#include "Topology.h"
#include "WindowRouter.h"
#include <cerrno>
#include <cstdio>
#include <cwchar>

namespace {
using topology::Output;
constexpr wchar_t probeClass[]=L"WindowProbe.Sample";

LRESULT CALLBACK procedure(HWND hwnd,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_DPICHANGED){
        const auto& r=*reinterpret_cast<const RECT*>(l);
        SetWindowPos(hwnd,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_NOZORDER);
        return 0;
    }
    return DefWindowProcW(hwnd,msg,w,l);
}

void pump(DWORD ms){
    const auto until=GetTickCount64()+ms;
    for(;;){
        MSG msg{};
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)){
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        auto now=GetTickCount64();
        if(now>=until)return;
        MsgWaitForMultipleObjectsEx(0,nullptr,DWORD(until-now),QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }
}

bool number(const wchar_t* s,LONG& n){
    wchar_t* end=nullptr;
    errno=0;
    n=std::wcstol(s,&end,10);
    return !errno && end!=s && !*end;
}

struct Test {
    const wchar_t* title;
    const Output* source;
    const Output* target;
    bool maximized=false,tool=false;
    HWND hwnd{};
    RECT initial{};
    bool started=false;

    void open(){
        auto& r=source->rect;
        int w=std::min(520L,r.right-r.left-24),h=std::min(320L,r.bottom-r.top-24);
        hwnd=CreateWindowExW(tool?WS_EX_TOOLWINDOW:0,probeClass,title,WS_OVERLAPPEDWINDOW,
            (r.left+r.right-w)/2,(r.top+r.bottom-h)/2,w,h,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!hwnd || MonitorFromWindow(hwnd,MONITOR_DEFAULTTONULL)!=source->monitor)return;
        const int cmd=maximized?SW_SHOWMAXIMIZED:SW_SHOWNOACTIVATE;
        ShowWindow(hwnd,cmd);
        // A hidden STARTUPINFO can override this process's first ShowWindow.
        if(!IsWindowVisible(hwnd))ShowWindow(hwnd,cmd);
        started=IsWindowVisible(hwnd) && GetWindowRect(hwnd,&initial) &&
            MonitorFromWindow(hwnd,MONITOR_DEFAULTTONULL)==source->monitor && !!IsZoomed(hwnd)==maximized;
    }

    bool check(){
        RECT actual{};
        bool ok=started && IsWindowVisible(hwnd) && GetWindowRect(hwnd,&actual) &&
            MonitorFromWindow(hwnd,MONITOR_DEFAULTTONULL)==target->monitor &&
            !!IsZoomed(hwnd)==maximized && !IsIconic(hwnd) &&
            (source!=target || EqualRect(&initial,&actual));
        wprintf(L"%ls %ls @ (%ld,%ld)%ls\n",ok?L"PASS":L"FAIL",title,actual.left,actual.top,
                started?L"":L" (initial placement failed)");
        if(hwnd && IsWindow(hwnd))DestroyWindow(hwnd);
        return ok;
    }
};
}

// Local exercise of the same placement and filtering path used by startup.
// Only touch windows owned by this probe, never enumerate foreign windows.
static int local(){
    HMONITOR monitor=MonitorFromPoint({0,0},MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{sizeof(mi)};
    if(!GetMonitorInfoW(monitor,&mi))return 2;
    Output output{};output.monitor=monitor;output.rect=mi.rcMonitor;
    Test normal{L"Startup window",&output,&output};
    Test utility{L"Tool window",&output,&output,false,true};
    normal.open();utility.open();pump(40);
    bool ok=normal.started && utility.started && WindowTransfer::eligible(normal.hwnd) &&
        !WindowTransfer::eligible(utility.hwnd);
    if(ok){
        WindowTransfer before(normal.hwnd,monitor);
        ShowWindow(normal.hwnd,SW_SHOWMINNOACTIVE);
        pump(50);
        WindowTransfer minimized(normal.hwnd,monitor);
        ok=minimized.minimized && minimized.exists() && minimized.moveTo(monitor,true);
        pump(50);
        ok &= IsIconic(normal.hwnd)!=FALSE;
        ShowWindow(normal.hwnd,SW_SHOWNOACTIVATE);
        pump(40);
        ok &= !IsIconic(normal.hwnd) && before.moveTo(monitor,true);
        ShowWindow(normal.hwnd,SW_HIDE);
        ok &= !before.exists() && !WindowTransfer::eligible(normal.hwnd);
    }
    if(normal.hwnd)DestroyWindow(normal.hwnd);
    if(utility.hwnd)DestroyWindow(utility.hwnd);
    wprintf(L"%ls normal, minimized, hidden, tool eligibility and placement\n",ok?L"PASS":L"FAIL");
    return ok?0:1;
}

// Start this first, then launch the desktop in the console. This mode never
// enables or disables displays, and never performs the recovery itself.
static int startup(const topology::Snapshot& desktop){
    const auto* gt=desktop.gt();
    if(!gt || desktop.outputs.size()!=1 || !gt->primary){
        wprintf(L"Start with only the GT active.\n");return 2;
    }
    Test normal{L"Existing window",gt,nullptr};
    Test maximized{L"Maximized window",gt,nullptr,true};
    Test minimized{L"Minimized window",gt,nullptr};
    normal.open();maximized.open();minimized.open();
    ShowWindow(minimized.hwnd,SW_SHOWMINNOACTIVE);
    wprintf(L"Start GT-Zone spatial desktop within 60 seconds.\n");fflush(stdout);
    bool ok=false;
    auto end=GetTickCount64()+60000;
    while(GetTickCount64()<end){
        pump(150);
        topology::Snapshot current;
        if(!current.read() || !current.gt() || current.gt()->primary)continue;
        auto a=std::find_if(current.outputs.begin(),current.outputs.end(),[](const auto& o){
            return o.primary && o.path.find(L"CHY0000")!=std::wstring::npos;
        });
        if(a==current.outputs.end())continue;
        auto onA=[&](HWND window){
            return window && IsWindowVisible(window) && MonitorFromWindow(window,MONITOR_DEFAULTTONULL)==a->monitor;
        };
        auto console=FindWindowW(L"GT-Zone.Console",nullptr);
        auto view=FindWindowW(L"GT-Zone.View",nullptr);
        ok=onA(normal.hwnd) && onA(maximized.hwnd) && IsZoomed(maximized.hwnd) &&
            onA(minimized.hwnd) && IsIconic(minimized.hwnd) && onA(console) && !IsIconic(console) &&
            IsWindowVisible(view) && MonitorFromWindow(view,MONITOR_DEFAULTTONULL)==current.gt()->monitor;
        if(ok)break;
    }
    for(auto h:{normal.hwnd,maximized.hwnd,minimized.hwnd})if(h)DestroyWindow(h);
    wprintf(L"%ls GT output and existing windows including console on primary A\n",ok?L"PASS":L"FAIL");
    return ok?0:1;
}

int wmain(int argc,wchar_t** argv){
    const bool self=argc==2 && !wcscmp(argv[1],L"--local");
    const bool before=argc==2 && !wcscmp(argv[1],L"--startup");
    const bool manual=argc==4 && !wcscmp(argv[3],L"manual");
    LONG x{},y{};
    if(!before && !self && ((argc!=3 && !manual) || !number(argv[1],x) || !number(argv[2],y))){
        wprintf(L"Usage: WindowProbe.exe <A-left> <A-top> [manual] | --local | --startup\n");return 2;
    }
    if(!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))return 2;
    WNDCLASSW wc{};
    wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=probeClass;
    wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc))return 2;
    if(self)return local();
    topology::Snapshot desktop;
    if(!desktop.read() || !desktop.gt() || desktop.mirrored()){
        wprintf(L"Independent GT output required\n");return 2;
    }
    if(before)return startup(desktop);
    const auto* gt=desktop.gt();
    const Output *a=nullptr,*other=nullptr;
    for(const auto& o:desktop.outputs){
        if(!o.monitor || o.monitor==gt->monitor)continue;
        if(o.path.find(L"CHY0000")!=std::wstring::npos){
            if(o.rect.left==x && o.rect.top==y)a=&o;
        }else if(!other || o.primary)other=&o;
    }
    if(!a){wprintf(L"Virtual monitor A missing at (%ld,%ld)\n",x,y);return 2;}
    std::vector<Test> tests{{L"Normal GT to A",gt,a}};
    if(!manual){
        tests.push_back({L"Maximized GT to A",gt,a,true});
        if(other)tests.push_back({L"Physical unchanged",other,other});
        else wprintf(L"SKIP no second physical output\n");
        tests.push_back({L"GT tool unchanged",gt,gt,false,true});
    }
    for(auto& test:tests)test.open();
    bool ok=true;
    if(manual){
        pump(650);
        ok=MonitorFromWindow(tests.front().hwnd,MONITOR_DEFAULTTONULL)==gt->monitor;
        wprintf(L"%ls Automatic move disabled\n",ok?L"PASS":L"FAIL");fflush(stdout);
    }
    pump(manual?3350:2000);
    for(auto& test:tests)ok &= test.check();
    return ok?0:1;
}
