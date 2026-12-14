#pragma once
#include <windows.h>
#include <shlobj.h>
#include <winrt/base.h>
#include <atomic>
#include <cstdio>
#include <share.h>
#include <mutex>
#include <thread>
#include <vector>
#include "Displays.h"
#include "Camera.h"
#include "Renderer.h"
#include "Topology.h"
#include "GTRefresh.h"

using std::wstring;
using std::vector;
inline wstring localTimeOf(const ImuSample& sample) {
    if(!sample.lastTick)return L"—";
    FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
    auto elapsed=std::chrono::steady_clock::now()-sample.receivedAt;
    ULARGE_INTEGER stamp{};stamp.LowPart=ft.dwLowDateTime;stamp.HighPart=ft.dwHighDateTime;
    stamp.QuadPart-=std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()/100;
    ft={stamp.LowPart,stamp.HighPart};
    FILETIME local{};SYSTEMTIME t{};
    FileTimeToLocalFileTime(&ft,&local); FileTimeToSystemTime(&local,&t);
    wchar_t buf[30];swprintf_s(buf,L"%02d:%02d:%02d.%03d",t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
    return buf;
}
inline wstring dataDirectory() {
    PWSTR path=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData,KF_FLAG_CREATE,nullptr,&path)))return {};
    wstring dir=wstring(path)+L"\\GT-Zone";CoTaskMemFree(path);
    CreateDirectoryW(dir.c_str(),nullptr);return dir;
}
enum class OutputMode { GT, Both };
struct Settings {
    DisplayRequest mode[4]={{3840,2160},{2560,1440},{1920,1080,DisplaySide::Left},{1920,1080,DisplaySide::Above}};
    Plane plane[4]={{0,0,2.4f,1.5f},{78,0,2.1f,1.5f},{-78,0,2.1f,1.5f},{0,49,2.1f,1.5f}};
    OutputMode output{OutputMode::GT};
    bool linkSpace{true};
    int number=1,prediction=6,stability=65;
    float fov=40.6f;
    pose::Calibration axes{};
    int count() const { return number; }
};
struct Destination {
    vector<DisplayInfo> screens;
    POINT desktopShift{};
    HMONITOR desktop{};
    RECT rect{};
    UINT hz{};
    bool operator==(const Destination& b)const{
        if(!EqualRect(&rect,&b.rect) || hz!=b.hz || screens.size()!=b.screens.size() ||
           desktopShift.x!=b.desktopShift.x || desktopShift.y!=b.desktopShift.y || desktop!=b.desktop)return false;
        for(size_t i=0;i<screens.size();++i)
            if(screens[i].monitor!=b.screens[i].monitor || screens[i].hz!=b.screens[i].hz ||
               !EqualRect(&screens[i].rect,&b.screens[i].rect))return false;
        return true;
    }
};
struct ViewRequest {
    const Destination& destination;
    HWND mirror{};
};
struct Diagnostics {
    RenderStats rates{};
    wstring note;
    bool live{};
    double hidToSubmit=-1;
};
constexpr UINT openView=WM_APP+21,closeView=WM_APP+22,finished=WM_APP+23,arranged=WM_APP+24;
class Session {
    std::thread thread;
    mutable std::mutex guard;
    Settings settings;
    vector<DisplayRequest> requestedLayout;
    Diagnostics status;
    std::atomic<bool> cancel{};
    std::atomic<ULONGLONG> changed{};
    HWND control{};
    void note(wstring text,bool live=false) {
        std::lock_guard lock(guard);
        status.note=std::move(text);status.live=live;
        if(!live){status.rates={};status.hidToSubmit=-1;}
    }
    void loop(Displays& displays,ScopedGTRefresh& gtMode,const Settings& initial,wstring& error) {
        Destination applied;
        Renderer renderer;
        HWND hwnd{};
        ULONGLONG nextCheck=0,badSince=0;
        unsigned restarts=0;
        bool wants120=std::any_of(initial.mode,initial.mode+initial.count(),
            [](const auto& screen){return screen.hz==120;});
        vector<Plane> planes(initial.count());
        while(!cancel) {
            vector<DisplayRequest> pending;
            {std::lock_guard lock(guard);pending.swap(requestedLayout);}
            if(!pending.empty()) {
                wstring why;
                bool success=displays.arrange(pending,why);
                SendMessageW(control,arranged,success,(LPARAM)&why);
                nextCheck=0;
            }
            auto now=GetTickCount64(),dirty=changed.load();
            if(!hwnd || now>=nextCheck || (dirty && now>=dirty)) {
                if(now>=dirty)changed.compare_exchange_strong(dirty,0);
                nextCheck=now+3500;
                Destination d;
                d.screens=displays.screens();
                topology::Snapshot topology;
                bool read=topology.read();
                d.desktopShift=displays.desktopShift();
                if(read)gtMode.observe(topology,d.desktopShift);
                bool ready=read && d.screens.size()==initial.count();
                if(ready && initial.output==OutputMode::Both){
                    auto display=topology.desktop();
                    if(display && std::none_of(d.screens.begin(),d.screens.end(),
                        [&](const auto& s){return s.monitor==display->monitor;}))d.desktop=display->monitor;
                }
                const auto gt=topology.gt();
                if(ready) {
                    ready=gt && !topology.mirrored();
                    if(ready && wants120 && gt->hz!=120 && !hwnd){
                        error=L"GT当前为"+std::to_wstring(gt->hz)+L"Hz，请切到120Hz后重试。";
                        return;
                    }
                    if(ready){d.rect=gt->rect;d.hz=gt->hz;}
                }
                if(!ready || !hwnd || !(applied==d)) {
                    if(hwnd) {
                        renderer.stop();SendMessageW(control,closeView,0,0);hwnd=nullptr;
                    }
                    if(!ready) {
                        if(d.screens.size()!=initial.count()){
                            if(!badSince) badSince=now;
                            if(now-badSince>9000){error=L"虚拟显示器已断开，请重新启动空间桌面。";return;}
                            note(L"等待Windows恢复虚拟扩展屏…");
                        } else note(topology.mirrored()?L"请在Win+P中选择扩展，等待GT独立输出…":L"等待GT重新连接，可按停止回收虚拟屏。");
                        Sleep(350);continue;
                    }
                    badSince=0;
                    applied=d;
                    ViewRequest request{applied};
                    hwnd=(HWND)SendMessageW(control,openView,0,(LPARAM)&request);
                    if(!hwnd) {if(!cancel)error=L"无法建立输出窗口。"; return;}
                    vector<HMONITOR> sources;
                    vector<unsigned> rates;
                    for(auto& screen:d.screens){sources.push_back(screen.monitor);rates.push_back(screen.hz);}
                    if(!renderer.start(hwnd,sources,error,d.hz,rates,request.mirror)) return;
                    note(L"正在等待首帧…");
                }
            }
            Settings cfg;
            {std::lock_guard lock(guard);cfg=settings;}
            std::copy_n(cfg.plane,initial.count(),planes.begin());
            renderer.waitForFrame();
            if(cancel)break;
            auto sample=imu.sample();
            auto q=camera.read(sample,cfg.axes);
            if(!renderer.draw(q.x,q.y,q.z,q.w,cfg.fov,planes,error)){
                renderer.stop();SendMessageW(control,closeView,0,0);hwnd=nullptr;
                if(++restarts>3)return;
                note(L"正在恢复捕获 · "+error);error.clear(); Sleep(450);continue;
            }
            auto stats=renderer.stats();
            now=GetTickCount64();
            bool ready=std::all_of(stats.widths,stats.widths+initial.count(),[](int width){return width>0;});
            if(ready) {
                restarts=0;
                std::lock_guard lock(guard);status.rates=stats;status.live=true;
                auto delta=stats.submittedAt-sample.receivedAt;
                bool tracked=sample.tracking && sample.lastTick && now-sample.lastTick<350;
                status.hidToSubmit=tracked && delta.count()>=0 ? std::chrono::duration<double,std::milli>(delta).count() : -1;
                status.note=tracked?L"空间锚定中":L"等待GT姿态恢复";
            }
        }
    }
    void run(Settings cfg) {
        wstring error;
        bool initialized=false;
        {
            ScopedGTRefresh gtMode;
            Displays displays;
            try{
                winrt::init_apartment();initialized=true;
                vector<DisplayRequest> requests(cfg.mode,cfg.mode+cfg.count());
                unsigned highest=0;
                for(auto& d:requests)highest=std::max(highest,d.hz);
                topology::Snapshot active;
                if(!active.read() || !active.gt() || active.mirrored() || !imu.sample().liveGT())
                    error=L"请连接GT并启用独立显示。";
                else if(gtMode.ensure(highest,error) && !cancel &&
                    displays.create(requests,error) && !cancel)loop(displays,gtMode,cfg,error);
            }catch(const winrt::hresult_error& e){error=e.message().c_str();}
            catch(...){error=L"建立空间桌面失败。";}
            SendMessageW(control,closeView,0,0);
            note(L"正在移回窗口并回收虚拟屏…");
            displays.close();
            if(!displays.cleanupError().empty()) error+=L" 回收失败："+displays.cleanupError();
            if(!displays.cleanupWarning().empty()) error+=L" "+displays.cleanupWarning();
            if(!gtMode.restore())error+=L" GT刷新率恢复失败。";
        }
        if(initialized)winrt::uninit_apartment();
        note(error.empty()?L"已结束空间桌面。":error);
        PostMessageW(control,finished,!error.empty(),0);
    }
public:
    Camera camera;
    Imu imu;
    void start(HWND h,const Settings& cfg){
        control=h;status={};settings=cfg;requestedLayout.clear();cancel=false;changed=0;camera.recenter();
        note(L"正在建立Windows扩展屏…");
        thread=std::thread([this,cfg]{run(cfg);});
    }
    void update(const Settings& cfg){std::lock_guard lock(guard); settings=cfg;}
    void arrange(vector<DisplayRequest> layout){std::lock_guard lock(guard); requestedLayout=std::move(layout);}
    void topologyChanged(){changed=GetTickCount64()+300;}
    Diagnostics diagnostics()const {std::lock_guard lock(guard);return status;}
    void stop(){cancel=true;}
    void join(){if(thread.joinable())thread.join();}
};
