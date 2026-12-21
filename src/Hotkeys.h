#pragma once
#include <windows.h>
#include "Journal.h"

// RegisterHotKey is preferred. Only handle a chord directly when another
// app already owns it. Do not change any other program's configuration.
class Hotkeys {
    static constexpr UINT keys[]={0,'R','P','Q','A','S'};
    inline static HWND owner{};
    inline static bool busy[6]{},held[6]{};
    bool capturing{},baseReady{},captureReady{true};
    HHOOK fallback{};
    static LRESULT CALLBACK onKey(int code,WPARAM msg,LPARAM data){
        if(code==HC_ACTION){
            auto key=reinterpret_cast<const KBDLLHOOKSTRUCT*>(data)->vkCode;
            for(int i=1;i<=5;++i){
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
    bool bindRange(int first,int last,Journal& log){
        bool ok=true;
        for(int i=first;i<=last;++i){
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
    static void unbind(int first,int last){
        for(int i=first;i<=last;++i){
            if(!busy[i])UnregisterHotKey(owner,i);
            busy[i]=held[i]=false;
        }
    }
public:
    // Called by the UI timer. Keep all chords free until rendering is live.
    bool update(HWND h,bool live,bool enable,Journal& log){
        if(!live){release();return true;}
        if(!owner){
            owner=h;
            baseReady=bindRange(1,3,log);
        }
        if(enable==capturing)return baseReady && captureReady;
        capturing=enable;
        if(enable){
            captureReady=bindRange(4,5,log);
            return baseReady && captureReady;
        }
        unbind(4,5);
        captureReady=true;
        if(fallback && !busy[1] && !busy[2] && !busy[3]){
            UnhookWindowsHookEx(fallback);fallback=nullptr;
        }
        return baseReady;
    }
    void release(){
        if(!owner)return;
        if(fallback){UnhookWindowsHookEx(fallback);fallback=nullptr;}
        unbind(1,capturing?5:3);
        capturing=false;
        captureReady=true;
        owner=nullptr;
    }
};
