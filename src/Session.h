#pragma once
#include <windows.h>
#include <shlobj.h>
#include <winrt/base.h>
#include <atomic>
#include <format>
#include <cstdio>
#include <share.h>
#include <mutex>
#include <thread>
#include <vector>
#include "Displays.h"
#include "Camera.h"
#include "PoseTiming.h"
#include "CaptureControl.h"
#include "Renderer.h"
#include "Topology.h"
#include "GTRefresh.h"
#include "Stereo.h"
#include "GTToolService.h"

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
    bool sbs{};
    int ipdMm=stereo::defaultIpdMm;
    bool linkSpace{true};
    bool latePose{};
    bool prioritizeGT{true};
    bool fastCursor{true};
    bool fullSbsCapture{};
    unsigned recordingHeight{2160},recordingFps{60},recordingEye{};
    bool recordAudio{true};
    int driverCleanup=driver_cleanup::automatic;
    int number=1,prediction=6,stability=65;
    float fov=40.6f;
    pose::Calibration axes{};
    int count() const { return number; }
    // mode[] keeps the user's independent 2D preferences. Only the copy
    // handed to the display driver and layout editor is constrained by SBS.
    unsigned refresh(int i) const { return stereo::effectiveHz(sbs,mode[i].hz); }
    vector<DisplayRequest> requests() const {
        vector<DisplayRequest> result(mode,mode+count());
        for(int i=0;i<count();++i)result[i].hz=refresh(i);
        return result;
    }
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
    wstring driverReport;
    bool live{};
    double hidToSubmit=-1;
    LatencySummary submitMs{},presentMs{},waitMs{},captureMs{},intervalMs{};
    LatencySummary desktopMs{},cursorMs{};
};
constexpr UINT openView=WM_APP+21,closeView=WM_APP+22,finished=WM_APP+23,arranged=WM_APP+24;
class Session {
    std::thread thread;
    mutable std::mutex guard;
    Settings settings;
    vector<DisplayRequest> requestedLayout;
    Diagnostics status;
    std::atomic<bool> cancel{},ending{};
    std::atomic<ULONGLONG> changed{};
    HWND control{};
    ULONGLONG nextPoll{};
    vector<topology::Output> observed;
    static bool sameTopology(const vector<topology::Output>& a,const vector<topology::Output>& b){
        if(a.size()!=b.size())return false;
        for(auto& x:a)if(std::none_of(b.begin(),b.end(),[&](const auto& y){
            return x.monitor==y.monitor && x.path==y.path && x.gdi==y.gdi &&
                x.primary==y.primary && x.hz==y.hz && x.signalWidth==y.signalWidth &&
                x.signalHeight==y.signalHeight && EqualRect(&x.rect,&y.rect);
        }))return false;
        return true;
    }
    void note(wstring text,bool live=false) {
        std::lock_guard lock(guard);
        status.note=std::move(text);status.live=live;
        if(!live){
            status.rates={};status.hidToSubmit=-1;
            status.submitMs=status.presentMs=status.waitMs=status.captureMs=status.intervalMs={};
            status.desktopMs=status.cursorMs={};
        }
    }
    void loop(Displays& displays,ScopedGTRefresh& gtMode,const Settings& initial,wstring& error) {
        Destination applied;
        Renderer renderer;
        HWND hwnd{};
        ULONGLONG badSince=0;
        bool recheck=true;
        unsigned restarts=0;
        bool wants120=!initial.sbs && std::any_of(initial.mode,initial.mode+initial.count(),
            [](const auto& screen){return screen.hz==120;});
        vector<Plane> planes(initial.count());
        LatencyWindow submits,presents,waits,captures,intervals,desktops,cursors;
        unsigned generation{};
        bool lastLate=false, measured=false;
        ULONGLONG nextSummary=0;
        while(!cancel) {
            if(!displays.healthy()){error=L"虚拟显示驱动已断开";break;}
            vector<DisplayRequest> pending;
            {std::lock_guard lock(guard);pending.swap(requestedLayout);}
            if(!pending.empty()) {
                wstring why;
                if(initial.sbs)for(auto& request:pending)request.hz=stereo::refreshHz;
                bool success=displays.arrange(pending,why);
                SendMessageW(control,arranged,success,(LPARAM)&why);
                recheck=true;
            }
            auto now=GetTickCount64(),dirty=changed.load();
            if(!hwnd || recheck || (dirty && now>=dirty)) {
                if(now>=dirty)changed.compare_exchange_strong(dirty,0);
                recheck=false;
                Destination d;
                d.screens=displays.screens();
                topology::Snapshot topology;
                bool read=topology.read();
                d.desktopShift=displays.desktopShift();
                if(read){
                    gtMode.observe(topology,d.desktopShift);
                    std::lock_guard lock(guard);
                    observed=topology.outputs;
                }
                bool ready=read && d.screens.size()==initial.count();
                if(ready && initial.output==OutputMode::Both){
                    auto display=topology.desktop();
                    if(display && std::none_of(d.screens.begin(),d.screens.end(),
                        [&](const auto& s){return s.monitor==display->monitor;}))d.desktop=display->monitor;
                }
                const auto gt=topology.gt();
                if(read && gt && !topology.mirrored() &&
                   stereo::modeError(initial.sbs,gt->rect,gt->signalWidth,gt->signalHeight)){
                    error=L"GT显示模式已改变，空间桌面已停止。";
                    return;
                }
                if(ready) {
                    ready=gt && !topology.mirrored();
                    if(ready && initial.sbs && (gt->hz!=stereo::refreshHz ||
                        std::any_of(d.screens.begin(),d.screens.end(),[](const auto& screen){
                            return screen.hz!=stereo::refreshHz;
                        }))){
                        error=L"SBS-3D模式要求GT和所有虚拟屏均为60Hz。";
                        return;
                    }
                    if(ready && wants120 && gt->hz!=120 && !hwnd){
                        error=L"GT当前为"+std::to_wstring(gt->hz)+L"Hz，请切到120Hz后重试。";
                        return;
                    }
                    if(ready){d.rect=gt->rect;d.hz=gt->hz ? gt->hz : 120;}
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
                        } else {
                            badSince=0;
                            note(topology.mirrored()?L"请在Win+P中选择扩展，等待GT独立输出…":L"等待GT重新连接，可按停止回收虚拟屏。");
                        }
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
                    if(!renderer.start(hwnd,sources,error,d.hz,rates,request.mirror,initial.prioritizeGT,
                                       {initial.sbs,initial.ipdMm},initial.fastCursor)) return;
                    measured=false;
                    note(L"正在等待首帧…");
                }
            }
            Settings cfg;
            {std::lock_guard lock(guard);cfg=settings;}
            std::copy_n(cfg.plane,initial.count(),planes.begin());
            renderer.captureTo(capture,cfg.fullSbsCapture,cfg.recordAudio,cfg.recordingHeight,cfg.recordingFps,cfg.recordingEye);
            if(cfg.latePose)renderer.waitForFrame(cfg.fov,planes);
            else renderer.waitForFrame();
            if(cancel)break;
            auto sample=imu.poseSample();
            pose_timing::align(sample,std::chrono::steady_clock::now());
            std::chrono::steady_clock::time_point usedAt{};
            auto q=camera.read(sample,cfg.axes,&usedAt);
            if(!renderer.draw(q.x,q.y,q.z,q.w,cfg.fov,planes,error)){
                renderer.stop();SendMessageW(control,closeView,0,0);hwnd=nullptr;
                if(++restarts>3)return;
                note(L"正在恢复捕获 · "+error);error.clear(); Sleep(450);continue;
            }
            auto stats=renderer.stats();
            // The GT signal stays at 60 Hz in SBS. Between two successful
            // presents, a faster single-eye movie gets a fresh pose of its own.
            if(stats.presented && renderer.waitForVideo() && !cancel && displays.healthy()){
                auto extra=imu.poseSample();
                pose_timing::align(extra,std::chrono::steady_clock::now());
                auto pose=camera.read(extra,cfg.axes);
                renderer.drawVideo(pose.x,pose.y,pose.z,pose.w,cfg.fov,planes);
            }
            now=GetTickCount64();
            bool ready=std::all_of(stats.widths,stats.widths+initial.count(),[](int width){return width>0;});
            if(ready) {
                restarts=0;
                const bool tracked=sample.liveGT();
                // Reset on a new connection or path. Comparisons should never
                // mix baseline with late-pose frames, or pre/post reconnect.
                if(!measured || generation!=sample.generation || (stats.presented && lastLate!=stats.latePose)){
                    submits.reset();presents.reset();waits.reset();captures.reset();intervals.reset();
                    desktops.reset();cursors.reset();
                    generation=sample.generation;lastLate=stats.latePose;measured=true;
                    nextSummary=0;
                }
                double age=-1;
                if(stats.presented){
                    if(usedAt!=std::chrono::steady_clock::time_point{} && usedAt<=stats.submittedAt){
                        age=hostMs(stats.submittedAt-usedAt);
                        submits.push(age);
                    }
                    presents.push(stats.presentCpuMs);
                    waits.push(stats.waitMs);
                    captures.push(stats.captureMs);
                    intervals.push(stats.intervalMs);
                    desktops.push(stats.desktopMs);
                    cursors.push(stats.cursorMs);
                }
                if(!tracked)submits.reset();
                // Do not sort on every frame or while holding the UI mutex.
                bool publish=now>=nextSummary;
                LatencySummary submit{},present{},wait{},capture{},interval{},desktop{},cursor{};
                if(publish){
                    nextSummary=now+250;
                    submit=submits.summary();present=presents.summary();
                    wait=waits.summary();capture=captures.summary();interval=intervals.summary();
                    desktop=desktops.summary();cursor=cursors.summary();
                }
                std::lock_guard lock(guard);status.rates=stats;status.live=true;
                status.hidToSubmit=age;
                if(publish){
                    status.submitMs=submit;status.presentMs=present;
                    status.waitMs=wait;status.captureMs=capture;status.intervalMs=interval;
                    status.desktopMs=desktop;status.cursorMs=cursor;
                }
                if(!tracked)status.submitMs={};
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
                auto requests=cfg.requests();
                unsigned highest=0;
                for(auto& d:requests)highest=std::max(highest,d.hz);
                topology::Snapshot active;
                if(!active.read() || !active.gt() || active.mirrored() || !imu.sample().liveGT())
                    error=L"请连接GT并启用独立显示。";
                else if(auto why=stereo::modeError(cfg.sbs,active.gt()->rect,active.gt()->signalWidth,active.gt()->signalHeight))
                    error=why;
                else if(gtMode.ensure(highest,error,cfg.sbs) && !cancel &&
                    displays.create(requests,error) && !cancel)loop(displays,gtMode,cfg,error);
            }catch(const winrt::hresult_error& e){error=e.message().c_str();}
            catch(...){error=L"建立空间桌面失败。";}
            SendMessageW(control,closeView,0,0);
            note(L"正在移回窗口并回收虚拟屏…");
            displays.close();
            if(!displays.cleanupError().empty()) error+=L" 回收失败："+displays.cleanupError();
            if(!displays.cleanupWarning().empty()) error+=L" "+displays.cleanupWarning();
            if(!gtMode.restore())error+=L" GT刷新率恢复失败。";
            // Best effort. A cleanup issue must not fail display restoration
            // or cause an error dialog on the UI thread during shutdown.
            if(initialized && cancel && error.empty() && !ending && displays.retirement().restored &&
               displays.retirement().removedAll && cfg.driverCleanup!=driver_cleanup::off){
                try {
                    auto result=gt_tool::service({cfg.driverCleanup==driver_cleanup::always?L"always":L"auto"});
                    auto report=std::format(L"GT-Tool cleanup policy={} result={}",cfg.driverCleanup,result);
                    std::lock_guard lock(guard);
                    status.driverReport=std::move(report);
                } catch(...) {}
            }
        }
        if(initialized)winrt::uninit_apartment();
        note(error.empty()?L"已结束空间桌面。":error);
        PostMessageW(control,finished,!error.empty(),0);
    }
public:
    Camera camera;
    Imu imu;
    gt_capture::Control capture;
    void start(HWND h,const Settings& cfg){
        nextPoll=0;observed.clear();ending=false;
        control=h;status={};settings=cfg;requestedLayout.clear();cancel=false;changed=0;camera.recenter();
        note(L"正在建立Windows扩展屏…");
        thread=std::thread([this,cfg]{run(cfg);});
    }
    void update(const Settings& cfg){std::lock_guard lock(guard); settings=cfg;}
    void arrange(vector<DisplayRequest> layout){std::lock_guard lock(guard); requestedLayout=std::move(layout);}
    // WM_DISPLAYCHANGE remains the fast path. Do the periodic safety check
    // on the UI timer, never inside the 8.33 ms render budget. Only a change
    // requires a full, serialized re-enumeration of the owned displays.
    void pollTopology(ULONGLONG now){
        if(now<nextPoll || cancel || changed.load())return;
        nextPoll=now+3500;
        topology::Snapshot current;
        if(!current.read())return;
        std::lock_guard lock(guard);
        if(!sameTopology(observed,current.outputs))topologyChanged();
    }
    void topologyChanged(){changed=GetTickCount64()+300;}
    Diagnostics diagnostics()const {std::lock_guard lock(guard);return status;}
    void shutdown(){ending=true;cancel=true;}
    void stop(){cancel=true;}
    void join(){if(thread.joinable())thread.join();}
};
