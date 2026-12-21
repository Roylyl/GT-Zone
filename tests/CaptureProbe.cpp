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

static void png(const std::wstring& path,UINT width,UINT height){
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
    for(size_t i=0;i<pixels.size();++i)
        VERIFY(pixels[i]==(i%width<1920?0xff1155bbu:0xffee6622u));
}

static void video(const std::wstring& path,UINT width,UINT height,UINT rate,bool sound,UINT expected,bool bench){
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
                check_hresult(buffer->Unlock());
                if(frames==1)printf("Y left/center/right: %d/%d/%d\n",left,center,right);
                if(frames>1 && marker!=previousMarker)++transitions;
                previousMarker=marker;
                VERIFY(left>72 && left<92 && abs(left-center)<=6);
                VERIFY(width>1920?right>110 && right<145:abs(left-right)<=6);
            }
        }
    }
    printf("%ux%u: target %u Hz, file %.3f fps | %d/%u decoded | %.3fs last timestamp | AAC=%d\n",
        w,h,rate,double(num)/den,frames,expected,last/1e7,int(present));
    printf("Longest gap first 2 s / overall %.2f / %.2f ms\n",firstTwo/10000.,longest/10000.);
    VERIFY(frames==int(expected) && last>0);
    if(bench){
        printf("Decoded marker transitions %d/%d\n",transitions,frames-1);
        if(expected==rate*5)VERIFY(transitions==frames-1);
    }
    if(!bench)VERIFY(std::abs((frames-1)*1.e7/last-rate)<rate*.1);
}

static void capture(bool stereo,bool both,bool onExit,bool bench=false){
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> ctx;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,ctx.put()));
    ctx.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    UINT w=stereo||bench?3840:2560,h=stereo?1080:bench?2160:1440;
    const UINT expected=stereo&&!both?1920:w;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w;desc.Height=h;desc.SampleDesc.Count=desc.ArraySize=desc.MipLevels=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
    std::vector<DWORD> pixels(w*h);
    for(UINT i=0;i<w*h;++i)pixels[i]=i%w<1920?0xff1155bb:0xffee6622;
    D3D11_SUBRESOURCE_DATA data{pixels.data(),w*4,0};
    com_ptr<ID3D11Texture2D> original,target;
    check_hresult(device->CreateTexture2D(&desc,&data,original.put()));
    check_hresult(device->CreateTexture2D(&desc,nullptr,target.put()));
    com_ptr<ID3D11RenderTargetView> view;
    check_hresult(device->CreateRenderTargetView(target.get(),nullptr,view.put()));
    gt_capture::Control control;
    gt_capture::Pipeline pipeline;
    wchar_t folder[MAX_PATH];
    VERIFY(GetFullPathNameW(L"obj",MAX_PATH,folder,nullptr));
    pipeline.setTestFolder(folder);
    const unsigned rate=stereo?60:120;
    const bool sound=!stereo || both;
    pipeline.prepare(device.get());
    pipeline.attach(control,!both,rate,!sound); // stale settings must not override the hotkey
    auto origin=std::chrono::steady_clock::now();
    unsigned submitted=0;
    unsigned seen=0;
    winrt::handle timer{CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS)};
    auto draw=[&]{
        ctx->CopyResource(target.get(),original.get());
        // The optional 4K run checks actual changes in decoded pixels, not
        // just the number of timestamps. The mid-run PNG is an even frame.
        if(bench && submitted%2){
            D3D11_BOX rect{2048,64,0,2176,192,1};
            ctx->CopySubresourceRegion(target.get(),0,64,64,0,original.get(),0,&rect);
        }
        pipeline.draw(device.get(),ctx.get(),view.get(),w,h,stereo);
        pipeline.submitted(true);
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
    VERIFY(control.toggle(both,sound) && control.preparing());
    for(unsigned n=0;n<1800 && control.preparing();++n)draw();
    VERIFY(submitted==1 && control.recording());
    for(unsigned n=1;n<(bench?rate*5:rate);++n){
        if(n==rate/2)VERIFY(control.screenshot(both));
        draw();
    }
    for(int n=0;n<200 && control.latest().empty();++n)draw();
    const auto shot=control.latest();
    VERIFY(shot.ends_with(L".png"));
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
        VERIFY(control.toggle(both,sound));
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
    png(shot,expected,h);video(movie,expected,h,rate,sound,submitted-skipped,bench);
    DeleteFileW(shot.c_str());DeleteFileW(movie.c_str());
    if(!bench)VERIFY(!skipped);
}

int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    winrt::init_apartment();
    try{
        check_hresult(MFStartup(MF_VERSION));
        if(argc==2 && !std::strcmp(argv[1],"--4k")){
            capture(false,false,false,true);
            MFShutdown();
            return 0;
        }
        auto alpha=gt_capture::Pipeline::opacity;
        VERIFY(alpha(0)==1 && alpha(1000)==1 && alpha(1175)==.5f && alpha(1350)==0);
        capture(false,false,false);
        capture(true,false,false);
        capture(true,true,true);
        puts("PASS clean screenshots while recording, 2D, single eye, Full SBS, stop and exit finalization");
        MFShutdown();
    }catch(...){printf("FAIL 0x%08X\n",unsigned(winrt::to_hresult()));return 1;}
}
