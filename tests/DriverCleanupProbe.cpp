// Default run is offline. --inspect reads the current driver and display state only.
#include "DriverCleanup.h"
#include <cstdio>
#include <string_view>

using namespace driver_cleanup;
#define CHECK(test) do { if(!(test)) { std::printf("FAIL line %d: %s\n",__LINE__,#test);return 1; } } while(0)

int offline() {
    CHECK(topology::isCherry(LR"(\\?\DISPLAY#cHy0000#1)"));
    CHECK(!topology::isCherry(LR"(\\?\DISPLAY#TCL03D4#1)"));
    DISPLAYCONFIG_VIDEO_SIGNAL_INFO timing{};
    timing.vSyncFreq={60000,1001};
    CHECK(topology::refreshHz({},&timing)==60);
    CHECK(topology::refreshHz({0,1},&timing)==60);
    CHECK(topology::refreshHz({120,1},&timing)==120);
    CHECK(topology::refreshHz({},nullptr)==0);
    // A single driver read can contain a State and only part of a Changed event.
    std::string pending="{\"State\":[{}]}\x04{\"Chan";
    auto first=cherry::takeState(pending);
    CHECK(first && first.Size()==1 && pending=="{\"Chan");
    pending+="ged\":[]}\x04{\"Sta";
    CHECK(!cherry::takeState(pending) && pending=="{\"Sta");
    pending+="te\":[]}\x04";
    auto second=cherry::takeState(pending);
    CHECK(second && !second.Size() && pending.empty());
    Sample host{41,72,threshold,3u<<20},low=host,changed=host;
    --low.commit;
    ++changed.created;
    CHECK(decide(automatic,host,host,true)==Decision::proceed);
    CHECK(decide(automatic,host,low,true)==Decision::below);
    CHECK(decide(off,host,host,true)==Decision::disabled);
    CHECK(decide(always,host,low,true)==Decision::proceed);
    CHECK(decide(always,host,changed,true)==Decision::changed);
    CHECK(decide(always,host,host,false)==Decision::unsafe);
    CHECK(decide(always,host,{},true)==Decision::changed);

    Retirement r;
    auto complete=[&](size_t initial,size_t owned,size_t configured,DWORD pid){
        r.begin(host,initial);
        r.check(pid,owned,2,configured);
        r.check(host.pid,2,2,2);
        r.removedAll=r.restored=true;
        return r.ready();
    };
    CHECK(!complete(1,2,2,41)); // shared at start
    CHECK(!complete(0,1,1,41)); // lost a monitor
    CHECK(!complete(0,2,3,41)); // another owner at stop
    CHECK(!complete(0,2,2,42)); // changed server
    CHECK(complete(0,2,2,41));
    r.restored=false;
    CHECK(!r.ready());
    r.restored=true;r.removedAll=false;
    CHECK(!r.ready());

    const wchar_t* args[]={serviceName,L"41",L"72",L"1"};
    int mode{};Sample expected{};
    CHECK(request(4,args,expected,mode) && sameHost(host,expected) && mode==automatic);
    CHECK(!request(3,args,expected,mode));
    for(auto key:{L"0",L"3",L"1 /force",L"",L"18446744073709551616"}){
        args[3]=key;
        CHECK(!request(4,args,expected,mode));
    }
    args[3]=L"2";args[1]=L"4294967296";
    CHECK(!request(4,args,expected,mode));
    using cherry_device::detail::validId;
    CHECK(validId(LR"(ROOT\DISPLAY\0001)"));
    CHECK(!validId(LR"(ROOT\DISPLAY\0001" /force)"));
    CHECK(!validId(LR"(PCI\DISPLAY\0001)"));
    int restarts=0;
    auto checkTwice=[&](int policy,Sample last,bool disappeared=false) {
        bool second=false;
        return cleanupIdle(policy,host,
            [&]{return std::wstring(second&&disappeared?L"":LR"(ROOT\DISPLAY\0001)");},
            [&](Sample){return second?last:host;},[&]{second=true;},
            [&](const std::wstring&){++restarts;return DWORD(second?ERROR_SUCCESS:ERROR_GEN_FAILURE);});
    };
    CHECK(checkTwice(automatic,low)==ERROR_RETRY);
    CHECK(checkTwice(always,{})==ERROR_RETRY);
    CHECK(checkTwice(always,changed)==ERROR_RETRY);
    CHECK(checkTwice(always,host,true)==ERROR_BUSY);
    CHECK(!restarts);
    CHECK(checkTwice(automatic,host)==ERROR_SUCCESS && restarts==1);
    std::puts("PASS display timing, split driver replies, cleanup policy, ownership, PID reuse, request validation and idle recheck");
    return 0;
}

int wmain(int argc,wchar_t** argv) {
    if(argc==1){
        winrt::init_apartment();
        int result=offline();
        winrt::uninit_apartment();
        return result;
    }
    if(argc!=2 || std::wstring_view(argv[1])!=L"--inspect")return 2;
    winrt::init_apartment();
    auto sample=idleHost();
    auto instance=cherry_device::idleInstance();
    auto ready=desktopReady();
    topology::Snapshot t;
    CHECK(t.read());
    std::wprintf(L"%ls device=%ls ready=%d outputs=%zu GT=%d\n",
        describe(sample).c_str(),instance.c_str(),int(ready),t.outputs.size(),int(t.gt()!=nullptr));
    winrt::uninit_apartment();
    return 0;
}
