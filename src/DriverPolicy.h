#pragma once
#include "DriverMemory.h"

namespace driver_cleanup {
using driver_memory::Sample;
constexpr auto threshold = 256ull * 1024 * 1024;
constexpr wchar_t serviceName[]=L"GTZoneCherryCleanup";
constexpr int off=0, automatic=1, always=2;
inline bool sameHost(Sample a, Sample b) noexcept {
    return a && b && a.pid==b.pid && a.created==b.created;
}

// Evidence from this session only. Disallow rollback, lost ownership, and
// even disabled configurations belonging to other driver clients.
struct Retirement {
    Sample before{};
    bool exclusive{},removedAll{},restored{};
    void begin(Sample host,size_t configured) {
        before=host;
        exclusive=host && configured==0;
        removedAll=restored=false;
    }
    void check(DWORD pid,size_t owned,size_t requested,size_t configured) {
        exclusive &= pid==before.pid && owned>0 && owned==requested && configured==owned;
    }
    bool ready() const {
        return exclusive && removedAll && restored && before;
    }
};

enum class Decision { proceed, disabled, unsafe, changed, below };
inline Decision decide(int mode, Sample expected, Sample now, bool idle) {
    if(mode!=automatic && mode!=always)return Decision::disabled;
    if(!idle)return Decision::unsafe;
    if(!sameHost(expected,now))return Decision::changed;
    if(mode==automatic && now.commit<threshold)return Decision::below;
    return Decision::proceed;
}

// Reject arbitrary service arguments. The caller never supplies a device,
// driver name, executable path, command line or memory measurement.
inline bool number(const wchar_t* text,ULONGLONG& result) {
    if(!text || !*text)return false;
    result=0;
    for(auto s=text;*s;++s){
        if(*s<L'0' || *s>L'9')return false;
        unsigned digit=*s-L'0';
        if(result>(~0ull-digit)/10)return false;
        result=result*10+digit;
    }
    return result!=0;
}
inline bool request(DWORD count, const wchar_t* const* args, Sample& expected, int& mode) {
    ULONGLONG pid{},created{},policy{};
    if(count!=4 || !args || !number(args[1],pid) || pid>MAXDWORD ||
       !number(args[2],created) || !number(args[3],policy) ||
       (policy!=automatic && policy!=always))return false;
    expected={static_cast<DWORD>(pid),created};
    mode=int(policy);
    return true;
}
} // namespace driver_cleanup
