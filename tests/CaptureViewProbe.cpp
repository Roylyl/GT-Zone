// Offscreen D3D11 exercise of the production eye matrices and recording clock.
// No WGC or personal content. The stationary white line only moves if the
// renderer actually samples another head pose. No real Present is performed.
#define GT_ZONE_CAPTURE_TEST
#include "../src/Renderer.cpp"
#include <cstdio>
#include <stdexcept>

namespace {
void requireView(bool value,const char* message){
    if(!value)throw std::runtime_error(message);
}
void checkFile(const std::wstring& path,unsigned rate,unsigned eye,unsigned h){
    com_ptr<IMFSourceReader> reader;
    check_hresult(MFCreateSourceReaderFromURL(path.c_str(),nullptr,reader.put()));
    com_ptr<IMFMediaType> decoded;
    check_hresult(MFCreateMediaType(decoded.put()));
    check_hresult(decoded->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
    check_hresult(decoded->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
    constexpr auto video=MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    check_hresult(reader->SetCurrentMediaType(video,nullptr,decoded.get()));
    com_ptr<IMFMediaType> format;
    check_hresult(reader->GetCurrentMediaType(video,format.put()));
    UINT w{},height{};
    check_hresult(MFGetAttributeSize(format.get(),MF_MT_FRAME_SIZE,&w,&height));
    requireView(h==height && w==h*16/9,"file size");
    int first=-1,last=-1,changed=0,frames=0;
    LONGLONG previous=-1,maxGap=0;
    for(;;){
        DWORD flags{};LONGLONG pts{};com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample(video,0,nullptr,&flags,&pts,sample.put()));
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
        if(!sample)continue;
        com_ptr<IMFMediaBuffer> data;
        check_hresult(sample->ConvertToContiguousBuffer(data.put()));
        BYTE* pixels{};DWORD size{};
        check_hresult(data->Lock(&pixels,nullptr,&size));
        int center=-1;
        if(size>=w*h){
            unsigned total=0,n=0;
            for(unsigned x=0;x<w;++x)if(pixels[(h/2)*w+x]>150){total+=x;++n;}
            if(n)center=int(total/n);
        }
        data->Unlock();
        requireView(center>=0,"lost white line");
        if(first<0)first=center;
        else {
            if(last!=center)++changed;
            maxGap=std::max(maxGap,pts-previous);
        }
        ++frames;last=center;previous=pts;
    }
    printf("%ux%u eye=%u %u fps: decoded %d/%u, changed %d/%d, first x=%d, max gap %.2fms\n",
        w,h,eye,rate,frames,rate*3,changed,frames-1,first,maxGap/10000.);
    requireView(eye==1?first>int(w/2+30):eye==2?first<int(w/2-30):abs(first-int(w/2))<5,"incorrect eye");
    requireView(frames>=int(rate*3*.97) && frames<=int(rate*3+2) && changed>=.97*(frames-1),"poor cadence");
}
}

void Renderer::checkCaptureView(unsigned output,unsigned rate,unsigned eye,unsigned h){
    gt_capture::Control control;
    State s;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,s.device.put(),nullptr,s.context.put()));
    s.context.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
    s.createPipeline();
    s.paceTimer.attach(CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,TIMER_ALL_ACCESS));
    s.display.sbs=eye!=0;
    s.outputHz=output;
    D3D11_TEXTURE2D_DESC d{};
    d.Width=s.width=eye?3840:1920;d.Height=s.height=1080;
    d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
    d.Format=bgra;d.BindFlags=D3D11_BIND_RENDER_TARGET;
    com_ptr<ID3D11Texture2D> back;
    check_hresult(s.device->CreateTexture2D(&d,nullptr,back.put()));
    s.createTargets(back.get());
    auto& src=s.source[0];
    src.size={3840,2160};s.count=1;
    d.Width=3840;d.Height=2160;d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
    std::vector<unsigned> pixels(d.Width*d.Height,0xff101010);
    for(int y=0;y<2160;y++)for(int x=1904;x<1936;x++)pixels[y*d.Width+x]=0xffffffff;
    D3D11_SUBRESOURCE_DATA data{pixels.data(),d.Width*4,0};
    check_hresult(s.device->CreateTexture2D(&d,&data,src.image.put()));
    check_hresult(s.device->CreateShaderResourceView(src.image.get(),nullptr,src.view.put()));
    std::vector<Plane> planes{{0,0,2.4f,1.5f}};
    constexpr float fov=40.6f;
    wchar_t folder[MAX_PATH]{};
    requireView(GetFullPathNameW(L"obj",MAX_PATH,folder,nullptr)!=0,"folder");
    s.capture.setTestFolder(folder);
    s.capture.prepare(s.device.get());
    s.capture.attach(control,false,output,false,h,rate,eye);
    requireView(control.toggle(),"hotkey");
    auto pose=[](double seconds){return XMQuaternionRotationRollPitchYaw(0,float(seconds*.075),0);};
    Clock::time_point epoch{};
    unsigned frames=0,extras=0;
    for(unsigned i=0;frames<output*3 && i<output*3+500;++i){
        const auto now=Clock::now();
        s.stats.latePose=false;
        if(frames%2)s.prepareGeometry(fov,planes);
        s.drawScene(pose(frames/double(output)),fov,planes);
        s.capture.draw(s.device.get(),s.context.get(),s.color.get(),s.width,s.height,s.display.sbs);
        s.capture.submitted(true,[&](unsigned width,unsigned height,unsigned e){return s.paintVideo(width,height,e);});
        s.context->Flush();
        check_hresult(control.error());
        if(control.preparing()){Sleep(4);continue;}
        if(!frames)epoch=now;
        ++frames;
        s.nextPresent=epoch+std::chrono::nanoseconds(1000000000LL*frames/output);
        if(s.waitForVideo()){
            s.extraVideo(pose(std::chrono::duration<double>(Clock::now()-epoch).count()),fov,planes);
            s.context->Flush();
            ++extras;
        }
        const auto wait=s.nextPresent-Clock::now();
        if(wait>std::chrono::microseconds(5)){
            LARGE_INTEGER delay{};
            delay.QuadPart=-std::chrono::duration_cast<std::chrono::nanoseconds>(wait).count()/100;
            requireView(SetWaitableTimer(s.paceTimer.get(),&delay,0,nullptr,nullptr,FALSE)!=FALSE,"timer");
            WaitForSingleObject(s.paceTimer.get(),24);
        }
    }
    s.capture.stop();
    check_hresult(control.error());
    printf("Offscreen %uHz, %u normal + %u extra samples, encoder skipped=%u\n",output,frames,extras,control.skipped());
    auto path=control.latest();
    requireView(path.ends_with(L".mp4"),"missing movie");
    struct Cleanup{std::wstring path;~Cleanup(){DeleteFileW(path.c_str());}} remove{path};
    checkFile(path,rate,eye,h);
}
int main(){
    winrt::init_apartment();
    try {
        check_hresult(MFStartup(MF_VERSION));
        Renderer::checkCaptureView(120,60,0,2160);
        Renderer::checkCaptureView(60,90,1,1440);
        Renderer::checkCaptureView(60,120,2,2160);
        MFShutdown();
    }catch(const std::exception& e){printf("FAIL %s\n",e.what());return 1;}
    catch(...){printf("FAIL 0x%08X\n",unsigned(winrt::to_hresult()));return 1;}
}
