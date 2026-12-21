// Included by Renderer.cpp. Sample once per GT frame, even when WGC is idle.
// All eyes and the preview use this same position in native desktop coordinates.
struct CursorLayer {
    com_ptr<ID3D11PixelShader> shader;
    com_ptr<ID3D11Buffer> box;
    com_ptr<ID3D11ShaderResourceView> masks[2];
    HCURSOR shape{};
    int w{},h{},hotX{},hotY{};
    size_t target=RenderStats::maxScreens;
    Clock::time_point polled{};

    bool init(ID3D11Device* device) noexcept {
        try{
            auto code=compile("cursorPS","ps_5_0");
            D3D11_BUFFER_DESC cb{};
            cb.ByteWidth=sizeof(XMFLOAT4);
            cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
            return SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),
                                                      nullptr,shader.put())) &&
                   SUCCEEDED(device->CreateBuffer(&cb,nullptr,box.put()));
        }catch(...){return false;}
    }
    bool upload(ID3D11Device* device,HCURSOR current) {
        if(current==shape)return true;
        gt_cursor::Image icon;
        if(!gt_cursor::rasterize(current,icon))return false;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=icon.width;d.Height=icon.height;
        d.ArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=bgra;
        d.Usage=D3D11_USAGE_IMMUTABLE;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE;
        com_ptr<ID3D11ShaderResourceView> next[2];
        for(int i=0;i<2;++i){
            D3D11_SUBRESOURCE_DATA data{(i?icon.light:icon.dark).data(),4*d.Width,0};
            com_ptr<ID3D11Texture2D> texture;
            if(FAILED(device->CreateTexture2D(&d,&data,texture.put())) ||
               FAILED(device->CreateShaderResourceView(texture.get(),nullptr,next[i].put())))return false;
        }
        masks[0]=std::move(next[0]); masks[1]=std::move(next[1]);
        w=icon.width;h=icon.height;hotX=icon.hotX;hotY=icon.hotY;
        shape=current;
        return true;
    }
    bool locate(ID3D11Device* device,ID3D11DeviceContext* ctx,Source* sources,size_t count,
                POINT pt,HCURSOR current) {
        target=RenderStats::maxScreens;
        if(!current)return true;
        for(size_t i=0;i<count;++i){
            const auto& r=sources[i].desktop;
            if(!sources[i].manualCursor || !PtInRect(&r,pt))continue;
            if(!upload(device,current))return false;
            const float width=float(r.right-r.left),height=float(r.bottom-r.top);
            const XMFLOAT4 uv{(pt.x-r.left-hotX)/width,(pt.y-r.top-hotY)/height,width/w,height/h};
            ctx->UpdateSubresource(box.get(),0,nullptr,&uv,0,0);
            target=i;
            break;
        }
        return true;
    }
    void poll(ID3D11Device* device,ID3D11DeviceContext* ctx,Source* sources,size_t count,RenderStats& stats){
        CURSORINFO info{sizeof info};
        polled=Clock::now();
        HCURSOR current=GetCursorInfo(&info) && (info.flags&CURSOR_SHOWING) &&
            !(info.flags&CURSOR_SUPPRESSED)?info.hCursor:nullptr;
        if(locate(device,ctx,sources,count,info.ptScreenPos,current))return;
        // The pointer owner can destroy a private shape while it is being copied.
        // Restore WGC cursor capture on this source if it cannot be drawn.
        for(size_t i=0;i<count;++i){
            auto& src=sources[i];
            if(!src.manualCursor || !PtInRect(&src.desktop,info.ptScreenPos))continue;
            try {
                src.session.IsCursorCaptureEnabled(true);
                if(src.session.IsCursorCaptureEnabled()){
                    src.manualCursor=false;
                    stats.cursorMask&=~(1u<<i);
                    return;
                }
            }catch(const winrt::hresult_error&){}
            locate(device,ctx,sources,count,info.ptScreenPos,LoadCursorW(nullptr,IDC_ARROW));
        }
    }
    void bind(ID3D11DeviceContext* ctx)const {
        auto* cb=box.get();
        ID3D11ShaderResourceView* views[]={masks[0].get(),masks[1].get()};
        ctx->PSSetConstantBuffers(1,1,&cb);
        ctx->PSSetShaderResources(1,2,views);
        ctx->PSSetShader(shader.get(),nullptr,0);
    }
};
