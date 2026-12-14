#pragma once
#include <shlwapi.h>
#include <winrt/base.h>
#include "Canvas.h"

#pragma comment(lib,"shlwapi.lib")

class DonationCode {
    winrt::com_ptr<IStream> stream;
    std::unique_ptr<Gdiplus::Bitmap> image;
    std::unique_ptr<Gdiplus::Bitmap> scaled;
    int lastHeight{};
public:
    void draw(theme::Canvas& canvas,int method,int x,int y,int width,int height){
        if(!image){
            auto resource=FindResourceW(nullptr,MAKEINTRESOURCEW(201+method),RT_RCDATA);
            if(!resource)return;
            auto bytes=static_cast<const BYTE*>(LockResource(LoadResource(nullptr,resource)));
            if(!bytes)return;
            stream.attach(SHCreateMemStream(bytes,SizeofResource(nullptr,resource)));
            if(!stream)return;
            image.reset(Gdiplus::Bitmap::FromStream(stream.get(),FALSE));
        }
        if(!image || !image->GetHeight())return;
        int h=canvas.u(float(height));
        if(!scaled || lastHeight!=h){
            lastHeight=h;
            int w=MulDiv(h,image->GetWidth(),image->GetHeight());
            scaled=std::make_unique<Gdiplus::Bitmap>(w,h,PixelFormat32bppPARGB);
            Gdiplus::Graphics g(scaled.get());
            g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            g.DrawImage(image.get(),0,0,w,h);
        }
        canvas.picture(scaled.get(),x,y,width,height);
    }
};
