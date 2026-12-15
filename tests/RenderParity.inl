// Built only by MotionProbe. Exercise the two rendering paths without
// activating a display, changing the desktop or connecting to a sensor.
bool Renderer::checkSoftwareRenderer(std::wstring& error) {
    try {
        State s;
        constexpr D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
        check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
            &level,1,D3D11_SDK_VERSION,s.device.put(),nullptr,s.context.put()));
        s.createPipeline();

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width=s.width=1920;
        desc.Height=s.height=1080;
        desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=bgra;
        desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        com_ptr<ID3D11Texture2D> back,staging;
        check_hresult(s.device->CreateTexture2D(&desc,nullptr,back.put()));
        s.createTargets(back.get());
        desc.BindFlags=0;
        desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        desc.Usage=D3D11_USAGE_STAGING;
        check_hresult(s.device->CreateTexture2D(&desc,nullptr,staging.put()));
        auto read=[&]{
            std::vector<unsigned> result(s.width*s.height);
            s.context->CopyResource(staging.get(),back.get());
            D3D11_MAPPED_SUBRESOURCE map{};
            check_hresult(s.context->Map(staging.get(),0,D3D11_MAP_READ,0,&map));
            for(int y=0;y<s.height;++y)
                std::memcpy(result.data()+y*s.width,static_cast<const char*>(map.pData)+y*map.RowPitch,s.width*4);
            s.context->Unmap(staging.get(),0);
            return result;
        };

        constexpr SizeInt32 sizes[]={{3840,2160},{2560,1440},{1920,1080},{2200,1280}};
        constexpr Plane layout[]={{0,0,2.4f,1.5f},{76,0,2.1f,1.5f},{-76,0,2.1f,1.5f},{0,47,50.f,50.f}};
        constexpr float fov=40.6f;
        std::vector<Plane> planes;
        desc.CPUAccessFlags=0;
        desc.Usage=D3D11_USAGE_IMMUTABLE;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        for(unsigned i=0;i<RenderStats::maxScreens;++i) {
            auto& src=s.source[i];
            src.size=sizes[i];
            desc.Width=src.size.Width;desc.Height=src.size.Height;
            std::vector<unsigned> pixels(desc.Width*desc.Height);
            const unsigned tag=32+48*i;
            for(unsigned y=0;y<desc.Height;++y)
                for(unsigned x=0;x<desc.Width;++x)
                    pixels[y*desc.Width+x]=0xff000000u|(tag<<16)|((x&1)?0xff00:0)|(y&255);
            D3D11_SUBRESOURCE_DATA input{pixels.data(),desc.Width*4,0};
            check_hresult(s.device->CreateTexture2D(&desc,&input,src.image.put()));
            check_hresult(s.device->CreateShaderResourceView(src.image.get(),nullptr,src.view.put()));

            planes.push_back(layout[i]);
            s.count=planes.size();
            const auto orientation=XMQuaternionRotationRollPitchYaw(
                -XMConvertToRadians(layout[i].pitch),XMConvertToRadians(layout[i].yaw),0);
            s.stats.latePose=false;
            s.drawScene(orientation,fov,planes);
            const auto baseline=read();
            if(((baseline[s.width*(s.height/2)+s.width/2]>>16)&255)!=tag){
                error=L"Incorrect center plane for "+std::to_wstring(i+1)+L" displays";
                return false;
            }
            s.prepareGeometry(fov,planes);
            if(!s.stats.latePose){error=L"Dynamic constants unavailable";return false;}
            s.drawScene(orientation,fov,planes);
            if(read()!=baseline){error=L"Late-pose pixels differ";return false;}
            // Reuse uploaded matrices for a second pass, as the mirror does.
            s.paint();
            if(read()!=baseline){error=L"Second-pass pixels differ";return false;}
        }
        return true;
    } catch (...) {
        error=describeError(L"D3D11 WARP");
        return false;
    }
}
