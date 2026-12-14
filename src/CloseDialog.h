#pragma once
#include <algorithm>
#include <commctrl.h>
#include <dwmapi.h>
#include "Canvas.h"

namespace close_dialog {
constexpr int minimizeId=101, exitId=102, rememberId=103;
constexpr int width=386, height=148, rememberWidth=136;
inline std::wstring buttonLabel(int id){
    if(id==rememberId)return i18n::tr(L"不再提示");
    if(id==minimizeId)return i18n::tr(L"最小化");
    return i18n::tr(L"完全退出");
}
struct State {
    bool running{},remember{};
    float scale=1;
    int px(int v) const {return int(std::lround(v*scale));}
    void layout(HWND dlg,RECT area,bool center){
        RECT r{0,0,px(width),px(height)};
        AdjustWindowRectExForDpi(&r,DWORD(GetWindowLongPtrW(dlg,GWL_STYLE)),FALSE,
            DWORD(GetWindowLongPtrW(dlg,GWL_EXSTYLE)),UINT(scale*96+.5f));
        int w=r.right-r.left,h=r.bottom-r.top;
        int x=center?(area.left+area.right-w)/2:area.left;
        int y=center?(area.top+area.bottom-h)/2:area.top;
        MONITORINFO mi{sizeof(mi)};
        if(GetMonitorInfoW(MonitorFromRect(&area,MONITOR_DEFAULTTONEAREST),&mi)){
            auto& a=mi.rcWork;
            x=std::max<int>(a.left,std::min<int>(x,a.right-w));
            y=std::max<int>(a.top,std::min<int>(y,a.bottom-h));
        }
        SetWindowPos(dlg,nullptr,x,y,w,h,SWP_NOZORDER|SWP_NOACTIVATE);
        for(int id:{rememberId,minimizeId,exitId}){
            int left=id==rememberId?20:id==minimizeId?166:270;
            MoveWindow(GetDlgItem(dlg,id),px(left),px(98),px(id==rememberId?rememberWidth:96),px(34),TRUE);
        }
    }
    void paint(HDC dc) const {
        using namespace theme;
        Canvas c(dc,scale);
        c.box(0,0,width,height,bg);
        c.box(0,0,width,82,cardColor);
        c.box(0,82,width,1,border);
        c.icon(20,19,44);
        c.label(78,14,width-90,27,L"关闭控制台？",17,ink,600);
        c.label(78,41,width-90,25,running?
                L"最小化后，空间桌面会继续运行。":
                L"最小化后，可从任务栏托盘重新打开。",13,dim);
    }
    void drawButton(HWND h,HDC dc,int id,bool focused,bool down) const {
        using namespace theme;
        Canvas c(dc,scale);
        c.box(0,0,id==rememberId?rememberWidth:96,34,bg);
        if(id==rememberId){
            bool checked=SendMessageW(h,BM_GETCHECK,0,0)==BST_CHECKED;
            c.box(2,9,16,16,checked?0x087BF3:focused?teal:dim,4);
            if(checked)c.symbol(Canvas::Check,3,10,14,white);
            else c.box(3,10,14,14,down?light:cardColor,3);
            c.label(25,0,rememberWidth-25,34,buttonLabel(id),13,ink);
            if(focused){RECT r=c.rect(0,5,i18n::english()?rememberWidth-1:87,24);DrawFocusRect(dc,&r);}
            return;
        }
        const bool primary=id==minimizeId;
        if(focused)c.box(0,0,96,34,teal,9);
        const int pad=focused?2:1;
        if(primary)c.fade(pad,pad,96-2*pad,34-2*pad,7,
            down?0x0066D4:0x188BFF,down?0x005ABD:0x0673E9);
        else {
            if(!focused)c.box(1,1,94,32,border,8);
            c.box(2,2,92,30,down?light:cardColor,7);
        }
        c.label(0,0,96,34,buttonLabel(id),13,primary?white:ink,500,DT_CENTER);
    }
};

// Retain native auto-check, keyboard and accessibility semantics.
inline LRESULT CALLBACK checkBox(HWND h,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR ref){
    auto& state=*reinterpret_cast<State*>(ref);
    if(msg==WM_ERASEBKGND)return TRUE;
    if(msg==WM_PAINT || msg==WM_PRINTCLIENT){
        PAINTSTRUCT ps{};
        HDC dc=msg==WM_PAINT?BeginPaint(h,&ps):reinterpret_cast<HDC>(w);
        state.drawButton(h,dc,rememberId,GetFocus()==h,(SendMessageW(h,BM_GETSTATE,0,0)&BST_PUSHED)!=0);
        if(msg==WM_PAINT)EndPaint(h,&ps);
        return 0;
    }
    auto result=DefSubclassProc(h,msg,w,l);
    if(msg==BM_SETCHECK || msg==WM_SETFOCUS || msg==WM_KILLFOCUS || msg==BM_SETSTATE)
        InvalidateRect(h,nullptr,FALSE);
    return result;
}
inline void applyTheme(HWND dlg){
    BOOL dark=theme::dark;
    DwmSetWindowAttribute(dlg,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof(dark));
    RedrawWindow(dlg,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
inline INT_PTR CALLBACK procedure(HWND dlg,UINT msg,WPARAM w,LPARAM l){
    auto state=reinterpret_cast<State*>(GetWindowLongPtrW(dlg,DWLP_USER));
    if(msg==WM_INITDIALOG){
        state=reinterpret_cast<State*>(l);
        SetWindowLongPtrW(dlg,DWLP_USER,l);
        SetWindowTextW(dlg,consoleTitle().c_str());
        auto add=[&](int id,DWORD style){
            return CreateWindowExW(0,L"BUTTON",buttonLabel(id).c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|style,0,0,0,0,
                dlg,reinterpret_cast<HMENU>(INT_PTR(id)),GetModuleHandleW(nullptr),nullptr);
        };
        auto mini=add(minimizeId,BS_OWNERDRAW);
        auto exit=add(exitId,BS_OWNERDRAW);
        auto check=add(rememberId,BS_AUTOCHECKBOX);
        if(!mini || !exit || !check){EndDialog(dlg,IDCANCEL);return TRUE;}
        SetWindowSubclass(check,checkBox,1,reinterpret_cast<DWORD_PTR>(state));
        RECT parent{};auto owner=GetWindow(dlg,GW_OWNER);
        GetWindowRect(owner,&parent);
        state->scale=GetDpiForWindow(owner)/96.f;
        state->layout(dlg,parent,true);
        applyTheme(dlg);
        SetFocus(mini);
        return FALSE;
    }
    if(!state)return FALSE;
    switch(msg){
    case WM_ERASEBKGND:return TRUE;
    case WM_SETTINGCHANGE:case WM_THEMECHANGED:applyTheme(dlg);return TRUE;
    case WM_DPICHANGED:
        state->scale=HIWORD(w)/96.f;
        state->layout(dlg,*reinterpret_cast<RECT*>(l),false);return TRUE;
    case WM_PAINT:{
        PAINTSTRUCT ps{};auto dc=BeginPaint(dlg,&ps);
        state->paint(dc);EndPaint(dlg,&ps);return TRUE;
    }
    case WM_DRAWITEM:{
        auto& item=*reinterpret_cast<DRAWITEMSTRUCT*>(l);
        if(item.CtlType!=ODT_BUTTON)return FALSE;
        state->drawButton(item.hwndItem,item.hDC,item.CtlID,
            (item.itemState&(ODS_FOCUS|ODS_NOFOCUSRECT))==ODS_FOCUS,(item.itemState&ODS_SELECTED)!=0);
        return TRUE;
    }
    case WM_CLOSE:EndDialog(dlg,IDCANCEL);return TRUE;
    case WM_COMMAND:{
        int id=LOWORD(w);
        if(id==IDCANCEL){EndDialog(dlg,IDCANCEL);return TRUE;}
        if(id==IDOK)id=GetFocus()==GetDlgItem(dlg,exitId)?exitId:minimizeId;
        if(id==minimizeId || id==exitId){
            state->remember=IsDlgButtonChecked(dlg,rememberId)==BST_CHECKED;
            EndDialog(dlg,id);return TRUE;
        }
        break;
    }
    }
    return FALSE;
}
} // namespace close_dialog

inline CloseAction askClose(HWND owner,HINSTANCE module,bool running,bool& remember){
    struct alignas(DWORD) Template {DLGTEMPLATE header;WORD menu,windowClass,title;} layout{};
    layout.header.style=WS_POPUP|WS_CAPTION|WS_SYSMENU|DS_MODALFRAME|WS_CLIPCHILDREN;
    close_dialog::State state{running};
    auto result=DialogBoxIndirectParamW(module,&layout.header,owner,close_dialog::procedure,reinterpret_cast<LPARAM>(&state));
    remember=state.remember;
    if(result==close_dialog::minimizeId)return CloseAction::Minimize;
    if(result==close_dialog::exitId)return CloseAction::Exit;
    return CloseAction::Ask;
}
