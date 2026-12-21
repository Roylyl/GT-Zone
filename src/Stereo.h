#pragma once
#include <windows.h>

namespace stereo {
inline constexpr int eyeWidth=1920, height=1080, width=eyeWidth*2;
inline constexpr unsigned refreshHz=60;
inline constexpr unsigned effectiveHz(bool sbs,unsigned selected) noexcept {
    return sbs ? refreshHz : selected;
}
inline constexpr int minIpdMm=50, maxIpdMm=80, defaultIpdMm=64;

struct Config {
    bool sbs{};
    int ipdMm=defaultIpdMm;
    int eyeCount() const noexcept { return sbs ? 2 : 1; }
    int viewWidth(int pixels) const noexcept { return pixels/eyeCount(); }
    // Transform the world into head coordinates first, then translate by
    // the negative eye position on the head's local X axis (metres).
    float viewOffset(int eye) const noexcept {
        return sbs ? (eye==0 ? 1.f : -1.f)*float(ipdMm)*0.0005f : 0.f;
    }
};

inline bool fullSize(LONG w,LONG h) noexcept { return w==width && h==height; }

// A scaled desktop may have two different dimensions: the desktop pixels
// and the active video signal. Reject a known incompatible signal as well.
inline const wchar_t* modeError(bool sbs,const RECT& rect,UINT activeWidth=0,UINT activeHeight=0) noexcept {
    const bool desktop=fullSize(rect.right-rect.left,rect.bottom-rect.top);
    const bool signal=fullSize(activeWidth,activeHeight);
    if(sbs){
        if(!desktop || (activeWidth && activeHeight && !signal))
            return L"请将GT切至Full SBS，并在Windows中选择3840×1080。";
    }else if(desktop || signal){
        return L"请先将GT切回2D模式。";
    }
    return nullptr;
}
} // namespace stereo
