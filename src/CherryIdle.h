#pragma once
#include "DriverPolicy.h"
#include "CherryDevice.h"
#include "CherryPipe.h"

namespace driver_cleanup {
// A read-only observation; never send Notify/Remove from the service.
// Do not parse messages from a different server during an ID check.
inline Sample idleHost(Sample expected={}) noexcept {
    try {
        cherry::Pipe pipe(450);
        auto host=driver_memory::read(pipe.hostId());
        if(!host || (expected && !sameHost(host,expected)) || pipe.state().Size())return {};
        return host;
    } catch(...) {return {};}
}

// This is the only path that may request a PnP restart. It is used in
// session zero too; a desktop display enumeration wouldn't work there.
template<class Device,class Snapshot,class Pause,class Restart>
DWORD cleanupIdle(int mode,Sample expected,Device device,Snapshot snapshot,Pause pause,Restart restart){
    if(!expected || (mode!=automatic && mode!=always))return ERROR_INVALID_PARAMETER;
    const auto instance=device();
    if(instance.empty())return ERROR_BUSY;
    for(int i=0;i<2;i++){
        if(i){
            pause();
            if(device()!=instance)return ERROR_BUSY;
        }
        const auto host=snapshot(expected);
        if(decide(mode,expected,host,bool(host))!=Decision::proceed)return ERROR_RETRY;
    }
    return restart(instance);
}

struct ScHandle {
    SC_HANDLE value;
    explicit ScHandle(SC_HANDLE h):value(h){}
    ScHandle(const ScHandle&)=delete;
    ScHandle& operator=(const ScHandle&)=delete;
    ~ScHandle(){if(value)CloseServiceHandle(value);}
    explicit operator bool() const noexcept{return value!=nullptr;}
};
} // namespace driver_cleanup
