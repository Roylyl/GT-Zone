#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#pragma comment(lib,"comdlg32.lib")
#include <shellapi.h>
#include <dwmapi.h>
#include <cstring>
#include <cwchar>
#include <cstdarg>
#include <algorithm>
#include "Session.h"
#include "Calibration.h"
#include "Canvas.h"
#include "Journal.h"
#include "Hotkeys.h"
#include "Layout.h"
#include "WindowRouter.h"
#include "Tray.h"
#include "Donation.h"
#include "UpdateCheck.h"
#include "DriverControl.h"
#ifdef GT_ZONE_WINUI
#include "WinUIHost.h"
#include <shcore.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Microsoft.UI.Xaml.Media.Imaging.h>
#include <winrt/Microsoft.UI.Xaml.Input.h>
#include <winrt/Microsoft.UI.Input.h>
#endif

namespace {
using namespace theme;
constexpr int W=968,H=724;
constexpr const wchar_t* consolePages[]={L"空间桌面",L"显示排列",L"头部追踪",L"实时诊断",L"录制",L"设置",L"关于",L"捐赠"};
constexpr wchar_t mainClass[]=L"GT-Zone.Console",viewClass[]=L"GT-Zone.View";
constexpr UINT refresh=11,showConsole=WM_APP+25,exitConsole=WM_APP+26;
constexpr int axisId=21,exportId=22,centerId=23,startId=24,outId=26,twoId=27,
    logId=28,fovId=29,flipId=31,resId=40,sideId=41,wideId=42,highId=43,yawId=44,pitchId=45,widthId=46,distId=47,refreshId=48;
constexpr int ipdId=94,modeId=95,curveId=97,widthSliderId=98,distSliderId=99,maxCurve=180;
constexpr int checkDriverId=807,repairDriverId=808;
constexpr int minPlaneCm=20,maxPlaneCm=5000;
constexpr double planeStep=.5;
constexpr unsigned refreshRates[]={60,90,120};
const vector<wstring> recordingSizes={L"1080p · 1920×1080",L"2K · 2560×1440",L"4K · 3840×2160"};
const vector<wstring> recordingRates={L"60fps",L"90fps",L"120fps"};
const vector<wstring> recordingEyes={L"双眼",L"左眼",L"右眼"};
const vector<wstring> screenshotViews={L"左眼 · 1920×1080",L"双眼 · 3840×1080"};
const vector<wstring> outputLabels={L"GT全屏",L"GT全屏及实屏预览"};
const vector<wstring> cleanupLabels={L"关闭",L"智能（256MiB）",L"每次停止后"};
const vector<wstring> closeLabels={L"每次询问",L"最小化",L"完全退出"};
const vector<wstring> languageLabels={L"跟随系统",L"简体中文",L"繁體中文",L"English"};
constexpr int themeId=10, languageId=13,updateId=14,releaseId=15,autoUpdateId=16,
    homeId=17,licenseId=18,paypalId=19,codeId=34,dismissId=37;
constexpr wchar_t releasesUrl[]=L"https://github.com/Roylyl/GT-Zone/releases";
constexpr wchar_t homepageUrl[]=L"https://github.com/Roylyl/GT-Zone";
constexpr const wchar_t* paymentNames[]={L"微信支付",L"支付宝",L"AlipayHK"};
const vector<wstring> sides={L"向右扩展",L"向左扩展",L"向上扩展",L"向下扩展"};
const vector<wstring> orders={L"偏航 · 俯仰 · 侧倾",L"偏航 · 侧倾 · 俯仰",L"俯仰 · 偏航 · 侧倾",L"俯仰 · 侧倾 · 偏航",L"侧倾 · 偏航 · 俯仰",L"侧倾 · 俯仰 · 偏航"};
constexpr int presets[][2]={{1920,1080},{2560,1440},{3840,2160}};
wstring fmt(const wchar_t* format,...){
    wchar_t buf[512];va_list args;va_start(args,format);
    auto localized=i18n::tr(format);
    _vsnwprintf_s(buf,_TRUNCATE,localized.c_str(),args);va_end(args);return buf;
}
struct Hit {int id;RECT rect;wstring value;bool edit;};
struct Console;
#ifdef GT_ZONE_WINUI
static bool beginNative(Console&);
static void tickNative(Console&);
static void resizeNative();
static void focusNative();
static void endNative();
#endif
struct Console {
    bool nativeActive{};
    HWND main{},view{},mirror{},editor{};
    HFONT editFont{};
    HINSTANCE module=GetModuleHandleW(nullptr);
    float scale=1;
    Settings cfg;
    TrackingOptions tracking{.responsive=true,.guardBias=true};
    int trackingPage{},diagPage{};
    static constexpr int fullSbsCaptureId=805,recordAudioId=806;
    static constexpr int recordingSizeId=809,recordingRateId=810,recordingEyeId=811;
    wstring profilePath,profileKey;
    unsigned activeGeneration{};
    enum Control { Response=200, Axes, Wizard, Overview, Timing,
        ReadOff,ReadLow,ReadMedium,ReadHigh,ReadMax, Hold, Predict, Refine, Late, Magnetic, Responsive, GuardBias,
        BiasOn, MountOn, CalStart, CalWear, CalCancel, CalSave, CalReset, CalMag, CalFinish, CalSkip };
    void trackAction(int id){
        auto command=[&](CalAction a){session.imu.calibrate(a);};
        if(id>=Response && id<=Wizard){
            trackingPage=id-Response;
            if(id!=Wizard)command(CalAction::Cancel);
            return;
        }
        if(id==Overview || id==Timing){diagPage=id-Overview;return;}
        if(id>=ReadOff && id<=ReadMax)tracking.reading=id-ReadOff;
        else if(id==Hold)tracking.disableHold=!tracking.disableHold;
        else if(id==Predict)tracking.adaptivePrediction=!tracking.adaptivePrediction;
        else if(id==Refine)tracking.refineBias=!tracking.refineBias;
        else if(id==Late)cfg.latePose=!cfg.latePose;
        else if(id==Responsive)tracking.responsive=!tracking.responsive;
        else if(id==GuardBias)tracking.guardBias=!tracking.guardBias;
        else if(id==Magnetic && tracking.field.valid())tracking.magnetic=!tracking.magnetic;
        else if(id==BiasOn)tracking.savedBias=!tracking.savedBias;
        else if(id==MountOn){tracking.savedMount=!tracking.savedMount;recenter();}
        else if(id==CalStart)command(CalAction::Start);
        else if(id==CalWear)command(CalAction::Wear);
        else if(id==CalCancel)command(CalAction::Cancel);
        else if(id==CalMag)command(CalAction::Magnet);
        else if(id==CalFinish)command(CalAction::Fit);
        else if(id==CalSkip)command(CalAction::Skip);
        else if(id==CalSave){
            auto latest=session.imu.sample();
            if(!latest.liveGT() || latest.generation!=activeGeneration || latest.deviceKey!=profileKey ||
               latest.calibration.step!=CalStep::Review)return;
            if(!calibration::save(profilePath,profileKey,latest.calibration.draft)){
                message=L"校准保存失败";return;
            }
            static_cast<SensorProfile&>(tracking)=latest.calibration.draft;
            tracking.savedBias=tracking.savedMount=true;
            tracking.magnetic=false;
            command(CalAction::Cancel);
            recenter();
            journal.event("calibration",L"校准已保存");
        }else if(id==CalReset){
            if(MessageBoxW(main,i18n::tr(L"清除已保存的传感器校准？").c_str(),L"GT-Zone",
               MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES)return;
            if(!DeleteFileW(profilePath.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND){
                message=L"无法清除校准";return;
            }
            static_cast<SensorProfile&>(tracking)={};
            tracking.savedBias=tracking.savedMount=tracking.magnetic=false;
            command(CalAction::Cancel);recenter();
            journal.event("calibration",L"已恢复默认校准");
        }
        session.imu.configure(tracking,profileKey);
        if(id<=MountOn || id==CalSave || id==CalReset)persist(true);
    }
    Session session;
    Journal journal;
    Hotkeys hotkeys;
    wstring lastCapture;
    ULONGLONG lastRecording{};
    HRESULT lastCaptureError{};
    void logCapture(){
        auto& capture=session.capture;
        const auto first=capture.firstFrame();
        if(first && first!=lastRecording){
            lastRecording=first;
            journal.event("capture",fmt(L"开始录屏 · %s · 准备%llums",
                capture.directGpu()?L"GPU NV12":L"NV12",capture.preparationMs()));
        }
        auto file=session.capture.latest();
        if(file!=lastCapture){
            lastCapture=std::move(file);
            journal.event("capture",L"已保存 "+lastCapture.substr(lastCapture.find_last_of(L"\\/")+1));
            if(lastCapture.ends_with(L".mp4")){
                journal.event("capture",fmt(L"录制丢帧%u",capture.skipped()));
                if(FAILED(capture.audioError()))journal.event("capture",fmt(L"系统声音不可用 0x%08X",unsigned(capture.audioError())));
            }
        }
        auto error=session.capture.error();
        if(FAILED(error) && error!=lastCaptureError)journal.event("capture",fmt(L"录制失败 0x%08X",unsigned(error)));
        lastCaptureError=error;
    }
    static constexpr int shotId=801,recordId=802,picturesId=803;
    void captureAction(int id){
        if(id==picturesId){
            auto path=gt_capture::desktop();
            if(!path.empty())ShellExecuteW(main,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
            return;
        }
        if(!running || !diag.live || stopping)return;
        auto& capture=session.capture;
        if(id==shotId && capture.screenshot(cfg.fullSbsCapture))journal.event("capture",L"请求截屏");
        if(id==recordId && capture.toggle(cfg.sbs,cfg.recordAudio,videoHeight(),videoFps(),cfg.sbs?cfg.recordingEye:0u))
            journal.event("capture",capture.recording()?
                fmt(L"准备录屏 · %s · %s · %ufps",cfg.sbs?recordingEyes[cfg.recordingEye].c_str():L"2D",
                    videoSizeLabel().c_str(),videoFps()):wstring(L"结束录屏"));
        invalidate();
    }
    WindowRouter router;
    WindowRouter::Startup startupWindows;
    Tray tray;
    Appearance appearance=Appearance::System;
    i18n::Language language=i18n::Language::System;
    DonationCode codes[3],expanded[3];
    int zoom=-1;
    UpdateCheck update;
    DriverControl driver;
    wstring driverNote;
    void pollDriver(){
        DWORD code{};
        bool repaired{};
        if(!driver.poll(code,repaired))return;
        if(repaired)driverNote=DriverControl::resultText(code);
        journal.event("driver",fmt(L"%s · %s · %lu",repaired?L"repair":L"check",driver.label().c_str(),code));
        invalidate();
    }
    bool autoUpdates=true;
    gt_updates::Schedule updateSchedule;
    CloseAction closeAction=CloseAction::Ask;
    bool minimizedToTray{},askingClose{},quitAfterPrompt{};
    bool autoMove=true;
    ULONGLONG windowNoticeUntil{};
    wstring windowNotice;
    ULONGLONG exportedUntil{};
    Destination dest;
    vector<Hit> hits;
    int hover{},editing{};
    bool running{},stopping{},exiting{},hasGT{},hasDesktop{},warnFollow{},mapped{true},ending{};
    unsigned modeEvents{};
    ULONGLONG nextSample{},nextDisplayRetry{};
    wstring gtNote=L"GT未连接",message,ini,lastDevice,lastNote;
    ImuSample sample;
    pose::Angles angles;
    Diagnostics diag;
    int page{},selected{},moving=-1,slider{};
    float diagramScale=1;
    POINT origin{},mouse{};
    vector<RECT> physical;
    RECT gtRect{};
    UINT gtSignalWidth{},gtSignalHeight{};
    vector<DisplayRequest> layoutDraft;
    bool waiting{},collapsed{};
    const static int applyId=84,resetId=85,linkId=86,recoverId=87,autoMoveId=88,closeActionId=89,priorityId=92,cleanupId=93,cursorId=96;
    void invalidate(){InvalidateRect(main,nullptr,FALSE);}
    void applyAppearance(){
        theme::apply(appearance);
        BOOL enabled=theme::dark;
        for(auto hwnd:{main,mirror}){
            if(hwnd)DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&enabled,sizeof(enabled));
        }
        if(editor)InvalidateRect(editor,nullptr,TRUE);
        invalidate();
    }
    void applyLanguage(){
        i18n::set(language);
        SetWindowTextW(main,consoleTitle().c_str());
        tray.refreshText();
        invalidate();
    }
    void checkAutomatically(ULONGLONG now){
        if(updateSchedule.due(now,autoUpdates))update.start();
    }
    void openLink(const wstring& url){
        if((INT_PTR)ShellExecuteW(main,L"open",url.c_str(),nullptr,nullptr,SW_SHOWNORMAL)<=32)
            message=L"无法打开链接";
    }
    void openLicense(){
        wchar_t module[MAX_PATH]{},system[MAX_PATH]{};
        auto n=GetModuleFileNameW(nullptr,module,MAX_PATH);
        auto m=GetSystemDirectoryW(system,MAX_PATH);
        if(n && n<MAX_PATH && m && m<MAX_PATH){
            wstring file(module,n);
            file.resize(file.find_last_of(L'\\')+1);
            file+=L"LICENSE";
            if(GetFileAttributesW(file.c_str())!=INVALID_FILE_ATTRIBUTES &&
               (INT_PTR)ShellExecuteW(main,L"open",(wstring(system)+L"\\notepad.exe").c_str(),
                   (L"\""+file+L"\"").c_str(),nullptr,SW_SHOWNORMAL)>32)return;
        }
        openLink(L"https://github.com/Roylyl/GT-Zone/blob/V2.0.0/LICENSE");
    }
    void refreshTopology(){
        topology::Snapshot s;
        bool read=s.read();
        hasGT=read && s.gt() && !s.mirrored();
        hasDesktop=read && s.desktop();
        if(read && !hasDesktop && !running)cfg.output=OutputMode::GT;
        if(!running){
            gtRect=hasGT?s.gt()->rect:RECT{};
            gtSignalWidth=hasGT?s.gt()->signalWidth:0;
            gtSignalHeight=hasGT?s.gt()->signalHeight:0;
            physical.clear();
            for(auto& o:s.outputs)if(o.monitor && std::none_of(physical.begin(),physical.end(),[&](auto& a){return EqualRect(&a,&o.rect);}))physical.push_back(o.rect);
        }
        gtNote=L"GT未连接";
        if(auto p=s.gt())gtNote=fmt(L"GT · %ld×%ld · %uHz",p->rect.right-p->rect.left,p->rect.bottom-p->rect.top,p->hz);
        if(s.mirrored())gtNote=L"GT处于复制模式";
    }
    void change(){
        session.imu.setTuning(cfg.prediction,cfg.stability);
        if(running)session.update(cfg);
        invalidate();
    }
    void selectMode(bool sbs){
        if(running || cfg.sbs==sbs)return;
        cfg.sbs=sbs;
        persist(true);
    }
    void setIpd(int mm){
        if(!running && cfg.sbs)cfg.ipdMm=std::clamp(mm,stereo::minIpdMm,stereo::maxIpdMm);
    }
    static wstring curveLabel(int degrees){
        return degrees?fmt(L"%d°",degrees):wstring(L"平面");
    }
    void setCurve(int index,int degrees){
        if(index<0 || index>=cfg.count())return;
        auto& curve=cfg.plane[index].curve;
        const float next=float(std::clamp(degrees,0,maxCurve));
        if(curve==next)return;
        curve=next;
        change();
    }
    static double snapMeters(double meters){
        // Keep the original 20 cm endpoint without shifting every half-metre tick.
        constexpr double minimum=minPlaneCm/100.;
        if(meters<(minimum+planeStep)/2)return minimum;
        return std::min(maxPlaneCm/100.,std::round(meters/planeStep)*planeStep);
    }
    void setPlaneSize(int index,int fieldId,double meters){
        if(index<0 || index>=cfg.count())return;
        const auto& p=cfg.plane[index];
        if((fieldId==widthId?p.width:p.distance)!=float(meters))setValue(fieldId+index*10,meters);
    }
    const wchar_t* modeIssue()const{
        return hasGT?stereo::modeError(cfg.sbs,gtRect,gtSignalWidth,gtSignalHeight):nullptr;
    }
    const wchar_t* modeHint()const{
        if(running)return nullptr;
        if(hasGT)return modeIssue();
        if(cfg.sbs)return L"请将GT切至Full SBS（3840×1080）。每眼1920×1080，3D输出60Hz。";
        return nullptr;
    }
    void persist(bool save) {
        if(ini.empty())return;
        auto field=[&](wstring name,int value,int lo,int hi){
            if(save){WritePrivateProfileStringW(L"GT-Zone",name.c_str(),std::to_wstring(value).c_str(),ini.c_str());return value;}
            auto read=(int)GetPrivateProfileIntW(L"GT-Zone",name.c_str(),value,ini.c_str());
            return std::clamp(read,lo,hi);
        };
        cfg.number=field(L"screens",cfg.number,1,4);
        // The former preview-only value (1) must never start a session.
        cfg.output=field(L"output",cfg.output==OutputMode::Both?2:0,0,2)==2?OutputMode::Both:OutputMode::GT;
        cfg.sbs=field(L"sbs",cfg.sbs,0,1)!=0;
        cfg.fullSbsCapture=field(L"fullSbsCapture",cfg.fullSbsCapture,0,1)!=0;
        cfg.recordAudio=field(L"recordAudio",cfg.recordAudio,0,1)!=0;
        // Mono settings are shared by 2D and either eye. Full-SBS never overwrites them.
        auto eye=field(L"recordingEye",cfg.recordingEye,0,1000);
        cfg.recordingEye=eye<=2?eye:0;
        auto height=field(L"recordingHeight",cfg.recordingHeight,0,8192);
        auto fps=field(L"recordingFps",cfg.recordingFps,0,1000);
        cfg.recordingHeight=(height==1080 || height==1440)?height:2160;
        cfg.recordingFps=(fps==90 || fps==120)?fps:60;
        cfg.ipdMm=field(L"ipdMm",cfg.ipdMm,stereo::minIpdMm,stereo::maxIpdMm);
        closeAction=CloseAction(field(L"closeAction",int(closeAction),0,2));
        appearance=Appearance(field(L"appearance",int(appearance),0,2));
        language=i18n::Language(field(L"language",int(language),0,3));
        autoUpdates=field(L"autoUpdates",autoUpdates,0,1)!=0;
        cfg.linkSpace=field(L"linkSpace",cfg.linkSpace,0,1)!=0;
        autoMove=field(L"moveGTWindows",autoMove,0,1)!=0;
        cfg.prediction=field(L"prediction",cfg.prediction,0,15);
        tracking.responsive=field(L"responsive",tracking.responsive,0,1)!=0;
        tracking.guardBias=field(L"guardBias",tracking.guardBias,0,1)!=0;
        tracking.reading=field(L"reading",tracking.reading,0,4);
        tracking.disableHold=field(L"disableHold",tracking.disableHold,0,1)!=0;
        tracking.adaptivePrediction=field(L"adaptivePrediction",tracking.adaptivePrediction,0,1)!=0;
        tracking.refineBias=field(L"refineBias",tracking.refineBias,0,1)!=0;
        tracking.magnetic=field(L"magnetic",tracking.magnetic,0,1)!=0;
        tracking.savedBias=field(L"savedBias",tracking.savedBias,0,1)!=0;
        tracking.savedMount=field(L"savedMount",tracking.savedMount,0,1)!=0;
        cfg.driverCleanup=field(L"driverCleanup",cfg.driverCleanup,0,2);
        cfg.prioritizeGT=field(L"prioritizeGT",cfg.prioritizeGT,0,1)!=0;
        cfg.fastCursor=field(L"fastCursor",cfg.fastCursor,0,1)!=0;
        cfg.latePose=field(L"latePose",cfg.latePose,0,1)!=0;
        cfg.stability=field(L"stability",cfg.stability,0,100);
        cfg.fov=field(L"fov",int(roundf(cfg.fov*10)),200,1200)/10.f;
        cfg.axes.order=field(L"order",cfg.axes.order,0,5);
        for(int i=0;i<3;++i)cfg.axes.reverse[i]=field(fmt(L"reverse%d",i),cfg.axes.reverse[i],0,1)!=0;
        for(int i=0;i<4;++i){
            const wstring key(1,wchar_t('A'+i));
            auto& d=cfg.mode[i];auto& p=cfg.plane[i];
            d.width=field(key+L"PixelsX",d.width,320,8192);d.height=field(key+L"PixelsY",d.height,200,8192);
            int hz=field(key+L"RefreshHz",d.hz,60,120);
            d.hz=hz==60||hz==90?hz:120;
            d.side=DisplaySide(field(key+L"Side",int(d.side),0,3));
            d.positioned=field(key+L"Placed",d.positioned,0,1)!=0;
            d.left=field(key+L"Left",d.left,-32768,32768);
            d.top=field(key+L"Top",d.top,-32768,32768);
            p.yaw=field(key+L"Yaw",int(roundf(p.yaw*10)),-1800,1800)/10.f;
            p.pitch=field(key+L"Pitch",int(roundf(p.pitch*10)),-850,850)/10.f;
            p.width=field(key+L"Width",int(roundf(p.width*100)),minPlaneCm,maxPlaneCm)/100.f;
            p.distance=field(key+L"Distance",int(roundf(p.distance*100)),minPlaneCm,maxPlaneCm)/100.f;
            p.curve=float(field(key+L"Curve",int(roundf(p.curve)),0,maxCurve));
        }
    }
    void button(Canvas& c,int id,int x,int y,int w,int h,const wstring& text,Color bgColor=light,
        Color textColor=ink,bool enabled=true,bool field=false,bool drop=false,int size=14) {
        bool over=enabled && hover==id;
        if(enabled) hits.push_back({id,c.rect(x,y,w,h),text,field});
        if(!enabled){bgColor=tone(0xF5F5F7,0x313237);textColor=tone(0x848892,0x9296A0);}
        if(bgColor==teal)c.fade(x,y,w,h,9,over?0x3796FF:0x188BFF,over?0x1583FA:0x0673E9);
        else if(bgColor==cardColor && !drop){
            c.box(x,y+1,w,h,tone(0xD9DCE2,0x17171B),9);
            c.box(x,y,w,h,over?tone(0xE9EDF4,0x42434A):cardColor,9);
        }else c.box(x,y,w,h,over?tone(0xE5EAF1,0x44464F):bgColor,9);
        if(drop){
            c.label(x+8,y,w-42,h,text,size,textColor,500,DT_RIGHT);
            c.symbol(Canvas::Picker,x+w-25,y+(h-15)/2,15,enabled?dim:textColor);
        }else if(id==2){
            c.label(x+12,y,w-42,h,text,size,textColor,500,DT_CENTER);
            c.symbol(Canvas::Chevron,x+w-27,y+(h-14)/2,14,textColor);
        }else if(id==startId || id==centerId || id==exportId || id==logId || id==applyId || id==recoverId){
            auto glyph=id==startId?(running?Canvas::Stop:Canvas::Play):id==centerId?Canvas::Focus:
                id==exportId?Canvas::Export:id==logId?Canvas::Folder:id==recoverId?Canvas::Arrangement:Canvas::Check;
            auto length=i18n::tr(text).size();
            c.symbol(glyph,x+std::max(6,(w-int(length)*(i18n::english()?7:size)-25)/2),y+(h-17)/2,17,textColor);
            c.label(x+22,y,w-21,h,text,size,textColor,id==startId?600:400,DT_CENTER);
        }else c.label(x+3,y,w-6,h,text,size,textColor,field?500:400,DT_CENTER);
    }
    #include "Panel.inl"
    Hit hit(POINT p)const {
        for(auto& b:hits)if(PtInRect(&b.rect,p))return b;
        return {};
    }
    int menu(RECT pos,const vector<wstring>& options,int current,int disabled=-1){
        theme::Popup popup(options,current,disabled,scale);
        POINT pt{pos.left,pos.bottom};ClientToScreen(main,&pt);
        return popup.show(main,pt)-1;
    }
    bool setValue(int id,double v){
        if(!std::isfinite(v))return false;
        if(id==fovId){
            if(v<20||v>120)return false;
            cfg.fov=float(round(v*10)/10);
        }else{
            int index=(id-resId)/10;
            auto& p=cfg.plane[index];auto& d=cfg.mode[index];
            switch(id-10*index){
            case wideId:if(v<320||v>8192||v!=int(v))return false;if(d.width!=int(v))resetPositions();d.width=int(v);break;
            case highId:if(v<200||v>8192||v!=int(v))return false;if(d.height!=int(v))resetPositions();d.height=int(v);break;
            case yawId:if(abs(v)>180)return false;p.yaw=float(round(v*10)/10);break;
            case pitchId:if(abs(v)>85)return false;p.pitch=float(round(v*10)/10);break;
            case widthId:case distId:
                if(v<minPlaneCm/100.0 || v>maxPlaneCm/100.0)return false;
                (id-10*index==widthId?p.width:p.distance)=float(round(v*100)/100);
                break;
            default:return false;
            }
        }
        message.clear();change();return true;
    }
    static const wchar_t* valueError(int editing){
        int id=editing>=resId?resId+(editing-resId)%10:editing;
        return id==fovId?L"水平视场角范围为20°到120°。":id==yawId?L"左右角度范围为-180°到180°。":
            id==pitchId?L"上下角度范围为-85°到85°。":id>=widthId?L"屏幕宽度和观看距离范围为0.2到50米。":
            L"请输入320×200到8192×8192范围内的整数宽高。";
    }
    void finishEdit(bool apply){
        if(!editor)return;
        HWND e=editor;editor=nullptr;
        if(apply){
            wchar_t buf[64]{},*end=nullptr;
            GetWindowTextW(e,buf,64);auto value=wcstod(buf,&end);
            if(end==buf || *end || !setValue(editing,value)) {
                message=valueError(editing);
            }
        }
        editing=0;
        DestroyWindow(e);DeleteObject(editFont);editFont=nullptr;
        invalidate();
    }
    static LRESULT CALLBACK editProc(HWND hwnd,UINT msg,WPARAM w,LPARAM l,UINT_PTR,DWORD_PTR ref){
        auto& self=*(Console*)ref;
        if(msg==WM_KEYDOWN && (w==VK_RETURN||w==VK_ESCAPE||w==VK_TAB)){
            self.finishEdit(w!=VK_ESCAPE);SetFocus(self.main);return 0;
        }
        if(msg==WM_KILLFOCUS && self.editor==hwnd){self.finishEdit(true);return 0;}
        return DefSubclassProc(hwnd,msg,w,l);
    }
    void beginEdit(Hit h){
        auto r=h.rect; int height=int(25*scale);
        editor=CreateWindowExW(0,L"EDIT",h.value.c_str(),WS_CHILD|WS_VISIBLE|ES_CENTER|ES_AUTOHSCROLL,
            r.left+3,(r.bottom+r.top-height)/2,r.right-r.left-6,height,main,nullptr,module,nullptr);
        if(!editor)return;
        editing=h.id;
        SetWindowSubclass(editor,editProc,1,(DWORD_PTR)this);
        editFont=CreateFontW(-int(16*scale),0,0,0,500,0,0,0,DEFAULT_CHARSET,0,0,CLEARTYPE_QUALITY,0,L"Microsoft YaHei UI");
        SendMessageW(editor,WM_SETFONT,(WPARAM)editFont,TRUE);
        SendMessageW(editor,EM_SETLIMITTEXT,10,0);
        SetFocus(editor);SendMessageW(editor,EM_SETSEL,0,-1);
    }
    void exportLog(){
        if(!journal.ready()){message=L"无法写入日志，请检查本地文件夹的权限和可用空间。";return;}
        SYSTEMTIME t{};GetLocalTime(&t);
        wchar_t name[4096]{};
        swprintf_s(name,L"GT-Zone-%04d%02d%02d-%02d%02d%02d.csv",
            t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute,t.wSecond);
        OPENFILENAMEW ofn{sizeof(ofn)};
        auto caption=i18n::tr(L"导出GT-Zone日志"),filter=i18n::tr(L"CSV日志文件 (*.csv)");
        filter.push_back(0);filter+=L"*.csv";filter.push_back(0);
        ofn.hwndOwner=main;ofn.lpstrTitle=caption.c_str();
        ofn.lpstrFilter=filter.c_str();
        ofn.lpstrDefExt=L"csv";ofn.lpstrFile=name;ofn.nMaxFile=std::size(name);
        ofn.Flags=OFN_EXPLORER|OFN_NOCHANGEDIR|OFN_PATHMUSTEXIST|OFN_OVERWRITEPROMPT;
        if(!GetSaveFileNameW(&ofn)){
            if(auto code=CommDlgExtendedError())message=fmt(L"无法打开保存窗口（%lu）。",code);
            return;
        }
        timer();
        DWORD code=journal.save(name);
        if(code){
            message=fmt(L"日志导出失败（%lu），请更换文件名或保存位置。",code);
            journal.event("error",message);
        }else{
            journal.event("export",L"已导出日志");
            exportedUntil=GetTickCount64()+3000;
        }
    }
    void recenter(){
        session.camera.recenter();warnFollow=false;
        journal.event("recenter",L"重新居中");
        nextSample=0;invalidate();
    }
    bool primaryA()const{
        return !dest.screens.empty() && dest.screens.front().primary &&
            (dest.desktopShift.x || dest.desktopShift.y);
    }
    void centerConsoleOnA(){
        if(!primaryA())return;
        const auto& a=dest.screens.front();
        MONITORINFO info{sizeof(info)};
        if(GetMonitorInfoW(a.monitor,&info) && EqualRect(&info.rcMonitor,&a.rect)){
            // The first move can trigger WM_DPICHANGED. Recalculate after it
            // so the fixed-size console is centred at the target scale.
            auto initial=GetDpiForWindow(main);
            sizeForDpi(initial,info.rcWork);
            auto current=GetDpiForWindow(main);
            if(current!=initial)sizeForDpi(current,info.rcWork);
        }
    }
    void panel(bool show){
        if(exiting || ending)return;
        if(!IsWindowEnabled(main)){
            if(show)SetForegroundWindow(GetLastActivePopup(main));
            return;
        }
        if(!show){
            ShowWindow(main,SW_HIDE);
            if(!view)return;
            SetWindowPos(view,HWND_TOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_SHOWWINDOW);
            SetForegroundWindow(view);return;
        }
        minimizedToTray=false;
        if(view && primaryA()){
            auto monitor=MonitorFromWindow(main,MONITOR_DEFAULTTONULL);
            if(!monitor || monitor==MonitorFromWindow(view,MONITOR_DEFAULTTONULL))centerConsoleOnA();
        }
        if(view && MonitorFromWindow(main,MONITOR_DEFAULTTONEAREST)==MonitorFromWindow(view,MONITOR_DEFAULTTONEAREST))
            SetWindowPos(view,HWND_BOTTOM,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        ShowWindow(main,SW_RESTORE);
        SetWindowPos(main,HWND_NOTOPMOST,0,0,0,0,SWP_NOSIZE|SWP_NOMOVE|SWP_SHOWWINDOW);
        SetForegroundWindow(main);
    }
    void destroyConsole(){
#ifdef GT_ZONE_WINUI
        if(nativeActive){nativeActive=false;endNative();}
#endif
        DestroyWindow(main);
    }
    void quit(){
        if(exiting)return;
        if(askingClose){
            quitAfterPrompt=true;
            auto popup=GetLastActivePopup(main);
            if(popup && popup!=main)PostMessageW(popup,WM_CLOSE,0,0);
            return;
        }
        finishEdit(true);
        exiting=true;
        if(running)stop();
        else destroyConsole();
    }
    void closeConsole(){
        if(exiting || askingClose || !IsWindowEnabled(main))return;
        finishEdit(true);
        auto action=closeAction;
        if(action==CloseAction::Ask){
            bool remember=false;
            askingClose=true;
            action=askClose(main,module,running,remember);
            askingClose=false;
            if(quitAfterPrompt){quit();return;}
            if(action==CloseAction::Ask)return;
            if(remember){closeAction=action;persist(true);invalidate();}
        }
        if(action==CloseAction::Exit){quit();return;}
        minimizedToTray=true;
        panel(false);
        journal.event("console",L"最小化到任务栏通知区域");
    }
    bool canRecover()const{
        return running && view && !stopping && !waiting && !dest.screens.empty();
    }
    void configureRouter(){
        router.stop();
        if(canRecover() && !router.start(view,dest.rect,dest.screens.front(),autoMove)){
            message=L"自动移窗未完全启用，可点击“找回窗口”。";
            journal.event("error",message);
        }
    }
    void closeOutput() {
        hotkeys.release();mapped=true;
        router.stop();windowNoticeUntil=0;
        auto old=view;view=nullptr;dest={};
        if(mirror){DestroyWindow(mirror);mirror=nullptr;}
        if(old)DestroyWindow(old);
        if(!minimizedToTray)panel(true);
    }
    HWND desktopWindow(HMONITOR monitor) {
        MONITORINFO mi{sizeof(mi)};
        if(!GetMonitorInfoW(monitor,&mi))return nullptr;
        const auto a=mi.rcWork;
        int width=std::min({1280L,(a.right-a.left)*3/4,(a.bottom-a.top)*16/12});
        RECT r{0,0,width,width*9/16};
        AdjustWindowRectExForDpi(&r,WS_OVERLAPPEDWINDOW,FALSE,0,GetDpiForWindow(main));
        int w=r.right-r.left,h=r.bottom-r.top;
        return CreateWindowExW(0,viewClass,L"GT-Zone",WS_OVERLAPPEDWINDOW,
            (a.left+a.right-w)/2,(a.top+a.bottom-h)/2,w,h,nullptr,nullptr,module,this);
    }
    HWND openOutput(ViewRequest& request) {
        if(stopping)return nullptr;
        const auto& d=request.destination;
        dest=d;
        auto r=d.rect;
        view=CreateWindowExW(WS_EX_TOPMOST,viewClass,L"GT-Zone",WS_POPUP,
            r.left,r.top,r.right-r.left,r.bottom-r.top,nullptr,nullptr,module,this);
        if(!view)return nullptr;
        if(d.desktop){
            mirror=desktopWindow(d.desktop);
            if(!mirror){closeOutput();return nullptr;}
            request.mirror=mirror;
            BOOL enabled=theme::dark;
            DwmSetWindowAttribute(mirror,DWMWA_USE_IMMERSIVE_DARK_MODE,&enabled,sizeof(enabled));
            ShowWindow(mirror,SW_SHOWNOACTIVATE);
        }
        for(size_t i=0;i<d.screens.size();++i){
            auto& s=d.screens[i];
            journal.event("display",fmt(L"Windows回读%c屏 %d×%d %uHz (%ld,%ld)%s",'A'+int(i),s.width,s.height,s.hz,s.rect.left,s.rect.top,s.primary?L" 主屏":L""));
        }
        journal.event("display",fmt(L"GT输出 %ld×%ld %uHz",r.right-r.left,r.bottom-r.top,d.hz));
        bool sameScreen=MonitorFromWindow(main,MONITOR_DEFAULTTONEAREST)==MonitorFromWindow(view,MONITOR_DEFAULTTONEAREST);
        const bool recover=primaryA() && startupWindows.armed;
        if(sameScreen && !recover)ShowWindow(main,SW_HIDE);
        SetWindowPos(view,HWND_TOPMOST,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_SHOWWINDOW);
        if(d.desktop)journal.event("display",L"实屏同步GT视角");
        configureRouter();
        if(recover && !minimizedToTray && IsWindowVisible(main) && !IsIconic(main)){
            centerConsoleOnA();
            panel(true);
        }else if(sameScreen)SetForegroundWindow(view);
        return view;
    }
    void stop(){
        if(running&&!stopping){
            stopping=true;hotkeys.release();mapped=true;router.stop();session.stop();journal.event("stop",L"停止虚拟屏，移回窗口");invalidate();
        }
    }
    void launch() {
        if(running){stop();return;}
        if(driver.repairing())return;
        session.imu.calibrate(CalAction::Cancel);
        refreshTopology();
        if(!hasGT || !session.imu.sample().liveGT()){
            message=hasGT?L"等待GT姿态数据":L"请连接GT并启用独立显示。";
            journal.event("error",message);return;
        }
        if(auto issue=modeIssue()){
            message=issue;
            journal.event("error",message);return;
        }
        if(!layoutDraft.empty()){
            applyLayout();
            if(!layoutDraft.empty()){journal.event("error",message);return;}
        }
        if(cfg.mode[0].positioned && !layout::valid(physical,vector<DisplayRequest>(cfg.mode,cfg.mode+cfg.count()))){
            resetPositions();
            if(!hasGT || physical.size()!=1){
                page=1;message=L"物理显示布局已变化，已恢复自动排列。确认后请重新启动。";
                journal.event("error",message);return;
            }
        }
        if(MessageBoxW(main,
            i18n::tr(cfg.sbs?L"请确认GT已切换到Full SBS和Follow（随行）模式。":
                L"请确认GT已切换到2D和Follow（随行）模式。").c_str(),
            i18n::tr(L"启动空间桌面").c_str(),MB_OKCANCEL|MB_ICONINFORMATION)!=IDOK)return;
        persist(true);
        message.clear();warnFollow=false;modeEvents=session.imu.sample().modeEvents;
        startupWindows.capture(physical.size()==1 && EqualRect(&physical.front(),&gtRect),gtRect);
        running=true;stopping=false;
        const auto mode=cfg.sbs?fmt(L"SBS-3D · ipdMm=%d",cfg.ipdMm):wstring(L"2D");
        journal.event("start",fmt(L"%s · %s · %d块虚拟屏 · %s",mode.c_str(),outputLabels[int(cfg.output)].c_str(),cfg.count(),gtNote.c_str()));
        for(auto r:physical)journal.event("layout",fmt(L"%s %ld×%ld (%ld,%ld)",EqualRect(&r,&gtRect)?L"GT":L"原屏",
            r.right-r.left,r.bottom-r.top,r.left,r.top));
        auto plan=layoutModel();
        for(int i=0;i<cfg.count();++i){
            auto& s=plan[i];
            journal.event("layout",fmt(L"计划%c屏 %d×%d %uHz (%d,%d)",'A'+i,s.width,s.height,s.hz,s.left,s.top));
        }
        nextSample=0;
        session.start(main,cfg); diag=session.diagnostics();
    }
    void click(Hit b) {
        if(!b.id)return;
        message.clear();
        if(b.edit){beginEdit(b);return;}
        int id=b.id;
        if(id>=Response && id<=CalSkip)trackAction(id);
        else if(id==shotId || id==recordId || id==picturesId)captureAction(id);
        else if(id==fullSbsCaptureId && canSwitchCapture()){
            setScreenshotView(menu(b.rect,screenshotViews,cfg.fullSbsCapture));
        }
        else if(id==recordAudioId && canSwitchAudio()){
            cfg.recordAudio=!cfg.recordAudio;
            persist(true);
        }
        else if(id==recordingEyeId && canSwitchCapture()){
            setVideoChoice(id,menu(b.rect,recordingEyes,cfg.recordingEye));
        }
        else if((id==recordingSizeId || id==recordingRateId) && canSetVideo()){
            const bool size=id==recordingSizeId;
            setVideoChoice(id,menu(b.rect,size?recordingSizes:recordingRates,
                                   size?videoSizeIndex():videoRateIndex()));
        }
        else if(id>=1 && id<=int(std::size(consolePages))){
            page=id-1;
            if(page==5 && !driver.checking()){driverNote.clear();driver.start(main);}
            if(page!=2 && sample.calibration.step!=CalStep::Idle)session.imu.calibrate(CalAction::Cancel);
        }
        else if(id>=themeId && id<themeId+3){
            appearance=Appearance(id-themeId);applyAppearance();persist(true);
        }
        else if(id==languageId){
            int choice=menu(b.rect,languageLabels,int(language));
            if(choice>=0){language=i18n::Language(choice);applyLanguage();persist(true);}
        }
        else if(id==homeId)openLink(homepageUrl);
        else if(id==licenseId)openLicense();
        else if(id==checkDriverId && !driver.checking()){
            driverNote.clear();driver.start(main);
        }
        else if(id==repairDriverId && !running && !stopping && driver.repairable()){
            const auto prompt=L"重装GT-Tool？显示器可能短暂闪烁。";
            if(MessageBoxW(main,i18n::tr(prompt).c_str(),i18n::tr(L"重装驱动").c_str(),
                     MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)==IDYES && !running && !stopping){
                driverNote.clear();driver.start(main,true);
            }
        }
        else if(id==updateId)update.start();
        else if(id==releaseId){auto state=update.status();openLink(state.url.empty()?releasesUrl:state.url);}
        else if(id==autoUpdateId){
            autoUpdates=!autoUpdates;checkAutomatically(GetTickCount64());
            persist(true);
        }
        else if(id==paypalId)openLink(L"https://paypal.me/RoyRoylyl");
        else if(id>=codeId && id<codeId+3)zoom=id-codeId;
        else if(id==dismissId)zoom=-1;
        else if(id==9)collapsed=!collapsed;
        else if(id>=80&&id<84)selected=id-80;
        else if(id==cleanupId && !running){
            int choice=menu(b.rect,cleanupLabels,cfg.driverCleanup);
            if(choice>=0){cfg.driverCleanup=choice;persist(true);}
        }
        else if(id==priorityId && !running){cfg.prioritizeGT=!cfg.prioritizeGT;persist(true);}
        else if(id==cursorId && !running){cfg.fastCursor=!cfg.fastCursor;persist(true);}
        else if(id==linkId)cfg.linkSpace=!cfg.linkSpace;
        else if(id==autoMoveId){
            autoMove=!autoMove;configureRouter();
            journal.event("windows",autoMove?L"自动移到A屏已开启":L"自动移到A屏已关闭");
        }
        else if(id==recoverId && canRecover()){
            windowNotice=router.recover()?L"正在找回窗口…":L"GT上没有可找回的窗口";
            windowNoticeUntil=GetTickCount64()+2500;
        }
        else if(id==applyId)applyLayout();
        else if(id==resetId){
            layoutDraft=cfg.requests();
            layout::automatic(physical,layoutDraft);
        }
        else if(id==closeActionId){
            int choice=menu(b.rect,closeLabels,int(closeAction));
            if(choice>=0){closeAction=CloseAction(choice);persist(true);}
        }
        else if(id==modeId)selectMode(!cfg.sbs);
        else if(id==outId && !running){
            refreshTopology();
            int choice=menu(b.rect,outputLabels,int(cfg.output),hasDesktop?-1:1);
            if(choice>=0)cfg.output=choice==1 && hasDesktop?OutputMode::Both:OutputMode::GT;
        }else if(id==startId)launch();
        else if(id==centerId)recenter();
        else if(id==exportId)exportLog();
        else if(id==logId){
            auto folder=dataDirectory();
            if(!folder.empty())ShellExecuteW(main,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        }
        else if(id==twoId && !running){
            int n=menu(b.rect,{L"1块虚拟屏",L"2块虚拟屏",L"3块虚拟屏",L"4块虚拟屏"},cfg.count()-1);
            if(n>=0&&n+1!=cfg.count()){
                cfg.number=n+1;resetPositions();selected=std::min(selected,n);
                if(cfg.linkSpace)layout::sync(layoutModel(),cfg.plane);
                page=1;
            }
        }
        else if(id==axisId){
            int choice=menu(b.rect,orders,cfg.axes.order);
            if(choice>=0)cfg.axes.order=choice;
        }else if(id>=flipId && id<flipId+3)cfg.axes.reverse[id-flipId]=!cfg.axes.reverse[id-flipId];
        else if(id>=resId && id<80 && !running){
            int i=(id-resId)/10;auto& d=cfg.mode[i];
            if(id-10*i==refreshId){
                if(cfg.sbs)return;
                vector<wstring> choices;
                int current=-1;
                for(auto rate:refreshRates){
                    if(rate==d.hz)current=int(choices.size());
                    choices.push_back(fmt(L"%uHz",rate));
                }
                int choice=menu(b.rect,choices,current);
                if(choice>=0)d.hz=refreshRates[choice];
            }else if(id-10*i==sideId) {
                int choice=menu(b.rect,sides,int(d.side));
                if(choice>=0)d.side=DisplaySide(choice);
            }else{
                int current=3;
                for(int j=0;j<3;++j)if(presets[j][0]==d.width&&presets[j][1]==d.height)current=j;
                int choice=menu(b.rect,{L"1920×1080",L"2560×1440",L"3840×2160",L"自定义宽高…"},current);
                if(choice==3){
                    for(auto& h:hits)if(h.id==wideId+i*10){beginEdit(h);break;}
                }else if(choice>=0){
                    if(d.width!=presets[choice][0]||d.height!=presets[choice][1])resetPositions();
                    d.width=presets[choice][0];d.height=presets[choice][1];
                }
            }
        }
        change();
    }
    void timer(){
        pollDriver();
        sample=session.imu.sample();
        if(sample.liveGT() && sample.generation!=activeGeneration){
            activeGeneration=sample.generation;
            profileKey=sample.deviceKey;
            static_cast<SensorProfile&>(tracking)=calibration::load(profilePath,profileKey);
            if(!tracking.valid())tracking.savedBias=tracking.savedMount=tracking.magnetic=false;
            if(!tracking.field.valid())tracking.magnetic=false;
            session.imu.configure(tracking,profileKey);
            if(tracking.savedMount)session.camera.recenter();
        }
        auto now=GetTickCount64();
        checkAutomatically(now);
        if(running){diag=session.diagnostics();if(diag.live)session.pollTopology(now);}
        else if(!hasGT && sample.liveGT() && now>=nextDisplayRetry){
            // HID often arrives before the independent DisplayPort path.
            nextDisplayRetry=now+2500;
            refreshTopology();
        }
        mapped=hotkeys.update(main,running && diag.live && !stopping && view,session.capture.available(),journal);
        if(running)logCapture();
        if(canRecover()){
            if(diag.live && startupWindows.armed && primaryA() &&
               router.recoverStartup(startupWindows,dest.screens)){
                journal.event("windows",L"仅GT启动，找回已有窗口到A屏");
            }
            auto count=router.tick();
            // Restoring a maximized app can cover the console after the
            // asynchronous placement. Raise it once without stealing focus.
            if(count.startupDone && primaryA() && !minimizedToTray && !exiting &&
               IsWindowVisible(main) && !IsIconic(main) &&
               MonitorFromWindow(main,MONITOR_DEFAULTTONULL)==dest.screens.front().monitor)
                SetWindowPos(main,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
            if(count.moved || count.failed){
                windowNotice=fmt(L"已移到A屏 %d个窗口",count.moved);
                if(count.failed)windowNotice+=fmt(L"  ·  %d个未移回",count.failed);
                windowNoticeUntil=now+3000;
                journal.event("windows",windowNotice);
            }
        }
        if(sample.modeEvents!=modeEvents){
            modeEvents=sample.modeEvents;warnFollow=running;
            journal.event("device",L"检测到眼镜空间键，请确认Follow模式");
        }
        angles=pose::angles(session.camera.read(sample,cfg.axes));
        auto device=sample.device+L" · "+sample.interfaceName+L" · "+
            (sample.tracking?L"已连接 "+std::to_wstring(sample.generation):sample.status);
        if(device!=lastDevice){
            journal.event("device",device);lastDevice=device;nextSample=0;
        }
        if(running && lastNote!=diag.note){
            lastNote=diag.note;journal.event("status",lastNote);nextSample=0;
        }
        if(now>=nextSample){
            journal.metrics(sample,angles,cfg,diag);
            nextSample=now+(running?250:1000);
        }
        if(IsWindowVisible(main)&&!IsIconic(main)){
#ifdef GT_ZONE_WINUI
            if(nativeActive){tickNative(*this);return;}
#endif
            invalidate();
        }
    }
    void sizeForDpi(UINT dpi,RECT area,int left=INT_MIN,int top=INT_MIN){
        finishEdit(true);
        scale=std::min({dpi/96.f,(area.right-area.left-12.f)/W,(area.bottom-area.top-60.f)/H});
        RECT r{0,0,LONG(roundf(W*scale)),LONG(roundf(H*scale))};
        AdjustWindowRectExForDpi(&r,(DWORD)GetWindowLongPtrW(main,GWL_STYLE),FALSE,0,dpi);
        auto width=r.right-r.left,height=r.bottom-r.top;
        if(left==INT_MIN)left=(area.left+area.right-width)/2;
        if(top==INT_MIN)top=(area.top+area.bottom-height)/2;
        SetWindowPos(main,nullptr,left,top,width,height,SWP_NOZORDER|SWP_NOACTIVATE);
    }

    LRESULT dispatch(UINT msg, WPARAM w,LPARAM l){
        if(tray.taskbarCreated && msg==tray.taskbarCreated){
            if(!exiting)tray.add(main);
            return 0;
        }
        switch(msg){
        case WM_ERASEBKGND:return 1;
        case WM_MEASUREITEM:
            if(theme::Popup::measure((MEASUREITEMSTRUCT*)l))return TRUE;
            break;
        case WM_DRAWITEM:
            if(theme::Popup::draw((DRAWITEMSTRUCT*)l))return TRUE;
            break;
        case WM_CTLCOLOREDIT:{
            auto dc=(HDC)w;
            SetTextColor(dc,rgb(ink));SetBkColor(dc,rgb(light));SetDCBrushColor(dc,rgb(light));
            return (LRESULT)GetStockObject(DC_BRUSH);
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            if(appearance==Appearance::System)applyAppearance();
            if(language==i18n::Language::System && msg==WM_SETTINGCHANGE)applyLanguage();
            break;
#ifdef GT_ZONE_WINUI
        case WM_SIZE:if(nativeActive)resizeNative();break;
        case WM_SETFOCUS:if(nativeActive)focusNative();break;
#endif
        case WM_PAINT:{
            if(nativeActive){ValidateRect(main,nullptr);return 0;}
            PAINTSTRUCT ps;auto dc=BeginPaint(main,&ps);RECT rc;GetClientRect(main,&rc);
            HDC mem=CreateCompatibleDC(dc);auto bmp=CreateCompatibleBitmap(dc,rc.right,rc.bottom);
            auto old=SelectObject(mem,bmp);paint(mem);
            BitBlt(dc,0,0,rc.right,rc.bottom,mem,0,0,SRCCOPY);SelectObject(mem,old);
            DeleteObject(bmp);DeleteDC(mem);EndPaint(main,&ps);return 0;
        }
        case WM_DPICHANGED:{
            auto r=(RECT*)l;MONITORINFO mi{sizeof(mi)};
            GetMonitorInfoW(MonitorFromRect(r,MONITOR_DEFAULTTONEAREST),&mi);
            sizeForDpi(HIWORD(w),mi.rcWork,r->left,r->top);return 0;
        }
        case WM_DISPLAYCHANGE:
            if(running)session.topologyChanged();
            SetTimer(main,12,450,nullptr);return 0;
        case WM_TIMER:
            if(w==refresh)timer();
            else if(w==Tray::retry && !exiting)tray.add(main);
            else if(w==12){KillTimer(main,12);refreshTopology();invalidate();}
            return 0;
        case WM_MOUSEMOVE:{
            if(moving>=0){mouse={GET_X_LPARAM(l),GET_Y_LPARAM(l)};invalidate();return 0;}
            if(slider){setSlider({GET_X_LPARAM(l),GET_Y_LPARAM(l)});return 0;}
            int id=hit({GET_X_LPARAM(l),GET_Y_LPARAM(l)}).id;
            if(hover!=id){hover=id;invalidate();}
            TRACKMOUSEEVENT t{sizeof(t),TME_LEAVE,main,0};TrackMouseEvent(&t);
            return 0;
        }
        case WM_MOUSELEAVE:hover=0;invalidate();return 0;
        case WM_SETCURSOR:
            if(LOWORD(l)==HTCLIENT){
                POINT pt{};GetCursorPos(&pt);ScreenToClient(main,&pt);
                auto h=hit(pt);
                SetCursor(LoadCursorW(nullptr,h.edit?IDC_IBEAM:h.id?IDC_HAND:IDC_ARROW));return TRUE;
            }break;
        case WM_MOUSEWHEEL:{
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};ScreenToClient(main,&p);
            auto b=hit(p);
            if(!editor && b.edit && b.id%10!=2 && b.id%10!=3){
                double inc=b.id!=fovId&&b.id%10>=6?.05:1;
                setValue(b.id,_wtof(b.value.c_str())+inc*GET_WHEEL_DELTA_WPARAM(w)/120.);
            }return 0;
        }
        case WM_LBUTTONDOWN:{
            auto b=hit({GET_X_LPARAM(l),GET_Y_LPARAM(l)});
            finishEdit(true);SetFocus(main);
            POINT p{GET_X_LPARAM(l),GET_Y_LPARAM(l)};
            if(b.id>=100&&b.id<104){startDrag(b.id-100,p);return 0;}
            if(b.id==90 || b.id==91 || b.id==ipdId || b.id==curveId || b.id==widthSliderId || b.id==distSliderId){
                slider=b.id;SetCapture(main);setSlider(p);return 0;
            }
            click(b);invalidate();return 0;
        }
        case WM_LBUTTONUP:
            if(moving>=0)endDrag({GET_X_LPARAM(l),GET_Y_LPARAM(l)});
            if(slider){
                if(slider==ipdId || slider==curveId || slider==widthSliderId || slider==distSliderId)persist(true);
                slider=0;ReleaseCapture();
            }
            return 0;
        case WM_CAPTURECHANGED:moving=-1;slider=0;invalidate();return 0;
        case arranged:
            waiting=false;
            if(w && layoutDraft.size()==cfg.count()){
                saveLayoutPositions();
                layoutDraft.clear();message.clear();change();persist(true);
                journal.event("layout",L"已应用新排列");
            }else{message=*(wstring*)l;journal.event("error",message);layoutDraft.clear();invalidate();}
            return 0;
        case showConsole:panel(true);return 0;
        case Tray::callback:
            switch(tray.command(w,l)){
                case Tray::Open:panel(true);break;
                case Tray::Exit:quit();break;
                default:break;
            }
            return 0;
        case exitConsole:
            // The updater can reach a hidden console without a close prompt.
            quit();return 1;
        case WM_HOTKEY:
            if(!running || stopping || !diag.live || !view)return 0;
            if(w==1)recenter();
            if(w==2){
                bool show=!IsWindowVisible(main) || IsIconic(main);
                if(IsWindowEnabled(main)){
                    panel(show);
                    journal.event("console",show?L"显示控制台":L"隐藏控制台");
                }
            }
            if(w==3)stop();
            if(w==4)captureAction(shotId);
            if(w==5)captureAction(recordId);
            return 0;
        case WM_KEYDOWN:
            if(w==VK_ESCAPE && zoom>=0){zoom=-1;invalidate();}
            else if(w==VK_ESCAPE && running)stop();
            return 0;
        case openView:return (LRESULT)openOutput(*(ViewRequest*)l);
        case closeView:closeOutput();return 0;
        case finished:
            hotkeys.release();mapped=true;
            logCapture();
            startupWindows={};
            session.join();running=stopping=waiting=false;layoutDraft.clear();diag=session.diagnostics();refreshTopology();
            if(!diag.driverReport.empty())journal.event("driver",diag.driverReport);
            journal.event(w?"error":"finish",diag.note);
            lastNote.clear();nextSample=0;
            if(w)message=diag.note;
            if(w&&!ending&&!exiting){panel(true);MessageBoxW(main,i18n::tr(message).c_str(),consoleTitle().c_str(),MB_ICONWARNING);}
            if(exiting)destroyConsole();
            else if(!minimizedToTray && !ending){
                if(!IsWindowVisible(main))ShowWindow(main,SW_SHOW);
                SetWindowPos(main,HWND_NOTOPMOST,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE);
                invalidate();
            }
            return 0;
        case WM_QUERYENDSESSION:{
            ending=true;
            if(running){session.shutdown();stop();}
            const auto until=GetTickCount64()+3500;
            while(running && GetTickCount64()<until){
                MSG m{};
                while(PeekMessageW(&m,main,finished,finished,PM_REMOVE))DispatchMessageW(&m);
                if(running)MsgWaitForMultipleObjects(0,nullptr,FALSE,30,QS_SENDMESSAGE|QS_POSTMESSAGE);
            }
            return TRUE;
        }
        case WM_ENDSESSION:ending=w!=0;return 0;
        case WM_CLOSE:
            closeConsole();return 0;
        case WM_DESTROY:
            tray.remove();
            router.stop();
            persist(true);
            journal.event("app",L"退出GT-Zone");
            hotkeys.release();
            session.imu.stop();PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(main,msg,w,l);
    }
    static LRESULT CALLBACK window(HWND h,UINT msg,WPARAM w,LPARAM l){
        auto self=(Console*)GetWindowLongPtrW(h,GWLP_USERDATA);
        if(msg==WM_NCCREATE){
            self=(Console*)((CREATESTRUCTW*)l)->lpCreateParams;
            SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)self);self->main=h;
        }
        return self?self->dispatch(msg,w,l):DefWindowProcW(h,msg,w,l);
    }
    static LRESULT CALLBACK output(HWND h,UINT msg,WPARAM w,LPARAM l){
        auto self=(Console*)GetWindowLongPtrW(h,GWLP_USERDATA);
        if(msg==WM_NCCREATE){
            self=(Console*)((CREATESTRUCTW*)l)->lpCreateParams;
            SetWindowLongPtrW(h,GWLP_USERDATA,(LONG_PTR)self);
        }
        if(!self)return DefWindowProcW(h,msg,w,l);
        switch(msg){
        case WM_ERASEBKGND:return 1;
        case WM_CLOSE:self->stop();return 0;
        case WM_KEYDOWN:
            if(w==VK_ESCAPE)self->stop();
            return 0;
        case WM_RBUTTONUP:self->panel(true);return 0;
        case WM_SETCURSOR:
            if(LOWORD(l)==HTCLIENT && h==self->view && !IsWindowVisible(self->main)){
                SetCursor(nullptr);return TRUE;
            }break;
        }
        return DefWindowProcW(h,msg,w,l);
    }
    int run() {
        WNDCLASSW wc{};wc.lpfnWndProc=window;wc.hInstance=module;wc.lpszClassName=mainClass;
        wc.hIcon=LoadIconW(module,MAKEINTRESOURCEW(1));wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        RegisterClassW(&wc);wc.lpszClassName=viewClass;wc.lpfnWndProc=output;wc.hbrBackground=(HBRUSH)GetStockObject(BLACK_BRUSH);RegisterClassW(&wc);
        refreshTopology();
        auto folder=dataDirectory();
        journal.start(folder);
        if(!folder.empty())ini=folder+L"\\settings.ini";
        if(!folder.empty())profilePath=folder+L"\\sensors.gtz";
        persist(false);
        session.imu.configure(tracking);
        i18n::set(language);
        theme::apply(appearance);
        if(!hasDesktop)cfg.output=OutputMode::GT;
        if(!CreateWindowExW(0,mainClass,consoleTitle().c_str(),WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX|WS_CLIPCHILDREN,
            CW_USEDEFAULT,CW_USEDEFAULT,W,H,nullptr,nullptr,module,this)) return 2;
        MONITORINFO mi{sizeof(mi)};GetMonitorInfoW(MonitorFromWindow(main,MONITOR_DEFAULTTOPRIMARY),&mi);
        sizeForDpi(GetDpiForWindow(main),mi.rcWork);
        tray.add(main);
        applyAppearance();
#ifdef GT_ZONE_WINUI
        nativeActive=beginNative(*this);
#endif
        checkAutomatically(GetTickCount64());
        session.imu.setTuning(cfg.prediction,cfg.stability);session.imu.start();
        SetTimer(main,refresh,100,nullptr);ShowWindow(main,SW_SHOW);
        if(!IsWindowVisible(main))ShowWindow(main,SW_SHOW);
        UpdateWindow(main);
        MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
#ifdef GT_ZONE_WINUI
        if(nativeActive){nativeActive=false;endNative();}
#endif
        return int(m.wParam);
    }
};
#ifdef GT_ZONE_WINUI
#include "NativePanel.inl"
#endif
}
int WINAPI wWinMain(HINSTANCE,HINSTANCE,PWSTR,int) {
    HANDLE singleton=CreateMutexW(nullptr,FALSE,L"Local\\GT-Zone.Desktop.Console");
    if(GetLastError()==ERROR_ALREADY_EXISTS){
        if(auto h=FindWindowW(mainClass,nullptr)){PostMessageW(h,showConsole,0,0);}
        if(singleton)CloseHandle(singleton);return 0;
    }
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token{};
    Gdiplus::GdiplusStartup(&token,&input,nullptr);
    int result=Console().run();
    Gdiplus::GdiplusShutdown(token);winrt::uninit_apartment();
    if(singleton)CloseHandle(singleton);return result;
}
