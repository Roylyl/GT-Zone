#include "Displays.h"
#include "Topology.h"
#include <cstdio>
#include <cwchar>
#include <fcntl.h>
#include <io.h>

namespace {
using topology::Snapshot;
using std::wstring;

void require(bool ok, const wstring& why) {
    if (!ok) throw why;
}

bool read(Snapshot& s) {
    return s.read() && s.outputs.size() == s.paths.size() &&
        std::all_of(s.outputs.begin(), s.outputs.end(), [](const auto& o) {
            return o.monitor && !o.path.empty() && o.hz && !IsRectEmpty(&o.rect);
        });
}

void dump(const wchar_t* label, const Snapshot& s) {
    wprintf(L"%ls\n", label);
    for (const auto& o : s.outputs)
        wprintf(L"  %ls %ls (%ld,%ld) %ldx%ld %uHz %ls\n", o.gdi.c_str(), o.friendly.c_str(),
                o.rect.left, o.rect.top, o.rect.right-o.rect.left, o.rect.bottom-o.rect.top,
                o.hz, o.primary ? L"PRIMARY" : L"");
    fflush(stdout);
}

bool sameDesktop(const Snapshot& before, const Snapshot& now) {
    if (before.outputs.size() != now.outputs.size()) return false;
    for (size_t i = 0; i < before.outputs.size(); ++i) {
        const auto& old = before.outputs[i];
        auto found = std::find_if(now.outputs.begin(), now.outputs.end(),
            [&](const auto& o){ return old.path == o.path; });
        if (found == now.outputs.end() || found->primary != old.primary ||
            !EqualRect(&found->rect, &old.rect) || found->hz != old.hz) return false;
        auto a = before.paths[i].targetInfo.refreshRate;
        auto b = now.paths[found - now.outputs.begin()].targetInfo.refreshRate;
        if (UINT64(a.Numerator)*b.Denominator != UINT64(b.Numerator)*a.Denominator) return false;
    }
    return true;
}

struct DesktopGuard {
    Snapshot original;
    bool armed = false;

    void isolateGT() {
        require(read(original), L"Cannot read all active outputs");
        dump(L"Original desktop", original);
        auto gt = original.gt();
        require(gt && !original.mirrored() && original.paths.size() <= 2,
                L"Expected only a standalone GT and optionally the internal panel");
        require(gt->rect.right-gt->rect.left == 1920 && gt->rect.bottom-gt->rect.top == 1080,
                L"Expected a 1920x1080 GT");
        for (size_t i = 0; i < original.paths.size(); ++i) {
            if (&original.outputs[i] == gt) continue;
            auto tech = original.paths[i].targetInfo.outputTechnology;
            require(!original.outputs[i].glasses && (tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
                    tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
                    tech == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS), L"Unexpected active output");
        }
        if (original.paths.size() == 1) { armed = true; return; }

        // Keep the virtual-mode-aware snapshot intact for exact restoration.
        // The temporary one-target layout uses ordinary source/target indices.
        UINT32 n = 2, m = 4;
        DISPLAYCONFIG_PATH_INFO paths[2]{};
        DISPLAYCONFIG_MODE_INFO modes[4]{};
        require(!QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &n, paths, &m, modes, nullptr) && n == 2,
                L"Active paths changed");
        const auto& wanted = original.paths[gt - original.outputs.data()].targetInfo;
        auto it = std::find_if(paths, paths+n, [&](const auto& p) {
            const auto& t = p.targetInfo;
            return t.id == wanted.id && t.adapterId.LowPart == wanted.adapterId.LowPart &&
                   t.adapterId.HighPart == wanted.adapterId.HighPart;
        });
        require(it != paths+n && it->sourceInfo.modeInfoIdx < m && it->targetInfo.modeInfoIdx < m,
                L"Cannot resolve GT display timings");
        DISPLAYCONFIG_MODE_INFO pair[]{modes[it->sourceInfo.modeInfoIdx], modes[it->targetInfo.modeInfoIdx]};
        pair[0].sourceMode.position = {0,0};
        it->sourceInfo.modeInfoIdx = 0;
        it->targetInfo.modeInfoIdx = 1;
        for (UINT32 op : {SDC_VALIDATE, SDC_APPLY}) {
            if (op == SDC_APPLY) armed = true;
            LONG code = SetDisplayConfig(1, it, 2, pair, SDC_USE_SUPPLIED_DISPLAY_CONFIG | op);
            require(!code, L"GT-only configuration failed " + std::to_wstring(code));
        }
    }

    bool restore() noexcept {
        if (!armed) return true;
        try {
            Snapshot current;
            for (int attempt = 0; attempt < 3; ++attempt) {
                if (read(current) && sameDesktop(original, current)) {
                    armed = false;
                    dump(L"Original desktop restored", current);
                    return true;
                }
                const LONG code = SetDisplayConfig(UINT32(original.paths.size()), original.paths.data(),
                    UINT32(original.modes.size()), original.modes.data(),
                    SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_VIRTUAL_MODE_AWARE | SDC_APPLY);
                if (code) wprintf(L"Restore returned %ld\n", code);
                for (int i = 0; i < 15; ++i) {
                    Sleep(100);
                    if (!code && read(current) && sameDesktop(original, current)) {
                        armed = false;
                        dump(L"Original desktop restored", current);
                        return true;
                    }
                }
            }
            dump(L"Restore mismatch", current);
        } catch (...) {}
        return false;
    }
    ~DesktopGuard() { if (!restore()) wprintf(L"ERROR restoring original desktop\n"); }
};

Snapshot onlyGT(const topology::Output& reference) {
    Snapshot s;
    RECT full{0,0,1920,1080};
    for (int i = 0; i < 40; ++i) {
        if (read(s) && s.paths.size() == 1 && s.gt() && s.gt()->path == reference.path &&
            s.gt()->primary && EqualRect(&s.gt()->rect, &full) && s.gt()->hz == reference.hz) {
            dump(L"GT only", s);
            return s;
        }
        Sleep(100);
    }
    dump(L"GT-only mismatch", s);
    throw wstring(L"GT did not become sole primary");
}

struct TestWindow {
    HWND handle{};
    ~TestWindow(){ if (handle) DestroyWindow(handle); }
};

void exercise(const topology::Output& gt, bool dual) {
    std::vector<DisplayRequest> req{{3840,2160,DisplaySide::Right,true,1920,0,120}};
    if (dual) req.push_back({2560,1440,DisplaySide::Right,true,5760,0,90});
    Displays displays;
    wstring error;
    if (!displays.create(req,error)) throw L"Create failed " + error;
    auto check = [&](const wchar_t* label, LONG x, LONG y) {
        Snapshot s;
        require(read(s), L"Cannot read active layout");
        dump(label, s);
        auto screens = displays.screens();
        RECT gtRect{x,y,x+1920,y+1080};
        require(screens.size() == req.size() && s.outputs.size() == req.size()+1 && s.gt() &&
                s.gt()->path == gt.path && !s.gt()->primary && s.gt()->hz == gt.hz &&
                EqualRect(&s.gt()->rect,&gtRect), L"GT placement or output count mismatch");
        for (size_t i = 0; i < screens.size(); ++i) {
            const auto& r = req[i];
            const auto& screen = screens[i];
            RECT expected{r.left+x,r.top+y,r.left+x+r.width,r.top+y+r.height};
            MONITORINFO mi{sizeof mi};
            require(GetMonitorInfoW(screen.monitor,&mi) && EqualRect(&mi.rcMonitor,&expected) &&
                    EqualRect(&screen.rect,&expected) && screen.hz == r.hz &&
                    bool(mi.dwFlags & MONITORINFOF_PRIMARY) == (i == 0), L"Virtual mode, position or primary mismatch");
        }
        return screens.back();
    };
    auto target = check(dual ? L"Dual A+B" : L"Single A", -1920,0);
    if (!dual) {
        req[0] = {3840,2160,DisplaySide::Above,true,-960,-2160,120};
        if (!displays.arrange(req,error)) throw L"Arrange failed " + error;
        target = check(L"Live A above GT",960,2160);
    }
    TestWindow test{CreateWindowW(L"STATIC",L"GT-Zone primary display test",WS_OVERLAPPEDWINDOW,
        target.rect.left+80,target.rect.top+80,480,300,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr)};
    require(test.handle != nullptr,L"Cannot create test window");
    ShowWindow(test.handle,SW_SHOWNOACTIVATE);
    UpdateWindow(test.handle);
    require(MonitorFromWindow(test.handle,MONITOR_DEFAULTTONULL) == target.monitor,L"Window missed virtual display");
    displays.close();
    require(displays.cleanupError().empty(), displays.cleanupError());
    if (!displays.cleanupWarning().empty()) wprintf(L"Warning %ls\n",displays.cleanupWarning().c_str());
    auto restored = onlyGT(gt);
    require(MonitorFromWindow(test.handle,MONITOR_DEFAULTTONULL) == restored.gt()->monitor,L"Window missed GT");
    wprintf(L"Window returned to GT\n");
}
}

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
    if (argc != 2 || wcscmp(argv[1],L"--gt-only")) {
        wprintf(L"Use --gt-only for a temporary GT-only display test\n");
        return 3;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    DesktopGuard desktop;
    bool ok = false;
    try {
        desktop.isolateGT();
        const auto& gt = *desktop.original.gt();
        onlyGT(gt);
        exercise(gt,false);
        exercise(gt,true);
        ok = true;
    } catch (const wstring& why) { wprintf(L"FAIL %ls\n",why.c_str()); }
      catch (...) { wprintf(L"Unexpected failure\n"); }
    if (!desktop.restore()) return 2;
    if (ok) wprintf(L"PASS GT-only primary and restoration\n");
    return ok ? 0 : 1;
}
