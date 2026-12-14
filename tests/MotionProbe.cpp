// Build with GT_ZONE_MOTION and GT_ZONE_ACCEPTANCE. Measures different encoded
// desktop frames sampled from the GT back buffer, not panel scanout or photons.
#include "Displays.h"
#include "Topology.h"
#include "Renderer.h"
#include "Pose.h"
#include <d3d11_1.h>
#include <dxgi1_3.h>
#include <winrt/base.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <thread>

namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;

struct Overlay {
    HWND h{};
    explicit Overlay(RECT r) {
        h=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"GT-Zone motion test",
                          WS_POPUP,r.left,r.top,r.right-r.left,r.bottom-r.top,
                          nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!h)winrt::throw_last_error();
        SetWindowPos(h,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE|SWP_SHOWWINDOW);
    }
    ~Overlay(){ DestroyWindow(h); }
};
void pump(){
    MSG msg{};
    while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
        TranslateMessage(&msg);DispatchMessageW(&msg);
    }
}

// Independent foreground content, paced by the virtual display's own DXGI chain.
void produce(std::stop_token stop,RECT r,std::atomic<unsigned>& submitted){
    using winrt::check_hresult;
    using winrt::com_ptr;
    Overlay window(r);
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> base;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,base.put()));
    auto context=base.as<ID3D11DeviceContext1>();
    auto dxgi=device.as<IDXGIDevice1>();
    check_hresult(dxgi->SetMaximumFrameLatency(1));
    com_ptr<IDXGIAdapter> adapter;
    com_ptr<IDXGIFactory2> factory;
    check_hresult(dxgi->GetAdapter(adapter.put()));
    check_hresult(adapter->GetParent(IID_PPV_ARGS(factory.put())));
    const LONG w=r.right-r.left,h=r.bottom-r.top;
    DXGI_SWAP_CHAIN_DESC1 d{};
    d.Width=w;d.Height=h;d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count=1;d.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount=2;d.SwapEffect=DXGI_SWAP_EFFECT_FLIP_DISCARD;
    com_ptr<IDXGISwapChain1> chain;
    check_hresult(factory->CreateSwapChainForHwnd(device.get(),window.h,&d,nullptr,nullptr,chain.put()));
    com_ptr<ID3D11Texture2D> back;
    com_ptr<ID3D11RenderTargetView> view;
    check_hresult(chain->GetBuffer(0,IID_PPV_ARGS(back.put())));
    check_hresult(device->CreateRenderTargetView(back.get(),nullptr,view.put()));

    const float bg[]={.045f,.08f,.12f,1},blue[]={.08f,.45f,.78f,1};
    const RECT center{w/2-80,h/2-48,w/2+80,h/2+48};
    auto start=Clock::now();
    unsigned frame=0;
    while(!stop.stop_requested()){
        pump();
        double t=std::chrono::duration<double>(Clock::now()-start).count();
        LONG x=LONG(w*(.5+.18*std::sin(t*3.1)));
        RECT bar{x-12,h/3,x+12,h*2/3};
        // 256 distinct colours with nearly constant luminance. A repeated
        // screen image produces exactly the same code even as the view turns.
        int a=frame&15,b=(frame>>4)&15;
        const float code[]={(32+8*a)/255.f,(112-2*a-b)/255.f,(40+8*b)/255.f,1};
        context->ClearRenderTargetView(view.get(),bg);
        context->ClearView(view.get(),blue,&bar,1);
        context->ClearView(view.get(),code,&center,1);
        HRESULT hr=chain->Present(1,0);
        check_hresult(hr);
        if(hr==DXGI_STATUS_OCCLUDED){Sleep(10);continue;}
        submitted.store(++frame,std::memory_order_relaxed);
    }
}

bool test(const DisplayInfo& screen,unsigned hz){
    topology::Snapshot desktop;
    if(!desktop.read() || !desktop.gt() || desktop.mirrored())return false;
    const auto& gt=*desktop.gt();
    const auto display=std::find_if(desktop.outputs.begin(),desktop.outputs.end(),
        [&](const auto& o){return o.monitor==screen.monitor;});
    if(display==desktop.outputs.end())return false;
    printf("requested %u Hz | A %dx%d @ (%ld,%ld) %u Hz | GT %ldx%ld %u Hz\n",hz,
        screen.width,screen.height,screen.rect.left,screen.rect.top,display->hz,
        gt.rect.right-gt.rect.left,gt.rect.bottom-gt.rect.top,gt.hz);

    std::atomic<unsigned> submitted{};
    std::atomic<HRESULT> failure{S_OK};
    std::jthread content([&](std::stop_token stop){
        try{produce(stop,screen.rect,submitted);}
        catch(...){failure=winrt::to_hresult();}
    });
    Overlay output(gt.rect);
    Renderer renderer;
    std::wstring error;
    if(!renderer.start(output.h,{screen.monitor},error,gt.hz,{screen.hz})){
        printf("renderer: %s\n",winrt::to_string(error).c_str());return false;
    }
    std::vector<Plane> planes{{0,0,2.4f,1.5f}};
    auto start=Clock::now(),measure=start+2s;
    unsigned previous=0,changes=0,samples=0,draws=0,initial=0;
    bool havePixel=false;
    while(Clock::now()<measure+4s){
        pump();
        winrt::check_hresult(failure.load());
        renderer.waitForFrame();
        float t=std::chrono::duration<float>(Clock::now()-start).count();
        auto q=pose::fromAngles({std::sin(3.f*t),0,0});
        if(!renderer.draw(q.x,q.y,q.z,q.w,40.6f,planes,error)){
            printf("draw: %s\n",winrt::to_string(error).c_str());return false;
        }
        unsigned rgb{};
        bool ready=renderer.samplePixel(rgb);
        auto now=Clock::now();
        if(now<measure)continue;
        if(!draws){measure=now;initial=submitted.load();}
        ++draws;
        if(!ready)continue;
        ++samples;
        if(havePixel && rgb!=previous)++changes;
        previous=rgb;havePixel=true;
    }
    double seconds=std::chrono::duration<double>(Clock::now()-measure).count();
    auto stats=renderer.stats();
    printf("%.3f s | producer %.2f fps | render %.2f fps | sampled %.2f fps | changed content %.2f fps\n",
        seconds,(submitted.load()-initial)/seconds,draws/seconds,samples/seconds,changes/seconds);
    printf("last interval: WGC %.2f fps | renderer %.2f fps | texture %dx%d -> %dx%d\n",
        stats.captureFps[0],stats.fps,stats.widths[0],stats.heights[0],stats.outputWidth,stats.outputHeight);
    return changes>0 && display->hz==hz && stats.widths[0]==screen.width && stats.heights[0]==screen.height &&
        stats.outputWidth==gt.rect.right-gt.rect.left && stats.outputHeight==gt.rect.bottom-gt.rect.top;
}
}

int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment();
    unsigned hz=argc>1?_wtoi(argv[1]):120;
    int height=argc>2?_wtoi(argv[2]):2160;
    if(hz<1 || hz>240 || (height!=1080 && height!=1440 && height!=2160))return 2;
    topology::Snapshot before;
    if(!before.read() || !before.gt() || before.mirrored()){
        puts("Independent GT display required");return 2;
    }
    DisplayRequest request{height*16/9,height};
    request.hz=hz;
    if(before.outputs.size()==2 && !before.gt()->primary && before.gt()->rect.bottom==0){
        for(auto& o:before.outputs)if(o.primary){
            request.positioned=true;request.left=o.rect.right;
            request.top=(o.rect.bottom-height)/2;
        }
    }
    Displays displays;
    std::wstring error;
    if(!displays.create({request},error)){
        printf("create: %s\n",winrt::to_string(error).c_str());return 1;
    }
    bool ok=false;
    try{
        auto screens=displays.screens();
        ok=screens.size()==1 && screens[0].height==height && test(screens.front(),hz);
    }catch(const winrt::hresult_error& e){
        printf("D3D or window error 0x%08X\n",unsigned(e.code().value));
    }
    displays.close();
    if(!displays.cleanupError().empty() || !displays.cleanupWarning().empty()){
        printf("cleanup: %s\n",winrt::to_string(displays.cleanupError()+displays.cleanupWarning()).c_str());return 1;
    }
    return ok?0:1;
}
