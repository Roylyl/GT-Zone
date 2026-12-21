#pragma once
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <winrt/base.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#pragma comment(lib,"ole32.lib")

namespace gt_audio {
inline constexpr unsigned rate=48000,channels=2;

namespace detail {
// Indices are absolute stereo frames since the first video frame. Missing
// packets must leave a hole in the timeline, never advance subsequent audio.
class Timeline {
    static constexpr int64_t capacity=rate*3;
    std::vector<int16_t> pcm_;
    int64_t end_{};
    static size_t offset(int64_t pos) noexcept {return size_t(pos%capacity)*channels;}
public:
    void reset(){
        end_=0;
        pcm_.assign(capacity*channels,0);
    }
    void clear() noexcept {
        end_=0;
        if(!pcm_.empty())SecureZeroMemory(pcm_.data(),pcm_.size()*sizeof(int16_t));
    }
    void put(const int16_t* pcm,unsigned n,int64_t first,bool discontinuity) noexcept {
        if(!n || n>capacity || first<=-int64_t(n))return;
        int64_t out=n;
        const auto error=first-end_;
        if(end_ && !discontinuity && error>-480 && error<480){
            // Reject sub-ms timestamp jitter. Slew a drifting audio clock
            // by at most one interpolated sample per packet instead of
            // periodically inserting zeros or skipping whole packets.
            first=end_;
            if(n>2)out+=(error>48)-(error<-48);
        }
        for(auto k=(std::max)(end_,first-capacity);k<first;++k){
            auto p=offset(k);
            pcm_[p]=pcm_[p+1]=0;
        }
        // Trim negative timestamps, duplicate packets and overlaps.
        for(auto i=(std::max)(int64_t(0),end_-first);i<out;++i){
            auto p=offset(first+i);
            if(!pcm)pcm_[p]=pcm_[p+1]=0;
            else if(out==n){
                pcm_[p]=pcm[2*i];pcm_[p+1]=pcm[2*i+1];
            }else{
                const auto phase=i*(n-1),a=phase/(out-1),b=(std::min)(a+1,int64_t(n-1));
                const auto f=phase%(out-1);
                for(int c=0;c<2;++c)
                    pcm_[p+c]=int16_t((pcm[2*a+c]*(out-1-f)+pcm[2*b+c]*f)/(out-1));
            }
        }
        end_=(std::max)(end_,first+out);
    }
    void read(int16_t* dst,unsigned n,int64_t first) const noexcept {
        if(!dst || !n)return;
        std::fill_n(dst,size_t(n)*channels,int16_t{});
        if(first>=end_ || first<=-int64_t(n))return;
        auto k=(std::max)({int64_t(0),first,end_-capacity});
        const auto limit=(std::min)(end_,first+n);
        while(k<limit){
            const auto count=(std::min)(limit-k,capacity-k%capacity);
            std::copy_n(pcm_.data()+offset(k),count*channels,dst+(k-first)*channels);
            k+=count;
        }
    }
};
} // namespace detail

class Loopback {
    using Clock=std::chrono::steady_clock;
    using Hns=std::chrono::duration<int64_t,std::ratio<1,10000000>>;
    detail::Timeline timeline_;
    std::mutex guard_;
    std::thread worker_;
    winrt::handle quit_{CreateEventW(nullptr,TRUE,FALSE,nullptr)};
    std::atomic_bool ready_{};
    std::atomic<HRESULT> status_{S_OK};

    // WASAPI's first-sample QPC is in 100 ns units. Calibrate its origin
    // against the encoder's steady clock once, independently of epoch.
    static int64_t origin(Clock::time_point start) noexcept {
        LARGE_INTEGER hz,t;
        QueryPerformanceFrequency(&hz);
        QueryPerformanceCounter(&t);
        auto elapsed=std::chrono::duration_cast<Hns>(Clock::now()-start).count();
        return (t.QuadPart/hz.QuadPart)*10000000+
            (t.QuadPart%hz.QuadPart)*10000000/hz.QuadPart-elapsed;
    }
    void signal(HRESULT hr) noexcept {
        status_=hr;
        ready_=true;
        ready_.notify_one();
    }

    HRESULT capture(Clock::time_point start,const std::atomic_bool* cancel){
        using winrt::check_hresult;
        using winrt::com_ptr;
        auto stopping=[&]{
            return (cancel && cancel->load()) || WaitForSingleObject(quit_.get(),0)==WAIT_OBJECT_0;
        };
        if(stopping())return S_FALSE;
        com_ptr<IMMDeviceEnumerator> devices;
        com_ptr<IMMDevice> output;
        com_ptr<IAudioClient> client;
        com_ptr<IAudioCaptureClient> packets;
        check_hresult(CoCreateInstance(__uuidof(MMDeviceEnumerator),nullptr,CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(devices.put())));
        check_hresult(devices->GetDefaultAudioEndpoint(eRender,eConsole,output.put()));
        check_hresult(output->Activate(__uuidof(IAudioClient),CLSCTX_INPROC_SERVER,nullptr,client.put_void()));
        // Shared-mode engine conversion also handles 44.1 kHz, floating
        // point and multichannel render mixes. Never open a capture endpoint.
        WAVEFORMATEX format{WAVE_FORMAT_PCM,channels,rate,rate*4,4,16,0};
        constexpr DWORD flags=AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
            AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
        check_hresult(client->Initialize(AUDCLNT_SHAREMODE_SHARED,flags,1000000,0,&format,nullptr));
        winrt::handle event{CreateEventW(nullptr,FALSE,FALSE,nullptr)};
        if(!event)return HRESULT_FROM_WIN32(GetLastError());
        check_hresult(client->SetEventHandle(event.get()));
        check_hresult(client->GetService(IID_PPV_ARGS(packets.put())));
        const HANDLE handles[]={quit_.get(),event.get()};
        const auto base=origin(start);
        if(stopping())return S_FALSE;
        check_hresult(client->Start());
        signal(S_OK);
        HRESULT hr=S_OK;
        while(!stopping()){
            // During complete silence the engine may never signal. Also
            // poll for cancellation or invalidation on an idle endpoint.
            const auto wait=WaitForMultipleObjects(2,handles,FALSE,20);
            if(wait==WAIT_FAILED){hr=HRESULT_FROM_WIN32(GetLastError());break;}
            while(!stopping()){
                BYTE* data=nullptr;
                UINT32 frames=0;
                DWORD state=0;
                UINT64 qpc=0;
                hr=packets->GetBuffer(&data,&frames,&state,nullptr,&qpc);
                if(FAILED(hr) || hr==AUDCLNT_S_BUFFER_EMPTY)break;
                if(frames && !stopping()){
                    const auto now=std::chrono::duration_cast<Hns>(Clock::now()-start).count();
                    const auto stamp=int64_t(qpc)-base;
                    const bool valid=qpc && !(state&AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) &&
                        stamp>=now-10000000 && stamp<=now+100000;
                    const auto first=valid ? stamp*rate/10000000 : now*rate/10000000-frames;
                    const auto pcm=(state&AUDCLNT_BUFFERFLAGS_SILENT) ? nullptr :
                        reinterpret_cast<const int16_t*>(data);
                    std::lock_guard lock(guard_);
                    if(!stopping())timeline_.put(pcm,frames,first,(state&AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY)!=0);
                }
                hr=packets->ReleaseBuffer(frames);
                if(FAILED(hr) || !frames)break;
            }
            if(FAILED(hr))break;
        }
        client->Stop();
        return FAILED(hr) ? hr : S_OK;
    }

public:
    Loopback()=default;
    Loopback(const Loopback&)=delete;
    Loopback& operator=(const Loopback&)=delete;
    ~Loopback(){stop();timeline_.clear();}

    // The optional cancel flag must remain alive through stop(). Only
    // requestStop() and error() need to be called outside the encoder.
    HRESULT start(Clock::time_point startTime,const std::atomic_bool* cancel=nullptr) noexcept {
        stop();
        try{
            timeline_.reset();
            if(startTime>Clock::now())return status_=E_INVALIDARG;
            if(cancel && cancel->load())return status_=S_FALSE;
            if(!quit_ || !ResetEvent(quit_.get()))return status_=E_FAIL;
            ready_=false;
            worker_=std::thread([this,startTime,cancel]{
                auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
                if(SUCCEEDED(hr)){
                    try{hr=capture(startTime,cancel);}
                    catch(...){hr=winrt::to_hresult();}
                    CoUninitialize();
                }
                signal(hr);
            });
            ready_.wait(false);
            return error();
        }catch(...){return status_=winrt::to_hresult();}
    }
    HRESULT error() const noexcept {return status_.load();}
    void read(int16_t* dst,unsigned frames,int64_t firstFrame) noexcept {
        std::lock_guard lock(guard_);
        timeline_.read(dst,frames,firstFrame);
    }
    void requestStop() noexcept {if(quit_)SetEvent(quit_.get());}
    void discard() noexcept {
        stop();
        timeline_.clear();
    }
    void stop() noexcept {
        requestStop();
        if(worker_.joinable())worker_.join();
        // Keep only the bounded tail so the encoder can drain after stop.
    }
};
} // namespace gt_audio
