// Installed in a protected, fixed path. SCM callers can submit validated
// modes or an idle cleanup policy, never a file path, device ID or executable.
#include "CherryIdle.h"
#include "GTToolSetup.h"
#include <shlobj.h>
#include <sddl.h>
#include <cwchar>
#include <vector>
#include <tlhelp32.h>

namespace {
using namespace driver_cleanup;
constexpr wchar_t displayName[]=L"GT-Zone GT-Tool";
SERVICE_STATUS_HANDLE statusHandle{};

std::wstring serviceCommand() {
    PWSTR dir{};
    if(FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64,KF_FLAG_DEFAULT,nullptr,&dir)))return {};
    std::wstring file(dir);
    CoTaskMemFree(dir);
    file+=LR"(\GT-Zone Driver Helper\GTZoneDriver.exe)";
    wchar_t actual[MAX_PATH]{};
    DWORD n=GetModuleFileNameW(nullptr,actual,MAX_PATH);
    if(!n || n>=MAX_PATH || _wcsicmp(actual,file.c_str()))return {};
    for(const auto& path:{file,file.substr(0,file.rfind(L'\\'))}){
        const auto attributes=GetFileAttributesW(path.c_str());
        if(attributes==INVALID_FILE_ATTRIBUTES || (attributes&FILE_ATTRIBUTE_REPARSE_POINT))return {};
    }
    return L"\""+file+L"\" --service";
}

bool ours(SC_HANDLE service, const std::wstring& command) {
    DWORD needed=0;
    QueryServiceConfigW(service,nullptr,0,&needed);
    if(!needed || needed>8192)return false;
    std::vector<BYTE> data(needed);
    auto cfg=reinterpret_cast<QUERY_SERVICE_CONFIGW*>(data.data());
    return QueryServiceConfigW(service,cfg,needed,&needed) &&
        cfg->dwServiceType==SERVICE_WIN32_OWN_PROCESS && cfg->dwStartType==SERVICE_DEMAND_START &&
        !_wcsicmp(cfg->lpBinaryPathName,command.c_str()) && !_wcsicmp(cfg->lpServiceStartName,L"LocalSystem");
}

DWORD configure(bool install) {
    auto command=serviceCommand();
    if(command.empty())return ERROR_ACCESS_DENIED;
    ScHandle scm(OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT|(install?SC_MANAGER_CREATE_SERVICE:0)));
    if(!scm)return GetLastError();
    const DWORD access=SERVICE_QUERY_CONFIG|SERVICE_QUERY_STATUS|DELETE|(install?WRITE_DAC:0);
    ScHandle svc(OpenServiceW(scm.value,serviceName,access));
    bool created=false;
    if(!svc){
        auto err=GetLastError();
        if(err!=ERROR_SERVICE_DOES_NOT_EXIST)return err;
        if(!install)return ERROR_SUCCESS;
        svc.value=CreateServiceW(scm.value,serviceName,displayName,access,SERVICE_WIN32_OWN_PROCESS,
            SERVICE_DEMAND_START,SERVICE_ERROR_NORMAL,command.c_str(),nullptr,nullptr,nullptr,nullptr,nullptr);
        if(!svc)return GetLastError();
        created=true;
    } else if(!ours(svc.value,command))return ERROR_SERVICE_EXISTS;

    if(!install){
        SERVICE_STATUS status{};
        for(int i=0;;i++){
            if(!QueryServiceStatus(svc.value,&status))return GetLastError();
            if(status.dwCurrentState==SERVICE_STOPPED)break;
            if(i>=80)return ERROR_BUSY;
            Sleep(125);
        }
        return DeleteService(svc.value)?ERROR_SUCCESS:GetLastError();
    }
    // Interactive users may start and query only. No custom account,
    // persistent worker, scheduled task or writable service configuration.
    PSECURITY_DESCRIPTOR desc{};
    bool ok=ConvertStringSecurityDescriptorToSecurityDescriptorW(
        L"D:(A;;GA;;;SY)(A;;GA;;;BA)(A;;LCRP;;;IU)",SDDL_REVISION_1,&desc,nullptr) &&
        SetServiceObjectSecurity(svc.value,DACL_SECURITY_INFORMATION,desc);
    DWORD error=ok?ERROR_SUCCESS:GetLastError();
    if(desc)LocalFree(desc);
    if(!ok && created)DeleteService(svc.value);
    return error;
}

DWORD restart(const std::wstring& instance) {
    if(!cherry_device::detail::validId(instance))return ERROR_INVALID_DATA;
    wchar_t system[MAX_PATH]{};
    auto n=GetSystemDirectoryW(system,MAX_PATH);
    if(!n || n>=MAX_PATH)return ERROR_BAD_PATHNAME;
    std::wstring tool=std::wstring(system)+L"\\pnputil.exe";
    std::wstring args=L"\""+tool+L"\" /restart-device \""+instance+L"\"";
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION proc{};
    if(!CreateProcessW(tool.c_str(),args.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                       nullptr,system,&si,&proc))return GetLastError();
    CloseHandle(proc.hThread);
    winrt::handle child(proc.hProcess);
    if(WaitForSingleObject(child.get(),6000)!=WAIT_OBJECT_0)return ERROR_TIMEOUT;
    DWORD code{};
    return GetExitCodeProcess(child.get(),&code)?code:GetLastError();
}

// UMDF runs in session zero. Match the actual loaded driver, never the
// largest WUDFHost process or a PID supplied by the caller.
Sample displayHost(){
    wchar_t dir[MAX_PATH]{};
    if(!GetSystemDirectoryW(dir,MAX_PATH))return {};
    const std::wstring module=std::wstring(dir)+LR"(\drivers\UMDF\mm.dll)";
    winrt::file_handle processes(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0));
    PROCESSENTRY32W entry{sizeof(entry)};
    Sample result{};
    if(!processes || !Process32FirstW(processes.get(),&entry))return {};
    do{
        if(_wcsicmp(entry.szExeFile,L"WUDFHost.exe"))continue;
        auto sample=driver_memory::read(entry.th32ProcessID);
        if(!sample)continue;
        winrt::file_handle modules(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE,sample.pid));
        MODULEENTRY32W mod{sizeof(mod)};
        if(!modules || !Module32FirstW(modules.get(),&mod))continue;
        do{
            if(_wcsicmp(mod.szExePath,module.c_str()))continue;
            if(result)return {};
            result=sample;
        }while(Module32NextW(modules.get(),&mod));
    }while(Process32NextW(processes.get(),&entry));
    return result;
}

DWORD serviceAction(DWORD count,LPWSTR* args){
    if(count<2 || !args || !args[1])return ERROR_INVALID_PARAMETER;
    gt_setup::Adapter device;
    gt_setup::Owner owner{};
    if(device.find()!=gt_setup::ready || !gt_setup::owned(device,owner))return ERROR_NOT_FOUND;
    if(!device.idle())return ERROR_BUSY;
    if(!wcscmp(args[1],L"modes"))return gt_modes::configure(count,args);
    if(count==2 && !wcscmp(args[1],L"restore"))return gt_modes::restore();
    if(count!=2 || (wcscmp(args[1],L"auto") && wcscmp(args[1],L"always")))return ERROR_INVALID_PARAMETER;
    const bool automatic=!wcscmp(args[1],L"auto");
    auto first=displayHost();
    if(automatic && (!first || first.commit<threshold))return ERROR_SUCCESS;
    Sleep(300);
    gt_setup::Adapter check;
    if(check.find()!=gt_setup::ready || !check.matches(owner) || !check.idle())return ERROR_BUSY;
    if(automatic){
        auto now=displayHost();
        if(!sameHost(first,now) || now.commit<threshold)return ERROR_RETRY;
    }
    return restart(check.id);
}
void WINAPI control(DWORD) {}
void WINAPI run(DWORD count,LPWSTR* args) {
    statusHandle=RegisterServiceCtrlHandlerW(serviceName,control);
    if(!statusHandle)return;
    SERVICE_STATUS status{SERVICE_WIN32_OWN_PROCESS,SERVICE_RUNNING};
    if(!SetServiceStatus(statusHandle,&status))return;
    DWORD result=ERROR_INVALID_PARAMETER;
    try {
        result=serviceAction(count,args);
    } catch(...) { result=ERROR_GEN_FAILURE; }
    status.dwCurrentState=SERVICE_STOPPED;
    status.dwWin32ExitCode=result;
    SetServiceStatus(statusHandle,&status);
}
} // namespace

int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR cmd,int){
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    try {
        if(!wcscmp(cmd,L"--install"))return configure(true);
        if(!wcscmp(cmd,L"--uninstall"))return configure(false);
        if(wcscmp(cmd,L"--service")){
            if(serviceCommand().empty() || !IsUserAnAdmin())return ERROR_ACCESS_DENIED;
            if(!wcscmp(cmd,L"--repair-driver")){
                if(auto error=configure(true))return error;
            }
            return gt_setup::dispatch(cmd);
        }
        SERVICE_TABLE_ENTRYW table[]={{const_cast<LPWSTR>(driver_cleanup::serviceName),run},{nullptr,nullptr}};
        return StartServiceCtrlDispatcherW(table)?0:GetLastError();
    } catch(...) {return ERROR_GEN_FAILURE;}
}
