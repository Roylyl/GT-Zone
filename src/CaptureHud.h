#pragma once
#include <d3d11.h>
#include <d2d1_1.h>
#include <dwrite.h>
#include <winrt/base.h>
#include <algorithm>
#include <cstdio>
#include <string>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace gt_hud {
class Overlay {
    ID3D11Device* owner_{};
    winrt::com_ptr<ID2D1DeviceContext> dc_;
    winrt::com_ptr<ID2D1SolidColorBrush> brush_;
    winrt::com_ptr<IDWriteTextFormat> clockFont_,captionFont_;
    winrt::com_ptr<ID2D1Bitmap1> timer_,shot_;
    int lastSecond_{-1};
    std::wstring caption_;

    void initialize(ID3D11Device* device) {
        using winrt::check_hresult;
        winrt::com_ptr<IDXGIDevice> dxgi;
        winrt::com_ptr<ID2D1Device> d2d;
        check_hresult(device->QueryInterface(IID_PPV_ARGS(dxgi.put())));
        check_hresult(D2D1CreateDevice(dxgi.get(),nullptr,d2d.put()));
        check_hresult(d2d->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,dc_.put()));
        dc_->SetDpi(96,96);
        dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        check_hresult(dc_->CreateSolidColorBrush(D2D1::ColorF(0xffffff),brush_.put()));

        winrt::com_ptr<IDWriteFactory> fonts;
        check_hresult(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,__uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(fonts.put())));
        auto format=[&](const wchar_t* name,float size,IDWriteTextFormat** result){
            check_hresult(fonts->CreateTextFormat(name,nullptr,DWRITE_FONT_WEIGHT_SEMI_BOLD,
                DWRITE_FONT_STYLE_NORMAL,DWRITE_FONT_STRETCH_NORMAL,size,L"",result));
            check_hresult((*result)->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER));
            check_hresult((*result)->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER));
            check_hresult((*result)->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP));
        };
        format(L"Consolas",22,clockFont_.put());
        format(L"Microsoft YaHei UI",19,captionFont_.put());
        owner_=device;
    }

    void finish() {
        auto result=dc_->EndDraw();
        dc_->SetTarget(nullptr);
        winrt::check_hresult(result);
    }

    // Rasterize only when the displayed second or language changes. Fading
    // the resulting premultiplied bitmap keeps text and background in sync.
    void label(winrt::com_ptr<ID2D1Bitmap1>& bitmap,const wchar_t* text,UINT length,bool clock) {
        const UINT w=clock ? 118+14*(length-5) : 132,h=clock ? 40 : 48;
        if(!bitmap || bitmap->GetPixelSize().width!=w){
            bitmap=nullptr;
            const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
            winrt::check_hresult(dc_->CreateBitmap({w,h},nullptr,0,&props,bitmap.put()));
        }
        dc_->SetTarget(bitmap.get());
        dc_->BeginDraw();
        dc_->Clear(D2D1::ColorF(0,0.f));
        const float radius=clock ? 19.5f : 16.f;
        auto pill=D2D1::RoundedRect(D2D1::RectF(.5f,.5f,w-.5f,h-.5f),radius,radius);
        brush_->SetColor(clock ? D2D1::ColorF(0x000000,.96f) : D2D1::ColorF(0x1b1b1f,.92f));
        dc_->FillRoundedRectangle(pill,brush_.get());
        brush_->SetColor(D2D1::ColorF(0xffffff,.18f));
        dc_->DrawRoundedRectangle(pill,brush_.get());
        if(clock){
            brush_->SetColor(D2D1::ColorF(0xff453a));
            dc_->FillEllipse(D2D1::Ellipse({23,20},6,6),brush_.get());
        }
        brush_->SetColor(D2D1::ColorF(0xffffff));
        dc_->DrawText(text,length,clock ? clockFont_.get() : captionFont_.get(),
            D2D1::RectF(clock ? 24.f : 0.f,clock ? 1.f : 0.f,float(w),float(h)),brush_.get());
        finish();
    }

public:
    void prepare(ID3D11Device* device) noexcept {
        if(!device || owner_==device)return;
        try{
            *this=Overlay{};
            initialize(device);
            label(timer_,L"00:00",5,true);
            lastSecond_=0;
        }catch(...){*this=Overlay{};}
    }
    void draw(ID3D11Device* device,ID3D11DeviceContext*,ID3D11RenderTargetView* color,
              int width,int height,bool sbs,int elapsedSeconds,float shotOpacity,
              const wchar_t* shotText=L"已截屏") noexcept {
        const bool clock=elapsedSeconds>=0,showShot=shotOpacity>0 && shotText && *shotText;
        if((!clock && !showShot) || !device || !color || width<2 || height<1)return;
        try {
            if(owner_!=device){
                *this=Overlay{};
                initialize(device);
            }
            if(clock && elapsedSeconds!=lastSecond_){
                wchar_t time[16];
                const int n=swprintf_s(time,L"%02d:%02d",elapsedSeconds/60,elapsedSeconds%60);
                label(timer_,time,n,true);
                lastSecond_=elapsedSeconds;
            }
            if(showShot && caption_!=shotText){
                caption_=shotText;
                label(shot_,caption_.c_str(),UINT(caption_.size()),false);
            }

            // The scene pass has already unbound its targets. Wrap the
            // current back buffer only for this draw so ResizeBuffers works.
            winrt::com_ptr<ID3D11Resource> buffer;
            winrt::com_ptr<ID2D1Bitmap1> target;
            color->GetResource(buffer.put());
            const auto props=D2D1::BitmapProperties1(
                D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_IGNORE));
            winrt::check_hresult(dc_->CreateBitmapFromDxgiSurface(buffer.as<IDXGISurface>().get(),&props,target.put()));
            dc_->SetTarget(target.get());
            dc_->BeginDraw();
            const int eyes=sbs ? 2 : 1,eyeWidth=width/eyes;
            for(int eye=0;eye<eyes;++eye){
                auto blit=[&](ID2D1Bitmap1* image,bool top,float opacity){
                    const auto size=image->GetPixelSize();
                    const float scale=(std::min)({1.f,float(eyeWidth)/size.width,float(height)/120.f});
                    const int w=int(size.width*scale),h=int(size.height*scale);
                    const int x=eye*eyeWidth+(eyeWidth-w)/2,y=top ? int(24*scale) : (height-h)/2;
                    dc_->DrawBitmap(image,D2D1::RectF(float(x),float(y),float(x+w),float(y+h)),opacity);
                };
                if(clock)blit(timer_.get(),true,1.f);
                if(showShot)blit(shot_.get(),false,(std::min)(1.f,shotOpacity));
            }
            finish();
        } catch (...) {
            // A lost overlay must not stop the spatial desktop.
            *this=Overlay{};
        }
    }
};
} // namespace gt_hud
