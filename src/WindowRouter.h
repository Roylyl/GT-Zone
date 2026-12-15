#pragma once
#include "Displays.h"
#include "WindowTransfer.h"
#include <optional>
#include <vector>

// Installed on the console thread during GT fullscreen only. WinEvent callbacks
// just queue top-level HWNDs. Let apps finish their own startup placement first.
class WindowRouter {
public:
    // Captured before Windows changes the desktop origin. A hotplug profile
    // can put an existing window on B, off-screen, or back on the original GT.
    struct Startup {
        bool armed{};
        std::vector<WindowTransfer> existing;

        void capture(bool onlyGT,RECT gt){
            existing.clear();
            armed=onlyGT;
            if(!armed)return;
            auto monitor=MonitorFromRect(&gt,MONITOR_DEFAULTTONULL);
            if(!monitor)return;
            struct Context { HMONITOR monitor; Startup* state; } ctx{monitor,this};
            EnumWindows([](HWND h,LPARAM param)->BOOL{
                const auto& c=*reinterpret_cast<Context*>(param);
                DWORD pid{};
                if(GetWindowThreadProcessId(h,&pid) && pid!=GetCurrentProcessId() &&
                   MonitorFromWindow(h,MONITOR_DEFAULTTONEAREST)==c.monitor && WindowTransfer::eligible(h))
                    c.state->existing.emplace_back(h,c.monitor);
                return TRUE;
            },reinterpret_cast<LPARAM>(&ctx));
        }
    };
private:
    struct Request {
        HWND window{};
        DWORD thread{};
        ULONGLONG due{};
        int attempts{};
        std::optional<WindowTransfer> original;
    };
    HWND view{};
    HMONITOR source{};
    RECT sourceRect{};
    DisplayInfo target;
    HWINEVENTHOOK shown{}, activated{};
    inline static WindowRouter* owner{};
    std::vector<Request> pending=std::vector<Request>(128);
    std::vector<HMONITOR> owned;
    bool queued{},starting{};

    static void CALLBACK notify(HWINEVENTHOOK hook,DWORD event,HWND window,LONG object,LONG child,DWORD,DWORD){
        if(!owner || !window || (hook!=owner->shown && hook!=owner->activated))return;
        if(event==EVENT_OBJECT_SHOW && (object!=OBJID_WINDOW || child!=CHILDID_SELF))return;
        if(GetAncestor(window,GA_ROOT)!=window)return;
        owner->enqueue(window,false);
    }
    bool enqueue(HWND h,bool manual,const WindowTransfer* original=nullptr){
        DWORD pid{};
        auto thread=GetWindowThreadProcessId(h,&pid);
        if(!thread || pid==GetCurrentProcessId())
            return false;
        Request* free=nullptr;
        for(auto& entry:pending){
            if(entry.window==h && entry.thread==thread){
                if(original)entry.original=*original;
                return true;
            }
            if(!entry.window && !free)free=&entry;
        }
        if(!free)return false;
        *free={h,thread,GetTickCount64()+(manual?0:100),0};
        if(original)free->original=*original;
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
    struct Result {int moved{},failed{};bool startupDone{};};
    ~WindowRouter(){stop();}
    void stop(){
        if(owner==this)owner=nullptr;
        if(shown)UnhookWinEvent(shown);
        if(activated)UnhookWinEvent(activated);
        shown=activated=nullptr;
        pending.assign(128,{});owned.clear();queued=starting=false;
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
    // Run once, independently of the hook for newly opened windows. Keep a
    // separate slot for every pre-existing window, even on a busy desktop.
    bool recoverStartup(Startup& state,const std::vector<DisplayInfo>& screens){
        if(!state.armed || !target.primary || !valid())return false;
        state.armed=false;
        for(const auto& d:screens)owned.push_back(d.monitor);
        pending.resize(pending.size()+state.existing.size());
        for(const auto& before:state.existing){
            if(before.exists())enqueue(before.hwnd,true,&before);
        }
        state.existing.clear();
        recover(); // Also include windows opened between attachment and the hooks.
        starting=queued;
        return true;
    }
    bool recover(){
        if(!valid())return false;
        if(!EnumWindows(collect,reinterpret_cast<LPARAM>(this)))return false;
        return queued;
    }
    Result tick(){
        Result result;
        if(!queued)return result;
        if(!valid()){pending.assign(128,{});queued=starting=false;return result;}
        auto now=GetTickCount64();
        queued=false;
        for(auto& req:pending){
            auto h=req.window;
            if(!h)continue;
            if(req.due>now){queued=true;continue;}
            if(GetWindowThreadProcessId(h,nullptr)!=req.thread || !IsWindowVisible(h) || (IsIconic(h) && !req.original)){
                req={};continue;
            }
            auto monitor=MonitorFromWindow(h,MONITOR_DEFAULTTONULL);
            if(monitor==target.monitor){
                if(req.attempts)++result.moved;
                req={};continue;
            }
            // A newly attached physical display is never a recovery source.
            if(monitor!=source && (!req.original || (monitor &&
                    std::find(owned.begin(),owned.end(),monitor)==owned.end()))){
                req={};continue;
            }
            if(!WindowTransfer::eligible(h)){req={};continue;}
            GUITHREADINFO gui{sizeof(gui)};
            if(GetGUIThreadInfo(req.thread,&gui) && (gui.flags&GUI_INMOVESIZE)){
                req={};continue;
            }
            // Use the pre-attach placement for windows stranded off-screen.
            // Otherwise keep the current state (including minimization).
            const auto transfer=monitor ? WindowTransfer(h,monitor) : *req.original;
            if(req.attempts>=2 || !transfer.moveTo(target.monitor,true)){
                ++result.failed;req={};continue;
            }
            ++req.attempts;
            req.due=now+350;
            queued=true;
        }
        if(starting && std::none_of(pending.begin(),pending.end(),[](auto& req){return req.original.has_value();})){
            starting=false;result.startupDone=true;
        }
        return result;
    }
};
