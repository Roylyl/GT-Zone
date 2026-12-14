#pragma once
#include <windows.h>
#include <array>
#include <algorithm>

namespace pattern {
constexpr wchar_t cls[]=L"GT-Zone.Pattern";
constexpr unsigned colors[]={0xED516B,0x35D49F,0x3E80ED,0xFFB72D,0xAC6BF3,0x1EC4DF,0xFB8634,0xA8D540};
inline COLORREF color(unsigned rgb){return RGB(rgb>>16,(rgb>>8)&255,rgb&255);}
inline void fill(HDC dc,int x,int y,int w,int h,unsigned rgb){
    RECT r{x,y,x+w,y+h};
    SetDCBrushColor(dc,color(rgb));
    FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH));
}
inline void draw(HDC dc,RECT r,int screen){
    int w=r.right,h=r.bottom, cx=w/2,cy=h/2;
    fill(dc,0,0,w,h,0x0D1528);
    for(int x=cx%80;x<w;x+=80) fill(dc,x,0,1,h,0x23334D);
    for(int y=cy%80;y<h;y+=80) fill(dc,0,y,w,1,0x23334D);
    HFONT large=CreateFontW(-40,0,0,0,650,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Segoe UI");
    HFONT fine=CreateFontW(-14,0,0,0,400,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Consolas");
    auto old=SelectObject(dc,large);
    SetBkMode(dc,TRANSPARENT);
    SetTextAlign(dc,TA_CENTER|TA_TOP);
    for (int i=0;i<5;++i) {
        int x=i==4?cx:(i%2?w-160:160), y=i==4?cy:(i>=2?h-160:160);
        unsigned rgb=colors[i==4?4+screen:i];
        fill(dc,x-36,y-36,72,72,rgb);
        const wchar_t* tags[]={L"01   NW",L"02   NE",L"03   SW",L"04   SE",L"CENTER"};
        SetTextColor(dc,color(rgb));
        SelectObject(dc,large);
        TextOutW(dc,x,y-98,tags[i],lstrlenW(tags[i]));
        wchar_t msg[128];
        swprintf_s(msg,L"%c   %d x %d   |   %d,%d",L'A'+screen,w,h,x,y);
        SelectObject(dc,fine); SetTextColor(dc,RGB(233,245,255));
        TextOutW(dc,x,y+46,msg,lstrlenW(msg));
        constexpr wchar_t detail[]=L"14px   AaBbCc   0123456789";
        TextOutW(dc,x,y+65,detail,lstrlenW(detail));
        // Two-pixel line pairs are also used by the automated GPU readback.
        for(int n=-100;n<100;n+=4) fill(dc,x+n,y+91,2,18,0xFFFFFF);
        for(int n=-100;n<100;n+=2) fill(dc,x+n,y+112,1,8,0xB7D8F9);
    }
    SelectObject(dc,old); DeleteObject(large); DeleteObject(fine);
}
inline LRESULT CALLBACK proc(HWND wnd,UINT msg,WPARAM wp,LPARAM lp){
    RECT rc{}; GetClientRect(wnd,&rc);
    switch(msg){
    case WM_CREATE: SetTimer(wnd,1,16,nullptr);return 0;
    case WM_TIMER: {RECT line{0,0,rc.right,6};InvalidateRect(wnd,&line,FALSE);return 0;}
    case WM_ERASEBKGND:return 1;
    case WM_PAINT:{
        PAINTSTRUCT ps{};
        auto dc=BeginPaint(wnd,&ps);
        if(ps.rcPaint.bottom>6)draw(dc,rc,(int)GetWindowLongPtrW(wnd,GWLP_USERDATA));
        fill(dc,0,0,rc.right,6,0x1A2538);
        fill(dc,int((GetTickCount64()/3)%std::max(1L,rc.right)),0,85,6,0x41D8B5);
        EndPaint(wnd,&ps);return 0;
    }
    case WM_KEYDOWN: if (wp==VK_ESCAPE) {ShowWindow(wnd,SW_HIDE);return 0;} break;
    case WM_CLOSE: ShowWindow(wnd,SW_HIDE);return 0;
    }
    return DefWindowProcW(wnd,msg,wp,lp);
}
inline HWND show(RECT r,int index) {
    WNDCLASSW wc{}; wc.lpfnWndProc=proc; wc.hInstance=GetModuleHandleW(nullptr);
    wc.lpszClassName=cls;wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    RegisterClassW(&wc);
    auto w=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,cls,L"GT-Zone  •  4K",WS_POPUP,
        r.left,r.top,r.right-r.left,r.bottom-r.top,nullptr,nullptr,wc.hInstance,nullptr);
    SetWindowLongPtrW(w,GWLP_USERDATA,index);
    SetWindowPos(w,HWND_TOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_SHOWWINDOW|SWP_NOACTIVATE);
    UpdateWindow(w);
    return w;
}
}
