#pragma once
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace gt_cursor {
struct Image {
    int width{},height{},hotX{},hotY{};
    std::vector<std::uint32_t> dark,light;
};

// Draw on black and white to preserve both alpha-blended pointers and
// monochrome AND/XOR cursors. The shader uses lerp(dark,light,desktop.rgb).
// The supplied handle is borrowed and may belong to another process.
inline bool rasterize(HCURSOR cursor,Image& out) noexcept {
    if(!cursor)return false;
    struct Capture {
        HICON icon{};
        ICONINFO info{};
        HDC dc{};
        HBITMAP dib{};
        HGDIOBJ old{};
        ~Capture(){
            if(old && old!=HGDI_ERROR)SelectObject(dc,old);
            if(dc)DeleteDC(dc);
            if(dib)DeleteObject(dib);
            if(info.hbmColor)DeleteObject(info.hbmColor);
            if(info.hbmMask)DeleteObject(info.hbmMask);
            if(icon)DestroyIcon(icon);
        }
    } c;
    c.icon=CopyIcon(cursor);
    if(!c.icon || !GetIconInfo(c.icon,&c.info))return false;
    BITMAP bitmap{};
    auto handle=c.info.hbmColor?c.info.hbmColor:c.info.hbmMask;
    if(!handle || GetObjectW(handle,sizeof bitmap,&bitmap)!=sizeof bitmap)return false;
    // Monochrome bitmaps contain the AND mask above the XOR mask.
    const int w=bitmap.bmWidth,h=c.info.hbmColor?bitmap.bmHeight:bitmap.bmHeight/2;
    if(w<=0 || h<=0 || w>2048 || h>2048 ||
       c.info.xHotspot>=DWORD(w) || c.info.yHotspot>=DWORD(h))return false;

    c.dc=CreateCompatibleDC(nullptr);
    if(!c.dc)return false;
    BITMAPINFO desc{};
    auto& header=desc.bmiHeader;
    header.biSize=sizeof header;
    header.biWidth=w;
    header.biHeight=-2*h; // one top-down DIB, one GDI flush per shape
    header.biPlanes=1;
    header.biBitCount=32;
    header.biCompression=BI_RGB;
    void* bits{};
    c.dib=CreateDIBSection(c.dc,&desc,DIB_RGB_COLORS,&bits,nullptr,0);
    if(!c.dib || !bits)return false;
    c.old=SelectObject(c.dc,c.dib);
    if(!c.old || c.old==HGDI_ERROR)return false;
    auto pixels=static_cast<std::uint32_t*>(bits);
    const int n=w*h;
    std::fill_n(pixels,n,0xff000000u);
    std::fill_n(pixels+n,n,0xffffffffu);
    constexpr UINT flags=DI_NORMAL|DI_NOMIRROR;
    if(!DrawIconEx(c.dc,0,0,c.icon,w,h,0,nullptr,flags) ||
       !DrawIconEx(c.dc,0,h,c.icon,w,h,0,nullptr,flags) || !GdiFlush())return false;
    try{
        Image image{w,h,int(c.info.xHotspot),int(c.info.yHotspot)};
        image.dark.assign(pixels,pixels+n);
        image.light.assign(pixels+n,pixels+2*n);
        out=std::move(image);
        return true;
    }catch(...){return false;}
}
} // namespace gt_cursor
