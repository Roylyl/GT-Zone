#pragma once
#include "DriverPolicy.h"
#include <windows.h>
#include <winsvc.h>
#include <string>
#include <vector>

namespace gt_tool {
inline DWORD service(const std::vector<std::wstring>& arguments){
    struct Scm { SC_HANDLE h;~Scm(){if(h)CloseServiceHandle(h);} };
    Scm manager{OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT)};
    if(!manager.h)return GetLastError();
    Scm svc{OpenServiceW(manager.h,driver_cleanup::serviceName,SERVICE_START|SERVICE_QUERY_STATUS)};
    if(!svc.h)return GetLastError();
    std::vector<const wchar_t*> args;
    for(auto& arg:arguments)args.push_back(arg.c_str());
    auto deadline=GetTickCount64()+11000;
    for(;;){
        if(StartServiceW(svc.h,DWORD(args.size()),args.data()))break;
        auto error=GetLastError();
        if(error!=ERROR_SERVICE_ALREADY_RUNNING || GetTickCount64()>=deadline)return error;
        Sleep(60);
    }
    for(;;){
        SERVICE_STATUS status{};
        if(!QueryServiceStatus(svc.h,&status))return GetLastError();
        if(status.dwCurrentState==SERVICE_STOPPED)return status.dwWin32ExitCode;
        if(GetTickCount64()>=deadline)return ERROR_TIMEOUT;
        Sleep(40);
    }
}
} // namespace gt_tool
