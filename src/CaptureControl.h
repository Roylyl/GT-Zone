#pragma once
#include <windows.h>
#include <shlobj.h>
#include <atomic>
#include <mutex>
#include <string>

namespace gt_capture {
inline std::wstring desktop(){
    PWSTR path=nullptr;
    if(FAILED(SHGetKnownFolderPath(FOLDERID_Desktop,KF_FLAG_DEFAULT,nullptr,&path)))return {};
    std::wstring dir(path);
    CoTaskMemFree(path);
    return dir;
}

class Control {
    friend class Pipeline;
    enum Mode {idle,record,closing};
    enum Shot {none,single,pair};
    // One atomic snapshot per hotkey. The screenshot preference is independent
    // of SBS video. Video eye 0 is the pair, 1 is left and 2 is right.
    struct Options {
        bool full{},audio{true};
        unsigned short height{2160},fps{60},eye{};
        static Options make(bool both,bool sound,unsigned h,unsigned rate,unsigned eye=0){
            return {both,sound,static_cast<unsigned short>(h==1080 || h==1440?h:2160),
                    static_cast<unsigned short>(rate==90 || rate==120?rate:60),
                    static_cast<unsigned short>(eye<=2?eye:0)};
        }
    };
    std::atomic<Mode> mode{idle};
    std::atomic<Shot> requested{none};
    std::atomic<Options> defaults{},recordOptions{};
    std::atomic_bool online{};
    std::atomic<ULONGLONG> started{},confirmed{};
    std::atomic<ULONGLONG> requestedAt{},startupMs{};
    std::atomic_bool direct{};
    std::atomic<HRESULT> lastError{};
    std::atomic<HRESULT> soundError{};
    std::atomic<unsigned> dropped{};
    std::atomic_bool cancelAudio{true};
    mutable std::mutex guard;
    std::wstring saved;
    void report(HRESULT hr,const std::wstring& file,bool shot){
        if(SUCCEEDED(hr)){
            std::lock_guard lock(guard);
            saved=file;
            if(shot)confirmed=GetTickCount64();
        }
        lastError=hr;
    }
public:
    bool available() const {return online.load();}
    bool directGpu() const {return direct.load();}
    ULONGLONG firstFrame() const {return started.load();}
    ULONGLONG preparationMs() const {return startupMs.load();}
    bool recording() const {return mode==record;}
    bool preparing() const {return recording() && !started.load();}
    bool finishing() const {return mode==closing;}
    int elapsedSeconds() const {
        const auto start=started.load(),now=GetTickCount64();
        return start && now>start?int((now-start)/1000):0;
    }
    HRESULT error() const {return lastError.load();}
    HRESULT audioError() const {return soundError.load();}
    unsigned skipped() const {return dropped.load();}
    std::wstring latest() const {std::lock_guard lock(guard);return saved;}
    bool screenshot(){return screenshot(defaults.load().full);}
    bool screenshot(bool both){
        std::lock_guard lock(guard);
        if(!online)return false;
        auto free=none;
        if(!requested.compare_exchange_strong(free,both?pair:single))return false;
        lastError=S_OK;
        return true;
    }
    bool toggle(){
        auto opt=defaults.load();
        return toggle(opt.full,opt.audio,opt.height,opt.fps,opt.eye);
    }
    bool toggle(bool both,bool audio,unsigned height=2160,unsigned fps=60,unsigned eye=0){
        std::lock_guard lock(guard);
        if(!online)return false;
        Mode old=record;
        if(mode.compare_exchange_strong(old,closing)){
            cancelAudio=true;
            return true;
        }
        if(old!=idle)return false;
        // A hotkey may arrive while the renderer is waiting for vblank
        // with the previous settings. Freeze this format until the file closes.
        recordOptions.store(Options::make(both,audio,height,fps,eye));
        lastError=S_OK;
        soundError=S_OK;dropped=0;cancelAudio=false;
        started=0;requestedAt=GetTickCount64();
        startupMs=0;direct=false;
        return mode.compare_exchange_strong(old,record);
    }
};
} // namespace gt_capture
