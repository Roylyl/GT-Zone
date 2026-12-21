#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <memory>
#include <string>
#include <cmath>
#include "AppLocale.h"
#pragma comment(lib,"gdiplus.lib")
using std::wstring;
namespace theme {
using Color=unsigned;
enum class Appearance { System, Light, Dark };
constexpr Color white=0xFFFFFF;
inline bool dark{};
inline Color bg,cardColor,ink,dim,border,light,teal,green,side,highlight,red,rose,sidebarBlue;
inline Color tone(Color normal,Color night){return dark?night:normal;}
inline bool systemDark(){
    DWORD useLight=1,size=sizeof(useLight);
    return RegGetValueW(HKEY_CURRENT_USER,LR"(Software\Microsoft\Windows\CurrentVersion\Themes\Personalize)",
        L"AppsUseLightTheme",RRF_RT_REG_DWORD,nullptr,&useLight,&size)==ERROR_SUCCESS && !useLight;
}
inline void apply(Appearance mode){
    dark=mode==Appearance::Dark || (mode==Appearance::System && systemDark());
    bg=tone(0xF6F6F8,0x1C1C1F);cardColor=tone(white,0x29292D);
    ink=tone(0x202126,0xF2F2F6);dim=tone(0x686B75,0xB3B4BE);
    border=tone(0xE3E4E9,0x3B3C42);light=tone(0xF0F1F5,0x37383F);
    teal=tone(0x087CF5,0x5BAEFF);green=tone(0xE5F1FF,0x203E5C);
    side=tone(0xEDF0F5,0x222327);highlight=tone(0xE0E5EE,0x34363C);
    red=tone(0xB53127,0xFF8D84);rose=tone(0xFBE9E8,0x542D31);
    sidebarBlue=tone(0x0078D4,0x53A9FF);
}
inline COLORREF rgb(Color c){return RGB(c>>16,(c>>8)&255,c&255);}
inline Gdiplus::Color rgba(Color c){return Gdiplus::Color(255,(BYTE)(c>>16),(BYTE)(c>>8),(BYTE)c);}
class Canvas {
    HDC dc;

    float sc;
public:
    Canvas(HDC d,float s):dc(d),sc(s) {SetBkMode(dc,TRANSPARENT);}

    int u(float v)const{return int(roundf(v*sc));}
    RECT rect(int x,int y,int w,int h)const{return {u(float(x)),u(float(y)),u(float(x+w)),u(float(y+h))};}
    void box(int x,int y,int w,int h,Color color,int rad=0) {
        if(rad<=0) {
            RECT r=rect(x,y,w,h); SetDCBrushColor(dc,rgb(color)); FillRect(dc,&r,(HBRUSH)GetStockObject(DC_BRUSH)); return;
        }
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);g.ScaleTransform(sc,sc);
        SolidBrush b(rgba(color));
        const int a=rad*2;
        GraphicsPath path;
        path.AddArc(x,y,a,a,180,90);path.AddArc(x+w-a,y,a,a,270,90);
        path.AddArc(x+w-a,y+h-a,a,a,0,90);path.AddArc(x,y+h-a,a,a,90,90);path.CloseFigure();
        g.FillPath(&b,&path);
    }

    void label(int x,int y,int w,int h,const wstring& source,int size=14,Color col=ink,int weight=400,
        UINT align=DT_LEFT,int mono=0) {
        if(source.empty())return;
        const auto value=i18n::tr(source);
        using namespace Gdiplus;
        Graphics g(dc);
        g.SetTextRenderingHint(TextRenderingHintAntiAlias);
        const bool latin=std::all_of(value.begin(),value.end(),[](wchar_t ch){return ch<256 || ch==0x2212;});
        const wchar_t* family=mono?L"Consolas":latin?(weight>=550?L"Segoe UI Semibold":L"Segoe UI"):L"Microsoft YaHei UI";
        Font font(family,(size+(latin?.6f:0.f))*sc,weight>=600&&!latin?FontStyleBold:FontStyleRegular,UnitPixel);
        StringFormat format(StringFormat::GenericTypographic());
        format.SetAlignment(align==DT_CENTER?StringAlignmentCenter:align==DT_RIGHT?StringAlignmentFar:StringAlignmentNear);
        format.SetLineAlignment(StringAlignmentCenter);
        format.SetTrimming(StringTrimmingEllipsisCharacter);
        format.SetFormatFlags(StringFormatFlagsNoWrap);
        SolidBrush brush(rgba(col));
        g.DrawString(value.c_str(),-1,&font,RectF(x*sc,y*sc,w*sc,h*sc),&format,&brush);
    }
    void icon(int x,int y,int size) {
        int px=u(float(size));
        auto ico=(HICON)LoadImageW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1),IMAGE_ICON,px,px,LR_DEFAULTCOLOR);
        if(ico){DrawIconEx(dc,u(float(x)),u(float(y)),ico,px,px,0,nullptr,DI_NORMAL);DestroyIcon(ico);}
    }
    void fade(int x,int y,int w,int h,int r,Color top,Color bottom){
        using namespace Gdiplus;
        if(r<=0){box(x,y,w,h,top);return;}
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);g.ScaleTransform(sc,sc);
        LinearGradientBrush brush(Point(x,y-1),Point(x,y+h+1),rgba(top),rgba(bottom));
        GraphicsPath p;
        int a=r*2;
        p.AddArc(x,y,a,a,180,90);p.AddArc(x+w-a,y,a,a,270,90);
        p.AddArc(x+w-a,y+h-a,a,a,0,90);p.AddArc(x,y+h-a,a,a,90,90);p.CloseFigure();
        g.FillPath(&brush,&p);
    }
    enum Symbol { Desktop, Arrangement, Tracking, Activity, Record, Gear, Info, Heart, Sidebar, Chevron, Picker, Arrow, Focus, Export, Folder, Play, Stop, Check, External, Cross };
    // Every control uses paths in a 24-unit view box, scaled directly to the
    // current monitor. No symbol fonts, bitmap arrows, or DPI-specific assets.
    void symbol(Symbol id,int x,int y,int size,Color color=ink) {
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.TranslateTransform(x*sc,y*sc);g.ScaleTransform(size*sc/24.f,size*sc/24.f);
        Pen pen(rgba(color),id==Picker?2.25f:id==Chevron?2.8f:id<=Heart?1.65f:1.85f);
        pen.SetLineJoin(LineJoinRound);pen.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        SolidBrush brush(rgba(color));
        auto l=[&](int x1,int y1,int x2,int y2){g.DrawLine(&pen,x1,y1,x2,y2);};
        auto line=[&](std::initializer_list<Point> ps){g.DrawLines(&pen,ps.begin(),(INT)ps.size());};
        auto rr=[&](int a,int b,int w,int h,int r){
            GraphicsPath p;int d=r*2;
            p.AddArc(a,b,d,d,180,90);p.AddArc(a+w-d,b,d,d,270,90);
            p.AddArc(a+w-d,b+h-d,d,d,0,90);p.AddArc(a,b+h-d,d,d,90,90);p.CloseFigure();g.DrawPath(&pen,&p);
        };
        switch(id) {
        case Desktop:rr(2,4,20,13,2);l(12,17,12,20);l(8,21,16,21);break;
        case Arrangement:
            line({{6,14},{4,14},{2,12},{2,6},{4,4},{13,4},{15,6},{15,7}});
            rr(8,10,14,10,2);break;
        case Tracking:
            g.DrawEllipse(&pen,2,9,9,9);g.DrawEllipse(&pen,13,9,9,9);
            g.DrawBezier(&pen,10,12,11,10,13,10,14,12);
            line({{2,13},{4,5},{7,5}});line({{22,13},{20,5},{17,5}});break;
        case Focus:
            g.DrawEllipse(&pen,4,4,16,16);g.DrawEllipse(&pen,10,10,4,4);
            l(12,1,12,6);l(12,18,12,23);l(1,12,6,12);l(18,12,23,12);break;
        case Activity:rr(2,2,20,20,4);line({{5,12},{8,12},{10,7},{14,17},{16,12},{19,12}});break;
        case Record:
            rr(2,5,14,14,3);line({{16,10},{22,6},{22,18},{16,14}});
            g.FillEllipse(&brush,6.5f,9.5f,5.f,5.f);break;
        case Gear:{
            PointF points[32];
            for(int i=0;i<32;++i){
                float a=(i-.5f)*3.14159265f/16.f;
                float r=i%4<2?10.3f:8.15f;
                points[i]={12.f+r*cosf(a),12.f+r*sinf(a)};
            }
            g.DrawPolygon(&pen,points,32);g.DrawEllipse(&pen,8.5f,8.5f,7.f,7.f);break;
        }
        case Info:g.DrawEllipse(&pen,2,2,20,20);g.FillEllipse(&brush,10.5f,5.5f,3.f,3.f);line({{10,11},{12,11},{12,17}});l(10,17,14,17);break;
        case Heart:{
            GraphicsPath p;
            p.AddBezier(12,21,8,17,2,13,2,8);
            p.AddBezier(2,8,2,2,9,1,12,6);p.AddBezier(12,6,15,1,22,2,22,8);
            p.AddBezier(22,8,22,13,16,17,12,21);p.CloseFigure();g.DrawPath(&pen,&p);break;
        }
        case External:line({{6,18},{18,6},{7,6}});l(18,6,18,17);break;
        case Cross:l(6,6,18,18);l(6,18,18,6);break;
        case Sidebar:rr(2,4,20,16,3);l(9,5,9,19);l(5,8,6,8);l(5,11,6,11);break;
        case Chevron:line({{9,5},{16,12},{9,19}});break;
        case Picker:line({{6,9},{12,3},{18,9}});line({{6,15},{12,21},{18,15}});break;
        case Arrow:l(3,12,21,12);line({{14,5},{21,12},{14,19}});break;
        case Export:{
            GraphicsPath tray;
            tray.AddLine(8,9,6,9);tray.AddArc(3,9,6,6,270,-90);
            tray.AddArc(3,16,6,6,180,-90);tray.AddArc(15,16,6,6,90,-90);
            tray.AddArc(15,9,6,6,0,-90);tray.AddLine(18,9,16,9);
            g.DrawPath(&pen,&tray);
            l(12,2,12,15);line({{8,6},{12,2},{16,6}});break;
        }
        case Folder:line({{2,9},{22,9},{22,18},{20,20},{4,20},{2,18},{2,5},{4,4},{10,4},{12,7},{20,7},{22,9}});break;
        case Play:{Point ps[]={{6,3},{21,12},{6,21}};g.FillPolygon(&brush,ps,3);break;}
        case Stop:g.FillRectangle(&brush,5,5,14,14);break;
        case Check:line({{4,12},{9,17},{20,6}});break;
        }
    }
    void attitude(int x,int y,float tilt,bool field) {
        using namespace Gdiplus;
        Graphics g(dc);g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.TranslateTransform(x*sc,y*sc);g.ScaleTransform(sc,sc);
        Pen rim(rgba(border),2.f),accent(rgba(teal),2.6f);
        accent.SetLineCap(LineCapRound,LineCapRound,DashCapRound);
        g.DrawEllipse(&rim,-48,-48,96,96);
        if(field){
            g.RotateTransform(tilt);
            g.DrawEllipse(&accent,-42,-17,84,34);
            g.RotateTransform(60.f);g.DrawEllipse(&accent,-42,-17,84,34);
            g.RotateTransform(60.f);g.DrawEllipse(&accent,-42,-17,84,34);
        }else{
            g.DrawLine(&rim,-44,0,44,0);
            g.RotateTransform(tilt);
            g.DrawLine(&accent,-35,-10,35,-10);
            g.DrawBezier(&accent,-34,-10,-34,18,-10,19,-5,1);
            g.DrawBezier(&accent,34,-10,34,18,10,19,5,1);
            g.DrawArc(&accent,-6,-3,12,10,180,180);
        }
    }
    void sidebarIcon(int index,int x,int y){
        symbol(Symbol(index),x+2,y+2,21,sidebarBlue);
    }
    void preview(int x,int y,Appearance mode){
        // Two clipped halves share the same drawing in the system preview.
        auto draw=[&](bool night){
            fade(x,y,176,101,8,night?0x244475:0x8ECAFF,night?0x142340:0xC4D4FA);
            box(x+16,y+14,144,76,night?0x22252F:0xEFF2F8,6);
            box(x+58,y+14,102,76,night?0x30333C:white,6);
            box(x+58,y+14,6,76,night?0x30333C:white);
            for(int i=0;i<3;i++)box(x+22+8*i,y+21,5,5,i==0?0xFF655B:i==1?0xFFBC35:0x31C955,2);
            box(x+21,y+35,32,9,night?0x235790:0xC5DDF8,3);
            for(int i=0;i<3;++i){
                box(x+23,y+50+11*i,25,4,night?0x4A5264:0xD2D8E4,2);
                box(x+70,y+46+12*i,i==2?57:76,6,night?0x535967:0xE4E7EF,3);
            }
            box(x+70,y+26,40,7,night?0xD7DBE8:0x434E64,3);
            box(x+126,y+25,20,10,0x1489FF,5);box(x+137,y+26,8,8,white,4);
        };
        if(mode!=Appearance::System){draw(mode==Appearance::Dark);return;}
        draw(false);
        int saved=SaveDC(dc);IntersectClipRect(dc,u(x+88.f),u(float(y)),u(x+176.f),u(y+101.f));
        draw(true);RestoreDC(dc,saved);
    }
    void picture(Gdiplus::Image* picture,int x,int y,int w,int h){
        if(!picture || !picture->GetHeight())return;
        float factor=std::min(float(w)/picture->GetWidth(),float(h)/picture->GetHeight());
        int iw=std::lround(factor*picture->GetWidth()*sc),ih=std::lround(factor*picture->GetHeight()*sc);
        Gdiplus::Graphics g(dc);
        g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.DrawImage(picture,(u(float(x+x+w))-iw)/2,(u(float(y+y+h))-ih)/2,iw,ih);
    }
    void shade(int w,int h){
        Gdiplus::Graphics g(dc);
        Gdiplus::SolidBrush layer(Gdiplus::Color(128,0,0,0));
        g.FillRectangle(&layer,0,0,u(float(w)),u(float(h)));
    }
    void switchControl(int x,int y,bool on) {
        fade(x,y,37,22,11,on?0x1387FF:tone(0xC5C7CD,0x4B4C52),on?0x0073ED:tone(0xD4D5D9,0x56575C));
        int dx=on?17:2;
        box(x+dx,y+3,18,18,on?0x0063D4:tone(0xA8ABB2,0x202126),9);
        box(x+dx,y+2,18,18,white,9);
    }
};
}

