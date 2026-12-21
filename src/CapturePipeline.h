#pragma once
#include "CaptureControl.h"
#include "CaptureHud.h"
#include "CaptureYuv.h"
#include "MediaWriter.h"
#include "LoopbackAudio.h"
#include "AppLocale.h"
#include <d3d11.h>
#include <array>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <thread>

namespace gt_capture {
// Pick the closest presented frame to each recording deadline. A late
// present cannot cause a burst of duplicate frames to catch up.
struct FrameClock {
    static int64_t tick(int64_t pts,unsigned hz,unsigned rate){
        // A higher recording rate has its own timer. Leave room for timer
        // jitter, without pulling the next pose forward by half a GT period.
        return (pts+(hz>rate?5000000/hz:14000))*rate/10000000;
    }
    static int64_t time(int64_t pts,unsigned hz,unsigned rate){
        return hz!=rate ? tick(pts,hz,rate)*10000000/rate : pts;
    }
};
// Commit a finished file without replacing another recording or a user file.
// The encoder requires an extension even while writing a temporary file.
class Output {
    std::wstring destination;
public:
    std::wstring temp;
    ~Output(){discard();}
    void discard(){
        if(!temp.empty())DeleteFileW(temp.c_str());
        temp.clear();
    }
    HRESULT begin(const std::wstring& folder,bool shot){
        if(folder.empty())return HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND);
        GUID id{};wchar_t uid[40],name[80];
        auto hr=CoCreateGuid(&id);
        if(FAILED(hr))return hr;
        StringFromGUID2(id,uid,40);
        SYSTEMTIME t{};GetLocalTime(&t);
        const wchar_t* ext=shot?L".png":L".mp4";
        swprintf_s(name,L"\\GT-Zone-%04d%02d%02d-%02d%02d%02d-%03d",t.wYear,t.wMonth,t.wDay,
                   t.wHour,t.wMinute,t.wSecond,t.wMilliseconds);
        destination=folder+name+ext;
        temp=folder+L"\\GT-Zone-"+uid+ext;
        return S_OK;
    }
    HRESULT finish(HRESULT hr,std::wstring& path){
        if(FAILED(hr)){discard();return hr;}
        if(!MoveFileW(temp.c_str(),destination.c_str())){
            auto error=GetLastError();
            // Keep the completed unique file if a name collision or sync
            // client prevented the cosmetic rename.
            if(GetFileAttributesW(temp.c_str())==INVALID_FILE_ATTRIBUTES)return HRESULT_FROM_WIN32(error);
            destination=temp;
        }
        temp.clear();path=destination;
        return S_OK;
    }
};

class Pipeline {
    using Clock=std::chrono::steady_clock;
    unsigned fps=60,outputHz=120;
    unsigned videoEye{};
    int64_t lastVideoPts=-1;
    struct Deferred {
        Clock::time_point now{};
        bool needed{},audio{};
    } deferred;
    Yuv yuv;
    struct Slot {
        winrt::com_ptr<ID3D11Texture2D> texture;
        winrt::com_ptr<IMFSample> sample;
        unsigned w{},h{};
        std::atomic_bool busy{};
    };
    struct Job {
        Slot* slot{}; // Null opens (video) or finalizes (!video) on the worker.
        bool video{},audio{};
        unsigned hz{};
        int64_t pts{};
        Clock::time_point start{};
        unsigned w{},h{};
        bool direct{};
    };
    // The render thread publishes an open request and never waits for MF.
    // primed publishes the allocator; cleanup runs only after the closing job.
    std::array<Slot,24> pool;
    std::atomic_bool primed{};
    gt_media::GpuFrames gpu;
    bool opening{},paused{};
    size_t allocated{};
    Slot snapshot;
    Job pending{};
    bool missed{};
    std::mutex guard;
    std::condition_variable changed;
    std::deque<Job> jobs;
    bool quitting{},filming{};
    std::atomic_bool stopSent{};
    unsigned videoWidth{},videoHeight{};
    Clock::time_point start{};
    gt_hud::Overlay hud;
    Control* control{};
    std::thread worker;
    winrt::com_ptr<ID3D11DeviceContext> context;
#ifdef GT_ZONE_CAPTURE_TEST
    std::wstring testFolder;
#endif

    void post(Job job){
        {std::lock_guard lock(guard);jobs.push_back(job);}
        changed.notify_one();
    }

    void process(HRESULT apartment) {
        const auto folder=
#ifdef GT_ZONE_CAPTURE_TEST
            testFolder;
#else
            desktop();
#endif
        gt_media::Video encoder;
        gt_audio::Loopback sound;
        bool audio=false;
        int64_t samples=0,until=0,audioOffset=0;
        Clock::time_point audioEpoch{};
        Output movie;
        bool opened=false;
        HRESULT result=S_OK;
        // Both timestamps are relative to the first submitted scene. Leave
        // a short margin for the audio engine to publish each loopback packet.
        auto drainAudio=[&](bool final){
            if(!audio)return;
            if(final)sound.stop();
            if(auto hr=sound.error();FAILED(hr))control->soundError=hr;
            const auto limit=until*48000/10000000-(final?0:3360);
            while(SUCCEEDED(result) && samples<limit){
                int16_t pcm[2048]{};
                const auto count=unsigned(std::min<int64_t>(1024,limit-samples));
                if(!final && count<1024)break;
#ifdef GT_ZONE_CAPTURE_TEST
                for(unsigned i=0;i<count;++i)pcm[2*i]=pcm[2*i+1]=((samples+i)/60)%2?3000:-3000;
#else
                sound.read(pcm,count,samples+audioOffset);
#endif
                result=encoder.writeAudio(pcm,count,samples*10000000/48000);
                samples+=count;
            }
        };
        auto finish=[&]{
            std::wstring file;
            drainAudio(true);
            sound.discard();
            const bool haveFrames=until>0;
            audio=false;samples=until=audioOffset=0;
            primed=false;
            gpu.reset();
            auto hr=encoder.close();
            if(haveFrames && SUCCEEDED(result))result=hr;
            if(haveFrames || FAILED(result)){
                const auto status=movie.finish(result,file);
                control->report(status,file,false);
            }else movie.discard(); // cancelled while starting: never publish a zero-frame MP4
            opened=false;result=S_OK;
            stopSent=false;
            control->mode=Control::idle;
        };
        for(;;){
            Job j;
            {
                std::unique_lock lock(guard);
                changed.wait(lock,[this]{return quitting || !jobs.empty();});
                if(jobs.empty())break;
                j=jobs.front();jobs.pop_front();
            }
            if(!j.slot){
                if(!j.video){finish();continue;}
                if(control->mode!=Control::record)continue;
                result=FAILED(apartment)?apartment:movie.begin(folder,false);
                winrt::com_ptr<ID3D11Device> device;
                if(j.direct)context->GetDevice(device.put());
                audio=j.audio;
                if(SUCCEEDED(result)){
                    result=encoder.open(movie.temp,j.w,j.h,j.hz,audio,true,device.get(),&gpu);
                    if(FAILED(result) && audio){
                        audio=false;control->soundError=result;
                        result=encoder.open(movie.temp,j.w,j.h,j.hz,false,true,device.get(),&gpu);
                    }
                }
                opened=SUCCEEDED(result);
                if(!opened){
                    control->lastError=result;
                    control->mode=Control::closing;
                    continue;
                }
                if(control->mode!=Control::record){audio=false;continue;}
                audioEpoch=Clock::now();
#ifndef GT_ZONE_CAPTURE_TEST
                if(audio){
                    auto status=sound.start(audioEpoch,&control->cancelAudio);
                    if(status!=S_OK){
                        if(FAILED(status))control->soundError=status;
                        sound.stop();audio=false;
                    }
                }
#endif
                control->direct=bool(gpu);
                primed=true;
                continue;
            }
            auto& slot=*j.slot;
            D3D11_MAPPED_SUBRESOURCE map{};
            HRESULT hr=apartment;
            if(!slot.sample && SUCCEEDED(hr)){
                auto deadline=Clock::now()+std::chrono::seconds(2);
                do {
                    hr=context->Map(slot.texture.get(),0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&map);
                    if(hr!=DXGI_ERROR_WAS_STILL_DRAWING)break;
                    Sleep(1);
                }while(Clock::now()<deadline);
            }
            const auto* data=static_cast<const uint8_t*>(map.pData);
            if(!j.video){
                Output image;
                auto status=FAILED(hr)?hr:image.begin(folder,true);
                if(SUCCEEDED(status))status=gt_media::savePng(image.temp,slot.w,slot.h,data,map.RowPitch);
                std::wstring path;
                status=image.finish(status,path);
                control->report(status,path,true);
            }
            if(j.video && SUCCEEDED(result)){
                if(FAILED(hr))result=hr;
                if(SUCCEEDED(result)){
                    if(!until)audioOffset=std::chrono::duration_cast<std::chrono::duration<int64_t,std::ratio<1,48000>>>(j.start-audioEpoch).count();
                    const int64_t duration=10000000/j.hz;
                    result=slot.sample?encoder.writeGpu(slot.sample.get(),j.pts,duration)
                                      :encoder.write(data,map.RowPitch,j.pts,duration);
                    until=j.pts+duration;
                    drainAudio(false);
                }
                if(FAILED(result)){
                    control->cancelAudio=true;
                    control->lastError=result;
                    control->mode=Control::closing;
                }
            }
            if(slot.sample)slot.sample=nullptr;
            else if(SUCCEEDED(hr))context->Unmap(slot.texture.get(),0);
            slot.busy=false;
        }
        if(opened || FAILED(result))finish();
    }

    void begin(ID3D11DeviceContext* ctx){
        context.copy_from(ctx);
        worker=std::thread([this]{
            auto hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            try{process(hr);}
            catch(...){
                control->lastError=winrt::to_hresult();
                control->online=false;
                control->mode=Control::idle;
            }
            if(SUCCEEDED(hr))CoUninitialize();
        });
    }

    void queueFrame(ID3D11Device* device,ID3D11DeviceContext* ctx,ID3D11RenderTargetView* color,
                    unsigned w,unsigned h,Clock::time_point now,bool video,bool audio=false){
        // Reserve a bounded staging slot; never wait for an encoder on GT.
        Slot* slot=&snapshot;
        if(video){
            slot=nullptr;
            const auto bytes=size_t(w)*h*3/2;
            const size_t limit=gpu?16:std::clamp<size_t>((128u<<20)/bytes,4,pool.size());
            for(size_t i=0;i<limit;++i)if(!pool[i].busy){
                slot=&pool[i];allocated=std::max(allocated,i+1);break;
            }
            if(!slot){missed=true;return;}
            if(!gpu)yuv.prepare(device,w,h);
        }else if(slot->busy)return;
        if(!worker.joinable())begin(ctx);
        winrt::com_ptr<ID3D11Resource> buffer;
        color->GetResource(buffer.put());
        if(video && gpu){
            winrt::com_ptr<ID3D11Texture2D> surface;
            winrt::com_ptr<IMFSample> frame;
            auto hr=gpu.acquire(frame,surface);
            if(hr==MF_E_SAMPLEALLOCATOR_EMPTY){missed=true;return;}
            winrt::check_hresult(hr);
            yuv.copyGpu(ctx,buffer.get(),surface.get());
            slot->sample=std::move(frame);
            slot->w=w;slot->h=h;
        }else if(!slot->texture || slot->w!=w || slot->h!=h){
            slot->texture=nullptr;
            D3D11_TEXTURE2D_DESC d{};
            d.Width=video?(w+3)/4:w;d.Height=video?h+h/2:h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=video?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_B8G8R8A8_UNORM;
            d.Usage=D3D11_USAGE_STAGING;
            d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            winrt::check_hresult(device->CreateTexture2D(&d,nullptr,slot->texture.put()));
            slot->w=w;slot->h=h;
        }
        if(video){
            if(!slot->sample)yuv.copy(ctx,buffer.get(),slot->texture.get());
        }
        else{
            D3D11_BOX region{0,0,0,w,h,1};
            ctx->CopySubresourceRegion(slot->texture.get(),0,0,0,0,buffer.get(),0,&region);
            control->requested=Control::none;
        }
        slot->busy=true;
        if(video){
            const auto origin=filming?start:now;
            const auto pts=std::chrono::duration_cast<std::chrono::nanoseconds>(now-origin).count()/100;
            pending={slot,true,audio,fps,FrameClock::time(pts,outputHz,fps),origin};
        }
        else post({slot});
    }

    void endVideo(){
        if(stopSent)return;
        if(opening){
            filming=opening=false;
            stopSent=true;
            post({});
        }else{
            auto closing=Control::closing;
            control->mode.compare_exchange_strong(closing,Control::idle);
        }
    }
public:
    Pipeline()=default;
    Pipeline(const Pipeline&)=delete;
    ~Pipeline(){stop();}
    void prepare(ID3D11Device* device) noexcept {
        // Compile once during renderer startup. Do not start an encoder,
        // open any audio endpoint or retain full-size textures here.
        if(!device)return;
        try{yuv.compile(device);}catch(...){}
        hud.prepare(device);
    }
    void attach(Control& sink,bool both,unsigned hz,bool audio,unsigned height=2160,unsigned rate=60,unsigned eye=0){
        outputHz=std::max(1u,hz);
        sink.defaults.store(Control::Options::make(both,audio,height,rate,eye),std::memory_order_relaxed);
        if(control==&sink)return;
        control=&sink;
        std::lock_guard lock(control->guard);
        control->confirmed=0;
        control->requested=Control::none;
        control->online=true;
    }
#ifdef GT_ZONE_CAPTURE_TEST
    void setTestFolder(std::wstring path){testFolder=std::move(path);}
#endif
    void pause(){
        if(!control || paused)return;
        paused=true;
        {
            std::lock_guard lock(control->guard);
            control->online=false;
            control->requested=Control::none;
            control->cancelAudio=true;
            if(control->mode==Control::record)control->mode=Control::closing;
        }
        if(control->mode==Control::closing)endVideo();
    }
    void stop(){
        if(!control)return;
        // Serialize detach with hotkeys, but never hold the UI lock while
        // a worker is finalizing a file or reporting the last path.
        {
            std::lock_guard lock(control->guard);
            control->online=false;
            control->cancelAudio=true;
        }
        if(worker.joinable()){
            if(context)context->Flush();
            {std::lock_guard lock(guard);quitting=true;}
            changed.notify_one();
            worker.join();
        }
        control->mode=Control::idle;
        control->requested=Control::none;
        control=nullptr;
    }
    bool needsTarget() const noexcept {return opening;}
    Clock::time_point extraDeadline() const noexcept {
        if(!filming || fps<=outputHz || !control || !control->recording() || !primed)return {};
        const auto next=(lastVideoPts*fps+5000000)/10000000+1;
        return start+std::chrono::nanoseconds(next*1000000000LL/fps);
    }
    template<class Paint>
    void extraFrame(Paint&& paint){
        if(extraDeadline()==Clock::time_point{})return;
        const auto now=Clock::now();
        const auto pts=std::chrono::duration_cast<std::chrono::nanoseconds>(now-start).count()/100;
        if(FrameClock::time(pts,outputHz,fps)<=lastVideoPts)return;
        deferred={now,true,control->recordOptions.load().audio};
        submitted(true,paint);
    }
    ID3D11RenderTargetView* sceneTarget(ID3D11Device* device){
        return yuv.sceneTarget(device,videoWidth,videoHeight);
    }
    template<class Paint>
    void submitted(bool presented,Paint&& paint){
        if(deferred.needed){
            auto request=deferred;
            deferred={};
            if(presented){
                try{
                    winrt::com_ptr<ID3D11Device> device;
                    context->GetDevice(device.put());
                    auto target=paint(videoWidth,videoHeight,videoEye);
                    if(!target)winrt::throw_hresult(E_INVALIDARG);
                    queueFrame(device.get(),context.get(),target,videoWidth,videoHeight,
                               request.now,true,request.audio);
                }catch(...){
                    control->lastError=winrt::to_hresult();
                    control->cancelAudio=true;
                    control->mode=Control::closing;
                }
            }
        }
        // When rates differ, count missing recording ticks only once the
        // next frame arrives. A second display frame can still fill this tick.
        if(missed && presented && fps==outputHz)++control->dropped;
        missed=false;
        if(!pending.slot)return;
        if(presented){
            // A failed first Present must not establish the AV epoch or
            // leave an empty recording for the encoder to finalize.
            if(!filming){
                start=pending.start;
                const auto now=GetTickCount64();
                control->startupMs=now-control->requestedAt.load();
                control->started=now;
                videoWidth=pending.slot->w;videoHeight=pending.slot->h;
                filming=true;
            }
            if(fps!=outputHz && lastVideoPts>=0){
                const auto gap=((pending.pts-lastVideoPts)*fps+5000000)/10000000;
                if(gap>1)control->dropped+=unsigned(gap-1);
            }
            lastVideoPts=pending.pts;
            post(pending);
        }else {
            pending.slot->sample=nullptr;
            pending.slot->busy=false;
        }
        pending={};
    }
    void submitted(bool presented){
        submitted(presented,[](unsigned,unsigned,unsigned)->ID3D11RenderTargetView*{return nullptr;});
    }
    static float opacity(ULONGLONG age){
        if(age<=1000)return 1.f;
        const auto f=std::min(1.f,(age-1000)/350.f);
        return 1.f-f*f*(3-2*f);
    }
    void draw(ID3D11Device* device,ID3D11DeviceContext* ctx,ID3D11RenderTargetView* color,
              int width,int height,bool sbs) noexcept {
        if(!control)return;
        if(paused){paused=false;control->online=true;}
        if(!control->online)return;
        auto mode=control->mode.load();
        if(mode==Control::idle && !control->requested && !worker.joinable())return;
        const auto options=control->recordOptions.load();
        const bool pair=sbs && options.eye==0;
        const unsigned h=pair?1080u:options.height,w=pair?3840u:h*16/9;
        const unsigned rate=pair?60u:options.fps;
        try{
            if(opening && (w!=videoWidth || h!=videoHeight || rate!=fps)){
                control->mode=mode=Control::closing;
            }
            if(mode==Control::closing)endVideo();
            const auto shot=control->requested.load();
            const auto now=Clock::now();
            if(mode==Control::record){
                if(sbs && (width!=3840 || height!=1080))winrt::throw_hresult(E_INVALIDARG);
                if(!opening){
                    if(!worker.joinable())begin(ctx);
                    videoWidth=w;videoHeight=h;fps=rate;lastVideoPts=-1;
                    videoEye=sbs && options.eye==2?1:0;
                    const bool direct=yuv.prepareGpu(device,videoWidth,videoHeight);
                    post({nullptr,true,options.audio,fps,0,{},videoWidth,videoHeight,direct});
                    opening=true;
                }else if(primed){
                    const auto pts=filming?std::chrono::duration_cast<std::chrono::nanoseconds>(now-start).count()/100:0;
                    if(FrameClock::time(pts,outputHz,fps)>lastVideoPts){
                        // Only the native back buffer must be copied before HUD/Present.
                        // Other sizes get a separate pass after a successful Present.
                        if((!sbs || pair) && w==unsigned(width) && h==unsigned(height))
                            queueFrame(device,ctx,color,w,h,now,true,options.audio);
                        else deferred={now,true,options.audio};
                    }
                }
            }
            if(shot)queueFrame(device,ctx,color,sbs && shot==Control::single?width/2:width,height,now,false);
            if(snapshot.texture && !snapshot.busy)snapshot.texture=nullptr;
            if(mode==Control::idle && !shot && (allocated || videoWidth)){
                // Return staging memory once encoding drains, even if GT
                // remains active for hours after recording.
                while(allocated && !pool[allocated-1].busy)pool[--allocated].texture=nullptr;
                yuv.releaseTextures();
                videoWidth=videoHeight=0;
            }
            const auto mark=control->confirmed.load();
            const float alpha=mark?opacity(GetTickCount64()-mark):0.f;
            if(alpha>0 || mode==Control::record){
                const bool preparing=mode==Control::record && !primed;
                const auto text=alpha>0?i18n::tr(L"已截屏"):preparing?i18n::tr(L"准备录屏…"):std::wstring{};
                hud.draw(device,ctx,color,width,height,sbs,
                         mode==Control::record && !preparing?control->elapsedSeconds():-1,preparing?1.f:alpha,text.c_str());
            }
        }catch(...){
            deferred={};
            control->requested=Control::none;
            control->lastError=winrt::to_hresult();
            control->cancelAudio=true;
            if(control->recording())control->mode=opening?Control::closing:Control::idle;
        }
    }
};
} // namespace gt_capture
