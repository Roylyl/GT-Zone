// Build with GT_ZONE_MOTION and GT_ZONE_ACCEPTANCE. Measures different encoded
// desktop frames sampled from the GT back buffer, not panel scanout or photons.
#include "Displays.h"
#include "Topology.h"
#include "Renderer.h"
#include "Camera.h"
#include "PoseTiming.h"
#include "ImuTrace.h"
// Use exactly the same internal Fusion decoder as ImuProbe. The motion
// target includes this translation unit instead of separately linking it.
#include "../src/Imu.cpp"
#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <dxgi1_5.h>
#include <winrt/base.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <optional>
#include <thread>

#pragma comment(lib, "d3dcompiler.lib")

namespace {
using Clock=std::chrono::steady_clock;
using namespace std::chrono_literals;

// Decode before changing the display layout. During rendering the latest
// report is selected by its recorded arrival time, never by frame number.
struct Replay {
    struct Entry {
        Clock::duration offset;
        PoseSample sample;
    };
    std::vector<Entry> entries;
    Clock::duration start{};

    bool load(const wchar_t* path,bool cursorCompare){
        trace::Reader reader;
        if(!reader.open(path) || reader.count()>1000000)return false;
        entries.reserve(size_t(reader.count()));
        std::optional<Fusion> fusion;
        TrackingOptions options{.responsive=true,.guardBias=true};
        ImuSample state;
        for(uint64_t n=0;n<reader.count();++n){
            trace::Frame f{};
            if(!reader.read(f))return false;
            if(!fusion || state.generation!=f.generation){
                fusion.emplace();
                state=ImuSample{};
                state.generation=f.generation;
                state.connected=state.tracking=state.gt=true;
            }
            const auto offset=std::chrono::duration_cast<Clock::duration>(std::chrono::nanoseconds(f.ns));
            if(!fusion->update(f.report.data(),Clock::time_point{}+1s+offset,state,
                              cursorCompare?15:6,cursorCompare?100:65,options))return false;
            entries.push_back({offset,state});
        }
        if(entries.back().offset<6s)return false;
        // Some recordings begin with several seconds of calibration. Keep
        // two seconds of lead-in and reserve a complete timed run afterwards.
        for(const auto& e:entries){
            if(e.offset>=2s && e.offset+5s<=entries.back().offset && e.sample.speedDps>=30.f){
                start=e.offset-2s;
                break;
            }
        }
        printf("GTIM: %zu reports, %.2f s; replay from %.3f s at 1x, including 2 s warmup.\n",
            entries.size(),hostMs(entries.back().offset)/1000.,hostMs(start)/1000.);
        return true;
    }
    bool read(Clock::time_point epoch,Clock::time_point now,size_t& index,ImuSample& sample) const {
        const auto due=start+(now-epoch);
        if(due>entries.back().offset)return false;
        while(index+1<entries.size() && entries[index+1].offset<=due)++index;
        const auto& item=entries[index];
        const auto age=due-item.offset;
        if(age>=350ms)return false;
        static_cast<PoseSample&>(sample)=item.sample;
        sample.receivedAt=now-age;
        sample.lastTick=GetTickCount64()-std::chrono::duration_cast<std::chrono::milliseconds>(age).count();
        return true;
    }
};

const topology::Output* outputFor(const topology::Snapshot& snapshot,bool replay){
    if(!replay)return snapshot.gt();
    // Match a built-in panel before considering another physical desktop.
    // Never use the virtual source or a GT in replay mode.
    for(size_t i=0;i<snapshot.outputs.size();++i){
        const auto& o=snapshot.outputs[i];
        if(o.desktop && !o.glasses && topology::isEmbedded(snapshot.paths[i].targetInfo.outputTechnology))
            return &o;
    }
    return snapshot.desktop();
}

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

// A bounded game-like scene on the producer's D3D device. One native-size
// triangle per content frame, with a fixed number of animated parallax layers.
// Retain the encoded marker for the same changed-frame test on both paths.
struct Scene {
    winrt::com_ptr<ID3D11VertexShader> vs;
    winrt::com_ptr<ID3D11PixelShader> ps;
    winrt::com_ptr<ID3D11Buffer> params;

    void start(ID3D11Device* device,ID3D11DeviceContext* ctx,LONG width,LONG height){
        static constexpr char source[]=R"(
            cbuffer Animation : register(b0) { float phase; };
            struct V {float4 position : SV_Position; float2 uv : TEXCOORD;};
            V vs(uint i : SV_VertexID){
                V o;
                o.uv=float2((i<<1)&2, i&2);
                o.position=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
                return o;
            }
            float4 ps(V v) : SV_Target {
                float3 col=lerp(float3(.04,.09,.19),float3(.45,.59,.76),v.uv.y);
                [unroll] for(int i=0;i<6;++i){
                    float s=v.uv.x*(5+i)+phase*(1+i*.5)+i;
                    float ridge=.38+i*.091+.061*sin(s)+.023*cos(s*2.4)+.008*sin(s*7.1);
                    col=lerp(col,float3(.22,.39,.50)*(1-i*.15),smoothstep(ridge-.001,ridge+.001,v.uv.y));
                }
                return float4(col,1);
            }
        )";
        auto compile=[&](const char* entry,const char* target){
            winrt::com_ptr<ID3DBlob> blob,errors;
            auto hr=D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,entry,target,
                               D3DCOMPILE_OPTIMIZATION_LEVEL3,0,blob.put(),errors.put());
            if(FAILED(hr) && errors)printf("producer shader: %s\n",static_cast<const char*>(errors->GetBufferPointer()));
            winrt::check_hresult(hr);
            return blob;
        };
        auto v=compile("vs","vs_5_0"),p=compile("ps","ps_5_0");
        winrt::check_hresult(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,vs.put()));
        winrt::check_hresult(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,ps.put()));
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth=16;
        desc.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        winrt::check_hresult(device->CreateBuffer(&desc,nullptr,params.put()));
        const D3D11_VIEWPORT vp{0,0,float(width),float(height),0,1};
        ctx->RSSetViewports(1,&vp);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.get(),nullptr,0);
        ctx->PSSetShader(ps.get(),nullptr,0);
        auto* buffer=params.get();
        ctx->PSSetConstantBuffers(0,1,&buffer);
    }
    void draw(ID3D11DeviceContext* ctx,ID3D11RenderTargetView* target,unsigned frame){
        const float animation[4]={frame*.01f};
        ctx->UpdateSubresource(params.get(),0,nullptr,animation,0,0);
        ctx->OMSetRenderTargets(1,&target,nullptr);
        ctx->Draw(3,0);
    }
};

// Independent foreground content, paced by the virtual display's own DXGI chain.
void produce(std::stop_token stop,RECT r,std::atomic<unsigned>& submitted,unsigned passes,bool uncapped){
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
    // Vary only the producer's swap chain. The GT always keeps its own
    // deadline, full-size source texture and regular output settings.
    if(uncapped){
        BOOL tearing=FALSE;
        auto f5=factory.try_as<IDXGIFactory5>();
        if(f5 && SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING,&tearing,sizeof(tearing))) && tearing)
            d.Flags|=DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    com_ptr<IDXGISwapChain1> chain;
    check_hresult(factory->CreateSwapChainForHwnd(device.get(),window.h,&d,nullptr,nullptr,chain.put()));
    com_ptr<ID3D11Texture2D> back;
    com_ptr<ID3D11RenderTargetView> view;
    check_hresult(chain->GetBuffer(0,IID_PPV_ARGS(back.put())));
    check_hresult(device->CreateRenderTargetView(back.get(),nullptr,view.put()));
    Scene scene;
    if(passes)scene.start(device.get(),context.get(),w,h);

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
        if(passes){
            for(unsigned pass=0;pass<passes;++pass)scene.draw(context.get(),view.get(),frame+pass);
        }
        else context->ClearRenderTargetView(view.get(),bg);
        context->ClearView(view.get(),blue,&bar,1);
        context->ClearView(view.get(),code,&center,1);
        HRESULT hr=chain->Present(uncapped?0:1,(d.Flags&DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING)?DXGI_PRESENT_ALLOW_TEARING:0);
        check_hresult(hr);
        if(hr==DXGI_STATUS_OCCLUDED){Sleep(10);continue;}
        submitted.store(++frame,std::memory_order_relaxed);
    }
}

void report(const char* label,const LatencyWindow& window){
    auto v=window.summary();
    if(v.count)printf("  %-32s n=%u P50/P95/P99 %.4f/%.4f/%.4f ms\n",label,v.count,v.p50,v.p95,v.p99);
    else printf("  %-32s no samples\n",label);
}

bool test(const DisplayInfo& screen,unsigned hz,bool late,const std::vector<pose::Quaternion>& input,Imu* imu,
          bool priority,unsigned passes,bool uncapped,bool sbs,bool cursor=false,float curve=0,
          const Replay* replay=nullptr){
    topology::Snapshot desktop;
    if(!desktop.read() || desktop.mirrored())return false;
    const auto target=outputFor(desktop,replay!=nullptr);
    if(!target || target->monitor==screen.monitor)return false;
    const auto& gt=*target;
    if(!replay && stereo::modeError(sbs,gt.rect,gt.signalWidth,gt.signalHeight))return false;
    const auto display=std::find_if(desktop.outputs.begin(),desktop.outputs.end(),
        [&](const auto& o){return o.monitor==screen.monitor;});
    if(display==desktop.outputs.end())return false;
    printf("requested %u Hz | A %dx%d @ (%ld,%ld) %u Hz | %s %ldx%ld %u Hz\n",hz,
        screen.width,screen.height,screen.rect.left,screen.rect.top,display->hz,
        replay?"physical panel":"GT",gt.rect.right-gt.rect.left,gt.rect.bottom-gt.rect.top,gt.hz);

    std::atomic<unsigned> submitted{};
    std::atomic<HRESULT> failure{S_OK};
    std::jthread content([&](std::stop_token stop){
        try{produce(stop,screen.rect,submitted,passes,uncapped);}
        catch(...){failure=winrt::to_hresult();}
    });
    Overlay output(gt.rect);
    Renderer renderer;
    std::wstring error;
    if(!renderer.start(output.h,{screen.monitor},error,gt.hz,{screen.hz},nullptr,priority,{sbs},cursor)){
        printf("renderer: %s\n",winrt::to_string(error).c_str());return false;
    }
    std::vector<Plane> planes{{0,0,2.4f,1.5f,curve}};
    printf("Horizontal arc %.0f deg\n",curve);
    const auto epoch=Clock::now();
    auto measure=epoch+2s;
    size_t replayIndex=0,replayBegin=0;
    float peakDps=0;
    unsigned previous=0,changes=0,samples=0,draws=0,initial=0,attempts=0,fast=0,initialStalls=0;
    Camera camera;
    unsigned generation=imu ? imu->poseSample().generation : 0;
    LatencyWindow software,hid,present,wait,capture,interval,age,pointer;
    Clock::time_point lastSubmit{};
    bool havePixel=false;
    while(attempts<input.size()){
        pump();
        winrt::check_hresult(failure.load());
        const auto now=Clock::now();
        const bool warmup=now<measure;
        if(!warmup && !attempts){
            measure=now;
            replayBegin=replayIndex;
            initial=submitted.load();
            initialStalls=renderer.stats().stalls;
        }
        if(now>measure+12s){puts("output stalled");return false;}
        if(late)renderer.waitForFrame(40.6f,planes);
        else renderer.waitForFrame();
        Clock::time_point usedAt{};
        const auto posePoll=Clock::now();
        auto q=input[attempts];
        if(imu || replay) {
            ImuSample sample;
            if(replay){
                if(!replay->read(epoch,posePoll,replayIndex,sample)){
                    puts("GTIM exhausted or interrupted; discarding this run.");
                    return false;
                }
                if(!warmup)peakDps=std::max(peakDps,sample.speedDps);
            }else sample=imu->poseSample();
            pose_timing::align(sample,replay?posePoll:Clock::now());
            if(!sample.liveGT() || (imu && sample.generation!=generation)){
                puts("HID stream interrupted; discarding this run.");
                return false;
            }
            q=camera.read(sample,{},&usedAt);
        }
        if(!renderer.draw(q.x,q.y,q.z,q.w,40.6f,planes,error)){
            printf("draw: %s\n",winrt::to_string(error).c_str());return false;
        }
        if(warmup)continue;
        ++attempts;
        auto frame=renderer.stats();
        if(!frame.presented)continue;
        software.push(hostMs(frame.submittedAt-posePoll));
        if(usedAt!=Clock::time_point{})hid.push(hostMs(frame.submittedAt-usedAt));
        present.push(frame.presentCpuMs);
        wait.push(frame.waitMs);
        capture.push(frame.captureMs);
        age.push(frame.desktopMs);
        pointer.push(frame.cursorMs);
        if(draws)interval.push(hostMs(frame.submittedAt-lastSubmit));
        lastSubmit=frame.submittedAt;
        if(frame.latePose)++fast;
        ++draws;
        unsigned rgb{};
        bool ready=renderer.samplePixel(rgb);
        if(!ready)continue;
        ++samples;
        if(havePixel && rgb!=previous)++changes;
        previous=rgb;havePixel=true;
    }
    double seconds=std::chrono::duration<double>(Clock::now()-measure).count();
    auto stats=renderer.stats();
    printf("%s | %s poses %u | presented %u | skipped %u | late path %u\n",
        late?"late":"baseline",imu?"HID":replay?"GTIM":"synthetic",attempts,draws,attempts-draws,fast);
    printf("scheduling %s | MMCSS %d | CPU boost %d | GPU priority %+d | stalls after warmup %u\n",
        priority?"priority":"original",int(stats.mmcss),int(stats.cpuBoost),stats.gpuPriority,stats.stalls-initialStalls);
    if(imu){
        auto reading=imu->sample();
        printf("GT IMU %.1f Hz, last sample age %llu ms\n",reading.hz,GetTickCount64()-reading.lastTick);
        report("Host HID receipt -> Present",hid);
    }else if(replay){
        printf("GTIM advanced %zu reports; peak %.2f deg/s. Recorded input timing, no live HID.\n",
               replayIndex-replayBegin,peakDps);
        report("Replay timestamp -> Present",hid);
    }
    report("Pose poll -> Present",software);
    report("CPU in Present",present);
    report("DXGI wait + pacing",wait);
    report("WGC pull + issue GPU copies",capture);
    report("Present call spacing",interval);
    printf("manual cursor requested %d, active mask %u\n",int(cursor),stats.cursorMask);
    report("WGC A pickup -> Present",age);
    report("GetCursorInfo -> Present",pointer);
    printf("%.3f s | producer %.2f fps | render %.2f fps | sampled %.2f fps | %s %.2f/s\n",
        seconds,(submitted.load()-initial)/seconds,draws/seconds,samples/seconds,
        (imu || replay)?"centre pixel transitions (includes head motion)":"changed desktop frames",changes/seconds);
    printf("last interval: WGC %.2f fps | renderer %.2f fps | texture %dx%d -> %dx%d\n",
        stats.captureFps[0],stats.fps,stats.widths[0],stats.heights[0],stats.outputWidth,stats.outputHeight);
    if(stats.dxgiFps>=0)printf("last interval: DXGI %.2f fps\n",stats.dxgiFps);
    else puts("last interval: DXGI statistics unavailable");
    // A wearer can look away from the centre marker. Its colour transitions
    // only measure content rate on the deterministic centre-facing path.
    return ((imu || replay) ? hid.summary().count>0 : changes>0) && (!late || fast==draws) && display->hz==hz &&
        (!replay || (replayIndex>replayBegin && stats.captureFps[0]>0 && submitted.load()>initial)) &&
        stats.widths[0]==screen.width && stats.heights[0]==screen.height &&
        stats.outputWidth==gt.rect.right-gt.rect.left && stats.outputHeight==gt.rect.bottom-gt.rect.top;
}
}

int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment();
    if(argc==2 && !wcscmp(argv[1],L"--warp")){
        std::wstring error;
        if(!Renderer::checkSoftwareRenderer(error)){
            printf("FAIL: %s\n",winrt::to_string(error).c_str());
            return 1;
        }
        puts("PASS D3D11 WARP: native 4K -> 1080p, 1-4 planes, baseline vs late vs reused matrices");
        puts("Offscreen software rendering only. No WGC, swap chain, GT or latency measurement.");
        return 0;
    }
    unsigned hz=argc>1?_wtoi(argv[1]):120;
    int height=argc>2?_wtoi(argv[2]):2160;
    bool compare=false,late=false,live=false,priorityCompare=false,uncapped=false,sbs=false;
    bool cursorCompare=false,wide=false;
    const wchar_t* tracePath=nullptr;
    int curve=0;
    unsigned passes=0;
    for(int i=3;i<argc;++i){
        if(!wcscmp(argv[i],L"--compare"))compare=true;
        else if(!wcscmp(argv[i],L"--late"))late=true;
        else if(!wcscmp(argv[i],L"--live"))live=true;
        else if(!wcscmp(argv[i],L"--replay") && i+1<argc && !tracePath)tracePath=argv[++i];
        else if(!wcscmp(argv[i],L"--cursor-compare"))cursorCompare=true;
        else if(!wcscmp(argv[i],L"--wide"))wide=true;
        else if(!wcscmp(argv[i],L"--curve") && i+1<argc){
            curve=_wtoi(argv[++i]);
            if(curve<0 || curve>180)return 2;
        }
        else if(!wcscmp(argv[i],L"--sbs"))sbs=true;
        else if(!wcscmp(argv[i],L"--priority-compare"))priorityCompare=true;
        else if(!wcscmp(argv[i],L"--uncapped"))uncapped=true;
        else if(!wcscmp(argv[i],L"--workload"))passes=1;
        else if(!wcscmp(argv[i],L"--passes") && i+1<argc){
            passes=_wtoi(argv[++i]);
            if(passes<1 || passes>24)return 2;
        }
        else return 2;
    }
    if(priorityCompare && (compare || late || live)){
        puts("--priority-compare uses a fixed sampling path; omit --compare, --late and --live.");
        return 2;
    }
    if((late && compare) || hz<1 || hz>240 || (height!=1080 && height!=1440 && height!=2160))return 2;
    if((cursorCompare && (compare || priorityCompare)) || (wide && height!=1440))return 2;
    std::optional<Replay> replay;
    if(tracePath){
        if(live || sbs){puts("--replay requires 2D output without --live.");return 2;}
        replay.emplace();
        if(!replay->load(tracePath,cursorCompare)){
            puts("Invalid or too short GTIM recording (minimum 6 seconds).");return 2;
        }
    }
    hz=stereo::effectiveHz(sbs,hz);
    topology::Snapshot before;
    if(!before.read() || !outputFor(before,replay.has_value()) || before.mirrored()){
        puts(replay?"Independent non-GT physical display required":"Independent GT display required");return 2;
    }
    const auto& gt=*outputFor(before,replay.has_value());
    printf("%s signal %ux%u, %u Hz, %s\n",replay?"Physical display":"GT",
           gt.signalWidth,gt.signalHeight,gt.hz,sbs?"Full SBS":"2D");
    if(!replay && (stereo::modeError(sbs,gt.rect,gt.signalWidth,gt.signalHeight) || (sbs && gt.hz!=stereo::refreshHz))){
        puts("Requested mode does not match active GT signal");return 2;
    }
    std::unique_ptr<Imu> imu;
    if(live){
        imu=std::make_unique<Imu>();
        if(cursorCompare){
            imu->configure({.responsive=true,.guardBias=true});
            imu->setTuning(15,100);
        }
        imu->start();
        auto until=Clock::now()+5s;
        while(!imu->poseSample().liveGT() && Clock::now()<until)Sleep(25);
        if(!imu->poseSample().liveGT()){
            puts("Live GT HID stream required");return 2;
        }
    }
    DisplayRequest request{wide?3840:height*16/9,height};
    request.hz=hz;
    if(!replay && !sbs && before.outputs.size()==2 && !gt.primary && gt.rect.bottom==0){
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
        // Repeat the identical ordered pose sequence. Video activity and OS/GPU
        // scheduling are live. Pixel sampling is included on both paths.
        unsigned rate=gt.hz ? gt.hz : hz;
        std::vector<pose::Quaternion> poses;
        for(unsigned i=0;i<std::min(512u,rate*4);++i)
            poses.push_back(pose::fromAngles({std::sin(3.f*i/rate),0,0}));
        const auto recorded=replay?&*replay:nullptr;
        puts(replay?"GTIM replay, prefused; physical panel output. No live HID, GT or optical latency measurement.":
             live?"Live HID. Motion varies between runs. Host software only, not motion-to-photon latency.":
                  "Host software only; synthetic orientation, no HID or optical latency.");
        if(uncapped)puts("Producer Present sync interval 0. Measured producer rate counts submissions.");
        if(passes)printf("Producer workload: animated full-resolution terrain and a frame marker, %u draws per frame.\n",passes);
        if(priorityCompare)puts("Scheduling comparison: original, then prioritized. Identical pose input; live OS and GPU scheduling.");
        ok=screens.size()==1 && screens[0].height==height && screens[0].width==request.width &&
           test(screens.front(),hz,late,poses,imu.get(),!priorityCompare,passes,uncapped,sbs,false,float(curve),recorded);
        if(ok && (compare || priorityCompare))ok=test(screens.front(),hz,compare,poses,imu.get(),true,passes,uncapped,sbs,false,float(curve),recorded);
        if(ok && cursorCompare)ok=test(screens.front(),hz,late,poses,imu.get(),true,passes,uncapped,sbs,true,float(curve),recorded);
    }catch(const winrt::hresult_error& e){
        printf("D3D or window error 0x%08X\n",unsigned(e.code().value));
    }
    displays.close();
    if(!displays.cleanupError().empty() || !displays.cleanupWarning().empty()){
        printf("cleanup: %s\n",winrt::to_string(displays.cleanupError()+displays.cleanupWarning()).c_str());return 1;
    }
    topology::Snapshot after;
    bool restored=after.read() && after.outputs.size()==before.outputs.size();
    for(const auto& a:before.outputs)
        restored &= std::any_of(after.outputs.begin(),after.outputs.end(),[&](const auto& b){
            return a.path==b.path && a.hz==b.hz && a.primary==b.primary && EqualRect(&a.rect,&b.rect);
        });
    puts(restored?"PASS original display layout and refresh rates restored":"FAIL display layout changed");
    return ok && restored?0:1;
}
