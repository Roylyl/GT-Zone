#pragma once
#include <windows.h>
#include "Journal.h"

// RegisterHotKey is preferred. Only handle a chord directly when another
// app already owns it. Do not change any other program's configuration.
class Hotkeys {
    static constexpr UINT keys[]={0,'R','P','Q'};
    inline static HWND owner{};
    inline static bool busy[4]{},held[4]{};
    HHOOK fallback{};
    static LRESULT CALLBACK onKey(int code,WPARAM msg,LPARAM data){
        if(code==HC_ACTION){
            auto key=reinterpret_cast<const KBDLLHOOKSTRUCT*>(data)->vkCode;
            for(int i=1;i<=3;++i){
                if(!busy[i] || key!=keys[i])continue;
                if(msg==WM_KEYUP || msg==WM_SYSKEYUP){
                    if(!held[i])break;
                    held[i]=false;return 1;
                }
                if(held[i])return 1;
                auto down=[](int k){return GetAsyncKeyState(k)<0;};
                if(!down(VK_CONTROL) || !down(VK_MENU) || down(VK_SHIFT) || down(VK_LWIN) || down(VK_RWIN))break;
                if(PostMessageW(owner,WM_HOTKEY,i,MAKELPARAM(MOD_CONTROL|MOD_ALT,key))){
                    held[i]=true;return 1;
                }
            }
        }
        return CallNextHookEx(nullptr,code,msg,data);
    }
public:
    bool bind(HWND h,Journal& log){
        owner=h;
        bool ok=true;
        for(int i=1;i<=3;++i){
            if(RegisterHotKey(owner,i,MOD_CONTROL|MOD_ALT|MOD_NOREPEAT,keys[i]))continue;
            auto error=GetLastError();
            if(error==ERROR_HOTKEY_ALREADY_REGISTERED){
                if(!fallback)fallback=SetWindowsHookExW(WH_KEYBOARD_LL,onKey,GetModuleHandleW(nullptr),0);
                if(fallback){
                    busy[i]=true;
                    log.event("shortcut",std::format(L"Ctrl+Alt+{}已被占用，启用兼容模式",wchar_t(keys[i])));
                    continue;
                }
                error=GetLastError();
            }
            ok=false;
            log.event("error",std::format(L"Ctrl+Alt+{}不可用（{}）",wchar_t(keys[i]),error));
        }
        return ok;
    }
    void release(){
        if(fallback){UnhookWindowsHookEx(fallback);fallback=nullptr;}
        for(int i=1;i<=3;++i){
            if(!busy[i])UnregisterHotKey(owner,i);
            busy[i]=held[i]=false;
        }
        owner=nullptr;
    }
};
