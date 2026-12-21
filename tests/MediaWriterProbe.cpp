// Synthetic BGRA with a red top half, blue bottom half, varying alpha and
// nonzero row padding. Never opens a user screen, camera or microphone.
#include "MediaWriter.h"
#include <cstdio>
#include <vector>
#include <chrono>
#include <cmath>

namespace {
using winrt::com_ptr;
using winrt::check_hresult;
void expect(bool pass){check_hresult(pass?S_OK:E_FAIL);}

void readPng(const std::wstring& path,unsigned w,unsigned h){
    com_ptr<IWICImagingFactory> factory;
    check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(factory.put())));
    com_ptr<IWICBitmapDecoder> decoder;
    check_hresult(factory->CreateDecoderFromFilename(path.c_str(),nullptr,GENERIC_READ,
                  WICDecodeMetadataCacheOnDemand,decoder.put()));
    com_ptr<IWICBitmapFrameDecode> frame;
    check_hresult(decoder->GetFrame(0,frame.put()));
    UINT x{},y{};
    check_hresult(frame->GetSize(&x,&y));
    expect(w==x && h==y);
    com_ptr<IWICBitmapSource> source;
    check_hresult(WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA,frame.get(),source.put()));
    for(auto row:{0u,h-1}){
        WICRect box{INT(w/2),INT(row),1,1};
        DWORD pixel{};
        check_hresult(source->CopyPixels(&box,4,4,reinterpret_cast<BYTE*>(&pixel)));
        expect(pixel==(row?0xff0000ffu:0xffff0000u));
    }
    printf("PASS PNG %ux%u: top and bottom decoded colors, opaque alpha\n",w,h);
}

void readAudio(const std::wstring& file,double expectedSeconds){
    com_ptr<IMFSourceReader> reader;
    check_hresult(MFCreateSourceReaderFromURL(file.c_str(),nullptr,reader.put()));
    constexpr auto audio=MF_SOURCE_READER_FIRST_AUDIO_STREAM;
    check_hresult(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE));
    check_hresult(reader->SetStreamSelection(audio,TRUE));
    com_ptr<IMFMediaType> encoded,pcm;
    check_hresult(reader->GetCurrentMediaType(audio,encoded.put()));
    GUID sub{};
    check_hresult(encoded->GetGUID(MF_MT_SUBTYPE,&sub));
    expect(sub==MFAudioFormat_AAC);
    expect(MFGetAttributeUINT32(encoded.get(),MF_MT_AUDIO_NUM_CHANNELS,0)==2);
    expect(MFGetAttributeUINT32(encoded.get(),MF_MT_AUDIO_SAMPLES_PER_SECOND,0)==48000);
    check_hresult(MFCreateMediaType(pcm.put()));
    check_hresult(pcm->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio));
    check_hresult(pcm->SetGUID(MF_MT_SUBTYPE,MFAudioFormat_PCM));
    check_hresult(pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16));
    check_hresult(reader->SetCurrentMediaType(audio,nullptr,pcm.get()));
    double energy=0;
    unsigned samples=0;
    int64_t last=-1;
    for(;;){
        DWORD flags{};
        LONGLONG timestamp{};
        com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample(audio,0,nullptr,&flags,&timestamp,sample.put()));
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
        if(!sample)continue;
        expect(timestamp>last);
        last=timestamp;
        com_ptr<IMFMediaBuffer> buffer;
        check_hresult(sample->ConvertToContiguousBuffer(buffer.put()));
        BYTE* data{};
        DWORD bytes{};
        check_hresult(buffer->Lock(&data,nullptr,&bytes));
        auto* pcm16=reinterpret_cast<int16_t*>(data);
        for(unsigned i=0;i<bytes/2;++i)energy+=double(pcm16[i])*pcm16[i];
        samples+=bytes/2;
        check_hresult(buffer->Unlock());
    }
    const double duration=samples/96000.;
    // AAC frames contain 1024 samples and the coder can include priming.
    expect(samples && std::abs(duration-expectedSeconds)<.060 && energy/samples>1e6);
    printf("PASS AAC stereo 48k: decoded %.3fs, RMS %.1f\n",duration,std::sqrt(energy/samples));
}

void readVideo(const std::wstring& file,unsigned w,unsigned h,unsigned frames,unsigned fps,bool audio){
    com_ptr<IMFSourceReader> reader;
    check_hresult(MFCreateSourceReaderFromURL(file.c_str(),nullptr,reader.put()));
    constexpr auto video=MF_SOURCE_READER_FIRST_VIDEO_STREAM;
    com_ptr<IMFMediaType> encoded;
    check_hresult(reader->GetCurrentMediaType(video,encoded.put()));
    UINT32 width{},height{};
    GUID subtype{};
    check_hresult(encoded->GetGUID(MF_MT_SUBTYPE,&subtype));
    check_hresult(MFGetAttributeSize(encoded.get(),MF_MT_FRAME_SIZE,&width,&height));
    expect(subtype==MFVideoFormat_H264 && width==w && height==h);
    PROPVARIANT duration{};
    check_hresult(reader->GetPresentationAttribute(MF_SOURCE_READER_MEDIASOURCE,MF_PD_DURATION,&duration));
    auto ticks=duration.uhVal.QuadPart;
    PropVariantClear(&duration);
    expect(std::abs(double(ticks)-frames*1e7/fps)<(audio?600000.:50000.));
    UINT32 numer{},denom{};
    check_hresult(MFGetAttributeRatio(encoded.get(),MF_MT_FRAME_RATE,&numer,&denom));
    expect(denom && std::abs(double(numer)/denom-fps)<.1);
    check_hresult(reader->SetStreamSelection(MF_SOURCE_READER_ALL_STREAMS,FALSE));
    check_hresult(reader->SetStreamSelection(video,TRUE));
    com_ptr<IMFMediaType> nv12;
    check_hresult(MFCreateMediaType(nv12.put()));
    check_hresult(nv12->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
    check_hresult(nv12->SetGUID(MF_MT_SUBTYPE,MFVideoFormat_NV12));
    check_hresult(reader->SetCurrentMediaType(video,nullptr,nv12.get()));
    unsigned count=0;
    int64_t last=-1;
    for(;;){
        DWORD flags{};
        LONGLONG timestamp{};
        com_ptr<IMFSample> sample;
        check_hresult(reader->ReadSample(video,0,nullptr,&flags,&timestamp,sample.put()));
        if(flags&MF_SOURCE_READERF_ENDOFSTREAM)break;
        if(!sample)continue;
        expect(timestamp>last);
        last=timestamp;
        if(!count){
            com_ptr<IMFMediaBuffer> buffer;
            check_hresult(sample->ConvertToContiguousBuffer(buffer.put()));
            BYTE* data{};
            DWORD bytes{};
            check_hresult(buffer->Lock(&data,nullptr,&bytes));
            if(bytes<w*h*3/2){buffer->Unlock();check_hresult(E_FAIL);}
            // NV12 decode may pad the bottom of each plane to a macroblock.
            auto* uv=data+bytes/3*2;
            const int topU=uv[0],topV=uv[1],bottomU=uv[(h/2-1)*w],bottomV=uv[(h/2-1)*w+1];
            check_hresult(buffer->Unlock());
            printf("  NV12 top UV %d %d bottom UV %d %d\n",topU,topV,bottomU,bottomV);
            expect(topV>180 && bottomU>180 && topU<150 && bottomV<150);
        }
        ++count;
    }
    expect(count==frames);
    printf("PASS H.264 %ux%u: %u decoded frames, %.3fs, colors and timestamps\n",width,height,count,ticks/1e7);
}
void test(unsigned w,unsigned h,unsigned frames,unsigned fps=30,bool nv12=false,bool audio=false){
    auto name=std::wstring(L"obj\\GT-Zone-MediaProbe-")+std::to_wstring(w)+L"x"+std::to_wstring(h);
    auto png=name+L".png",mp4=name+L".mp4";
    const unsigned stride=w+32;
    std::vector<uint32_t> pixels(size_t(stride)*h,0xff00ff00u);
    for(unsigned y=0;y<h;++y)
        for(unsigned x=0;x<w;++x)pixels[size_t(stride)*y+x]=y<h/2?0x00ff0000u:0xff0000ffu;
    auto* data=reinterpret_cast<uint8_t*>(pixels.data());
    unsigned pitch=stride*4;
    if(nv12){
        pitch=stride;
        for(unsigned y=0;y<h;++y)std::memset(data+y*pitch,y<h/2?63:32,w);
        for(unsigned y=0;y<h/2;++y){
            auto* uv=data+(h+y)*pitch;
            for(unsigned x=0;x<w;x+=2){uv[x]=y<h/4?102:240;uv[x+1]=y<h/4?240:118;}
        }
    }
    if(w&1){
        check_hresult(gt_media::savePng(png,w,h,data,stride*4));
        readPng(png,w,h);
    }
    gt_media::Video output;
    printf("Encoding %ux%u @ %u fps, NV12=%d AAC=%d\n",w,h,fps,int(nv12),int(audio));
    check_hresult(output.open(mp4,w,h,fps,audio,nv12));
    expect(FAILED(output.write(data,w-8,0,333333)));
    std::vector<int16_t> tone(2*48000/fps);
    for(unsigned i=0;i<tone.size()/2;++i)tone[2*i]=tone[2*i+1]=int16_t(std::sin(i*6.28318530718/40)*8192);
    auto startTime=std::chrono::steady_clock::now();
    for(unsigned i=0;i<frames;++i){
        int64_t start=i*10000000LL/fps,end=(i+1)*10000000LL/fps;
        std::memset(data+pitch*(h/2),i,8*pitch);
        check_hresult(output.write(data,pitch,start,end-start));
        if(audio)check_hresult(output.writeAudio(tone.data(),48000/fps,start));
    }
    auto submitted=std::chrono::steady_clock::now();
    check_hresult(output.close());check_hresult(output.close());
    double wall=std::chrono::duration<double>(std::chrono::steady_clock::now()-startTime).count();
    printf("  writer %.3fs, including finalize %.3fs %.2f fps\n",std::chrono::duration<double>(submitted-startTime).count(),wall,frames/wall);
    readVideo(mp4,w&~1u,h&~1u,frames,fps,audio);
    if(audio)readAudio(mp4,double(frames)/fps);
}
}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    winrt::init_apartment();
    auto hr=MFStartup(MF_VERSION);
    if(FAILED(hr))return 2;
    try{
        bool bench=argc==2 && !std::strcmp(argv[1],"--bench");
        if(!bench)test(641,361,30);
        test(2560,1440,bench?120:12,120,true,true);
        test(3840,1080,bench?60:6,60,true,true);
        if(!bench)test(3840,2160,6);
    }catch(...){hr=winrt::to_hresult();printf("FAIL 0x%08X\n",unsigned(hr));}
    MFShutdown();
    winrt::uninit_apartment();
    return FAILED(hr);
}
