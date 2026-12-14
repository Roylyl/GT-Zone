#include "Displays.h"
#include "Topology.h"
#include <cstdio>
#include <io.h>
#include <fcntl.h>

bool dump(topology::Snapshot& desktop) {
    // EnumDisplayDevices(source,0) may name the inactive built-in panel.
    if(!desktop.read())return false;
    for(auto& o:desktop.outputs){
        auto& r=o.rect;
        wprintf(L"  %s %ld,%ld %ldx%ld %s %uHz %s\n",o.gdi.c_str(),r.left,r.top,r.right-r.left,r.bottom-r.top,
                o.friendly.c_str(),o.hz,o.primary?L"primary":L"");
    }
    auto gt=desktop.gt();
    RECT expected{0,0,1920,1080};
    return gt && gt->primary && EqualRect(&gt->rect,&expected);
}

bool mixedDesktop(const topology::Snapshot& desktop) {
    auto gt=desktop.gt();
    if(desktop.outputs.size()!=2 || !gt || gt->primary || gt->path.empty())return false;
    auto& r=gt->rect;
    if(r.top!=-1080 || r.bottom!=0 || r.right-r.left!=1920)return false;
    RECT internal{0,0,2560,1600};
    return std::any_of(desktop.outputs.begin(),desktop.outputs.end(),[&](const auto& s){
        return s.primary && !s.path.empty() && EqualRect(&s.rect,&internal);
    });
}

bool checkDesktop(const topology::Snapshot& before,const topology::Snapshot& current,size_t added) {
    bool ok=current.outputs.size()==before.outputs.size()+added && current.paths.size()==current.outputs.size();
    for(const auto& old:before.outputs){
        bool kept=std::any_of(current.outputs.begin(),current.outputs.end(),[&](const auto& s){
            return s.monitor && s.path==old.path && s.primary==old.primary && EqualRect(&s.rect,&old.rect);
        });
        if(!kept)wprintf(L"Original output missing or moved: %s\n",old.path.c_str());
        ok &= kept;
    }
    wprintf(L"Original outputs and expected monitor count: %s\n",ok?L"PASS":L"FAIL");
    return ok;
}

int wmain(int argc, wchar_t** argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    _setmode(_fileno(stdout), _O_U8TEXT);
    wprintf(L"Initial desktop\n");
    topology::Snapshot before,current;
    bool gtPrimary=dump(before);
    std::vector<DisplayRequest> req{{3840,2160}};
    const bool quad = argc > 1 && !wcscmp(argv[1], L"quad");
    if (quad) req.resize(4, {1920,1080});
    if(argc>1 && !wcscmp(argv[1],L"inspect")) return 0;
    if(argc>1 && !wcscmp(argv[1],L"dual")) req.push_back({2560,1440});
    if(argc>1 && !wcscmp(argv[1],L"custom")) req={{2200,1280,DisplaySide::Above},{1920,1080,DisplaySide::Left}};
    const bool above=argc>1 && !wcscmp(argv[1],L"gt-above");
    const bool right=argc>1 && !wcscmp(argv[1],L"gt-right");
    if((above || right) && !gtPrimary){wprintf(L"GT must be primary at 1920x1080\n");return 3;}
    if(above || right) req={{2560,1440,DisplaySide::Right,true,above?-320:1920,above?-1440:0}};
    const bool mixed4k=argc>1 && !wcscmp(argv[1],L"mixed-4k");
    const bool mixedDual=argc>1 && !wcscmp(argv[1],L"mixed-dual");
    const bool mixed=mixed4k || mixedDual;
    if(mixed && !mixedDesktop(before)){
        wprintf(L"Expected 2560x1600 primary with 1920x1080 GT above it\n");
        return 3;
    }
    if(mixed4k)req={{3840,2160,DisplaySide::Right,true,2560,-280}};
    if(mixedDual)req={{2560,1440,DisplaySide::Right,true,2560,62,120},
                      {2560,1440,DisplaySide::Right,true,5120,62,90}};
    Displays displays;
    std::wstring error;
    auto start=GetTickCount64();
    if(!displays.create(req,error)){
        wprintf(L"create error: %s\n", error.c_str());
        dump(current);
        if(mixed && !checkDesktop(before,current,0))return 2;
        return 1;
    }
    wprintf(L"Created in %llu ms\n",GetTickCount64()-start);
    dump(current);
    auto screens=displays.screens();
    const bool gtOnly=gtPrimary && before.outputs.size()==1;
    auto shift=displays.desktopShift();
    bool ok=screens.size()==req.size();
    if(gtOnly)ok &= !screens.empty() && screens.front().primary && current.gt() && !current.gt()->primary &&
        screens.front().rect.left==0 && screens.front().rect.top==0 &&
        current.gt()->rect.left==shift.x && current.gt()->rect.top==shift.y;
    else ok &= checkDesktop(before,current,req.size());
    std::vector<HWND> windows;
    for(size_t i=0;i<screens.size();++i){
        auto& s=screens[i];
        wprintf(L"Readback %s: %d x %d at %ld,%ld\n",s.name.c_str(),s.width,s.height,s.rect.left,s.rect.top);
        ok &= s.width==req[i].width && s.height==req[i].height && s.hz==req[i].hz;
        if(req[i].positioned) ok &= s.rect.left==req[i].left+shift.x && s.rect.top==req[i].top+shift.y;
        if(mixed)ok &= std::any_of(current.outputs.begin(),current.outputs.end(),[&](const auto& o){
            return o.monitor==s.monitor && !o.primary && EqualRect(&o.rect,&s.rect);
        });
        HWND h=CreateWindowW(L"STATIC",L"GT-Zone display test",WS_OVERLAPPEDWINDOW,
                             s.rect.left+90,s.rect.top+120,640,420,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        ShowWindow(h,SW_SHOWNOACTIVATE);
        UpdateWindow(h);
        windows.push_back(h);
        ok &= MonitorFromWindow(h,MONITOR_DEFAULTTONULL)==s.monitor;
    }
    if (quad && ok) {
        // The first display reaches the physical desktop through display 2.
        int x=screens.front().rect.left-shift.x, y=screens.front().rect.top-shift.y;
        POINT offsets[] = {{1920,0},{0,0},{2240,-1080},{2640,2160}};
        for(size_t i=0;i<req.size();++i){
            req[i].positioned=true;
            req[i].left=x+offsets[i].x;
            req[i].top=y+offsets[i].y;
        }
        start=GetTickCount64();
        bool arranged=displays.arrange(req,error);
        wprintf(L"Live rearrangement in %llu ms: %s\n",GetTickCount64()-start,error.c_str());
        auto changed=displays.screens();
        shift=displays.desktopShift();
        ok &= arranged && changed.size()==screens.size();
        for(size_t i=0;i<changed.size();++i){
            auto& s=changed[i];
            wprintf(L"Reordered %s: %d x %d at %ld,%ld\n",s.name.c_str(),s.width,s.height,s.rect.left,s.rect.top);
            bool follows=MonitorFromWindow(windows[i],MONITOR_DEFAULTTONULL)==s.monitor;
            wprintf(L"  Window on same display: %d\n",int(follows));
            ok &= follows && s.name==screens[i].name && s.width==req[i].width && s.height==req[i].height &&
                  s.rect.left==req[i].left+shift.x && s.rect.top==req[i].top+shift.y;
        }
        if (arranged) {
            bool unchanged = displays.arrange(req,error);
            wprintf(L"Unchanged arrangement accepted: %d %s\n",int(unchanged),error.c_str());
            ok &= unchanged;
        }
    }
    start=GetTickCount64();
    displays.close();
    wprintf(L"Closed in %llu ms: %s %s\n",GetTickCount64()-start,displays.cleanupError().c_str(),displays.cleanupWarning().c_str());
    bool primaryRestored=dump(current);
    if(gtOnly)ok &= primaryRestored;
    if(mixed)ok &= checkDesktop(before,current,0);
    for(auto h:windows){
        MONITORINFOEXW m{};
        m.cbSize=sizeof m;
        bool found=GetMonitorInfoW(MonitorFromWindow(h,MONITOR_DEFAULTTONULL),&m);
        wprintf(L"Test window restored on %s\n",m.szDevice);
        ok &= found && (m.dwFlags & MONITORINFOF_PRIMARY);
        DestroyWindow(h);
    }
    return ok && displays.cleanupError().empty() && displays.cleanupWarning().empty()?0:2;
}
