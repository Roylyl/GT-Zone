#pragma once
// Read-only device identification shared by the console and installer.
#include "CherryDevice.h"
#include "GTToolSession.h"
#include "DriverPolicy.h"
#include <winsvc.h>
#include <objbase.h>
#include <winrt/base.h>
#include <initguid.h>
#include <devpkey.h>
#undef INITGUID
#include <string_view>

namespace gt_setup {
using namespace cherry_device::detail;
constexpr wchar_t hardware[]=L"Root\\Parsec\\VDA\0";
constexpr wchar_t key[]=LR"(SOFTWARE\GT-Zone\GTTool)";
constexpr DEVPROPKEY ownershipKey{{0xd17df985,0x4928,0x44b7,{0xa9,0x29,0xa1,0xa2,0x82,0x2f,0x25,0x69}},2};
enum Result : DWORD { ready=0, absent=20, incompatible=21, reboot=22, trustError=23, changed=24,
                      busy=25, offline=26, unknown=27, needsRepair=29 };
// Keep OS errors distinct from the above protocol.
inline DWORD failure(DWORD error=GetLastError()){return 0x10000u | (error & 0xffffu);}

struct Owner {
    GUID tag{};
    wchar_t instance[MAX_DEVICE_ID_LEN]{}, inf[MAX_PATH]{}, store[MAX_PATH]{};
    // A prior adapter is borrowed, never deleted. Keep its package staged.
    wchar_t originalInf[MAX_PATH]{},originalStore[MAX_PATH]{},originalName[MAX_PATH]{};
    DWORD staged{}; // The vendor installer and device were both absent before GT-Zone.
};
inline bool oemName(View name){
    return name.size()>=8 && name.size()<20 && same(name.substr(0,3),L"oem") &&
        same(name.substr(name.size()-4),L".inf") &&
        name.substr(3,name.size()-7).find_first_not_of(L"0123456789")==View::npos;
}
inline LSTATUS readOwner(Owner& record){
    DWORD size=sizeof(record);
    auto status=RegGetValueW(HKEY_LOCAL_MACHINE,key,L"Owner",RRF_RT_REG_BINARY,nullptr,&record,&size);
    if(status!=ERROR_SUCCESS)return status;
    if(size!=sizeof(record) || record.instance[MAX_DEVICE_ID_LEN-1] || record.inf[MAX_PATH-1] ||
       record.store[MAX_PATH-1] || !*record.store || !validId(record.instance) || !oemName(record.inf) ||
       IsEqualGUID(record.tag,GUID_NULL) || record.staged>1 ||
       record.originalInf[MAX_PATH-1] || record.originalStore[MAX_PATH-1] || record.originalName[MAX_PATH-1] ||
       (*record.originalInf && (!oemName(record.originalInf) || !*record.originalStore)) ||
       (!*record.originalInf && *record.originalStore))return ERROR_INVALID_DATA;
    return ERROR_SUCCESS;
}
struct Adapter {
    HDEVINFO list{SetupDiGetClassDevsW(nullptr,L"ROOT",nullptr,DIGCF_ALLCLASSES)};
    SP_DEVINFO_DATA node{sizeof(node)};
    wchar_t id[MAX_DEVICE_ID_LEN]{};
    Adapter()=default;
    Adapter(const Adapter&)=delete;
    ~Adapter(){ if(list!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(list); }
    std::wstring property(const DEVPROPKEY& key) {
        wchar_t value[MAX_PATH]{};
        DEVPROPTYPE type{};
        DWORD bytes{};
        if(!SetupDiGetDevicePropertyW(list,&node,&key,&type,reinterpret_cast<BYTE*>(value),
              sizeof(value),&bytes,0) || type!=DEVPROP_TYPE_STRING || !bytes || bytes>sizeof(value) ||
              bytes%sizeof(wchar_t) || value[bytes/sizeof(wchar_t)-1])return {};
        return {value,bytes/sizeof(wchar_t)-1};
    }
    // Include disabled and non-present devices. Never add a second instance
    // when a user's adapter is stopped, broken or temporarily unavailable.
    DWORD find(){
        if(list==INVALID_HANDLE_VALUE)return failure();
        for(DWORD i=0;;i++){
            SP_DEVINFO_DATA entry{sizeof(entry)};
            if(!SetupDiEnumDeviceInfo(list,i,&entry)){
                if(GetLastError()!=ERROR_NO_MORE_ITEMS)return failure();
                return *id?ready:absent;
            }
            wchar_t ids[2048]{};
            DWORD type{},bytes{};
            if(!SetupDiGetDeviceRegistryPropertyW(list,&entry,SPDRP_HARDWAREID,&type,
                        reinterpret_cast<BYTE*>(ids),sizeof(ids),&bytes)){
                if(GetLastError()==ERROR_INVALID_DATA)continue;
                return failure();
            }
            if(type!=REG_MULTI_SZ || bytes<4 || bytes>sizeof(ids) || bytes%2 ||
               ids[bytes/2-1] || ids[bytes/2-2])return incompatible;
            bool match=false;
            for(auto p=ids; *p; p+=wcslen(p)+1)match|=same(p,hardware);
            if(!match)continue;
            if(*id || !IsEqualGUID(entry.ClassGuid,GUID_DEVCLASS_DISPLAY) ||
               !SetupDiGetDeviceInstanceIdW(list,&entry,id,MAX_DEVICE_ID_LEN,nullptr) ||
               !validId(id))return incompatible;
            node=entry;
        }
    }
    bool compatible(){
        return same(property(DEVPKEY_Device_Manufacturer),L"Parsec Cloud, Inc.") &&
               same(property(DEVPKEY_Device_Service),L"WUDFRd") &&
               same(property(DEVPKEY_Device_DriverVersion),L"0.45.0.0");
    }
    bool matches(const Owner& record){
        GUID tag{};
        DEVPROPTYPE type{};
        DWORD bytes{};
        return same(id,record.instance) && compatible() &&
            same(property(DEVPKEY_Device_DriverVersion),L"0.45.0.0") &&
            same(property(DEVPKEY_Device_DriverInfPath),record.inf) &&
            SetupDiGetDevicePropertyW(list,&node,&ownershipKey,&type,reinterpret_cast<BYTE*>(&tag),
                                      sizeof(tag),&bytes,0) && type==DEVPROP_TYPE_GUID &&
            bytes==sizeof(tag) && IsEqualGUID(tag,record.tag);
    }
    bool idle(){
        DEVINST child{};
        return CM_Get_Child(&child,node.DevInst,0)==CR_NO_SUCH_DEVNODE;
    }
    bool responding(bool requireIdle=false){
        ULONG status{},problem{};
        return CM_Get_DevNode_Status(&status,&problem,node.DevInst,0)==CR_SUCCESS &&
            (status&DN_STARTED) && !(status&DN_HAS_PROBLEM) && !problem &&
            (!requireIdle || idle()) && gt_tool::available();
    }
    bool waitForState(DWORD timeout){
        const auto until=GetTickCount64()+timeout;
        do {
            if(compatible() && responding())return true;
            Sleep(200);
        }while(GetTickCount64()<until);
        return false;
    }
};

inline DWORD inspect(){
    Adapter current;
    DWORD status=current.find();
    if(status!=ready)return status;
    return current.waitForState(2500)?ready:incompatible;
}
struct Status {
    DWORD result{unknown};
    std::wstring name,version;
};
inline bool serviceAccessible(){
    auto scm=OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT);
    if(!scm)return false;
    auto service=OpenServiceW(scm,driver_cleanup::serviceName,SERVICE_START|SERVICE_QUERY_STATUS);
    if(service)CloseServiceHandle(service);
    CloseServiceHandle(scm);
    return service!=nullptr;
}
inline Status queryStatus(){
    Adapter a;
    auto code=a.find();
    if(code!=ready)return {code};
    auto name=a.property(DEVPKEY_Device_FriendlyName);
    if(name!=L"GT-Tool")name=L"GT-Tool (Parsec VDD)";
    auto state=!a.compatible()?incompatible:(!a.waitForState(1500)?offline:ready);
    Owner owner{};
    if(state==ready && (name!=L"GT-Tool" || readOwner(owner) || !a.matches(owner) || !serviceAccessible()))
        state=needsRepair;
    return {state,name,a.property(DEVPKEY_Device_DriverVersion)};
}
} // namespace gt_setup
