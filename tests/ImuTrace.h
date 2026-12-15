#pragma once
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace trace {
// GTIM v1, Windows x64 little endian. The timestamp is relative to the
// first received report. The original device tick stays inside the payload.
// No HID path, serial number, window titles or desktop pixels are recorded.
using Time = std::chrono::steady_clock::time_point;
struct Frame {
    uint64_t ns{};
    uint32_t generation{}, reserved{};
    std::array<unsigned char,64> report{};
};
struct Header {
    char id[4]{'G','T','I','M'};
    uint16_t version=1, bytes=sizeof(Frame);
    uint64_t count{};
};
static_assert(sizeof(Header)==16 && sizeof(Frame)==80);

class Writer {
    FILE* file{};
    Header header;
    Time start{};
    // The HID producer never waits on a file, an allocation or the consumer.
    // The caller drains the buffer once per second and once after joining.
    std::vector<Frame> queue;
    std::atomic<uint64_t> produced{}, consumed{};
    std::atomic<bool> overflow{};
public:
    ~Writer(){if(file)fclose(file);}
    bool create(const wchar_t* path) {
        queue.resize(4096);
        return !_wfopen_s(&file,path,L"wbx") && fwrite(&header,sizeof header,1,file)==1;
    }
    void push(const unsigned char* data,Time received,unsigned generation) {
        auto n=produced.load(std::memory_order_relaxed);
        if(n-consumed.load(std::memory_order_acquire)>=queue.size()){
            overflow.store(true,std::memory_order_relaxed);
            return;
        }
        if(!n)start=received;
        auto& frame=queue[n%queue.size()];
        frame.ns=std::chrono::duration_cast<std::chrono::nanoseconds>(received-start).count();
        frame.generation=generation;
        std::memcpy(frame.report.data(),data,frame.report.size());
        produced.store(n+1,std::memory_order_release);
    }
    bool drain() {
        const auto end=produced.load(std::memory_order_acquire);
        while(header.count<end) {
            const auto first=header.count%queue.size();
            const auto n=std::min<uint64_t>(end-header.count,queue.size()-first);
            if(fwrite(queue.data()+first,sizeof(Frame),n,file)!=n)return false;
            header.count+=n;
            consumed.store(header.count,std::memory_order_release);
        }
        return !overflow.load(std::memory_order_relaxed);
    }
    bool finish() {
        if(!drain()||!header.count||fseek(file,0,SEEK_SET)||fwrite(&header,sizeof header,1,file)!=1)return false;
        bool ok=fclose(file)==0;
        file=nullptr;
        return ok;
    }
    uint64_t count() const {return header.count;}
};

class Reader {
    FILE* file{};
    Header header;
    uint64_t lastNs{}, index{};
    unsigned generation{};
public:
    ~Reader(){if(file)fclose(file);}
    bool open(const wchar_t* path) {
        if(_wfopen_s(&file,path,L"rb") || fread(&header,sizeof header,1,file)!=1)return false;
        if(std::memcmp(header.id,"GTIM",4) || header.version!=1 || header.bytes!=sizeof(Frame)
           || !header.count || _fseeki64(file,0,SEEK_END))return false;
        const auto length=_ftelli64(file);
        return length>=static_cast<int64_t>(sizeof header) && (length-sizeof header)%sizeof(Frame)==0 &&
            (length-sizeof header)/sizeof(Frame)==header.count && !_fseeki64(file,sizeof header,SEEK_SET);
    }
    uint64_t count() const {return header.count;}
    bool read(Frame& f) {
        if(index>=header.count || fread(&f,sizeof f,1,file)!=1)return false;
        if(f.reserved || f.report[0]!=0x99 || f.report[1]!=0x65 || !f.generation ||
           f.generation<generation || (!index&&f.ns) || f.ns<lastNs || f.ns>86400ull*1000000000ull)return false;
        generation=f.generation;
        lastNs=f.ns;
        ++index;
        return true;
    }
};
} // namespace trace
