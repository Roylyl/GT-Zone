#pragma once
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mftransform.h>
#include <d3d11.h>
#include <wincodec.h>
#include <winrt/base.h>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "delayimp.lib")

// All calls run on the media worker in a COM apartment. Screenshots use
// top-down BGRA. Video can also take limited-range BT.709 NV12 with a single
// pitch shared by the Y rows and the interleaved UV rows immediately below.
namespace gt_media {
inline HRESULT savePng(const std::wstring& path,unsigned w,unsigned h,const uint8_t* bgra,unsigned stride) noexcept {
    if(path.empty() || !bgra || !w || !h || w>stride/4 || h>UINT_MAX/stride)return E_INVALIDARG;
    using winrt::check_hresult;
    using winrt::com_ptr;
    try {
        com_ptr<IWICImagingFactory> factory;
        check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,
                                       IID_PPV_ARGS(factory.put())));
        com_ptr<IWICStream> stream;
        check_hresult(factory->CreateStream(stream.put()));
        check_hresult(stream->InitializeFromFilename(path.c_str(),GENERIC_WRITE));
        com_ptr<IWICBitmapEncoder> encoder;
        check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.put()));
        check_hresult(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache));
        com_ptr<IWICBitmapFrameEncode> frame;
        check_hresult(encoder->CreateNewFrame(frame.put(),nullptr));
        check_hresult(frame->Initialize(nullptr));
        check_hresult(frame->SetSize(w,h));
        // Ignore swap-chain alpha. A BGRX desktop can have zeros there.
        WICPixelFormatGUID format=GUID_WICPixelFormat24bppBGR;
        check_hresult(frame->SetPixelFormat(&format));
        com_ptr<IWICBitmap> source;
        check_hresult(factory->CreateBitmapFromMemory(w,h,GUID_WICPixelFormat32bppBGR,stride,
            (h-1)*stride+w*4,const_cast<BYTE*>(bgra),source.put()));
        check_hresult(frame->WriteSource(source.get(),nullptr));
        check_hresult(frame->Commit());
        return encoder->Commit();
    }catch(...){return winrt::to_hresult();}
}

// A sample returns to the DXGI allocator only after the encoder has released
// its last reference. Never overwrite a texture still in use by the MFT.
class GpuFrames {
    winrt::com_ptr<IMFVideoSampleAllocatorEx> pool;
public:
    void reset() noexcept {pool=nullptr;}
    explicit operator bool() const noexcept {return bool(pool);}
    HRESULT acquire(winrt::com_ptr<IMFSample>& sample,winrt::com_ptr<ID3D11Texture2D>& texture) const noexcept {
        using winrt::check_hresult;
        try{
            check_hresult(pool->AllocateSample(sample.put()));
            winrt::com_ptr<IMFMediaBuffer> buffer;
            check_hresult(sample->GetBufferByIndex(0,buffer.put()));
            auto surface=buffer.as<IMFDXGIBuffer>();
            UINT subresource{};
            check_hresult(surface->GetSubresourceIndex(&subresource));
            check_hresult(surface->GetResource(IID_PPV_ARGS(texture.put())));
            D3D11_TEXTURE2D_DESC desc{};
            texture->GetDesc(&desc);
            if(subresource || desc.ArraySize!=1 || desc.Format!=DXGI_FORMAT_NV12 ||
               !(desc.BindFlags&D3D11_BIND_RENDER_TARGET))return E_INVALIDARG;
            return S_OK;
        }catch(...){return winrt::to_hresult();}
    }
    void initialize(IMFDXGIDeviceManager* manager,IMFMediaType* type,ID3D11Device* device){
        using winrt::check_hresult;
        check_hresult(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(pool.put())));
        check_hresult(pool->SetDirectXManager(manager));
        winrt::com_ptr<IMFAttributes> attr;
        check_hresult(MFCreateAttributes(attr.put(),2));
        check_hresult(attr->SetUINT32(MF_SA_D3D11_BINDFLAGS,D3D11_BIND_RENDER_TARGET));
        check_hresult(attr->SetUINT32(MF_SA_D3D11_USAGE,D3D11_USAGE_DEFAULT));
        check_hresult(pool->InitializeSampleAllocatorEx(6,16,attr.get(),type));
        winrt::com_ptr<IMFSample> sample;
        winrt::com_ptr<ID3D11Texture2D> texture;
        check_hresult(acquire(sample,texture));
        winrt::com_ptr<ID3D11Device> owner;
        texture->GetDevice(owner.put());
        if(owner.get()!=device)check_hresult(E_INVALIDARG);
    }
};

class Video {
    winrt::com_ptr<IMFSinkWriter> writer;
    DWORD stream{},sound{};
    unsigned width{},height{};
    int64_t lastTime{-1},lastAudio{-1};
    bool started{},withAudio{},useNv12{};

    // Disabling the writer's clock throttling keeps up with short bursts
    // above 120 Hz. Bound the outstanding video samples separately: a slow
    // encoder must never queue the whole recording in RAM.
    HRESULT waitForCapacity(DWORD frameBytes) const noexcept {
        const DWORD limit=std::clamp<DWORD>((96u*1024*1024)/frameBytes,10u,24u);
        const auto until=GetTickCount64()+1500;
        for(;;){
            MF_SINK_WRITER_STATISTICS stats{sizeof stats};
            auto hr=writer->GetStatistics(stream,&stats);
            if(FAILED(hr))return hr;
            if(stats.qwNumSamplesReceived<stats.qwNumSamplesEncoded+limit)return S_OK;
            if(GetTickCount64()>=until)return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
            Sleep(1);
        }
    }

    HRESULT begin(const std::wstring& path,unsigned fps,bool hardware,ID3D11Device* device=nullptr,
                  GpuFrames* frames=nullptr) noexcept {
        using winrt::com_ptr;
        using winrt::check_hresult;
        try{
            com_ptr<IMFAttributes> attributes;
            check_hresult(MFCreateAttributes(attributes.put(),4));
            check_hresult(attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE,MFTranscodeContainerType_MPEG4));
            check_hresult(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS,hardware));
            check_hresult(attributes->SetUINT32(MF_LOW_LATENCY,TRUE));
            check_hresult(attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING,TRUE));
            com_ptr<IMFDXGIDeviceManager> manager;
            if(device && frames){
                UINT token{};
                check_hresult(MFCreateDXGIDeviceManager(&token,manager.put()));
                check_hresult(manager->ResetDevice(device,token));
                check_hresult(attributes->SetUnknown(MF_SINK_WRITER_D3D_MANAGER,manager.get()));
            }
            com_ptr<IMFSinkWriter> sink;
            check_hresult(MFCreateSinkWriterFromURL(path.c_str(),nullptr,attributes.get(),sink.put()));
            auto videoType=[&](REFGUID subtype){
                com_ptr<IMFMediaType> type;
                check_hresult(MFCreateMediaType(type.put()));
                check_hresult(type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Video));
                check_hresult(type->SetGUID(MF_MT_SUBTYPE,subtype));
                check_hresult(MFSetAttributeSize(type.get(),MF_MT_FRAME_SIZE,width,height));
                check_hresult(MFSetAttributeRatio(type.get(),MF_MT_FRAME_RATE,fps,1));
                check_hresult(MFSetAttributeRatio(type.get(),MF_MT_PIXEL_ASPECT_RATIO,1,1));
                check_hresult(type->SetUINT32(MF_MT_INTERLACE_MODE,MFVideoInterlace_Progressive));
                if(useNv12){
                    check_hresult(type->SetUINT32(MF_MT_YUV_MATRIX,MFVideoTransferMatrix_BT709));
                    check_hresult(type->SetUINT32(MF_MT_VIDEO_PRIMARIES,MFVideoPrimaries_BT709));
                    check_hresult(type->SetUINT32(MF_MT_TRANSFER_FUNCTION,MFVideoTransFunc_709));
                    check_hresult(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE,MFNominalRange_16_235));
                }
                return type;
            };
            auto out=videoType(MFVideoFormat_H264);
            // 2160p120 exceeds the macroblock budget of H.264 level 5.2.
            // An unspecified level can reject NV12 even on a capable GPU.
            const auto blocksPerSecond=uint64_t((width+15)/16)*((height+15)/16)*fps;
            if(manager && blocksPerSecond>2073600 && blocksPerSecond<=4177920){
                check_hresult(out->SetUINT32(MF_MT_MPEG2_PROFILE,100)); // High
                check_hresult(out->SetUINT32(MF_MT_MPEG2_LEVEL,60));
            }
            auto bitrate=std::clamp<uint64_t>(uint64_t(width)*height*fps/6,4000000,60000000);
            check_hresult(out->SetUINT32(MF_MT_AVG_BITRATE,UINT32(bitrate)));
            check_hresult(sink->AddStream(out.get(),&stream));
            auto audioType=[](bool encoded){
                com_ptr<IMFMediaType> type;
                check_hresult(MFCreateMediaType(type.put()));
                check_hresult(type->SetGUID(MF_MT_MAJOR_TYPE,MFMediaType_Audio));
                check_hresult(type->SetGUID(MF_MT_SUBTYPE,encoded?MFAudioFormat_AAC:MFAudioFormat_PCM));
                check_hresult(type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS,2));
                check_hresult(type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND,48000));
                check_hresult(type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE,16));
                check_hresult(type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND,encoded?24000:192000));
                if(!encoded)check_hresult(type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT,4));
                return type;
            };
            if(withAudio)check_hresult(sink->AddStream(audioType(true).get(),&sound));
            auto in=videoType(useNv12?MFVideoFormat_NV12:MFVideoFormat_RGB32);
            check_hresult(in->SetUINT32(MF_MT_DEFAULT_STRIDE,useNv12?width:width*4));
            if(manager)frames->initialize(manager.get(),in.get(),device);
            check_hresult(sink->SetInputMediaType(stream,in.get(),nullptr));
            if(withAudio)check_hresult(sink->SetInputMediaType(sound,audioType(false).get(),nullptr));
            check_hresult(sink->BeginWriting());
            writer=std::move(sink);
            return S_OK;
        }catch(...){return winrt::to_hresult();}
    }

public:
    Video()=default;
    Video(const Video&)=delete;
    Video& operator=(const Video&)=delete;
    ~Video(){close();}

    HRESULT open(const std::wstring& path,unsigned w,unsigned h,unsigned fps,bool audio=false,bool nv12=false,
                 ID3D11Device* device=nullptr,GpuFrames* frames=nullptr) noexcept {
        if(started)return MF_E_INVALIDREQUEST;
        if(path.empty() || w<2 || h<2 || w>16384 || h>16384 || fps<1 || fps>240 ||
           (nv12 && ((w|h)&1u)))return E_INVALIDARG;
        // Delay-load Media Foundation so Windows N without the optional
        // Media Feature Pack can still use the desktop and save screenshots.
        static const HMODULE platform=LoadLibraryExW(L"mfplat.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const HMODULE media=LoadLibraryExW(L"mfreadwrite.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!platform || !media)return HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND);
        auto hr=MFStartup(MF_VERSION);
        if(FAILED(hr))return hr;
        started=true;
        width=w&~1u;height=h&~1u;
        lastTime=lastAudio=-1;
        withAudio=audio;
        useNv12=nv12;
        if(frames)frames->reset();
        if(device && frames && useNv12){
            hr=begin(path,fps,true,device,frames);
            if(SUCCEEDED(hr))return hr;
            frames->reset();
        }
        hr=begin(path,fps,true);
        if(FAILED(hr))hr=begin(path,fps,false);
        if(FAILED(hr))close();
        return hr;
    }
    HRESULT writeGpu(IMFSample* sample,int64_t pts,int64_t duration) noexcept {
        if(!writer || !sample || pts<=lastTime || duration<=0)return E_INVALIDARG;
        winrt::com_ptr<IMFMediaBuffer> buffer;
        auto hr=sample->GetBufferByIndex(0,buffer.put());
        if(SUCCEEDED(hr))hr=buffer->SetCurrentLength(width*height*3/2);
        if(SUCCEEDED(hr))hr=sample->SetSampleTime(pts);
        if(SUCCEEDED(hr))hr=sample->SetSampleDuration(duration);
        if(SUCCEEDED(hr))hr=writer->WriteSample(stream,sample);
        if(SUCCEEDED(hr))lastTime=pts;
        return hr;
    }
    HRESULT write(const uint8_t* pixels,unsigned stride,int64_t time100ns,int64_t duration100ns) noexcept {
        if(!writer)return MF_E_NOT_INITIALIZED;
        const DWORD row=useNv12?width:width*4,rows=useNv12?height+height/2:height;
        if(!pixels || stride<row || time100ns<=lastTime || duration100ns<=0)return E_INVALIDARG;
        using winrt::com_ptr;
        using winrt::check_hresult;
        try{
            const DWORD bytes=row*rows;
            check_hresult(waitForCapacity(bytes));
            com_ptr<IMFMediaBuffer> buffer;
            check_hresult(MFCreateMemoryBuffer(bytes,buffer.put()));
            BYTE* data=nullptr;
            check_hresult(buffer->Lock(&data,nullptr,nullptr));
            if(stride==row)std::memcpy(data,pixels,bytes);
            else for(unsigned y=0;y<rows;++y)std::memcpy(data+y*row,pixels+size_t(y)*stride,row);
            check_hresult(buffer->Unlock());
            check_hresult(buffer->SetCurrentLength(bytes));
            com_ptr<IMFSample> sample;
            check_hresult(MFCreateSample(sample.put()));
            check_hresult(sample->AddBuffer(buffer.get()));
            check_hresult(sample->SetSampleTime(time100ns));
            check_hresult(sample->SetSampleDuration(duration100ns));
            check_hresult(writer->WriteSample(stream,sample.get()));
            lastTime=time100ns;
            return S_OK;
        }catch(...){return winrt::to_hresult();}
    }
    HRESULT writeAudio(const int16_t* interleaved,unsigned frames,int64_t pts100ns) noexcept {
        if(!writer || !withAudio)return MF_E_NOT_INITIALIZED;
        if(!interleaved || !frames || frames>UINT_MAX/4 || pts100ns<=lastAudio)return E_INVALIDARG;
        using winrt::com_ptr;
        using winrt::check_hresult;
        try{
            const DWORD bytes=frames*4;
            com_ptr<IMFMediaBuffer> buffer;
            check_hresult(MFCreateMemoryBuffer(bytes,buffer.put()));
            BYTE* data=nullptr;
            check_hresult(buffer->Lock(&data,nullptr,nullptr));
            std::memcpy(data,interleaved,bytes);
            check_hresult(buffer->Unlock());
            check_hresult(buffer->SetCurrentLength(bytes));
            com_ptr<IMFSample> sample;
            check_hresult(MFCreateSample(sample.put()));
            check_hresult(sample->AddBuffer(buffer.get()));
            check_hresult(sample->SetSampleTime(pts100ns));
            check_hresult(sample->SetSampleDuration((frames*10000000LL+24000)/48000));
            check_hresult(writer->WriteSample(sound,sample.get()));
            lastAudio=pts100ns;
            return S_OK;
        }catch(...){return winrt::to_hresult();}
    }
    HRESULT close() noexcept {
        HRESULT hr=S_OK;
        if(writer){
            hr=writer->Finalize();
            writer=nullptr;
        }
        if(started){
            const auto result=MFShutdown();
            started=false;
            if(SUCCEEDED(hr))hr=result;
        }
        return hr;
    }
};
} // namespace gt_media
