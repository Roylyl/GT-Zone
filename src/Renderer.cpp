#include "Renderer.h"
#include "CursorImage.h"
#include "CapturePipeline.h"

#include <avrt.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <dxgi1_3.h>
#include <DirectXMath.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <exception>
#include <utility>

#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "user32.lib")

using namespace DirectX;
using namespace winrt::Windows::Graphics::Capture;
using winrt::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice;
using winrt::Windows::Graphics::SizeInt32;
using winrt::check_hresult;
using winrt::com_ptr;

namespace {
using Clock = std::chrono::steady_clock;
constexpr auto captureFormat = winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized;
constexpr auto bgra = DXGI_FORMAT_B8G8R8A8_UNORM;
constexpr int poolSize = 2;
using SurfaceAccess = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

void checkSize(int width, int height) {
    constexpr int limit = D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION;
    if (width <= 0 || height <= 0 || width > limit || height > limit)
        throw winrt::hresult_invalid_argument(L"画面尺寸超出D3D11支持范围");
}

// Varyings use perspective-correct interpolation. Clip space determines visibility;
// no CPU crop, atlas or output-sized version of the source desktop is needed.
constexpr char shader[] = R"(
cbuffer View : register(b0) { row_major float4x4 clipFromLocal; float4 cylinder; };
struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
Vertex vs(uint id : SV_VertexID) {
    Vertex v;
    float4 local;
    if(cylinder.x>0) {
        // One strip, bottom then top. Equal U increments are equal lengths
        // on the arc, including the left/right edges of a 180-degree screen.
        v.uv=float2((id >> 1)*cylinder.y,1-(id & 1));
        float a=(v.uv.x-.5)*cylinder.x;
        float s=sin(.5*a);
        local=float4(sin(a)/cylinder.x,.5-v.uv.y,-2*s*s/cylinder.x,1);
    }else{
        v.uv = float2(id & 1, id >> 1);
        local=float4(v.uv.x - 0.5, 0.5 - v.uv.y, 0, 1);
    }
    v.position = mul(local, clipFromLocal);
    return v;
}
Texture2D desktop : register(t0);
SamplerState linearClamp : register(s0);
float4 ps(Vertex v) : SV_Target { return float4(desktop.Sample(linearClamp, v.uv).rgb, 1); }
cbuffer Pointer : register(b1) { float4 pointerBox; };
Texture2D onBlack : register(t1);
Texture2D onWhite : register(t2);
float4 cursorPS(Vertex v) : SV_Target {
    float3 c = desktop.Sample(linearClamp,v.uv).rgb;
    float2 p = (v.uv-pointerBox.xy)*pointerBox.zw;
    [branch] if(all(p>=0) && all(p<1)) {
        float3 a=onBlack.SampleLevel(linearClamp,p,0).rgb;
        float3 b=onWhite.SampleLevel(linearClamp,p,0).rgb;
        c=lerp(a,b,c);
    }
    return float4(c,1);
}
)";

com_ptr<ID3DBlob> compile(const char* entry, const char* target) {
    com_ptr<ID3DBlob> code, error;
    HRESULT hr = D3DCompile(shader, sizeof(shader)-1, "GT-Zone", nullptr, nullptr, entry, target,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.put(), error.put());
    if (FAILED(hr) && error)
        throw winrt::hresult_error(hr, winrt::to_hstring(static_cast<const char*>(error->GetBufferPointer())));
    check_hresult(hr);
    return code;
}

std::wstring describeError(const wchar_t* where) {
    try {
        throw;
    } catch (const winrt::hresult_error& ex) {
        wchar_t value[24]{};
        swprintf_s(value, L" (0x%08X) ", static_cast<unsigned>(ex.code().value));
        return std::wstring(where) + value + ex.message().c_str();
    } catch (...) {
        return std::wstring(where) + L"失败";
    }
}

com_ptr<IDXGIAdapter1> findAdapter(IDXGIFactory2* factory, HMONITOR target) {
    // On hybrid notebooks, prefer the GPU that is already scanning out to the glasses.
    for (UINT i = 0; ; ++i) {
        com_ptr<IDXGIAdapter1> adapter;
        if (FAILED(factory->EnumAdapters1(i, adapter.put()))) return {};
        for (UINT j = 0; ; ++j) {
            com_ptr<IDXGIOutput> output;
            if (FAILED(adapter->EnumOutputs(j, output.put()))) break;
            DXGI_OUTPUT_DESC info{};
            if (SUCCEEDED(output->GetDesc(&info)) && info.Monitor == target) return adapter;
        }
    }
}

// Only the thread driving the glasses enters MMCSS. The controller, sensor
// reader and unrelated applications keep their normal scheduling policies.
class RenderPriority {
    HANDLE task{};
    int saved=THREAD_PRIORITY_ERROR_RETURN;
public:
    RenderPriority()=default;
    RenderPriority(const RenderPriority&)=delete;
    RenderPriority& operator=(const RenderPriority&)=delete;
    void enable(IDXGIDevice* device,RenderStats& stats) {
        // Relative priority on this device only. Never request absolute or
        // realtime GPU scheduling. Some drivers ignore or reject this hint.
        INT before=0,actual=0;
        if(SUCCEEDED(device->GetGPUThreadPriority(&before)) && before<3)
            device->SetGPUThreadPriority(3);
        if(SUCCEEDED(device->GetGPUThreadPriority(&actual)))stats.gpuPriority=actual;
        DWORD index=0;
        task=AvSetMmThreadCharacteristicsW(L"Games",&index);
        if(task){
            stats.mmcss=true;
            stats.cpuBoost=AvSetMmThreadPriority(task,AVRT_PRIORITY_HIGH)!=FALSE;
        }else{
            auto thread=GetCurrentThread();
            const int old=GetThreadPriority(thread);
            if(old<THREAD_PRIORITY_ABOVE_NORMAL && SetThreadPriority(thread,THREAD_PRIORITY_ABOVE_NORMAL)){
                saved=old;
                stats.cpuBoost=true;
            }
        }
    }
    ~RenderPriority(){
        if(task)AvRevertMmThreadCharacteristics(task);
        if(saved!=THREAD_PRIORITY_ERROR_RETURN)SetThreadPriority(GetCurrentThread(),saved);
    }
};

constexpr unsigned arcSegments=256;
struct ViewConstants {
    XMFLOAT4X4 matrix{};
    XMFLOAT4 cylinder{};
};
static_assert(sizeof(ViewConstants)==80);

struct Source {
    GraphicsCaptureItem item{nullptr};
    Direct3D11CaptureFramePool pool{nullptr};
    GraphicsCaptureSession session{nullptr};
    std::shared_ptr<std::atomic_bool> closed = std::make_shared<std::atomic_bool>(false);
    com_ptr<ID3D11Texture2D> image;
    com_ptr<ID3D11ShaderResourceView> view;
    SizeInt32 size{}, textureSize{};
    RECT desktop{};
    bool manualCursor{};
    Clock::time_point acquired{};
    double submissionAge(Clock::time_point submitted) noexcept {
        auto start=std::exchange(acquired,Clock::time_point{});
        return start==Clock::time_point{} || start>submitted ? -1 : hostMs(submitted-start);
    }
    Clock::time_point awaitingFrame{};
    struct Eye {
        ViewConstants transform{};
        com_ptr<ID3D11Buffer> lateConstants;
        void* upload{};
    } eyes[2];
    XMFLOAT4X4 world{};
    unsigned frames{};
    unsigned hz{}, phase{};

    void close() noexcept {
        try { if (session) session.Close(); } catch (...) {}
        session=nullptr;
        try { if (pool) pool.Close(); } catch (...) {}
        pool=nullptr;
        item=nullptr;
        view=nullptr;
        image=nullptr;
        for(auto& eye:eyes)eye.lateConstants=nullptr;
    }
    ~Source() { close(); }

    void open(HMONITOR monitor, const IDirect3DDevice& bridge,bool fastCursor) {
        auto factory = winrt::get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
        check_hresult(factory->CreateForMonitor(monitor, winrt::guid_of<GraphicsCaptureItem>(),
                                                winrt::put_abi(item)));
        item.Closed([flag = closed](auto const&, auto const&) { flag->store(true); });
        size = item.Size();
        checkSize(size.Width, size.Height);
        pool = Direct3D11CaptureFramePool::CreateFreeThreaded(bridge, captureFormat, poolSize, size);
        session = pool.CreateCaptureSession(item);
        MONITORINFO info{sizeof info};
        if(fastCursor && GetMonitorInfoW(monitor,&info)){
            desktop=info.rcMonitor;
            try {
                session.IsCursorCaptureEnabled(false);
                manualCursor=!session.IsCursorCaptureEnabled();
            } catch(const winrt::hresult_error&) {}
        }
        if(!manualCursor)session.IsCursorCaptureEnabled(true);
        // Older Windows 11 builds have no interval control. Request no additional
        // throttling where available, otherwise retain the system default.
        if (auto timing = session.try_as<IGraphicsCaptureSession5>()) {
            try { timing.MinUpdateInterval(std::chrono::milliseconds(0)); }
            catch (const winrt::hresult_error&) {
                try { timing.MinUpdateInterval(std::chrono::milliseconds(1)); }
                catch (const winrt::hresult_error&) {}
            }
        }
        session.StartCapture();
        awaitingFrame = Clock::now();
    }

    void update(ID3D11Device* device, ID3D11DeviceContext* context, const IDirect3DDevice& bridge) {
        if (closed->load()) throw winrt::hresult_error(RO_E_CLOSED, L"捕获源已断开，请重新启动空间桌面");
        // A static desktop may produce no new frames. Retain the last complete image
        // so head rotation continues at display refresh independently of capture.
        auto frame = pool.TryGetNextFrame();
        if (!frame) return;
        // Drain the bounded pool before submitting any GPU copies. Even when
        // capture outruns presentation only the newest desktop image is used.
        for (int i = 1; i < poolSize; ++i) {
            auto newer = pool.TryGetNextFrame();
            if (!newer) break;
            frame.Close();
            frame = std::move(newer);
        }
        // WGC SystemRelativeTime can be ahead of QPC when the compositor
        // targets the upcoming refresh. Time only our side of the hand-off.
        const auto taken=Clock::now();
        const auto content = frame.ContentSize();
        if (content.Width < 1 || content.Height < 1) {
            frame.Close();
            return;
        }
        if (size.Width != content.Width || size.Height != content.Height) {
            frame.Close();
            checkSize(content.Width, content.Height);
            view = nullptr;
            image = nullptr;
            acquired={};
            textureSize = {};
            size = content;
            pool.Recreate(bridge, captureFormat, poolSize, size);
            awaitingFrame = Clock::now();
            return;
        }
        com_ptr<ID3D11Texture2D> texture;
        auto access = frame.Surface().as<SurfaceAccess>();
        check_hresult(access->GetInterface(IID_PPV_ARGS(texture.put())));
        D3D11_TEXTURE2D_DESC incoming{};
        texture->GetDesc(&incoming);
        if (incoming.Width < UINT(size.Width) || incoming.Height < UINT(size.Height)) {
            // A transitional frame during a monitor mode switch can be clipped.
            frame.Close();
            return;
        }
        if (!image) {
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width = size.Width;
            desc.Height = size.Height;
            desc.ArraySize = desc.MipLevels = desc.SampleDesc.Count = 1;
            desc.Format = bgra;
            desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
            check_hresult(device->CreateTexture2D(&desc, nullptr, image.put()));
            check_hresult(device->CreateShaderResourceView(image.get(), nullptr, view.put()));
            image->GetDesc(&desc);
            textureSize = {int(desc.Width), int(desc.Height)};
        }
        // One native-size copy protects the last complete desktop when capture
        // pauses. Close the WGC frame immediately rather than pinning a pool slot
        // or sampling the surface after it was returned to the compositor.
        D3D11_BOX sourceBox{0, 0, 0, UINT(size.Width), UINT(size.Height), 1};
        context->CopySubresourceRegion(image.get(), 0, 0, 0, 0, texture.get(), 0, &sourceBox);
        acquired=taken;
        ++frames; // Count the texture used by this draw, not discarded WGC buffers.
        frame.Close();
    }
};
#include "CursorLayer.inl"
} // namespace

struct Renderer::State {
    HWND target{};
    int width{}, height{};
    stereo::Config display{};
    int viewWidth() const noexcept { return display.viewWidth(width); }
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    com_ptr<IDXGISwapChain1> chain;
    UINT chainFlags{};
    struct Mirror {
        HWND window{};
        com_ptr<IDXGISwapChain1> chain;
        UINT flags{};
        winrt::handle ready;
        com_ptr<ID3D11RenderTargetView> color;
        com_ptr<ID3D11DepthStencilView> depth;
        unsigned rendered{};
        bool permit{};
    } mirror;
    winrt::handle frameReady;
    winrt::handle paceTimer;
    Clock::time_point nextPresent{},lastSubmit{};
    RenderPriority priority;
    bool prioritize=true;
    DXGI_FRAME_STATISTICS previousDisplay{};
    Clock::time_point displayTime{};
    bool haveDisplayStats{};
    unsigned outputHz=120;
    unsigned timeouts{};
    com_ptr<ID3D11RenderTargetView> color;
    com_ptr<ID3D11DepthStencilView> depth;
    com_ptr<ID3D11VertexShader> vs;
    com_ptr<ID3D11PixelShader> ps;
    com_ptr<ID3D11Buffer> constants;
    com_ptr<ID3D11SamplerState> sampler;
    IDirect3DDevice bridge{nullptr};
    Source source[RenderStats::maxScreens];
    CursorLayer cursor;
    gt_capture::Pipeline capture;
    com_ptr<ID3D11DepthStencilView> videoDepth;
    unsigned videoDepthHeight{};
    size_t count{};
    Clock::time_point sampleTime{};
    RenderStats stats{};
    unsigned rendered{};
#ifdef GT_ZONE_MOTION
    static constexpr unsigned probeDepth=6;
    com_ptr<ID3D11Texture2D> pixel[probeDepth];
    unsigned samples{};
    void capturePixel(){
        auto& current=pixel[samples%probeDepth];
        if(!current){
            D3D11_TEXTURE2D_DESC desc{};
            desc.Width=desc.Height=desc.ArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
            desc.Format=bgra;
            desc.Usage=D3D11_USAGE_STAGING;
            desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
            check_hresult(device->CreateTexture2D(&desc,nullptr,current.put()));
        }
        com_ptr<ID3D11Resource> back;
        color->GetResource(back.put());
        UINT x=viewWidth()/2, y=height/2;
        D3D11_BOX box{x,y,0,x+1,y+1,1};
        context->CopySubresourceRegion(current.get(),0,0,0,0,back.get(),0,&box);
        ++samples;
    }
#endif
    bool hasScene{};
    bool prepared{}, drawable{};
    bool lateSupported{true}, nonblocking{true}, retryPresent{};
    unsigned busyCount{};
    XMFLOAT4X4 preparedProjection{};
    std::exception_ptr preparationError;

    ~State() {
        finishUploads(false);
        capture.stop();
        // Stop WGC and unbind resources before the session removes monitors.
        // Flush deferred D3D11 releases only at teardown, never per frame.
        if(context)context->ClearState();
        for(auto& src:source)src.close();
        mirror.color=nullptr;
        mirror.depth=nullptr;
        color=nullptr;
        depth=nullptr;
        mirror.chain=nullptr;
        chain=nullptr;
        if(context)context->Flush();
    }

    void createGraphics(HWND window, HWND companion) {
        target = window;
        com_ptr<IDXGIFactory2> factory;
        check_hresult(CreateDXGIFactory1(IID_PPV_ARGS(factory.put())));
        auto adapter = findAdapter(factory.get(), MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST));
        constexpr D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
        check_hresult(D3D11CreateDevice(adapter.get(), adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE,
                      nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, &level, 1, D3D11_SDK_VERSION,
                      device.put(), nullptr, context.put()));
        context.as<ID3D11Multithread>()->SetMultithreadProtected(TRUE);
        auto dxgi = device.as<IDXGIDevice1>();
        com_ptr<::IInspectable> inspectable;
        check_hresult(CreateDirect3D11DeviceFromDXGIDevice(dxgi.get(), inspectable.put()));
        bridge = inspectable.as<IDirect3DDevice>();

        DXGI_SWAP_CHAIN_DESC1 desc{};
        desc.BufferCount = 2;
        desc.Format = bgra;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
        desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        HRESULT hr = factory->CreateSwapChainForHwnd(device.get(), target, &desc, nullptr, nullptr, chain.put());
        if (SUCCEEDED(hr)) {
            chainFlags = desc.Flags;
            auto lowLatency = chain.try_as<IDXGISwapChain2>();
            if (lowLatency && SUCCEEDED(lowLatency->SetMaximumFrameLatency(1)))
                frameReady.attach(lowLatency->GetFrameLatencyWaitableObject());
            stats.waitable = bool(frameReady);
        } else {
            // Remote, legacy and virtual adapters can reject waitable chains.
            desc.Flags = 0;
            check_hresult(factory->CreateSwapChainForHwnd(device.get(), target, &desc, nullptr, nullptr, chain.put()));
            dxgi->SetMaximumFrameLatency(1);
        }
        check_hresult(factory->MakeWindowAssociation(target, DXGI_MWA_NO_ALT_ENTER));
        if (companion) {
            mirror.window = companion;
            // Keep the back buffer at single-eye resolution. The compositor stretches
            // it during interactive resizing without stalling GT on ResizeBuffers.
            desc.Scaling = DXGI_SCALING_STRETCH;
            desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
            hr = factory->CreateSwapChainForHwnd(device.get(), companion, &desc, nullptr, nullptr, mirror.chain.put());
            if (SUCCEEDED(hr)) {
                mirror.flags = desc.Flags;
                auto lowLatency = mirror.chain.try_as<IDXGISwapChain2>();
                if (lowLatency && SUCCEEDED(lowLatency->SetMaximumFrameLatency(1)))
                    mirror.ready.attach(lowLatency->GetFrameLatencyWaitableObject());
            } else {
                desc.Flags = 0;
                check_hresult(factory->CreateSwapChainForHwnd(device.get(), companion, &desc, nullptr, nullptr,
                                                              mirror.chain.put()));
            }
        }

        createPipeline();
    }

    void createPipeline() {
        auto vertex = compile("vs", "vs_5_0"), pixel = compile("ps", "ps_5_0");
        check_hresult(device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, vs.put()));
        check_hresult(device->CreatePixelShader(pixel->GetBufferPointer(), pixel->GetBufferSize(), nullptr, ps.put()));
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(ViewConstants);
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        check_hresult(device->CreateBuffer(&cb, nullptr, constants.put()));
        D3D11_SAMPLER_DESC sm{};
        sm.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sm.AddressU = sm.AddressV = sm.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sm.ComparisonFunc = D3D11_COMPARISON_NEVER;
        check_hresult(device->CreateSamplerState(&sm, sampler.put()));
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        context->VSSetShader(vs.get(), nullptr, 0);
        auto* buffer = constants.get();
        context->VSSetConstantBuffers(0, 1, &buffer);
        context->PSSetShader(ps.get(), nullptr, 0);
        auto* sample = sampler.get();
        context->PSSetSamplers(0, 1, &sample);
    }

    bool resize() {
        RECT rc{};
        if (!GetClientRect(target, &rc)) winrt::throw_last_error();
        if (rc.right <= 0 || rc.bottom <= 0 || IsIconic(target)) return false;
        if(display.sbs && !stereo::fullSize(rc.right,rc.bottom))
            throw winrt::hresult_invalid_argument(L"GT全屏窗口必须为3840×1080。");
        if (rc.right == width && rc.bottom == height) return true;
        haveDisplayStats=false;
        lastSubmit=nextPresent={};
        stats.dxgiFps=-1;
        checkSize(rc.right, rc.bottom);
        context->OMSetRenderTargets(0, nullptr, nullptr);
        color = nullptr;
        depth = nullptr;
        width = rc.right;
        height = rc.bottom;
        check_hresult(chain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, chainFlags));
        com_ptr<ID3D11Texture2D> back;
        check_hresult(chain->GetBuffer(0, IID_PPV_ARGS(back.put())));
        createTargets(back.get());
        if (mirror.chain) {
            mirror.color = nullptr;
            mirror.depth = nullptr;
            check_hresult(mirror.chain->ResizeBuffers(0, viewWidth(), height, DXGI_FORMAT_UNKNOWN, mirror.flags));
            com_ptr<ID3D11Texture2D> mirrorBack;
            check_hresult(mirror.chain->GetBuffer(0, IID_PPV_ARGS(mirrorBack.put())));
            check_hresult(device->CreateRenderTargetView(mirrorBack.get(), nullptr, mirror.color.put()));
            if(display.sbs)mirror.depth=createDepth(mirrorBack.get());
        }
        return true;
    }

    com_ptr<ID3D11DepthStencilView> createDepth(ID3D11Texture2D* back) {
        com_ptr<ID3D11Texture2D> depthTexture;
        com_ptr<ID3D11DepthStencilView> result;
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        desc.Format = DXGI_FORMAT_D32_FLOAT;
        desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
        desc.MiscFlags = 0;
        check_hresult(device->CreateTexture2D(&desc, nullptr, depthTexture.put()));
        check_hresult(device->CreateDepthStencilView(depthTexture.get(), nullptr, result.put()));
        return result;
    }

    void createTargets(ID3D11Texture2D* back) {
        check_hresult(device->CreateRenderTargetView(back, nullptr, color.put()));
        D3D11_TEXTURE2D_DESC desc{};
        back->GetDesc(&desc);
        stats.outputWidth=int(desc.Width);
        stats.outputHeight=int(desc.Height);
        depth=createDepth(back);
    }

    void beginPass(ID3D11RenderTargetView* targetView, ID3D11DepthStencilView* z) {
        context->OMSetRenderTargets(1, &targetView, z);
        constexpr float black[4]{0, 0, 0, 1};
        context->ClearRenderTargetView(targetView, black);
        context->ClearDepthStencilView(z, D3D11_CLEAR_DEPTH, 1.f, 0);
    }

    void paintEye(int eye,const D3D11_VIEWPORT& viewport,bool primaryOnly) {
        context->RSSetViewports(1, &viewport);
        const size_t visibleCount = primaryOnly ? 1 : count;
        for (size_t i = 0; i < visibleCount; ++i) {
            auto* view = source[i].view.get();
            if (!view) continue;
            auto& data=source[i].eyes[eye];
            if (stats.latePose) {
                // The mirror uses exactly the same matrices, without uploading
                // again or contending with a previous draw on a shared buffer.
                auto* cb=data.lateConstants.get();
                context->VSSetConstantBuffers(0,1,&cb);
            } else context->UpdateSubresource(constants.get(), 0, nullptr, &data.transform, 0, 0);
            context->PSSetShaderResources(0, 1, &view);
            if(cursor.target==i)cursor.bind(context.get());
            context->Draw(data.transform.cylinder.x>0 ? 2*(arcSegments+1) : 4,0);
            if(cursor.target==i)context->PSSetShader(ps.get(),nullptr,0);
        }
    }
    void endPass() {
        if(stats.latePose) {
            auto* legacy=constants.get();
            context->VSSetConstantBuffers(0,1,&legacy);
        }
        ID3D11ShaderResourceView* empty[3]{};
        context->PSSetShaderResources(0, 3, empty);
        context->OMSetRenderTargets(0, nullptr, nullptr);
    }

    void paint(bool primaryOnly = false, bool alreadyCleared=false) {
        // Clear once for the full frame. Each eye owns a disjoint viewport
        // in both color and depth, sharing the same native WGC textures.
        if(!alreadyCleared)beginPass(color.get(),depth.get());
        const auto w=float(viewWidth());
        for(int eye=0;eye<display.eyeCount();++eye)
            paintEye(eye,{eye*w,0,w,float(height),0,1},primaryOnly);
        endPass();
    }

    XMMATRIX projection(float fov) const {
        const float aspect=float(viewWidth())/float(height);
        const float vfov=2.f*atanf(tanf(XMConvertToRadians(fov)*0.5f)/aspect);
        return XMMatrixPerspectiveFovLH(vfov,aspect,0.005f,1000.f);
    }
    static XMMATRIX placement(const Source& src,const Plane& p) {
        if (!(p.width>0 && p.distance>0))
            throw winrt::hresult_invalid_argument(L"屏幕宽度和距离必须大于零");
        const auto scale=XMMatrixScaling(p.width,p.width*float(src.size.Height)/float(src.size.Width),p.width);
        const auto offset=XMMatrixTranslation(0,0,p.distance) *
            XMMatrixRotationRollPitchYaw(-XMConvertToRadians(p.pitch),XMConvertToRadians(p.yaw),0);
        return scale*offset;
    }

    // Mappings only span the last pose fetch on the render thread. Cancellation
    // and exceptions also unmap, even if draw() isn't called after preparation.
    void finishUploads(bool write) noexcept {
        for(size_t i=0;i<count;++i) {
            for(auto& eye:source[i].eyes){
                if(!eye.upload) continue;
                if(write)std::memcpy(eye.upload,&eye.transform,sizeof(eye.transform));
                context->Unmap(eye.lateConstants.get(),0);
                eye.upload=nullptr;
            }
        }
    }
    bool prepareUploads() {
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth=sizeof(ViewConstants);
        cb.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        cb.Usage=D3D11_USAGE_DYNAMIC;
        cb.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        for(size_t i=0;i<count;++i) {
            auto& src=source[i];
            if(!src.view) continue;
            for(int k=0;k<display.eyeCount();++k){
                auto& eye=src.eyes[k];
                if(!eye.lateConstants && FAILED(device->CreateBuffer(&cb,nullptr,eye.lateConstants.put())))return false;
                D3D11_MAPPED_SUBRESOURCE map{};
                if(FAILED(context->Map(eye.lateConstants.get(),0,D3D11_MAP_WRITE_DISCARD,0,&map))) return false;
                eye.upload=map.pData;
            }
        }
        return true;
    }
    void prepareGeometry(float fov,const std::vector<Plane>& planes) {
        if(planes.size()!=count || !(fov>0 && fov<180))
            throw winrt::hresult_invalid_argument(L"视场角或屏幕数量不正确");
        XMStoreFloat4x4(&preparedProjection,projection(fov));
        for(size_t i=0;i<count;++i)
            if(source[i].view)XMStoreFloat4x4(&source[i].world,placement(source[i],planes[i]));
        if(!prepareUploads()){
            finishUploads(false);
            lateSupported=false;
            return;
        }
        beginPass(color.get(),depth.get());
        stats.latePose=true;
    }

    // Present() returning S_OK is a submission. Only expose a second rate
    // if DXGI reports an advancing flip counter for the actual GT swap chain.
    void sampleDisplay(Clock::time_point now) {
        DXGI_FRAME_STATISTICS current{};
        stats.dxgiFps=-1;
        if(FAILED(chain->GetFrameStatistics(&current)) || !current.PresentRefreshCount){
            haveDisplayStats=false;
            return;
        }
        if(haveDisplayStats){
            const double elapsed=std::chrono::duration<double>(now-displayTime).count();
            const unsigned flips=current.PresentCount-previousDisplay.PresentCount;
            const unsigned refreshes=current.PresentRefreshCount-previousDisplay.PresentRefreshCount;
            if(elapsed>0 && refreshes && flips<=refreshes+1 && refreshes/elapsed<outputHz*1.25)
                stats.dxgiFps=flips/elapsed;
        }
        displayTime=now;
        previousDisplay=current;
        haveDisplayStats=true;
    }

    void presentMirror() {
        RECT rc{};
        if (!mirror.chain || !IsWindowVisible(mirror.window) || IsIconic(mirror.window) ||
            !GetClientRect(mirror.window, &rc) || rc.right <= 0 || rc.bottom <= 0) return;
        // In a frame overrun leave the remaining GPU time for the headset.
        // No lower resolution or lower GT refresh rate is substituted.
        if(prioritize && stats.waitable && nextPresent!=Clock::time_point{} &&
           Clock::now()+std::chrono::microseconds(1200)>=nextPresent){
            ++stats.mirrorDeferred;
            return;
        }
        // Never wait for the companion's refresh cycle or queue an old pose.
        if (mirror.ready && !mirror.permit) {
            auto result = WaitForSingleObject(mirror.ready.get(), 0);
            if (result == WAIT_TIMEOUT) return;
            if (result != WAIT_OBJECT_0) mirror.ready.close();
        }
        paintPreview(rc.right,rc.bottom);
        auto hr = mirror.chain->Present(0, DXGI_PRESENT_DO_NOT_WAIT);
        mirror.permit = hr == DXGI_ERROR_WAS_STILL_DRAWING || hr == DXGI_STATUS_OCCLUDED;
        if (mirror.permit) return;
        check_hresult(hr);
        if (hr == S_OK) ++mirror.rendered;
    }

    // Reuse the current pose, native desktop SRVs and cursor. Render into
    // the video converter's own BGRA surface, never stretch the GT buffer.
    ID3D11RenderTargetView* paintVideo(unsigned w,unsigned h,unsigned eye) {
        auto target=capture.sceneTarget(device.get());
        if(!videoDepth || videoDepthHeight!=h){
            com_ptr<ID3D11Resource> surface;
            target->GetResource(surface.put());
            videoDepth=createDepth(surface.as<ID3D11Texture2D>().get());
            videoDepthHeight=h;
        }
        // Normally both are 16:9. Preserve the complete view on other modes.
        const float scale=std::min(float(w)/viewWidth(),float(h)/height);
        const float vw=viewWidth()*scale,vh=height*scale;
        beginPass(target,videoDepth.get());
        paintEye(int(eye),{(w-vw)*.5f,(h-vh)*.5f,vw,vh,0,1},false);
        endPass();
        return target;
    }
    void paintPreview(int clientWidth,int clientHeight) {
        // Show a single undistorted left-eye image on an ordinary display.
        // Reuse this frame's uploaded view, even with late pose enabled.
        const float pixels=float(viewWidth());
        const float ratio = float(clientWidth) * height / (float(clientHeight) * pixels);
        const float w = ratio > 1.f ? pixels / ratio : pixels;
        const float h = ratio < 1.f ? height * ratio : float(height);
        beginPass(mirror.color.get(),display.sbs ? mirror.depth.get() : depth.get());
        paintEye(0,{(pixels-w)*.5f,(height-h)*.5f,w,h,0,1},false);
        endPass();
    }

    void pauseOutput() {
        // No Present (and no recording draw) while the target is minimized.
        // Preserve native textures, but never count the pause as a long frame
        // or keep reporting the previous FPS while no frames are submitted.
        capture.pause();
        lastSubmit=nextPresent={};
        haveDisplayStats=false;
        stats.dxgiFps=-1;
        stats.fps=stats.mirrorFps=0;
        rendered=mirror.rendered=0;
        for(size_t i=0;i<count;++i){
            stats.captureFps[i]=0;
            source[i].frames=0;
            source[i].acquired={};
        }
        sampleTime=Clock::now();
    }

    // Do potentially blocking work before sampling the head pose. Keep the
    // wait bounded so a lost output cannot hang cancellation or reconnection.
    void prepare(bool late=false) {
        stats.presented=stats.latePose=false;
        stats.submittedAt={};
        stats.intervalMs=stats.presentCpuMs=stats.waitMs=stats.captureMs=-1;
        stats.desktopMs=stats.cursorMs=-1;
        drawable = resize();
        if (!drawable) {
            pauseOutput();
            Sleep(30);
            return;
        }
        const auto waitStart=Clock::now();
        // A nonblocking Present which didn't submit anything has not used up
        // the current waitable-chain permit. Still pace retries at the GT rate.
        if (stats.waitable && !std::exchange(retryPresent,false)) {
            const DWORD result = WaitForSingleObject(frameReady.get(), 50);
            if (result == WAIT_OBJECT_0) timeouts = 0;
            else if (result != WAIT_TIMEOUT || ++timeouts >= 3) stats.waitable = false;
            else if(late && lateSupported) {
                drawable=false;
                ++stats.skipped;
                return; // no queue space; don't then block with a sampled pose
            }
            // Present(1) still paces the ordinary path even after a wait failure.
        }
        // Mixed-refresh DWM can pace a window on the faster laptop panel.
        // Do any additional waiting before WGC and the last IMU poll. Carry
        // deadlines forward instead of accumulating per-frame rounding error.
        auto now=Clock::now();
        auto period=std::chrono::nanoseconds(1000000000LL/outputHz);
        if(nextPresent==Clock::time_point{} || now>nextPresent+period)nextPresent=now;
        // The flip queue can already have spent an entire refresh waiting.
        // Re-align after a late permit and avoid following it with a second
        // timer wait. Preserve the cap on a faster mixed-refresh desktop.
        if(!display.sbs && prioritize && stats.waitable &&
           (now>nextPresent+period/2 || (now-waitStart>=period*9/10 && nextPresent>now)))
            nextPresent=now;
        auto remaining=nextPresent-now;
        if(remaining>std::chrono::microseconds(500) && paceTimer){
            LARGE_INTEGER due{};
            due.QuadPart=-std::chrono::duration_cast<std::chrono::nanoseconds>(remaining).count()/100;
            if(SetWaitableTimer(paceTimer.get(),&due,0,nullptr,nullptr,FALSE))
                WaitForSingleObject(paceTimer.get(),30);
        }
        nextPresent+=period;
        const auto captureStart=Clock::now();
        stats.waitMs=hostMs(captureStart-waitStart);
        for (size_t i = 0; i < count; ++i) {
            auto& src = source[i];
            // Keep head tracking at the GT rate. Only reuse the desktop
            // texture when that screen was explicitly set to a lower rate.
            src.phase+=src.hz;
            if(src.phase<outputHz && src.view)continue;
            src.phase%=outputHz;
            src.update(device.get(), context.get(), bridge);
            stats.widths[i] = src.textureSize.Width;
            stats.heights[i] = src.textureSize.Height;
            if (!src.view) {
                if (Clock::now() - src.awaitingFrame > std::chrono::seconds(8))
                    throw winrt::hresult_error(HRESULT_FROM_WIN32(ERROR_TIMEOUT), L"未收到虚拟屏画面，请确认已扩展桌面");
            }
        }
        stats.captureMs=hostMs(Clock::now()-captureStart);
        if(stats.cursorMask)cursor.poll(device.get(),context.get(),source,count,stats);
    }

    void updatePose(FXMVECTOR orientation, float fov, const std::vector<Plane>& planes) {
        if (!(XMVectorGetX(XMQuaternionLengthSq(orientation)) > 1e-8f))
            throw winrt::hresult_invalid_argument(L"头部姿态无效");
        auto view = XMMatrixRotationQuaternion(XMQuaternionConjugate(XMQuaternionNormalize(orientation)));
        auto proj=stats.latePose?XMLoadFloat4x4(&preparedProjection):projection(fov);
        for (size_t i = 0; i < count; ++i) {
            auto& src = source[i];
            if (!src.view) continue;
            auto world=stats.latePose?XMLoadFloat4x4(&src.world):placement(src,planes[i]);
            const auto head=world*view;
            const XMFLOAT4 curve{planes[i].arcRadians(),1.f/arcSegments,0,0};
            src.eyes[0].transform.cylinder=curve;
            if(!display.sbs)XMStoreFloat4x4(&src.eyes[0].transform.matrix,head*proj);
            else{
                // Parallel cameras. Move in head space so the baseline
                // follows yaw, pitch and roll without vertical disparity.
                for(int eye=0;eye<2;++eye){
                    const auto offset=XMMatrixTranslation(display.viewOffset(eye),0,0);
                    src.eyes[eye].transform.cylinder=curve;
                    XMStoreFloat4x4(&src.eyes[eye].transform.matrix,head*offset*proj);
                }
            }
        }
        if(stats.latePose)finishUploads(true);
    }
    void drawScene(FXMVECTOR orientation, float fov, const std::vector<Plane>& planes) {
        updatePose(orientation,fov,planes);
        paint(false,stats.latePose);
    }

    bool waitForVideo() noexcept {
        const auto deadline=capture.extraDeadline();
        // Never push a display deadline back for a recording. Near-coincident
        // ticks use the normal GT pass instead. At most one extra frame is
        // needed between presents (120 fps on a 60 Hz output).
        const auto limit=nextPresent-std::chrono::milliseconds(2);
        if(!paceTimer || deadline==Clock::time_point{} || deadline>=limit)return false;
        const auto now=Clock::now();
        if(now<deadline){
            LARGE_INTEGER due{};
            due.QuadPart=-std::max<LONGLONG>(1,std::chrono::duration_cast<std::chrono::nanoseconds>(deadline-now).count()/100);
            if(!SetWaitableTimer(paceTimer.get(),&due,0,nullptr,nullptr,FALSE) ||
               WaitForSingleObject(paceTimer.get(),16)!=WAIT_OBJECT_0)return false;
        }
        return Clock::now()<limit;
    }
    void extraVideo(FXMVECTOR q,float fov,const std::vector<Plane>& planes) {
        capture.extraFrame([&](unsigned w,unsigned h,unsigned eye){
            // The normal late-pose upload buffers have been unmapped by
            // Present. Use the ordinary constant buffer for this pass only.
            struct Restore { bool& flag; bool value; ~Restore(){flag=value;} } restore{stats.latePose,stats.latePose};
            stats.latePose=false;
            updatePose(q,fov,planes);
            return paintVideo(w,h,eye);
        });
    }

    void frame(float x, float y, float z, float w, float fov, const std::vector<Plane>& planes) {
        if (!std::exchange(prepared, false)) prepare();
        if (preparationError) std::rethrow_exception(std::exchange(preparationError, nullptr));
        if (planes.size() != count || !(fov > 0 && fov < 180))
            throw winrt::hresult_invalid_argument(L"视场角或屏幕数量不正确");
        if (!drawable) return;
        drawScene(XMVectorSet(x,y,z,w),fov,planes);
        // Queue the clean head view before drawing the GT-only HUD. The
        // companion preview renders from the same scene, without controls.
        capture.draw(device.get(),context.get(),color.get(),width,height,display.sbs);
#ifdef GT_ZONE_MOTION
        capturePixel();
#endif
        hasScene = true;
        // The waitable queue and the GT deadline have already paced this frame.
        // Avoid a second wait on the laptop panel's refresh cycle.
        const bool paced=stats.waitable && paceTimer;
        const bool tryNow=stats.latePose && paced && nonblocking;
        stats.submittedAt=Clock::now();
        // One stereo pair per 60 Hz vblank. The frame-latency wait and
        // timer stay ahead of the pose poll even on a faster primary panel.
        const UINT syncInterval=display.sbs || !paced ? 1u : 0u;
        auto hr=chain->Present(syncInterval,tryNow?DXGI_PRESENT_DO_NOT_WAIT:0);
        if(tryNow && (hr==DXGI_ERROR_INVALID_CALL || hr==DXGI_ERROR_UNSUPPORTED)){
            nonblocking=false;
            hr=chain->Present(syncInterval,0);
        }
        stats.presentCpuMs=hostMs(Clock::now()-stats.submittedAt);
        capture.submitted(hr==S_OK,[this](unsigned w,unsigned h,unsigned eye){return paintVideo(w,h,eye);});
        if(videoDepth && !capture.needsTarget())videoDepth=nullptr;
        if(tryNow && hr==DXGI_ERROR_WAS_STILL_DRAWING) {
            ++stats.skipped;
            retryPresent=true;
            if(++busyCount>=2)nonblocking=false; // guarantee forward progress
            return;
        }
        busyCount=0;
        check_hresult(hr);
        stats.presented=hr==S_OK;
        if(stats.presented){
            ++rendered;
            if(cursor.target<count)stats.cursorMs=hostMs(stats.submittedAt-cursor.polled);
            stats.desktopMs=source[0].submissionAge(stats.submittedAt);
            if(lastSubmit!=Clock::time_point{}){
                stats.intervalMs=hostMs(stats.submittedAt-lastSubmit);
                if(stats.intervalMs>1500./outputHz)++stats.stalls;
            }
            lastSubmit=stats.submittedAt;
        }else if(hr==DXGI_STATUS_OCCLUDED){
            lastSubmit={};
            Sleep(30);
        }
        presentMirror();
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - sampleTime).count();
        if (seconds >= 1) {
            sampleDisplay(now);
            stats.fps = rendered / seconds;
            stats.mirrorFps = mirror.rendered / seconds;
            mirror.rendered = 0;
            rendered = 0;
            for (size_t i = 0; i < count; ++i) {
                stats.captureFps[i] = source[i].frames / seconds;
                source[i].frames = 0;
            }
            sampleTime = now;
        }
    }
};

Renderer::Renderer() = default;
Renderer::~Renderer() = default;

bool Renderer::start(HWND target, const std::vector<HMONITOR>& sources, std::wstring& error,
                     unsigned outputHz,const std::vector<unsigned>& sourceHz, HWND mirror, bool prioritizeGT,
                     stereo::Config display,bool fastCursor) {
    stop();
    error.clear();
    if (!IsWindow(target) || sources.empty() || sources.size() > RenderStats::maxScreens) {
        error = L"请提供输出窗口和1至4个显示器";
        return false;
    }
    if (mirror && (mirror == target || !IsWindow(mirror))) {
        error = L"实屏窗口不可用";
        return false;
    }
    if(display.sbs){
        RECT rc{};
        if(!GetClientRect(target,&rc) || !stereo::fullSize(rc.right,rc.bottom)){
            error=L"GT全屏窗口必须为3840×1080。";
            return false;
        }
        display.ipdMm=std::clamp(display.ipdMm,stereo::minIpdMm,stereo::maxIpdMm);
    }
    const wchar_t* step = L"初始化D3D11";
    try {
        auto next = std::make_unique<State>();
        next->display=display;
        next->outputHz=stereo::effectiveHz(display.sbs,outputHz ? outputHz : 120);
        next->paceTimer.attach(CreateWaitableTimerExW(nullptr,nullptr,CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                                     TIMER_MODIFY_STATE|SYNCHRONIZE));
        next->createGraphics(target, mirror);
        next->capture.prepare(next->device.get());
        step = L"启动Windows屏幕捕获";
        if (!GraphicsCaptureSession::IsSupported()) {
            error = L"此会话不支持Windows.Graphics.Capture";
            return false;
        }
        next->count = sources.size();
        fastCursor=fastCursor && next->cursor.init(next->device.get());
        for (size_t i = 0; i < sources.size(); ++i){
            auto& src=next->source[i];
            src.hz=i<sourceHz.size() && sourceHz[i]?std::min(sourceHz[i],next->outputHz):next->outputHz;
            src.phase=next->outputHz-src.hz;
            src.open(sources[i],next->bridge,fastCursor);
            if(src.manualCursor)next->stats.cursorMask|=1u<<i;
        }
        next->prioritize=prioritizeGT;
        if(next->prioritize)next->priority.enable(next->device.as<IDXGIDevice>().get(),next->stats);
        next->sampleTime = Clock::now();
        state = std::move(next);
        return true;
    } catch (...) {
        error = describeError(step);
        return false;
    }
}

void Renderer::captureTo(gt_capture::Control& control,bool fullSbs,bool audio,unsigned videoHeight,unsigned fps,unsigned eye){
    if(state)state->capture.attach(control,fullSbs,state->outputHz,audio,videoHeight,fps,eye);
}

bool Renderer::waitForVideo() noexcept {
    return state && state->waitForVideo();
}
void Renderer::drawVideo(float x,float y,float z,float w,float fov,const std::vector<Plane>& planes){
    if(state)state->extraVideo(XMVectorSet(x,y,z,w),fov,planes);
}

void Renderer::waitForFrame() noexcept {
    if (!state || state->prepared) return;
    state->prepared = true;
    try { state->prepare(); }
    catch (...) { state->preparationError = std::current_exception(); }
}

void Renderer::waitForFrame(float horizontalFovDeg,const std::vector<Plane>& planes) noexcept {
    if(!state || state->prepared)return;
    state->prepared=true;
    try {
        state->prepare(true);
        if(state->drawable && state->lateSupported)state->prepareGeometry(horizontalFovDeg,planes);
    } catch (...) {
        state->finishUploads(false);
        state->preparationError=std::current_exception();
    }
}

bool Renderer::draw(float x, float y, float z, float w, float horizontalFovDeg,
                    const std::vector<Plane>& planes, std::wstring& error) {
    error.clear();
    if (!state) {
        error = L"尚未初始化渲染器";
        return false;
    }
    try {
        state->frame(x, y, z, w, horizontalFovDeg, planes);
        return true;
    } catch (...) {
        state->finishUploads(false);
        error = describeError(L"捕获或渲染");
        return false;
    }
}

RenderStats Renderer::stats() const { return state ? state->stats : RenderStats{}; }

void Renderer::stop() { state.reset(); }

#ifdef GT_ZONE_MOTION
#include "../tests/RenderParity.inl"
bool Renderer::samplePixel(unsigned& rgb){
    if(!state || state->samples<State::probeDepth)return false;
    auto* texture=state->pixel[state->samples%State::probeDepth].get();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if(FAILED(state->context->Map(texture,0,D3D11_MAP_READ,D3D11_MAP_FLAG_DO_NOT_WAIT,&mapped)))return false;
    rgb=*static_cast<const unsigned*>(mapped.pData)&0xFFFFFFu;
    state->context->Unmap(texture,0);
    return true;
}
#endif

#ifdef GT_ZONE_ACCEPTANCE
bool Renderer::readPixel(int x, int y, unsigned int& rgb) {
    if (!state || !state->hasScene || x < 0 || y < 0 || x >= state->width || y >= state->height) return false;
    try {
        // Flip-discard back buffers have no defined contents after Present. Replaying
        // identical transforms and source textures avoids a full copy in normal use.
        state->paint();
        com_ptr<ID3D11Texture2D> back, staging;
        check_hresult(state->chain->GetBuffer(0, IID_PPV_ARGS(back.put())));
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = desc.Height = desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = bgra;
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        check_hresult(state->device->CreateTexture2D(&desc, nullptr, staging.put()));
        D3D11_BOX box{UINT(x), UINT(y), 0, UINT(x+1), UINT(y+1), 1};
        auto* context = state->context.get();
        context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, back.get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        rgb = *static_cast<const unsigned int*>(mapped.pData) & 0xFFFFFFu;
        context->Unmap(staging.get(), 0);
        return true;
    } catch (...) {
        return false;
    }
}
#include "../tests/GpuEvidence.inl"
#endif
