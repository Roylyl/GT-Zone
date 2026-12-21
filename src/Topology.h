#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cwchar>
#include <cwctype>

namespace topology {
inline bool isCherry(const std::wstring& path) {
    auto pos=path.find(L'#');
    return pos!=path.npos && (!_wcsnicmp(path.c_str()+pos,L"#CHY0000#",9) ||
                             !_wcsnicmp(path.c_str()+pos,L"#PSCCDD0#",9));
}
inline UINT refreshHz(DISPLAYCONFIG_RATIONAL rate,const DISPLAYCONFIG_VIDEO_SIGNAL_INFO* signal) {
    // A path may leave its refresh unspecified even with an active target timing.
    if((!rate.Numerator || !rate.Denominator) && signal)rate=signal->vSyncFreq;
    if(!rate.Denominator)return 0;
    return UINT((UINT64(rate.Numerator)+rate.Denominator/2)/rate.Denominator);
}
inline bool isEmbedded(DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY tech) {
    return tech==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INTERNAL ||
           tech==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_DISPLAYPORT_EMBEDDED ||
           tech==DISPLAYCONFIG_OUTPUT_TECHNOLOGY_LVDS;
}
inline bool isGlasses(const std::wstring& path,const std::wstring& friendly) {
    std::wstring id=path+L" "+friendly;
    std::transform(id.begin(),id.end(),id.begin(),[](wchar_t c){return (wchar_t)std::towupper(c);});
    return id.find(L"TCL03D4")!=id.npos || id.find(L"RAYNEO")!=id.npos || id.find(L"SMARTGLASSES")!=id.npos;
}
struct Output {
    std::wstring gdi, friendly, path;
    RECT rect{};
    HMONITOR monitor{};
    bool glasses = false;
    bool primary = false;
    UINT hz = 0;
    bool desktop = false;
    UINT signalWidth{},signalHeight{};
};
struct Snapshot {
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    std::vector<DISPLAYCONFIG_MODE_INFO> modes;
    std::vector<Output> outputs;

    bool read() {
        outputs.clear();
        UINT32 n=0, m=0;
        LONG result=ERROR_INSUFFICIENT_BUFFER;
        for (int trial=0; trial<5 && result==ERROR_INSUFFICIENT_BUFFER; ++trial) {
            constexpr UINT32 flags=QDC_ONLY_ACTIVE_PATHS|QDC_VIRTUAL_MODE_AWARE;
            if (GetDisplayConfigBufferSizes(flags,&n,&m)!=ERROR_SUCCESS) return false;
            paths.resize(n);
            modes.resize(m);
            result=QueryDisplayConfig(flags,&n,paths.data(),&m,modes.data(),nullptr);
        }
        if (result!=ERROR_SUCCESS) return false;
        paths.resize(n); modes.resize(m);
        for (auto &p: paths) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
            src.header={DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME,sizeof(src),p.sourceInfo.adapterId,p.sourceInfo.id};
            DISPLAYCONFIG_TARGET_DEVICE_NAME tgt{};
            tgt.header={DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME,sizeof(tgt),p.targetInfo.adapterId,p.targetInfo.id};
            // Don't expose a partial snapshot as a GT-only desktop during hotplug.
            if (DisplayConfigGetDeviceInfo(&src.header) || DisplayConfigGetDeviceInfo(&tgt.header)) {
                outputs.clear();
                return false;
            }
            Output o{src.viewGdiDeviceName,tgt.monitorFriendlyDeviceName,tgt.monitorDevicePath};
            const bool cherry=isCherry(o.path);
            o.glasses=!cherry && isGlasses(o.path,o.friendly);
            const auto tech=p.targetInfo.outputTechnology;
            o.desktop=!o.glasses && !cherry &&
                tech!=DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_VIRTUAL &&
                tech!=DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_WIRED;
            const auto targetIndex=(p.flags&DISPLAYCONFIG_PATH_SUPPORT_VIRTUAL_MODE)
                ? p.targetInfo.targetModeInfoIdx : p.targetInfo.modeInfoIdx;
            const DISPLAYCONFIG_VIDEO_SIGNAL_INFO* timing=nullptr;
            if(targetIndex<modes.size() && modes[targetIndex].infoType==DISPLAYCONFIG_MODE_INFO_TYPE_TARGET){
                timing=&modes[targetIndex].targetMode.targetVideoSignalInfo;
                const auto& active=timing->activeSize;
                o.signalWidth=active.cx;
                o.signalHeight=active.cy;
            }
            o.hz=refreshHz(p.targetInfo.refreshRate,timing);
            EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR hm,HDC,LPRECT,LPARAM data)->BOOL{
                auto &out=*reinterpret_cast<Output*>(data);
                MONITORINFOEXW i{}; i.cbSize=sizeof(i);
                if (GetMonitorInfoW(hm,&i) && out.gdi==i.szDevice) {
                    out.monitor=hm; out.rect=i.rcMonitor; out.primary=!!(i.dwFlags&MONITORINFOF_PRIMARY);
                }
                return TRUE;
            },reinterpret_cast<LPARAM>(&o));
            if(!o.monitor){outputs.clear();return false;}
            outputs.push_back(o);
        }
        return true;
    }
    const Output* gt() const {
        for (auto& o:outputs) if (o.glasses && o.monitor) return &o;
        return nullptr;
    }
    const Output* desktop() const {
        const auto glasses=gt();
        const Output* first=nullptr;
        for(const auto& o:outputs) {
            if(!o.desktop || !o.monitor || (glasses && o.monitor==glasses->monitor))continue;
            if(o.primary)return &o;
            if(!first)first=&o;
        }
        return first;
    }
    bool mirrored() const {
        auto g=gt();
        if (!g) return false;
        for (auto& o:outputs) if (&o!=g && g->monitor==o.monitor) return true;
        return false;
    }
    LONG apply() {
        return SetDisplayConfig(static_cast<UINT32>(paths.size()),paths.data(),
            static_cast<UINT32>(modes.size()),modes.data(),
            SDC_APPLY|SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_ALLOW_CHANGES|SDC_VIRTUAL_MODE_AWARE);
    }
};
}
