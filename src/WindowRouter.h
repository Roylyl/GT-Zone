#pragma once
#include "Displays.h"
#include "WindowTransfer.h"
#include <array>

// Installed on the console thread during GT fullscreen only. WinEvent callbacks
// just queue top-level HWNDs. Let apps finish their own startup placement first.
class WindowRouter {
    struct Request {
        HWND window{};
        DWORD thread{};
        ULONGLONG due{};
        int attempts{};
    };
    HWND view{};
    HMONITOR source{};
    RECT sourceRect{};
    DisplayInfo target;
    HWINEVENTHOOK shown{}, activated{};
    inline static WindowRouter* owner{};
    std::array<Request,128> pending{};
    bool queued{};

    static void CALLBACK notify(HWINEVENTHOOK hook,DWORD event,HWND window,LONG object,LONG child,DWORD,DWORD){
        if(!owner || !window || (hook!=owner->shown && hook!=owner->activated))return;
        if(event==EVENT_OBJECT_SHOW && (object!=OBJID_WINDOW || child!=CHILDID_SELF))return;
        if(GetAncestor(window,GA_ROOT)!=window)return;
        owner->enqueue(window,false);
    }
    bool enqueue(HWND h,bool manual){
        DWORD pid{};
        auto thread=GetWindowThreadProcessId(h,&pid);
        if(!thread || pid==GetCurrentProcessId())
            return false;
        Request* free=nullptr;
        for(auto& entry:pending){
            if(entry.window==h && entry.thread==thread)return true;
            if(!entry.window && !free)free=&entry;
        }
        if(!free)return false;
        *free={h,thread,GetTickCount64()+(manual?0:100),0};
        queued=true;
        return true;
    }
    bool valid()const{
        MONITORINFO src{sizeof(src)};
        MONITORINFOEXW dst{};dst.cbSize=sizeof(dst);
        return view && IsWindowVisible(view) && !IsIconic(view) && source && source!=target.monitor &&
            MonitorFromWindow(view,MONITOR_DEFAULTTONULL)==source &&
            GetMonitorInfoW(source,&src) && EqualRect(&src.rcMonitor,&sourceRect) &&
            GetMonitorInfoW(target.monitor,&dst) && EqualRect(&dst.rcMonitor,&target.rect) &&
            target.name==dst.szDevice;
    }
    static BOOL CALLBACK collect(HWND window,LPARAM context){
        auto& router=*reinterpret_cast<WindowRouter*>(context);
        if(MonitorFromWindow(window,MONITOR_DEFAULTTONULL)==router.source &&
           !IsIconic(window) && WindowTransfer::eligible(window))router.enqueue(window,true);
        return TRUE;
    }
public:
    struct Result {int moved{},failed{};};
    ~WindowRouter(){stop();}
    void stop(){
        if(owner==this)owner=nullptr;
        if(shown)UnhookWinEvent(shown);
        if(activated)UnhookWinEvent(activated);
        shown=activated=nullptr;
        pending={};queued=false;
        view=nullptr;source=nullptr;
    }
    bool start(HWND output,RECT gt,const DisplayInfo& screenA,bool automatic){
        stop();
        view=output;sourceRect=gt;source=MonitorFromRect(&gt,MONITOR_DEFAULTTONULL);
        target=screenA;
        if(!automatic)return true;
        owner=this;
        constexpr DWORD flags=WINEVENT_OUTOFCONTEXT|WINEVENT_SKIPOWNPROCESS;
        shown=SetWinEventHook(EVENT_OBJECT_SHOW,EVENT_OBJECT_SHOW,nullptr,notify,0,0,flags);
        activated=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,notify,0,0,flags);
        return shown && activated;
    }
    bool recover(){
        if(!valid())return false;
        if(!EnumWindows(collect,reinterpret_cast<LPARAM>(this)))return false;
        return queued;
    }
    Result tick(){
        Result result;
        if(!queued)return result;
        if(!valid()){pending={};queued=false;return result;}
        auto now=GetTickCount64();
        queued=false;
        for(auto& req:pending){
            auto h=req.window;
            if(!h)continue;
            if(req.due>now){queued=true;continue;}
            if(GetWindowThreadProcessId(h,nullptr)!=req.thread || !IsWindowVisible(h) || IsIconic(h)){
                req={};continue;
            }
            auto monitor=MonitorFromWindow(h,MONITOR_DEFAULTTONULL);
            if(monitor!=source){
                if(req.attempts && monitor==target.monitor)++result.moved;
                req={};continue;
            }
            if(!WindowTransfer::eligible(h)){req={};continue;}
            GUITHREADINFO gui{sizeof(gui)};
            if(GetGUIThreadInfo(req.thread,&gui) && (gui.flags&GUI_INMOVESIZE)){
                req={};continue;
            }
            if(req.attempts>=2 || !WindowTransfer(h,source).moveTo(target.monitor,true)){
                ++result.failed;req={};continue;
            }
            ++req.attempts;
            req.due=now+350;
            queued=true;
        }
        return result;
    }
};
