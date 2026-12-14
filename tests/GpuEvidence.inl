#include <wincodec.h>
#pragma comment(lib,"windowscodecs.lib")

// Freeze the WGC frame and all transforms. For the control only, generate a
// 1920x1080 box-filtered mip and expose JUST that level through the same SRV slot.
bool Renderer::compareDetail(const wchar_t* nativeFile, const wchar_t* reducedFile, double& direct, double& reduced) {
    constexpr UINT w=448,h=260,offset=212;
    if(!state || !state->hasScene || state->prepared || !state->count ||
        state->width<int(w) || state->height<int(2*offset) ||
        !state->source[0].image || !state->source[0].view ||
        state->stats.widths[0]!=3840 || state->stats.heights[0]!=2160)return false;
    auto& s=*state;
    auto& src=s.source[0];
    auto original=src.view;
    try {
        auto ctx=s.context.get();
        auto dev=s.device.get();
        com_ptr<IWICImagingFactory> factory;
        check_hresult(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(factory.put())));
        auto save=[&](const wchar_t* file) {
            // Exclude B/C/D even if a custom placement overlaps screen A.
            s.paint(true);
            // Read a 448x260 region around the top-left marker, without any scaling.
            UINT x=s.width/2-w/2, y=s.height/2-offset;
            com_ptr<ID3D11Texture2D> back, staging;
            check_hresult(s.chain->GetBuffer(0,IID_PPV_ARGS(back.put())));
            D3D11_TEXTURE2D_DESC d{};
            d.Width=w;d.Height=h;
            d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=bgra;d.Usage=D3D11_USAGE_STAGING;d.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            check_hresult(dev->CreateTexture2D(&d,nullptr,staging.put()));
            D3D11_BOX box{x,y,0,x+w,y+h,1};
            ctx->CopySubresourceRegion(staging.get(),0,0,0,0,back.get(),0,&box);
            D3D11_MAPPED_SUBRESOURCE map{};
            std::vector<unsigned char> pixels(w*h*4);
            check_hresult(ctx->Map(staging.get(),0,D3D11_MAP_READ,0,&map));
            for(UINT j=0;j<h;++j)memcpy(pixels.data()+j*w*4,(unsigned char*)map.pData+j*map.RowPitch,w*4);
            ctx->Unmap(staging.get(),0);
            com_ptr<IWICStream> stream;
            check_hresult(factory->CreateStream(stream.put()));
            check_hresult(stream->InitializeFromFilename(file,GENERIC_WRITE));
            com_ptr<IWICBitmapEncoder> encoder;
            check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng,nullptr,encoder.put()));
            check_hresult(encoder->Initialize(stream.get(),WICBitmapEncoderNoCache));
            com_ptr<IWICBitmapFrameEncode> output;
            check_hresult(encoder->CreateNewFrame(output.put(),nullptr));check_hresult(output->Initialize(nullptr));
            check_hresult(output->SetSize(w,h));
            auto format=GUID_WICPixelFormat32bppBGRA;check_hresult(output->SetPixelFormat(&format));
            if(format!=GUID_WICPixelFormat32bppBGRA)winrt::throw_hresult(E_FAIL);
            check_hresult(output->WritePixels(h,w*4,w*h*4,pixels.data()));
            check_hresult(output->Commit());check_hresult(encoder->Commit());
            // Central 41 pixels stay inside the tilted one-pixel line pattern.
            // Mean absolute difference in green between adjacent columns, 0..255.
            double sum=0;
            for(int i=-20;i<20;++i){
                int index=((offset*w+w/2)+i)*4+1;
                sum+=abs(int(pixels[index])-int(pixels[index+4]));
            }
            return sum/40.;
        };
        direct=save(nativeFile);
        D3D11_TEXTURE2D_DESC source{};
        src.image->GetDesc(&source);
        source.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        source.MiscFlags=D3D11_RESOURCE_MISC_GENERATE_MIPS;
        source.MipLevels=2;
        com_ptr<ID3D11Texture2D> mip;
        check_hresult(dev->CreateTexture2D(&source,nullptr,mip.put()));
        ctx->CopySubresourceRegion(mip.get(),0,0,0,0,src.image.get(),0,nullptr);
        com_ptr<ID3D11ShaderResourceView> full,levelOne;
        check_hresult(dev->CreateShaderResourceView(mip.get(),nullptr,full.put()));
        ctx->GenerateMips(full.get());
        D3D11_SHADER_RESOURCE_VIEW_DESC view{};
        view.Format=bgra;view.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;
        view.Texture2D.MipLevels=1;view.Texture2D.MostDetailedMip=1;
        check_hresult(dev->CreateShaderResourceView(mip.get(),&view,levelOne.put()));
        src.view=levelOne;
        reduced=save(reducedFile);
        src.view=original;
        return true;
    } catch(...){src.view=original;return false;}
}
