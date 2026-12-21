// Real D3D11 readback -> WIC + Media Foundation on generated eye images.
// No display changes, user content, keyboard hooks or writes to the desktop.
#define GT_ZONE_CAPTURE_TEST
#include "CapturePipeline.h"
#include <d3d11_4.h>
#include <vector>
#include <cstdio>
#pragma comment(lib,"d3d11.lib")

using winrt::com_ptr;
using winrt::check_hresult;
static void require(bool ok,int line){
    if(!ok){printf("FAIL line %d\n",line);check_hresult(E_FAIL);}
}
#define VERIFY(expr) require((expr),__LINE__)

static void png(const std::wstring& path,UINT width,UINT height,bool referencePatch=false){
    com_ptr<IWICImagingFactory> wic;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(wic.put())));
    com_ptr<IWICBitmapDecoder> file;
    check_hresult(wic->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,WICDecodeMetadataCacheOnDemand,file.put()));
    com_ptr<IWICBitmapFrameDecode> frame;
    check_hresult(file->GetFrame(0,frame.put()));
    UINT x{},y{};check_hresult(frame->GetSize(&x,&y));
    VERIFY(x==width && y==height);
    com_ptr<IWICBitmapSource> source;
    check_hresult(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA,frame.get(),source.put()));
    std::vector<DWORD> pixels(width*height);
    check_hresult(source->CopyPixels(nullptr,width*4,UINT(pixels.size()*4),reinterpret_cast<BYTE*>(pixels.data())));
    for(size_t i=0;i<pixels.size();++i){
        auto x=i%width,y=i/width;
        bool orange=x>=1920 || (referencePatch && x>=1280 && x<1408 && y>=64 && y<192);
        VERIFY(pixels[i]==(orange?0xffee6622u:0xff1155bbu));
    }
}

static void video(const std::wstring& path,UINT width,UINT height,UINT rate,bool sound,UINT expected,bool bench,
                  unsigned eye){
    com_ptr<IMFSourceReader> file;
    check_hresult(MFCreateSourceReaderFromURL(path.c_str(),nullptr,file.put()));
    com_ptr<IMFMediaType> type;
    constexpr auto stream=MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    check_hresult(file->GetCurrentMediaType(stream,type.put()));
    UINT w{},h{};
    check_hresult(MFGetAttributeSize(type.get(),MF_MT_FRAME_SIZE,&w,&h));
    VERIFY(w==width && h==height);
    UINT num{},den{};
    check_hresult(MFGetAttributeRatio(type.get(),MF_MT_FRAME_RATE,&num,&den));
    VERIFY(den && std::abs(double(num)/den-rate)<rate*.1);
    com_ptr<IMFMediaType> audio;
    const bool present=SUCCEEDED(file->GetCurrentMediaType(MF_SOURCE_READER_FIRST_AUDIO_STREAM,audio.put()));
    VERIFY(present==sound);
    if(sound){
        GUID id{};check_hresult(audio->GetGUID(MF_MT_SUBTYPE,&id));VERIFY(id==MFAudioFormat_AAC);
    }
    if(present)check_hresult(file->SetStreamSelection(MF_SOURCE_READER_FIRST_AUDIO_STREAM,FALSE));
    com_ptr<IMFMediaType> decoded;
    check_hresult(MFCreateMediaType(decoded.put()));
    check_hresult(decoded->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
    check_hresult(decoded->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
    check_hresult(file->SetCurrentMediaType(stream,nullptr,decoded.get()));
    int frames=0,transitions=0;
    bool previousMarker=false;
    LONGLONG last=-1,longest=0,firstTwo=0;
    for(;;){
        DWORD flags{};
        LONGLONG pts{};
        com_ptr<IMFSample> sample;
        check_hresult(file->ReadSample(stream,0,nullptr,&flags,&pts,sample.put()));
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
        if(sample){
            if(last>=0){
                longest=std::max(longest,pts-last);
                if(last<20000000)firstTwo=std::max(firstTwo,pts-last);
            }
            ++frames;VERIFY(pts>last);last=pts;
            if(frames==1 || bench){
                com_ptr<IMFMediaBuffer> buffer;
                check_hresult(sample->ConvertToContiguousBuffer(buffer.put()));
                BYTE* p{};DWORD bytes{};
                check_hresult(buffer->Lock(&p,nullptr,&bytes));
                VERIFY(bytes>=width*height*3/2);
                // Limited BT.709 Y is about 82 on the left, 122 on the right.
                int left=p[44*width+960],center=p[(height/2)*width+960],right=p[44*width+width-30];
                const bool marker=p[128*width+128]>102;
                const int eyePatch=p[384*width+384];
                check_hresult(buffer->Unlock());
                if(frames==1)printf("Y left/center/right: %d/%d/%d, eye=%u patch=%d\n",left,center,right,eye,eyePatch);
                if(frames>1 && marker!=previousMarker)++transitions;
                previousMarker=marker;
                VERIFY(left>72 && left<92 && abs(left-center)<=6);
                VERIFY(width>1920?right>110 && right<145:abs(left-right)<=6);
                VERIFY(eye==1?eyePatch<32:eye==2?eyePatch>220:abs(eyePatch-left)<=6);
            }
        }
    }
    printf("%ux%u: target %u Hz, file %.3f fps | %d/%u decoded | %.3fs last timestamp | AAC=%d\n",
        w,h,rate,double(num)/den,frames,expected,last/1e7,int(present));
    printf("Longest gap first 2 s / overall %.2f / %.2f ms\n",firstTwo/10000.,longest/10000.);
    VERIFY(frames==int(expected) && last>0);
    if(bench){
        printf("Decoded marker transitions %d/%d\n",transitions,frames-1);
        VERIFY(transitions==frames-1);
    }
    if(present){
        com_ptr<IMFSourceReader> reader;
        check_hresult(MFCreateSourceReaderFromURL(path.c_str(),nullptr,reader.put()));
        check_hresult(reader->SetStreamSelection(stream,FALSE));
        LONGLONG first=-1,end=-1;
        for(;;){
            DWORD flags{};LONGLONG pts{},duration{};
            com_ptr<IMFSample> frame;
            check_hresult(reader->ReadSample(MF_SOURCE_READER_FIRST_AUDIO_STREAM,0,nullptr,&flags,&pts,frame.put()));
            if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
            if(!frame)continue;
            if(first<0)first=pts;
            check_hresult(frame->GetSampleDuration(&duration));
            end=pts+duration;
        }
        // Compare stream endpoints, not acoustic sync. Allow two AAC
        // packets for priming and padding plus one video frame.
        double delta=(end-last)/10000.-1000./rate;
        printf("AAC first %.2f ms, audio minus video end %.2f ms\n",first/10000.,delta);
        VERIFY(end>0 && std::abs(delta)<43.+1000./rate);
    }
    VERIFY(std::abs((frames-1)*1.e7/last-rate)<rate*.1);
}

// The output and the optional recording pass have independent full-size
// surfaces. The orange right side is absent from the 1080p output, so its
// presence in 1440p/2160p files also detects accidental upscaling.
struct Scene {
    com_ptr<ID3D11Texture2D> original,target;
    com_ptr<ID3D11RenderTargetView> view;
    UINT markerX{};
    void create(ID3D11Device* device,UINT w,UINT h,unsigned eye=0){
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=w;desc.Height=h;desc.SampleDesc.Count=desc.ArraySize=desc.MipLevels=1;
        desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        std::vector<DWORD> pixels(w*h);
        for(UINT i=0;i<w*h;++i)pixels[i]=i%w<1920?0xff1155bb:0xffee6622;
        if(w==1920)for(UINT y=64;y<192;y++)for(UINT x=1280;x<1408;x++)pixels[y*w+x]=0xffee6622;
        // A separate eye pass must be encoded even at native 1920x1080.
        // Black marks the left eye and white the right. Neither is in the PNG.
        if(eye)for(UINT y=320;y<448;y++)for(UINT x=320;x<448;x++)
            pixels[y*w+x]=eye==1?0xff000000:0xffffffff;
        markerX=w==1920?1280:2048;
        D3D11_SUBRESOURCE_DATA data{pixels.data(),w*4,0};
        check_hresult(device->CreateTexture2D(&desc,&data,original.put()));
        check_hresult(device->CreateTexture2D(&desc,nullptr,target.put()));
        check_hresult(device->CreateRenderTargetView(target.get(),nullptr,view.put()));
    }
    void paint(ID3D11DeviceContext* ctx,bool marker){
        ctx->CopyResource(target.get(),original.get());
        if(marker){
            D3D11_BOX rect{markerX,64,0,markerX+128,192,1};
            ctx->CopySubresourceRegion(target.get(),0,64,64,0,original.get(),0,&rect);
        }
    }
};

static void capture(bool stereo,bool both,bool onExit,bool bench=false,unsigned seconds=1,
                    unsigned selectedHeight=2160,unsigned selectedFps=60,unsigned selectedEye=0){
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> ctx;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,ctx.put()));
    ctx.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    const UINT w=stereo?3840:1920,h=1080;
    const UINT shotWidth=stereo&&!both?1920:w;
    const unsigned eye=stereo?selectedEye:0;
    const bool fullSbs=stereo && eye==0;
    const UINT movieWidth=fullSbs?3840:selectedHeight*16/9,movieHeight=fullSbs?1080:selectedHeight;
    const unsigned rate=fullSbs?60:selectedFps;
    const bool separate=eye || movieWidth!=w || movieHeight!=h;
    Scene output,recording;
    output.create(device.get(),w,h);
    if(separate)recording.create(device.get(),movieWidth,movieHeight,eye);
    gt_capture::Control control;
    gt_capture::Pipeline pipeline;
    wchar_t folder[MAX_PATH];
    VERIFY(GetFullPathNameW(L"obj",MAX_PATH,folder,nullptr));
    pipeline.setTestFolder(folder);
    const bool sound=!stereo || both;
    pipeline.prepare(device.get());
    pipeline.attach(control,!both,rate,!sound); // stale settings must not override the hotkey
    auto origin=std::chrono::steady_clock::now();
    unsigned submitted=0,redrawn=0;
    unsigned seen=0;
    winrt::handle timer{CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS)};
    auto draw=[&]{
        const bool marker=bench && submitted%2;
        output.paint(ctx.get(),marker);
        pipeline.draw(device.get(),ctx.get(),output.view.get(),w,h,stereo);
        pipeline.submitted(true,
            [&](unsigned width,unsigned height,unsigned eyeIndex)->ID3D11RenderTargetView*{
                VERIFY(separate && width==movieWidth && height==movieHeight);
                VERIFY(eyeIndex==(eye==2?1u:0u));
                ++redrawn;
                recording.paint(ctx.get(),marker);
                return recording.view.get();
            });
        if(control.skipped()>seen){
            if(seen==0 || control.skipped()%10==0)printf("saturated at submitted %u, skipped %u\n",submitted,control.skipped());
            seen=control.skipped();
        }
        ctx->Flush();
        if(control.recording() && !control.preparing()){
            if(!submitted){
                printf("Ready after %.1f ms, DXGI=%d\n",std::chrono::duration<double,std::milli>(
                    std::chrono::steady_clock::now()-origin).count(),int(control.directGpu()));
                origin=std::chrono::steady_clock::now();
            }
            ++submitted;
            auto end=origin+std::chrono::nanoseconds(submitted*1000000000LL/rate);
            auto wait=end-std::chrono::steady_clock::now();
            if(wait>std::chrono::microseconds(10)){
                LARGE_INTEGER delay{};delay.QuadPart=-std::chrono::duration_cast<std::chrono::nanoseconds>(wait).count()/100;
                VERIFY(SetWaitableTimer(timer.get(),&delay,0,nullptr,nullptr,FALSE));
                WaitForSingleObject(timer.get(),100);
            }
        }else Sleep(5);
        check_hresult(control.error());
    };
    auto start=[&]{
        if(!selectedEye && selectedHeight==2160 && selectedFps==60)return control.toggle(both,sound);
        return control.toggle(both,sound,selectedHeight,selectedFps,selectedEye);
    };
    VERIFY(start() && control.preparing());
    for(unsigned n=0;n<1800 && control.preparing();++n)draw();
    VERIFY(submitted==1 && control.recording());
    for(unsigned n=1;n<rate*seconds;++n){
        // Capture the unmarked frame even at 90fps.
        if(n==(rate/2&~1u))VERIFY(control.screenshot(both));
        draw();
    }
    for(int n=0;n<200 && control.latest().empty();++n)draw();
    const auto shot=control.latest();
    VERIFY(shot.ends_with(L".png"));
    VERIFY(redrawn==(separate?submitted:0));
    const auto skipped=control.skipped();
    if(!onExit){
        if(stereo){
            pipeline.pause();pipeline.pause();
            VERIFY(!control.available() && !control.toggle());
        }else VERIFY(control.toggle());
        for(int n=0;n<300 && control.finishing();++n)draw();
        VERIFY(!control.finishing());
        // Two taps before the next render must not leave a stale closing state.
        VERIFY(control.toggle() && control.toggle());
        draw();
        VERIFY(!control.recording() && !control.finishing());
        // Cancel during encoder warmup. Keep the previous file and do not
        // start a timer, save an empty video or leave the device stuck.
        auto saved=control.latest();
        VERIFY(start());
        draw();
        VERIFY(control.preparing() && control.toggle());
        for(int n=0;n<1000 && control.finishing();++n)draw();
        VERIFY(!control.finishing() && control.latest()==saved && !control.firstFrame());
    }
    pipeline.stop();
    check_hresult(control.error());
    const auto movie=control.latest();
    VERIFY(movie.ends_with(L".mp4") && !control.recording());
    printf("submitted=%u skipped=%u\n",submitted,skipped);
    png(shot,shotWidth,h,w==1920);
    video(movie,movieWidth,movieHeight,rate,sound,submitted-skipped,bench,eye);
    DeleteFileW(shot.c_str());DeleteFileW(movie.c_str());
    VERIFY(!skipped);
}

int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    winrt::init_apartment();
    try{
        check_hresult(MFStartup(MF_VERSION));
        if(argc==2 && !std::strcmp(argv[1],"--soak")){
            capture(false,false,false,true,30);
            capture(true,true,true,true,30);
            MFShutdown();
            return 0;
        }
        if(argc==2 && !std::strcmp(argv[1],"--4k")){
            capture(false,false,false,true,5,2160,120);
            MFShutdown();
            return 0;
        }
        if(argc==2 && !std::strcmp(argv[1],"--matrix")){
            for(auto h:{1080u,1440u,2160u})for(auto fps:{60u,90u,120u})
                capture(false,false,true,true,1,h,fps,h==1440 && fps==90?2u:0u); // 2D ignores the saved right eye.
            // An incompatible 2D preset and a single-eye screenshot must
            // not change the Full SBS recording resolution or frame rate.
            capture(true,false,true,true,1,1440,120);
            // The screenshot choice is independent of the recorded eye.
            capture(true,true,true,true,1,1080,60,1);
            capture(true,false,true,true,1,1440,90,2);
            capture(true,true,true,true,1,2160,120,2);
            MFShutdown();
            return 0;
        }
        auto alpha=gt_capture::Pipeline::opacity;
        VERIFY(alpha(0)==1 && alpha(1000)==1 && alpha(1175)==.5f && alpha(1350)==0);
        capture(false,false,false);
        capture(true,false,false);
        capture(true,true,true);
        puts("PASS 4K60 default, single/dual eye screenshots with Full SBS recording, stop and exit finalization");
        MFShutdown();
    }catch(...){printf("FAIL 0x%08X\n",unsigned(winrt::to_hresult()));return 1;}
}
