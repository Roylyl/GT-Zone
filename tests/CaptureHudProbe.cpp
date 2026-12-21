#include "CaptureHud.h"
#include <vector>
#include <iostream>
#include <cassert>
#include <dxgi1_3.h>
using namespace winrt;
int main(){
    init_apartment();
    gt_hud::Overlay hud;
    com_ptr<ID3D11Device> d;
    com_ptr<ID3D11DeviceContext> c;
    D3D_FEATURE_LEVEL level=D3D_FEATURE_LEVEL_11_0;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        &level,1,D3D11_SDK_VERSION,d.put(),nullptr,c.put()));
    com_ptr<IDXGIFactory2> f;
    check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(f.put())));
    com_ptr<IDXGISwapChain1> chain;
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width=1920;sd.Height=1080;sd.BufferCount=2;
    sd.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.SampleDesc.Count=1;
    sd.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SwapEffect=DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    sd.Scaling=DXGI_SCALING_STRETCH;
    sd.AlphaMode=DXGI_ALPHA_MODE_IGNORE;
    check_hresult(f->CreateSwapChainForComposition(d.get(),&sd,nullptr,chain.put()));
    D3D11_VIEWPORT sent{0,0,73,17,0,1};
    c->RSSetViewports(1,&sent);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    for(int n:{1,2}){
        const int w=1920*n,h=1080;
        com_ptr<ID3D11Texture2D> back,stage;
        check_hresult(chain->GetBuffer(0,IID_PPV_ARGS(back.put())));
        com_ptr<ID3D11RenderTargetView> rtv;
        check_hresult(d->CreateRenderTargetView(back.get(),nullptr,rtv.put()));
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;desc.BindFlags=0;desc.MiscFlags=0;
        check_hresult(d->CreateTexture2D(&desc,nullptr,stage.put()));
        auto frame=[&](int sec,float alpha,const wchar_t* shot=L"已截屏"){
            constexpr float bg[]{.25f,.55f,.72f,1.f};
            c->ClearRenderTargetView(rtv.get(),bg);
            hud.draw(d.get(),c.get(),rtv.get(),w,h,n==2,sec,alpha,shot);
            D3D11_VIEWPORT vp{};UINT nv=1;
            c->RSGetViewports(&nv,&vp);
            assert(nv==1 && vp.Width==73 && vp.Height==17);
            D3D11_PRIMITIVE_TOPOLOGY topo{};c->IAGetPrimitiveTopology(&topo);
            assert(topo==D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
            c->CopyResource(stage.get(),back.get());
            D3D11_MAPPED_SUBRESOURCE m{};
            check_hresult(c->Map(stage.get(),0,D3D11_MAP_READ,0,&m));
            std::vector<unsigned> pixels(1920*h);
            for(int y=0;y<h;++y){
                auto p=reinterpret_cast<unsigned*>(static_cast<char*>(m.pData)+y*m.RowPitch);
                if(n==2)assert(!memcmp(p,p+1920,1920*4));
                memcpy(pixels.data()+1920*y,p,1920*4);
            }
            c->Unmap(stage.get(),0);
            return pixels;
        };
        auto clean=frame(-1,0),t=frame(0,0),t1=frame(1,0),s=frame(-1,1),mixed=frame(1,1);
        auto faded=frame(-1,.5f);
        int red=0,white=0,caption=0,clockDiff=0,shotDiff=0;
        for(int i=0;i<1920*h;i++){
            int x=i%1920,y=i/1920;
            unsigned rgb=t[i]&0xffffff;
            if(t[i]!=clean[i]){
                assert(abs(x-960)<=59 && y>=24 && y<64);
                if(rgb==0xff453a)red++;
                if(rgb==0xffffff)white++;
                if(t[i]!=t1[i])clockDiff++;
            }
            if(s[i]!=clean[i]){
                assert(abs(x-960)<=66 && abs(y-540)<=24);
                if((s[i]&0xffffff)==0xffffff)caption++;
                if(faded[i]!=s[i] && faded[i]!=clean[i])shotDiff++;
            }
            assert(mixed[i]==(y<100?t1[i]:s[i]));
        }
        printf("eyes=%d dot=%d time=%d caption=%d clockDiff=%d fade=%d\n",n,red,white,caption,clockDiff,shotDiff);
        fflush(stdout);
        assert(red>40 && white>20 && caption>30 && clockDiff>10 && shotDiff>1000);
        auto en=frame(-1,1,L"Captured"),tw=frame(-1,1,L"已截圖");
        assert(en!=s && tw!=s);
        assert(frame(6000,0)!=t1);
        assert(frame(-1,0)==clean);
        back=nullptr;rtv=nullptr;
        check_hresult(chain->ResizeBuffers(0,n==1?3840:1920,h,DXGI_FORMAT_UNKNOWN,0));
    }
    puts("PASS HUD and composition ResizeBuffers without a window");
}
