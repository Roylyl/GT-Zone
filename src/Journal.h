#pragma once
#include "Session.h"
#include <format>
#include <memory>
#include <string_view>

// The console owns this file. Neither IMU processing nor drawing waits for
// disk I/O. Flush complete rows so a live log reader sees the latest data.
class Journal {
    static constexpr long limit=16*1024*1024;
    static constexpr std::string_view header=
        "\xef\xbb\xbftime,type,message,source,last_imu,age_ms,imu_hz,yaw_deg,pitch_deg,roll_deg,"
        "capture_a_fps,capture_b_fps,render_fps,width_a,height_a,width_b,height_b,output_width,output_height,"
        "capture_c_fps,capture_d_fps,width_c,height_c,width_d,height_d,waitable,prediction_ms,stability,still,"
        "hid_to_present_call_ms,imu_packets\r\n";
    wstring path,previous;
    std::unique_ptr<FILE,decltype(&fclose)> file{nullptr,fclose};
    long bytes{};
    ULONGLONG nextMirrorLog{};
    void append(std::string_view data) {
        if(!file)return;
        if(fwrite(data.data(),1,data.size(),file.get())!=data.size() || fflush(file.get())!=0){
            file.reset();return;
        }
        bytes+=static_cast<long>(data.size());
    }
    void open() {
        file.reset(_wfsopen(path.c_str(),L"ab",_SH_DENYWR));
        if(!file)return;
        if(fseek(file.get(),0,SEEK_END)!=0 || (bytes=ftell(file.get()))<0){file.reset();return;}
        if(!bytes)append(header);
    }
    static std::string field(const wstring& value){
        std::string s="\"";
        for(char c:winrt::to_string(value)){
            if(c=='"')s+='"';
            s+=(c=='\r'||c=='\n')?' ':c;
        }
        return s+'"';
    }
    void row(std::string_view type,const wstring& detail,const std::string& data){
        if(!file)return;
        if(bytes>=limit){
            file.reset();
            if(!MoveFileExW(path.c_str(),previous.c_str(),MOVEFILE_REPLACE_EXISTING))return;
            open();
        }
        FILETIME stamp{},local{};SYSTEMTIME t{};
        GetSystemTimePreciseAsFileTime(&stamp);
        FileTimeToLocalFileTime(&stamp,&local);FileTimeToSystemTime(&local,&t);
        append(std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}.{:03},{},{},{}\r\n",
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,type,field(detail),data));
    }
public:
    bool ready() const {return file!=nullptr;}
    void start(const wstring& dir) {
        if(dir.empty())return;
        path=dir+L"\\GT-Zone.csv";previous=dir+L"\\GT-Zone.previous.csv";
        open();
        event("app",L"GT-Zone 1.0.0启动");
    }
    void event(std::string_view type,const wstring& detail){
        if(ready())row(type,detail,std::string(std::count(header.begin(),header.end(),',')-3,','));
    }
    void metrics(const ImuSample& s,pose::Angles a,const Settings& cfg,const Diagnostics& d) {
        if(!ready())return;
        auto& r=d.rates;
        double age=s.lastTick?std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-s.receivedAt).count():-1;
        row("sample",s.status,std::format(
            "GT,{},{:.3f},{:.1f},{:.2f},{:.2f},{:.2f},{:.1f},{:.1f},{:.1f},{},{},{},{},{},{},"
            "{:.1f},{:.1f},{},{},{},{},{},{},{},{},{:.3f},{}",
            s.lastTick?winrt::to_string(localTimeOf(s)):"",age,s.hz,a.yaw,a.pitch,a.roll,
            r.captureFps[0],r.captureFps[1],r.fps,r.widths[0],r.heights[0],r.widths[1],r.heights[1],
            r.outputWidth,r.outputHeight,r.captureFps[2],r.captureFps[3],r.widths[2],r.heights[2],
            r.widths[3],r.heights[3],int(r.waitable),cfg.prediction,cfg.stability,int(s.still),
            d.live?d.hidToSubmit:-1,s.packets));
        if (d.live && cfg.output==OutputMode::Both && GetTickCount64()>=nextMirrorLog) {
            event("mirror",std::format(L"实屏 {:.1f}fps",r.mirrorFps));
            nextMirrorLog=GetTickCount64()+1000;
        }
    }
    DWORD save(const wchar_t* target) {
        if(!ready())return ERROR_WRITE_FAULT;
        if(!_wcsicmp(path.c_str(),target)||!_wcsicmp(previous.c_str(),target))return ERROR_INVALID_NAME;
        return CopyFileW(path.c_str(),target,FALSE)?ERROR_SUCCESS:GetLastError();
    }
};
