#include "Topology.h"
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

int wmain(int argc,wchar_t** argv){
    const bool manual=argc==4 && !wcscmp(argv[3],L"manual");
    LONG x{},y{};
    if((argc!=3 && !manual) || !number(argv[1],x) || !number(argv[2],y)){
        wprintf(L"Usage: WindowProbe.exe <A-left> <A-top> [manual]\n");return 2;
    }
    if(!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2))return 2;
    topology::Snapshot desktop;
    if(!desktop.read() || !desktop.gt() || desktop.mirrored()){
        wprintf(L"Independent GT output required\n");return 2;
    }
    const auto* gt=desktop.gt();
    const Output *a=nullptr,*other=nullptr;
    for(const auto& o:desktop.outputs){
        if(!o.monitor || o.monitor==gt->monitor)continue;
        if(o.path.find(L"CHY0000")!=std::wstring::npos){
            if(o.rect.left==x && o.rect.top==y)a=&o;
        }else if(!other || o.primary)other=&o;
    }
    if(!a){wprintf(L"Virtual monitor A missing at (%ld,%ld)\n",x,y);return 2;}
    WNDCLASSW wc{};
    wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=probeClass;
    wc.hbrBackground=GetSysColorBrush(COLOR_WINDOW);wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc))return 2;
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
