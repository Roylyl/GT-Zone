#include <windows.h>
#include <winrt/base.h>
#include <cstdio>
#include <string>
#include <vector>
#include "Topology.h"
#include "Displays.h"
#include "Pose.h"
#include "Renderer.h"
#include "Pattern.h"
#include "Camera.h"

static void pump(unsigned ms=0) {
    auto end=GetTickCount64()+ms;
    do {
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);DispatchMessageW(&msg);
        }
        if(ms)Sleep(4);
    } while(GetTickCount64()<end);
}
static int failed=0;
static void expect(bool ok,const char* test) {
    printf("%s %s\n",ok?"PASS":"FAIL",test);
    failed+=!ok;
}
static bool nearColor(unsigned a,unsigned b) {
    for(int s:{0,8,16}) if(abs(int((a>>s)&255)-int((b>>s)&255))>16) return false;
    return true;
}
static void showError(std::wstring msg) {
    printf("Error: %s\n",winrt::to_string(msg).c_str());++failed;
}
static std::vector<std::wstring> monitorNames() {
    topology::Snapshot s; s.read();
    std::vector<std::wstring> result;
    for(auto& o:s.outputs) result.push_back(o.path+std::to_wstring(o.rect.left)+L","+std::to_wstring(o.rect.top)+L"/"+std::to_wstring(o.rect.right)+L","+std::to_wstring(o.rect.bottom));
    std::sort(result.begin(),result.end()); return result;
}
static void run(bool dual,bool withImu,bool mixed4k=false) {
    using namespace pose;
    auto previous=monitorNames();
    std::wstring error;
    Displays displays;
    std::vector<DisplayRequest> requests={{3840,2160}};
    if(mixed4k){
        topology::Snapshot initial;
        if(!initial.read() || !initial.gt() || initial.gt()->primary || initial.outputs.size()!=2 ||
           std::none_of(initial.outputs.begin(),initial.outputs.end(),[](const auto& o){
               return o.primary && o.rect.right==2560 && o.rect.bottom==1600;
           })){
            showError(L"Expected GT and 2560x1600 primary");return;
        }
        requests.front()={3840,2160,DisplaySide::Right,true,2560,-280};
    }
    if(dual) requests.push_back({2560,1440});
    printf("\n--- %s ---\n",dual?"dual":"single");
    if(!displays.create(requests,error)) {showError(error);return;}
    pump(250);
    auto screens=displays.screens();
    expect(screens.size()==requests.size(),"Windows monitor count");
    if(screens.size()!=requests.size()) return;
    std::vector<HMONITOR> sources;
    std::vector<HWND> cards;
    std::vector<Plane> planes;
    for(size_t i=0;i<screens.size();++i) {
        auto &s=screens[i];
        printf("  %s %d x %d @ %ld,%ld\n",winrt::to_string(s.name).c_str(),s.width,s.height,s.rect.left,s.rect.top);
        expect(s.monitor && s.width==requests[i].width && s.height==requests[i].height,"read back requested desktop mode");
        if(mixed4k)expect(s.rect.left==2560 && s.rect.top==-280,"4K desktop beside laptop panel");
        sources.push_back(s.monitor);
        planes.push_back({i?85.f:0.f,0,2.4f,1.5f});
        cards.push_back(pattern::show(s.rect,int(i)));
    }
    if(dual)expect(sources[0]!=sources[1] && screens[0].rect.right==screens[1].rect.left,"independent contiguous display paths");
    topology::Snapshot state; state.read();
    auto output=state.gt();
    if(mixed4k && !output){showError(L"GT output missing");return;}
    if(!output) for(auto& o:state.outputs) if(o.primary)output=&o;
    if(!output) {showError(L"Missing physical output");return;}
    auto r=output->rect; int w=r.right-r.left,h=r.bottom-r.top;
    printf("  Target %s %dx%d %u Hz\n",winrt::to_string(output->friendly).c_str(),w,h,output->hz);
    HWND wnd=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,L"STATIC",L"GT-Zone GPU test",WS_POPUP,
        r.left,r.top,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    SetWindowPos(wnd,HWND_TOPMOST,r.left,r.top,w,h,SWP_NOACTIVATE|SWP_SHOWWINDOW);
    Renderer renderer;
    Imu imu;
    if(withImu)imu.start();
    auto frame=[&](Quaternion q) {
        pump();
        if(!renderer.draw(q.x,q.y,q.z,q.w,40.6f,planes,error)){showError(error);return false;}
        return true;
    };
    if(!renderer.start(wnd,sources,error))showError(error);
    else {
        auto start=GetTickCount64();
        Camera camera;
        unsigned trackedFrames=0;
        std::vector<double> ages;
        while(GetTickCount64()-start<2600) {
            renderer.waitForFrame();
            auto q=identity;
            std::chrono::steady_clock::time_point arrival{};
            if(withImu){
                auto s=imu.sample();
                if(s.tracking && GetTickCount64()-s.lastTick<200){
                    q=camera.read(s);++trackedFrames;
                    arrival=s.receivedAt;
                }
            }
            if(!frame(q))break;
            if(arrival.time_since_epoch().count()>0){
                auto delta=renderer.stats().submittedAt-arrival;
                if(delta.count()>=0)ages.push_back(std::chrono::duration<double,std::milli>(delta).count());
            }
        }
        if(withImu){
            auto s=imu.sample();
            printf("  GT-driven frames %u, valid IMU packets %llu, rate %.1f Hz, last packet age %llu ms\n",trackedFrames,s.packets,s.hz,GetTickCount64()-s.lastTick);
            expect(trackedFrames>30 && s.tracking,"live HID -> pose fusion -> render loop");
            if(!ages.empty()){
                std::sort(ages.begin(),ages.end());
                printf("  Host HID receipt to Present call (not scanout): median %.3f ms, P95 %.3f ms (%zu frames)\n",
                    ages[ages.size()/2],ages[ages.size()*95/100],ages.size());
            }
            imu.stop();
        }
        auto stats=renderer.stats();
        printf("  GPU: texture %dx%d -> swapchain %dx%d\n",stats.widths[0],stats.heights[0],stats.outputWidth,stats.outputHeight);
        expect(stats.outputWidth==w && stats.outputHeight==h,"output swapchain matches active mode");
        printf("  FPS render %.2f  capture A %.2f  B %.2f  waitable %d\n",stats.fps,stats.captureFps[0],stats.captureFps[1],int(stats.waitable));
        expect(stats.fps>0 && stats.captureFps[0]>0 && (!dual || stats.captureFps[1]>0),"live rendering and capture");
        for(size_t i=0;i<requests.size();++i)
            expect(stats.widths[i]==requests[i].width && stats.heights[i]==requests[i].height,"WGC source texture retains native resolution");
        auto marker=[&](Quaternion q,int index,const char* title) {
            unsigned pixel=0;
            bool ok=frame(q)&&renderer.readPixel(w/2,h/2,pixel);
            printf("  RGB %06X expected %06X  ",pixel,pattern::colors[index]);
            expect(ok && nearColor(pixel,pattern::colors[index]),title);
        };
        marker(identity,4,"center");
        if(!dual) {
            // At the centre, 2.4m width at 1.5m projects to roughly twice the GT field.
            // Use the exact per-pixel horizontal projection to check a 2px line pair.
            const auto& s=screens[0];
            float scale=(w*0.5f)/tanf(XMConvertToRadians(40.6f/2))*(2.4f/1.5f)/s.width;
            int highest=0,lowest=255; unsigned value=0;
            for(int i=-14;i<14;++i) if(renderer.readPixel(w/2+i,h/2+int(100*scale),value)) {
                highest=std::max(highest,int(value&255));lowest=std::min(lowest,int(value&255));
            }
            printf("  Detail range %d..%d  ",lowest,highest);
            expect(highest-lowest>130,"2px stripes visible on 4K source");
            for(int i=0;i<4;++i){
                float x=(i%2?1.f:-1.f)*2.4f*(0.5f-160.f/s.width);
                float y=(i>=2?-1.f:1.f)*2.4f*(0.5f*s.height-160.f)/s.width;
                Angles a{XMConvertToDegrees(atan2f(x,1.5f)),XMConvertToDegrees(atan2f(y,hypotf(x,1.5f))),0};
                auto head=fromAngles(a);
                marker(relative(head,identity),i,"corner after yaw/pitch");
                if(!i){
                    // Same off-centre view into the 1px stripes under the NW text.
                    a.pitch=XMConvertToDegrees(atan2f(y-116*2.4f/s.width,hypotf(x,1.5f)));
                    wchar_t exe[MAX_PATH]{};GetModuleFileNameW(nullptr,exe,MAX_PATH);
                    std::wstring folder=exe;folder.resize(folder.find_last_of(L'\\')+1);
                    double direct=0,reduced=0;
                    bool compared=frame(fromAngles(a)) && renderer.compareDetail((folder+L"direct-4k.png").c_str(),
                        (folder+L"scaled-1080p.png").c_str(),direct,reduced);
                    printf("  View yaw %.2f pitch %.2f | adjacent green difference: 4K %.2f, 1080p %.2f\n",a.yaw,a.pitch,direct,reduced);
                    expect(compared && direct>reduced+20,"4K retains more detail than pre-shrunk 1080p at identical pose");
                    marker(relative(head,head),4,"recenter at nonzero yaw and pitch");
                }
            }
            marker(identity,4,"return to original anchor");
        } else {
            marker(fromAngles({85,0,0}),5,"turn to independent second display");
            marker(identity,4,"return to display A");
        }
    }
    renderer.stop(); DestroyWindow(wnd);
    for(auto card:cards)DestroyWindow(card);
    auto area=screens.back().rect;
    auto probe=CreateWindowExW(WS_EX_APPWINDOW,L"STATIC",L"GT-Zone • exit test",WS_OVERLAPPEDWINDOW,
        area.left+140,area.top+110,420,250,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    ShowWindow(probe,SW_SHOWNOACTIVATE);pump(100);
    expect(MonitorFromWindow(probe,MONITOR_DEFAULTTONULL)==sources.back(),"ordinary window on virtual desktop");
    displays.close();
    if(!displays.cleanupError().empty())showError(displays.cleanupError());
    pump(350);
    expect(monitorNames()==previous,"original display paths and positions restored");
    expect(MonitorFromWindow(probe,MONITOR_DEFAULTTONULL)!=nullptr,"window restored to physical desktop");
    DestroyWindow(probe);
}
int wmain(int argc,wchar_t** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment();
    auto q=pose::fromAngles({35,15,-5});
    auto a=pose::angles(pose::relative(q,pose::identity,{0,{true,false,true}}));
    expect(fabsf(pose::angles(q).yaw-35)<0.01f && a.yaw<0 && a.pitch>0,"axis calibration");
    bool gt=argc>1 && std::wstring(argv[1])==L"gt";
    if(argc>1 && std::wstring(argv[1])==L"mixed-4k") run(false,true,true);
    if(argc==1 || gt || std::wstring(argv[1])==L"single") run(false,gt);
    if(argc==1 || std::wstring(argv[1])==L"dual") run(true,false);
    printf("Failures: %d\n",failed);
    return failed?1:0;
}
