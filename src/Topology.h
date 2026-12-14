#pragma once
#include <windows.h>
#include <vector>
#include <string>
#include <algorithm>
#include <cwctype>

namespace topology {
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
            if (DisplayConfigGetDeviceInfo(&src.header) || DisplayConfigGetDeviceInfo(&tgt.header)) continue;
            Output o{src.viewGdiDeviceName,tgt.monitorFriendlyDeviceName,tgt.monitorDevicePath};
            o.glasses=isGlasses(o.path,o.friendly);
            const auto tech=p.targetInfo.outputTechnology;
            o.desktop=!o.glasses && o.path.find(L"#CHY0000#")==o.path.npos &&
                tech!=DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_VIRTUAL &&
                tech!=DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_WIRED;
            auto rate=p.targetInfo.refreshRate;
            if (rate.Denominator) o.hz=(rate.Numerator+rate.Denominator/2)/rate.Denominator;
            EnumDisplayMonitors(nullptr,nullptr,[](HMONITOR hm,HDC,LPRECT,LPARAM data)->BOOL{
                auto &out=*reinterpret_cast<Output*>(data);
                MONITORINFOEXW i{}; i.cbSize=sizeof(i);
                if (GetMonitorInfoW(hm,&i) && out.gdi==i.szDevice) {
                    out.monitor=hm; out.rect=i.rcMonitor; out.primary=!!(i.dwFlags&MONITORINFOF_PRIMARY);
                }
                return TRUE;
            },reinterpret_cast<LPARAM>(&o));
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
