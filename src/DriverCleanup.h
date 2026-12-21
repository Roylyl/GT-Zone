#pragma once
#include "CherryIdle.h"
#include "Topology.h"
#include <format>
#include <atomic>

namespace driver_cleanup {
inline std::wstring describe(Sample host) {
    if(!host)return L"unavailable";
    return std::format(L"pid={} commit_MiB={:.2f} working_MiB={:.2f}",
        host.pid,host.commit/1048576.,host.working/1048576.);
}

inline bool desktopReady(){
    topology::Snapshot t;
    if(!t.read() || t.paths.empty() || t.outputs.size()!=t.paths.size() || t.mirrored())return false;
    for(auto& o:t.outputs)
        if(!o.monitor || o.path.empty() || topology::isCherry(o.path))return false;
    return true;
}

// Start only the installed service. Never elevate the console, install on
// demand or substitute a command line after a missing/failed service.
inline DWORD invoke(Sample host,int mode,const std::atomic_bool& ending) {
    ScHandle scm(OpenSCManagerW(nullptr,nullptr,SC_MANAGER_CONNECT));
    if(!scm)return GetLastError();
    ScHandle svc(OpenServiceW(scm.value,serviceName,SERVICE_START|SERVICE_QUERY_STATUS));
    if(!svc)return GetLastError();
    auto id=std::to_wstring(host.pid),stamp=std::to_wstring(host.created),choice=std::to_wstring(mode);
    const wchar_t* args[]={id.c_str(),stamp.c_str(),choice.c_str()};
    if(ending || GetSystemMetrics(SM_SHUTTINGDOWN))return ERROR_CANCELLED;
    if(!StartServiceW(svc.value,3,args))return GetLastError();
    const auto deadline=GetTickCount64()+8500;
    for(;;){
        SERVICE_STATUS status{};
        if(!QueryServiceStatus(svc.value,&status))return GetLastError();
        if(status.dwCurrentState==SERVICE_STOPPED)return status.dwWin32ExitCode;
        if(ending || GetTickCount64()>=deadline)return ERROR_TIMEOUT;
        Sleep(75);
    }
}

// The normal shutdown path has already returned windows to a physical
// display, retired our monitors, closed the IPC handle and restored GT Hz.
inline std::wstring finish(const Retirement& retired,int mode,bool cleanStop,
                            const std::atomic_bool& ending) {
    if(!retired.before)return L"skipped=no_initial_host";
    auto result=std::format(L"policy={} before({})",mode,describe(retired.before));
    if(mode==off || !cleanStop || !retired.ready() || ending)
        return result + (mode==off?L" skipped=off":L" skipped=shared_or_incomplete");
    auto now=driver_memory::read(retired.before.pid);
    result+=L" stopped("+describe(now)+L")";
    if(decide(mode,retired.before,now,true)!=Decision::proceed)
        return result+L" skipped=below_threshold_or_changed";

    // Give UMDF time to release the last frame, and re-check for another
    // client after the grace period. The service repeats its own checks.
    for(int i=0;i<8 && !ending;++i)Sleep(100);
    if(ending || !desktopReady() || cherry_device::idleInstance().empty())
        return result+L" skipped=desktop_or_device_busy";
    auto idle=idleHost(retired.before);
    result+=L" idle("+describe(idle)+L")";
    if(decide(mode,retired.before,idle,bool(idle))!=Decision::proceed)
        return result+L" skipped=changed_busy_or_released";
    auto code=invoke(idle,mode,ending);
    if(code==ERROR_SERVICE_DOES_NOT_EXIST)return result+L" skipped=service_not_installed";
    if(code!=ERROR_SUCCESS)return result+std::format(L" restart_error={}",code);
    const auto deadline=GetTickCount64()+3500;
    do{
        if(ending)break;
        auto after=idleHost();
        if(after && !sameHost(idle,after) && !cherry_device::idleInstance().empty()){
            return result+L" restarted("+describe(after)+L")"+
                std::format(L" commit_delta_MiB={:+.2f}",(double(after.commit)-idle.commit)/1048576.);
        }
        Sleep(120);
    }while(GetTickCount64()<deadline);
    return result+L" restart=unconfirmed";
}
} // namespace driver_cleanup
