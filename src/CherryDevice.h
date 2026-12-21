#pragma once
#include <windows.h>
#include <cfgmgr32.h>
#include <setupapi.h>
#include <devguid.h>
#include <string>
#include <string_view>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "uuid.lib")

namespace cherry_device {
namespace detail {
using View = std::wstring_view;

inline bool same(View a, View b) noexcept {
    return a.size()==b.size() && CompareStringOrdinal(a.data(), int(a.size()), b.data(), int(b.size()), TRUE)==CSTR_EQUAL;
}

inline bool validId(View id) noexcept {
    constexpr View prefix = LR"(ROOT\DISPLAY\)";
    return id.size()==prefix.size()+4 && same(id.substr(0,prefix.size()),prefix) &&
           id.find_first_not_of(L"0123456789",prefix.size())==View::npos;
}

struct Devices {
    HDEVINFO list;
    explicit Devices(const GUID& type) noexcept
        : list(SetupDiGetClassDevsW(&type,nullptr,nullptr,DIGCF_PRESENT)) {}
    Devices(const Devices&)=delete;
    Devices& operator=(const Devices&)=delete;
    ~Devices(){ if(list!=INVALID_HANDLE_VALUE) SetupDiDestroyDeviceInfoList(list); }

    // A missing, oversized or malformed property cannot authorize a restart.
    bool matches(SP_DEVINFO_DATA& node,DWORD key,View expected,bool& found) const noexcept {
        wchar_t value[2048]{};
        DWORD bytes{},type{};
        if(!SetupDiGetDeviceRegistryPropertyW(list,&node,key,&type,reinterpret_cast<BYTE*>(value),
                                              sizeof(value),&bytes)) return false;
        if(bytes<sizeof(wchar_t)*2 || bytes>sizeof(value) || bytes%sizeof(wchar_t)) return false;
        const auto length=bytes/sizeof(wchar_t);
        if(value[length-1]!=0 || !value[0]) return false;
        if(key!=SPDRP_HARDWAREID){
            if(type!=REG_SZ) return false;
            found=same(View(value,length-1),expected);
            return true;
        }
        if(type!=REG_MULTI_SZ || value[length-2]!=0) return false;
        found=false;
        for(View ids(value,length-1); !ids.empty(); ){
            const auto end=ids.find(L'\0');
            if(!end || end==View::npos) return false;
            found |= same(ids.substr(0,end),expected);
            ids.remove_prefix(end+1);
        }
        return true;
    }
};
} // namespace detail

// PnP enumeration also works in Session 0. A monitor can still be present
// after it disappears from the interactive Windows desktop.
inline std::wstring idleInstance() noexcept {
    using namespace detail;
    try {
        std::wstring result;
        DEVINST adapter{};
        for(const GUID* type : {&GUID_DEVCLASS_DISPLAY,&GUID_DEVCLASS_MONITOR}){
            Devices devices(*type);
            if(devices.list==INVALID_HANDLE_VALUE) return {};
            for(DWORD i=0;;++i){
                SP_DEVINFO_DATA node{sizeof(node)};
                if(!SetupDiEnumDeviceInfo(devices.list,i,&node)){
                    if(GetLastError()!=ERROR_NO_MORE_ITEMS) return {};
                    break;
                }
                wchar_t instance[MAX_DEVICE_ID_LEN]{};
                if(!IsEqualGUID(*type,node.ClassGuid) ||
                   !SetupDiGetDeviceInstanceIdW(devices.list,&node,instance,MAX_DEVICE_ID_LEN,nullptr)) return {};
                bool hardware{},cherry{},umdf{};
                if(type==&GUID_DEVCLASS_MONITOR){
                    constexpr View prefix = LR"(DISPLAY\CHY0000\)";
                    if(same(View(instance).substr(0,prefix.size()),prefix) ||
                       !devices.matches(node,SPDRP_HARDWAREID,LR"(MONITOR\CHY0000)",hardware) || hardware) return {};
                    continue;
                }
                if(!devices.matches(node,SPDRP_HARDWAREID,LR"(Root\VirtualDisplayDriver)",hardware) ||
                   !devices.matches(node,SPDRP_MFG,L"Cherry",cherry)) return {};
                if(!hardware && !cherry) continue;
                if(!hardware || !cherry || !result.empty() || !validId(instance) ||
                   !devices.matches(node,SPDRP_SERVICE,L"WUDFRd",umdf) || !umdf) return {};
                adapter=node.DevInst;
                result=instance;
            }
        }
        DEVINST child{};
        ULONG status{},problem{};
        if(result.empty() || CM_Get_Child(&child,adapter,0)!=CR_NO_SUCH_DEVNODE ||
           CM_Get_DevNode_Status(&status,&problem,adapter,0)!=CR_SUCCESS ||
           !(status&DN_STARTED) || (status&DN_HAS_PROBLEM) || problem) return {};
        return result;
    } catch(...) { return {}; }
}
} // namespace cherry_device
