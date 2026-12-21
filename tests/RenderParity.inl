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
        constexpr Plane layout[]={{0,0,2.4f,1.5f},{76,0,2.1f,1.5f,90},{-76,0,2.1f,1.5f,180},{0,47,50.f,50.f,35}};
        constexpr float fov=40.6f;
        const float fx=960.f/tanf(XMConvertToRadians(fov)*.5f);
        std::vector<Plane> planes;
        const auto arrow=LoadCursorW(nullptr,IDC_ARROW);
        gt_cursor::Image shape;
        if(!s.cursor.init(s.device.get()) || !gt_cursor::rasterize(arrow,shape)){
            error=L"Cursor initialization";return false;
        }
        // Keep the 4K texture immutable. Only the injected pointer state
        // changes, including a move across the desktop's exclusive right edge.
        auto checkCursor=[&]{
            auto& src=s.source[0];
            src.desktop={-src.size.Width,-src.size.Height,0,0};
            const POINT center{-src.size.Width/2,-src.size.Height/2};
            const POINT a{center.x-350,center.y-150},b{center.x+350,center.y+150};
            auto render=[&]{
                s.stats.latePose=false;
                if(s.display.sbs)s.prepareGeometry(fov,planes);
                s.drawScene(XMQuaternionIdentity(),fov,planes);
                return read();
            };
            const auto clean=render();
            src.manualCursor=true;
            auto sample=[&](POINT p,HCURSOR handle){
                s.cursor.locate(s.device.get(),s.context.get(),s.source,s.count,p,handle);
                return render();
            };
            auto visible=[&](POINT p){
                const auto frame=sample(p,arrow);
                const float scale=fx*planes[0].width/(planes[0].distance*src.size.Width);
                const float top=s.height*.5f+(p.y-center.y-shape.hotY)*scale;
                for(int eye=0;eye<s.display.eyeCount();++eye){
                    const float left=s.viewWidth()*.5f+(p.x-center.x-shape.hotX)*scale+
                        fx*s.display.viewOffset(eye)/planes[0].distance;
                    bool seen=false;
                    for(int y=0;y<s.height;++y)for(int x=0;x<s.viewWidth();++x){
                        const int i=y*s.width+eye*s.viewWidth()+x;
                        if(frame[i]==clean[i])continue;
                        // WARP's pass-through and arithmetic shaders round
                        // filtered UNORM values differently by one code.
                        auto diff=[&](int shift){
                            return std::abs(int((frame[i]>>shift)&255)-int((clean[i]>>shift)&255));
                        };
                        if(std::max({diff(0),diff(8),diff(16)})<=1)continue;
                        // Each eye must change only inside its projected
                        // cursor rectangle, with no trail at the old position.
                        if(x<left-2 || x>left+shape.width*scale+2 ||
                           y<top-2 || y>top+shape.height*scale+2){
                            printf("eye %d at %d,%d expected %.1f,%.1f (%dx%d) %08x -> %08x\n",
                                eye,x,y,left,top,shape.width,shape.height,clean[i],frame[i]);
                            return false;
                        }
                        seen=true;
                    }
                    if(!seen){printf("eye %d target %zu invisible\n",eye,s.cursor.target);return false;}
                }
                return true;
            };
            if(!visible(a) || !visible(b)){error=L"Cursor movement or projection";return false;}
            if(sample(b,nullptr)!=clean){error=L"Hidden cursor left pixels";return false;}
            if(!visible(a) || sample({0,a.y},arrow)!=clean){error=L"Cursor desktop exit";return false;}
            src.manualCursor=false;
            return true;
        };
        desc.CPUAccessFlags=0;
        desc.Usage=D3D11_USAGE_IMMUTABLE;
        desc.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        for(unsigned i=0;i<RenderStats::maxScreens;++i) {
            auto& src=s.source[i];
            src.textureSize=src.size=sizes[i];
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
            if(i==0 && !checkCursor())return false;
        }

        // Compare the actual rasterized silhouette and centre height against
        // a cylinder of known arc length. Switch back to planar while running.
        auto curvature=[&]{
            s.count=1;
            for(float arc:{1.f,90.f,180.f,0.f}){
                planes={{0,0,.9f,1.8f,arc}};
                s.stats.latePose=false;
                s.drawScene(XMQuaternionIdentity(),fov,planes);
                auto pixels=read();
                s.prepareGeometry(fov,planes);
                s.drawScene(XMQuaternionIdentity(),fov,planes);
                if(!s.stats.latePose || read()!=pixels){error=L"Curved late-pose mismatch";return false;}
                double a=arc*3.141592653589793/180.;
                double x=a?.9*sin(.5*a)/a:.45;
                double z=a?1.8-.9*(1.-cos(.5*a))/a:1.8;
                for(int eye=0;eye<s.display.eyeCount();++eye){
                    auto lit=[&](int u,int v){
                        return (pixels[v*s.width+eye*s.viewWidth()+u]&0xffffffu)!=0;
                    };
                    int left=s.viewWidth(),right=-1;
                    for(int u=0;u<s.viewWidth();++u)if(lit(u,s.height/2)){
                        left=std::min(left,u);right=u;
                    }
                    const float shift=s.display.viewOffset(eye);
                    double center=s.viewWidth()/2.;
                    if(std::abs(left-(center+fx*(shift-x)/z))>1. ||
                       std::abs(right+1-(center+fx*(shift+x)/z))>1.){
                        error=L"Curved arc width or eye position";return false;
                    }
                    int height=0;
                    for(int y=0;y<s.height;++y)height+=lit(int(center+fx*shift/1.8),y);
                    if(std::abs(height-fx*.9*9/16/1.8)>1.){error=L"Curved centre moved";return false;}
                    for(int u=left;u<=right;++u)if(!lit(u,s.height/2)){error=L"Gap in cylinder";return false;}
                }
            }
            return true;
        };
        if(!curvature())return false;
        RECT full{-659,-1080,3181,0},mono{0,0,1920,1080};
        if(stereo::modeError(true,full,3840,1080) || stereo::modeError(false,mono) ||
            !stereo::modeError(false,full) || !stereo::modeError(true,mono) ||
            !stereo::modeError(true,full,1920,1080)){
            error=L"Full SBS mode validation";return false;
        }
        // Retain the mono surface as the preview and use the exact same
        // source textures and production shaders for both eye viewports.
        auto preview=back;
        s.mirror.color=std::move(s.color);
        s.mirror.depth=std::move(s.depth);
        back=nullptr;staging=nullptr;
        s.display={true,64};
        desc.Width=s.width=stereo::width;desc.Height=s.height=stereo::height;
        desc.Usage=D3D11_USAGE_DEFAULT;desc.BindFlags=D3D11_BIND_RENDER_TARGET;
        check_hresult(s.device->CreateTexture2D(&desc,nullptr,back.put()));
        s.createTargets(back.get());
        desc.BindFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        check_hresult(s.device->CreateTexture2D(&desc,nullptr,staging.put()));
        for(int n=1;n<=4;n++){
            planes.assign(layout,layout+n);
            s.count=n;
            auto q=XMQuaternionRotationRollPitchYaw(-XMConvertToRadians(layout[n-1].pitch),
                XMConvertToRadians(layout[n-1].yaw),0.09f);
            s.stats.latePose=false;
            s.drawScene(q,fov,planes);
            auto pixels=read();
            for(int eye=0;eye<2;eye++){
                const int center=(s.height/2)*s.width+eye*s.viewWidth()+s.viewWidth()/2;
                if(int((pixels[center]>>16)&255)!=32+48*(n-1)){
                    error=L"SBS missing or wrong plane";return false;
                }
            }
            s.prepareGeometry(fov,planes);
            s.drawScene(q,fov,planes);
            if(!s.stats.latePose || read()!=pixels){error=L"SBS late pose mismatch";return false;}
            if(n==1){
                s.paintPreview(960,540);
                s.context->CopySubresourceRegion(staging.get(),0,0,0,0,preview.get(),0,nullptr);
                D3D11_MAPPED_SUBRESOURCE map{};
                check_hresult(s.context->Map(staging.get(),0,D3D11_MAP_READ,0,&map));
                bool matches=true;
                for(int y=0;y<s.height;++y)
                    matches &= !std::memcmp(pixels.data()+y*s.width,
                        static_cast<const char*>(map.pData)+y*map.RowPitch,s.viewWidth()*4);
                s.context->Unmap(staging.get(),0);
                if(!matches){error=L"Preview does not match left eye";return false;}
                if(!checkCursor())return false;
            }
        }
        puts("PASS independent cursor: immutable 4K, 2D and SBS pixels, movement, hide, desktop exit");
        if(!curvature())return false;
        puts("PASS cylinder: 1/90/180 degrees -> flat, unbroken projection, centre, 2D and SBS");
        // Measure the rendered silhouette, not the matrix. For a frontal
        // plane disparity in pixels must be focal_length * IPD / distance.
        s.count=1;s.stats.latePose=false;
        for(auto ipd:{64,80})for(float distance:{1.5f,3.f}){
            s.display.ipdMm=ipd;
            planes={{0,0,.6f,distance}};
            s.drawScene(XMQuaternionIdentity(),fov,planes);
            auto pixels=read();
            int x0[2]={1920,1920},x1[2]={-1,-1},y0[2]={1080,1080},y1[2]={-1,-1};
            for(int y=0;y<s.height;++y)for(int x=0;x<s.width;++x){
                if(!(pixels[y*s.width+x]&0xffffffu))continue;
                const int eye=x/1920,local=x%1920;
                x0[eye]=std::min(x0[eye],local);x1[eye]=std::max(x1[eye],local);
                y0[eye]=std::min(y0[eye],y);y1[eye]=std::max(y1[eye],y);
            }
            float disparity=.5f*(x0[0]+x1[0]-x0[1]-x1[1]);
            float expected=fx*ipd*.001f/distance;
            printf("SBS %d mm %.1f m: disparity %.1f px (expected %.2f), vertical %d px\n",
                ipd,distance,disparity,expected,y0[0]-y0[1]);
            if(fabsf(disparity-expected)>1.f || y0[0]!=y0[1] || y1[0]!=y1[1] ||
               fabsf((x1[0]-x0[0]+1)-.6f*fx/distance)>1.f ||
               fabsf((y1[0]-y0[0]+1)-.6f*fx/distance*9/16)>1.f){
                error=L"Incorrect stereo scale or disparity";return false;
            }
        }
        puts("PASS Full SBS: 3840x1080, left/right order, 1-4 planes, IPD, late pose, left preview");
        s.lastSubmit=s.nextPresent=s.source[0].acquired=Clock::now();
        s.stats.fps=s.stats.mirrorFps=s.stats.captureFps[0]=s.stats.dxgiFps=60;
        s.rendered=s.mirror.rendered=s.source[0].frames=60;
        s.haveDisplayStats=true;
        s.pauseOutput();
        if(s.stats.fps || s.stats.mirrorFps || s.stats.captureFps[0] || s.stats.dxgiFps!=-1 ||
           s.rendered || s.mirror.rendered || s.source[0].frames || s.haveDisplayStats ||
           s.lastSubmit!=Clock::time_point{} || s.nextPresent!=Clock::time_point{} ||
           s.source[0].acquired!=Clock::time_point{} || !s.source[0].view){
            error=L"Stale FPS or discarded texture across pause";return false;
        }
        return true;
    } catch (...) {
        error=describeError(L"D3D11 WARP");
        return false;
    }
}
