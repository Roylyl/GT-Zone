#pragma once
// Administrative operations are never dispatched via the cleanup service.
#include "GTToolStatus.h"
#include <newdev.h>
#include "GTToolModes.h"
#include "GTToolPackage.h"
#pragma comment(lib,"newdev.lib")

namespace gt_setup {
inline DWORD updateOwner(const Owner* record){
    gt_registry::Branch branch(L"GT-Zone",L"GTTool");
    if(auto rc=branch.begin(record!=nullptr))return rc;
    if(branch.leaf.h){
        gt_registry::Key change;
        auto rc=RegOpenKeyTransactedW(branch.leaf.h,L"",0,KEY_SET_VALUE|KEY_WOW64_64KEY,
                                      &change.h,branch.tx,nullptr);
        if(rc)return rc;
        if(record)rc=RegSetValueExW(change.h,L"Owner",0,REG_BINARY,
                                    reinterpret_cast<const BYTE*>(record),sizeof(*record));
        else rc=RegDeleteValueW(change.h,L"Owner");
        if(rc && (record || rc!=ERROR_FILE_NOT_FOUND))return rc;
    }
    return branch.commit(!record);
}
inline DWORD saveOwner(const Owner& record){return updateOwner(&record);}
inline DWORD forget(){
    if(auto rc=updateOwner(nullptr))return failure(rc);
    return ready;
}

inline bool storePath(const wchar_t* name,wchar_t (&path)[MAX_PATH]){
    return SetupGetInfDriverStoreLocationW(name,nullptr,nullptr,path,MAX_PATH,nullptr)!=FALSE;
}
inline DWORD bindDriver(HDEVINFO list,SP_DEVINFO_DATA& node,const wchar_t* path){
    SP_DEVINSTALL_PARAMS_W params{sizeof(params)};
    if(!SetupDiGetDeviceInstallParamsW(list,&node,&params))return failure();
    params.Flags|=DI_ENUMSINGLEINF|DI_QUIETINSTALL;
    wcscpy_s(params.DriverPath,path);
    if(!SetupDiSetDeviceInstallParamsW(list,&node,&params) ||
       !SetupDiBuildDriverInfoList(list,&node,SPDIT_COMPATDRIVER))return failure();
    SP_DRVINFO_DATA_W driver{sizeof(driver)};
    BOOL restart{};
    DWORD result=ready;
    if(!SetupDiEnumDriverInfoW(list,&node,SPDIT_COMPATDRIVER,0,&driver) ||
       !DiInstallDevice(nullptr,list,&node,&driver,0,&restart))result=failure();
    SetupDiDestroyDriverInfoList(list,&node,SPDIT_COMPATDRIVER);
    return result?result:(restart?reboot:ready);
}

// SPDRP_FRIENDLYNAME is independent of the signed INF and publisher.
inline bool friendlyName(HDEVINFO list,SP_DEVINFO_DATA& node,const wchar_t* name){
    if(*name)return SetupDiSetDeviceRegistryPropertyW(list,&node,SPDRP_FRIENDLYNAME,
                reinterpret_cast<const BYTE*>(name),DWORD((wcslen(name)+1)*sizeof(wchar_t)))!=FALSE;
    return SetupDiSetDeviceRegistryPropertyW(list,&node,SPDRP_FRIENDLYNAME,nullptr,0) ||
           GetLastError()==ERROR_INVALID_DATA;
}
inline bool samePackage(const wchar_t* inf,const wchar_t* original){
    wchar_t path[MAX_PATH]{};
    return oemName(inf) && storePath(inf,path) && same(path,original);
}

constexpr wchar_t vendorKey[]=LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\ParsecVDD)";
inline bool vendorInstalled(){
    HKEY sub{};
    auto result=RegOpenKeyExW(HKEY_LOCAL_MACHINE,vendorKey,0,KEY_READ,&sub);
    if(!result)RegCloseKey(sub);
    return result!=ERROR_FILE_NOT_FOUND;
}
inline bool samePackage(const Owner& r){
    wchar_t path[MAX_PATH]{};
    return storePath(r.inf,path) && same(path,r.store);
}
inline bool owned(Adapter& a,Owner& record){
    return readOwner(record)==ERROR_SUCCESS && a.matches(record) && samePackage(record);
}
inline DWORD ensureDriver(){
    Adapter a;
    auto state=a.find();
    if(state!=ready)return state;
    if(!a.compatible())return incompatible;
    Owner record{};
    if(owned(a,record) && a.property(DEVPKEY_Device_FriendlyName)==L"GT-Tool" && a.waitForState(1000))
        return ready;
    return a.idle()?absent:busy;
}
inline DWORD installDriver(bool repair){
    Adapter prior;
    auto status=prior.find();
    if(status!=absent && status!=ready)return status;
    bool created=status==absent;
    DWORD result=ready;
    if(created){
        // The vendor setup replaces every matching device. Never run it
        // over an existing installation, including disabled/hidden devices.
        if(vendorInstalled())return incompatible;
        auto code=gt_package::install();
        if(code==ERROR_SUCCESS_REBOOT_REQUIRED)result=reboot;
        else if(code==gt_package::detail::offline)return 28;
        else if(code==ERROR_INVALID_IMAGE_HASH || code==DWORD(TRUST_E_SUBJECT_NOT_TRUSTED))return trustError;
        else if(code)return failure(code);
    }
    Adapter a;
    if(a.find()!=ready || !a.compatible())return incompatible;
    if(!a.idle())return busy;
    auto inf=a.property(DEVPKEY_Device_DriverInfPath);
    if(!oemName(inf))return incompatible;
    Owner record{};
    const bool managed=!created && owned(a,record);
    if(!managed){
        record={};
        wcscpy_s(record.inf,inf.c_str());
        if(!storePath(record.inf,record.store))return failure();
        wcscpy_s(record.instance,a.id);
        if(FAILED(CoCreateGuid(&record.tag)))return failure(ERROR_GEN_FAILURE);
        if(created)record.staged=1;
        else{
            // Existing Parsec users keep the device, package and original
            // friendly name. They never run the broad vendor uninstaller.
            wcscpy_s(record.originalInf,record.inf);
            wcscpy_s(record.originalStore,record.store);
            auto original=a.property(DEVPKEY_Device_FriendlyName);
            if(original.empty() && GetLastError()!=ERROR_NOT_FOUND)return failure();
            wcscpy_s(record.originalName,original.c_str());
        }
    }
    if(!created && (repair || !a.waitForState(1200))){
        result=bindDriver(a.list,a.node,record.store);
        if(result!=ready && result!=reboot)return result;
    }
    if(!managed){
        if(!SetupDiSetDevicePropertyW(a.list,&a.node,&ownershipKey,DEVPROP_TYPE_GUID,
                 reinterpret_cast<BYTE*>(&record.tag),sizeof(record.tag),0))return failure();
        auto code=saveOwner(record);
        if(code!=ERROR_SUCCESS){
            SetupDiSetDevicePropertyW(a.list,&a.node,&ownershipKey,DEVPROP_TYPE_EMPTY,nullptr,0,0);
            return failure(code);
        }
    }
    if(!friendlyName(a.list,a.node,L"GT-Tool"))return failure();
    Adapter verify;
    if(verify.find()!=ready || !verify.matches(record) ||
       verify.property(DEVPKEY_Device_FriendlyName)!=L"GT-Tool")return failure(ERROR_DEVICE_NOT_AVAILABLE);
    if(result!=reboot && !verify.waitForState(9000))return offline;
    return result;
}
inline DWORD removeDriver(){
    Owner record{};
    auto code=readOwner(record);
    if(code==ERROR_FILE_NOT_FOUND)return ready;
    if(code!=ERROR_SUCCESS)return changed;
    Adapter a;
    auto result=a.find();
    if(result!=ready && result!=absent && result!=incompatible)return result;
    if(result!=ready || !a.matches(record) || !samePackage(record)){
        auto error=forget();
        return error?error:changed;
    }
    if(!a.idle())return busy;
    if(auto status=gt_modes::restore())return failure(status);
    if(record.staged && !*record.originalInf){
        // Recheck identity after restoring the per-session modes.
        Adapter check;
        if(check.find()!=ready || !check.matches(record) || !check.idle())return busy;
        auto error=gt_package::uninstall();
        if(error==ERROR_SUCCESS_REBOOT_REQUIRED)result=reboot;
        else if(error)return failure(error);
        else if(Adapter{}.find()!=absent)return failure(ERROR_BUSY);
    }else{
        if(a.property(DEVPKEY_Device_FriendlyName)==L"GT-Tool" &&
           !friendlyName(a.list,a.node,record.originalName))return failure();
        SetupDiSetDevicePropertyW(a.list,&a.node,&ownershipKey,DEVPROP_TYPE_EMPTY,nullptr,0,0);
    }
    auto error=forget();
    return error?error:result;
}
inline DWORD dispatch(const wchar_t* cmd){
    winrt::handle mutex(CreateMutexW(nullptr,FALSE,L"Global\\GT-Zone.GTToolSetup.2"));
    if(!mutex)return failure();
    auto wait=WaitForSingleObject(mutex.get(),10000);
    if(wait!=WAIT_OBJECT_0 && wait!=WAIT_ABANDONED)return failure(ERROR_BUSY);
    struct Release {HANDLE h; ~Release(){ReleaseMutex(h);}} lock{mutex.get()};

    if(!wcscmp(cmd,L"--ensure-driver"))return ensureDriver();
    if(!wcscmp(cmd,L"--install-driver"))return installDriver(false);
    if(!wcscmp(cmd,L"--repair-driver"))return installDriver(true);
    if(!wcscmp(cmd,L"--remove-driver"))return removeDriver();
    if(!wcscmp(cmd,L"--keep-driver"))return forget();
    return ERROR_INVALID_PARAMETER;
}
} // namespace gt_setup
