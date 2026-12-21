#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <winrt/base.h>
#pragma comment(lib,"d3dcompiler.lib")

namespace gt_capture {
// Convert the GT output, never the original desktop. Native NV12 targets
// avoid a GPU readback. The fallback packs four bytes per RGBA pixel.
class Yuv {
    winrt::com_ptr<ID3D11VertexShader> vs;
    winrt::com_ptr<ID3D11PixelShader> ps,lumaPS,chromaPS;
    winrt::com_ptr<ID3D11Texture2D> source,packed;
    winrt::com_ptr<ID3D11ShaderResourceView> view;
    winrt::com_ptr<ID3D11RenderTargetView> target,scene;
    UINT width{},height{};
    bool planar{};
    void shaders(ID3D11Device* device){
        constexpr char code[]=R"(
            Texture2D<float4> scene:register(t0);
            float4 vs(uint i:SV_VertexID):SV_Position{
                return float4(float(i&1)*2-1,1-float(i>>1)*2,0,1);
            }
            float3 rgb(int x,int y){return scene.Load(int3(x,y,0)).rgb;}
            float luma(float3 c){return dot(c,float3(.2126,.7152,.0722));}
            float2 uv(int x,int y){
                float3 average=.25*(rgb(x,y)+rgb(x+1,y)+rgb(x,y+1)+rgb(x+1,y+1));
                return 128.0+224.0*(average.br-luma(average))/float2(1.8556,1.5748);
            }
            float yPlane(float4 p:SV_Position):SV_Target{
                return (16+219*luma(rgb(int(p.x),int(p.y))))/255;
            }
            float2 uvPlane(float4 p:SV_Position):SV_Target{
                return uv(int(p.x)*2,int(p.y)*2)/255;
            }
            float4 ps(float4 p:SV_Position):SV_Target{
                uint w,h; scene.GetDimensions(w,h);
                int x=int(p.x)*4,y=int(p.y);
                if(y<int(h)){
                    float4 a=float4(luma(rgb(x,y)),luma(rgb(x+1,y)),luma(rgb(x+2,y)),luma(rgb(x+3,y)));
                    return (16+219*a)/255;
                }
                y=(y-int(h))*2;
                return float4(uv(x,y),uv(x+2,y))/255;
            }
        )";
        winrt::com_ptr<ID3DBlob> vert;
        using winrt::check_hresult;
        check_hresult(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,"vs","vs_5_0",
                      D3DCOMPILE_OPTIMIZATION_LEVEL3,0,vert.put(),nullptr));
        auto makePixel=[&](const char* entry){
            winrt::com_ptr<ID3DBlob> pixel;
            check_hresult(D3DCompile(code,sizeof(code)-1,nullptr,nullptr,nullptr,entry,"ps_5_0",
                          D3DCOMPILE_OPTIMIZATION_LEVEL3,0,pixel.put(),nullptr));
            winrt::com_ptr<ID3D11PixelShader> shader;
            check_hresult(device->CreatePixelShader(pixel->GetBufferPointer(),pixel->GetBufferSize(),nullptr,shader.put()));
            return shader;
        };
        if(!vs)check_hresult(device->CreateVertexShader(vert->GetBufferPointer(),vert->GetBufferSize(),nullptr,vs.put()));
        ps=makePixel("ps");
        try{
            lumaPS=makePixel("yPlane");
            chromaPS=makePixel("uvPlane");
        }catch(...){lumaPS=nullptr;chromaPS=nullptr;}
    }
    static auto planeView(ID3D11Device* device,ID3D11Texture2D* nv12,DXGI_FORMAT format){
        // D3D11 selects the plane of an NV12 resource by the view format.
        D3D11_RENDER_TARGET_VIEW_DESC d{};
        d.ViewDimension=D3D11_RTV_DIMENSION_TEXTURE2D;
        d.Format=format;
        winrt::com_ptr<ID3D11RenderTargetView> result;
        winrt::check_hresult(device->CreateRenderTargetView(nv12,&d,result.put()));
        return result;
    }
    void prepareSource(ID3D11Device* device,UINT w,UINT h){
        if(width==w && height==h && view)return;
        releaseTextures();
        width=w;height=h;
        D3D11_TEXTURE2D_DESC d{};
        d.Width=w;d.Height=h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
        d.BindFlags=D3D11_BIND_SHADER_RESOURCE|D3D11_BIND_RENDER_TARGET;
        winrt::check_hresult(device->CreateTexture2D(&d,nullptr,source.put()));
        winrt::check_hresult(device->CreateShaderResourceView(source.get(),nullptr,view.put()));
    }
public:
    void compile(ID3D11Device* device){
        if(!ps)shaders(device);
    }
    void releaseTextures(){
        scene=nullptr;target=nullptr;view=nullptr;source=nullptr;packed=nullptr;
        planar=false;
    }
    ID3D11RenderTargetView* sceneTarget(ID3D11Device* device,UINT w,UINT h){
        prepareSource(device,w,h);
        if(!scene)winrt::check_hresult(device->CreateRenderTargetView(source.get(),nullptr,scene.put()));
        return scene.get();
    }
    bool prepareGpu(ID3D11Device* device,UINT w,UINT h) noexcept {
        if(!device || w<2 || h<2 || ((w|h)&1))return false;
        if(planar && width==w && height==h)return true;
        try{
            compile(device);
            if(!lumaPS || !chromaPS)return false;
            D3D11_TEXTURE2D_DESC d{};
            d.Width=w;d.Height=h;d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
            d.Format=DXGI_FORMAT_NV12;d.BindFlags=D3D11_BIND_RENDER_TARGET;
            winrt::com_ptr<ID3D11Texture2D> test;
            if(FAILED(device->CreateTexture2D(&d,nullptr,test.put())))return false;
            planeView(device,test.get(),DXGI_FORMAT_R8_UNORM);
            planeView(device,test.get(),DXGI_FORMAT_R8G8_UNORM);
            prepareSource(device,w,h);
            planar=true;
            return true;
        }catch(...){return false;}
    }
    void prepare(ID3D11Device* device,UINT w,UINT h){
        compile(device);
        w&=~1u;h&=~1u;
        if(width==w && height==h && target)return;
        prepareSource(device,w,h);
        using winrt::check_hresult;
        packed=nullptr;
        D3D11_TEXTURE2D_DESC d{};
        d.MipLevels=d.ArraySize=d.SampleDesc.Count=1;
        d.Width=(w+3)/4;d.Height=h+h/2;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        d.BindFlags=D3D11_BIND_RENDER_TARGET;
        check_hresult(device->CreateTexture2D(&d,nullptr,packed.put()));
        check_hresult(device->CreateRenderTargetView(packed.get(),nullptr,target.put()));
    }
private:
    void convert(ID3D11DeviceContext* ctx,ID3D11Resource* frame,ID3D11RenderTargetView* y,ID3D11RenderTargetView* uv){
        // Called after the scene's endPass. No render targets or SRVs bound.
        D3D11_BOX region{0,0,0,width,height,1};
        if(frame!=source.get())ctx->CopySubresourceRegion(source.get(),0,0,0,0,frame,0,&region);
        winrt::com_ptr<ID3D11VertexShader> prevVS;
        winrt::com_ptr<ID3D11PixelShader> prevPS;
        ctx->VSGetShader(prevVS.put(),nullptr,nullptr);
        ctx->PSGetShader(prevPS.put(),nullptr,nullptr);
        D3D11_VIEWPORT old[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
        UINT n=ARRAYSIZE(old);ctx->RSGetViewports(&n,old);
        D3D11_PRIMITIVE_TOPOLOGY topology{};
        ctx->IAGetPrimitiveTopology(&topology);
        auto* input=view.get();
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        ctx->VSSetShader(vs.get(),nullptr,0);
        ctx->PSSetShaderResources(0,1,&input);
        auto pass=[&](ID3D11RenderTargetView* output,ID3D11PixelShader* shader,UINT w,UINT h){
            D3D11_VIEWPORT vp{0,0,float(w),float(h),0,1};
            ctx->OMSetRenderTargets(1,&output,nullptr);
            ctx->RSSetViewports(1,&vp);
            ctx->PSSetShader(shader,nullptr,0);
            ctx->Draw(4,0);
        };
        if(uv){
            pass(y,lumaPS.get(),width,height);
            pass(uv,chromaPS.get(),width/2,height/2);
        }else pass(y,ps.get(),(width+3)/4,height+height/2);
        input=nullptr;
        ctx->PSSetShaderResources(0,1,&input);
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        ctx->VSSetShader(prevVS.get(),nullptr,0);
        ctx->PSSetShader(prevPS.get(),nullptr,0);
        ctx->IASetPrimitiveTopology(topology);
        ctx->RSSetViewports(n,old);
    }
public:
    void copyGpu(ID3D11DeviceContext* ctx,ID3D11Resource* frame,ID3D11Texture2D* nv12){
        winrt::com_ptr<ID3D11Device> device;
        ctx->GetDevice(device.put());
        auto y=planeView(device.get(),nv12,DXGI_FORMAT_R8_UNORM);
        auto uv=planeView(device.get(),nv12,DXGI_FORMAT_R8G8_UNORM);
        convert(ctx,frame,y.get(),uv.get());
    }
    void copy(ID3D11DeviceContext* ctx,ID3D11Resource* frame,ID3D11Texture2D* staging){
        convert(ctx,frame,target.get(),nullptr);
        ctx->CopyResource(staging,packed.get());
    }
};
} // namespace gt_capture
