#pragma once
#include <windows.h>
#include <shellapi.h>
#include <commctrl.h>
#include "Popup.h"
#include "AppLocale.h"

inline std::wstring consoleTitle(){return i18n::tr(L"GT-Zone控制台");}
enum class CloseAction { Ask, Minimize, Exit };
#include "CloseDialog.h"

class Tray {
    NOTIFYICONDATAW data{sizeof(data)};
    bool version4{},added{};
public:
    enum Command { None, Open, Exit };
    static constexpr UINT callback=WM_APP+27, retry=13;
    const UINT taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
    void add(HWND owner){
        data.hWnd=owner;
        data.uID=1;
        data.uFlags=NIF_ICON|NIF_TIP|NIF_MESSAGE|NIF_SHOWTIP;
        data.uCallbackMessage=callback;
        data.hIcon=reinterpret_cast<HICON>(GetClassLongPtrW(owner,GCLP_HICON));
        wcscpy_s(data.szTip,consoleTitle().c_str());
        added=Shell_NotifyIconW(NIM_ADD,&data) || Shell_NotifyIconW(NIM_MODIFY,&data);
        if(!added){SetTimer(owner,retry,2000,nullptr);return;}
        KillTimer(owner,retry);
        data.uVersion=NOTIFYICON_VERSION_4;
        version4=Shell_NotifyIconW(NIM_SETVERSION,&data)!=FALSE;
    }
    void refreshText(){
        wcscpy_s(data.szTip,consoleTitle().c_str());
        if(!added)return;
        auto tip=data;
        tip.uFlags=NIF_TIP|NIF_SHOWTIP;
        if(!Shell_NotifyIconW(NIM_MODIFY,&tip))add(data.hWnd);
    }
    void remove(){
        KillTimer(data.hWnd,retry);
        if(added)Shell_NotifyIconW(NIM_DELETE,&data);
        added=false;
    }
    Command command(WPARAM w,LPARAM l)const{
        UINT event=LOWORD(l);
        if(event==NIN_SELECT || event==NIN_KEYSELECT || event==WM_LBUTTONDBLCLK ||
           (!version4 && event==WM_LBUTTONUP))return Open;
        if(event!=(version4?WM_CONTEXTMENU:WM_RBUTTONUP))return None;
        POINT pos{GET_X_LPARAM(w),GET_Y_LPARAM(w)};
        if(!version4 || (pos.x==-1 && pos.y==-1))GetCursorPos(&pos);
        theme::Popup menu({L"打开GT-Zone控制台",L"退出GT-Zone控制台"},-1,-1,GetDpiForWindow(data.hWnd)/96.f);
        SetForegroundWindow(data.hWnd);
        int result=menu.show(data.hWnd,pos);
        PostMessageW(data.hWnd,WM_NULL,0,0);
        return Command(result);
    }
};
