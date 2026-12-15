// Standalone offscreen regression probe. Link Renderer.cpp, Displays.cpp and
// GT-Zone.res, but not Imu.cpp. The simulated snapshots below replace all HID
// access. Console::run is never called. Pass --images to save optional PNGs.
#include "../src/Main.cpp"
#include <stdexcept>

namespace {
ImuSample fixture;
TrackingOptions sent;
CalAction action{};
}
Imu::~Imu()=default;
void Imu::start() {}
void Imu::stop() {}
void Imu::setTuning(int,int) {}
ImuSample Imu::sample() const {
    auto snapshot=fixture;
    snapshot.receivedAt=std::chrono::steady_clock::now();
    return snapshot;
}
ImuSample Imu::poseSample() const {return sample();}
void Imu::configure(const TrackingOptions& t,const std::wstring&) {sent=t;}
void Imu::calibrate(CalAction a) {action=a;}

namespace {
void check(bool ok,const char* what) {
    if(!ok)throw std::runtime_error(what);
}

struct Surface {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ old{};
    void* bits{};
    Surface(){
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),W,-H,1,32,BI_RGB};
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        check(dc && bitmap && bits,"DIB creation");
        old=SelectObject(dc,bitmap);
    }
    ~Surface(){ SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc); }
    void save(const wstring& name){
        const CLSID png={0x557cf406,0x1a04,0x11d3,{0x9a,0x73,0,0,0xf8,0x1e,0xf3,0x2e}};
        GdiFlush();
        Gdiplus::Bitmap image(W,H,W*4,PixelFormat32bppRGB,static_cast<BYTE*>(bits));
        check(image.Save((L"obj\\panelcheck\\"+name+L".png").c_str(),&png)==Gdiplus::Ok,"PNG export");
    }
};

void run(Surface& canvas,i18n::Language language,bool dark,bool save) {
    i18n::set(language);
    theme::apply(dark?Appearance::Dark:Appearance::Light);
    const wstring prefix=std::to_wstring(int(language))+(dark?L"-dark-":L"-light-");
    Console ui;
    // A message-only handle keeps invalidations local even when testing clicks.
    ui.main=CreateWindowExW(0,L"STATIC",L"",0,0,0,0,0,HWND_MESSAGE,nullptr,ui.module,nullptr);
    check(ui.main && ui.ini.empty() && ui.profilePath.empty(),"isolated settings");
    fixture={};
    fixture.gt=fixture.tracking=fixture.connected=fixture.magFresh=true;
    fixture.lastTick=1;
    fixture.magRaw={-40.f,20.f,35.f};
    fixture.magHz=96;
    fixture.magState=mag::Status::Disturbed;
    ui.hasGT=true;
    ui.page=2;
    auto paint=[&](const wchar_t* name=nullptr){
        ui.paint(canvas.dc);
        for(const auto& hit:ui.hits){
            auto r=hit.rect;
            check(r.left>=0 && r.top>=0 && r.right<=W && r.bottom<=H,"control outside canvas");
            check(ui.hit({(r.left+r.right)/2,(r.top+r.bottom)/2}).id==hit.id,"hit target occluded");
        }
        if(save && name)canvas.save(prefix+name);
    };
    auto has=[&](int id){
        return std::any_of(ui.hits.begin(),ui.hits.end(),[&](const Hit& h){return h.id==id;});
    };
    auto press=[&](int id){
        auto it=std::find_if(ui.hits.begin(),ui.hits.end(),[&](const Hit& h){return h.id==id;});
        check(it!=ui.hits.end(),"missing control");
        auto r=it->rect;
        ui.click(ui.hit({(r.left+r.right)/2,(r.top+r.bottom)/2}));
    };
    paint(L"default");
    check(!has(Console::Hold) && has(91) && !has(Console::Magnetic),"safe defaults");
    for(int i=0;i<5;++i){
        press(Console::ReadOff+i);
        paint();
        check(sent.reading==i && has(Console::Hold)==bool(i) && has(91)==!i,"reading levels");
    }
    press(Console::ReadMedium);
    press(Console::Hold);
    press(Console::Predict);
    press(Console::Refine);
    press(Console::Late);
    check(sent.disableHold && sent.adaptivePrediction && sent.refineBias && ui.cfg.latePose,"toggle state");
    paint(L"reading");
    press(Console::Axes);
    paint(L"axes");
    check(has(flipId) && has(flipId+2),"axis controls");
    press(Console::Wizard);
    fixture.connected=false;
    paint();
    check(!has(Console::CalStart),"calibration offline");
    fixture.connected=true;
    paint(L"idle");
    press(Console::CalStart);
    check(action==CalAction::Start,"begin calibration");
    auto& v=fixture.calibration;
    v.progress=.6f; v.angle=9;v.seconds=3.7f;
    for(auto step:{CalStep::Bias,CalStep::Wear,CalStep::Neutral,CalStep::Nod,CalStep::Return,
                   CalStep::Failed,CalStep::Review,CalStep::Field,CalStep::RetryField}){
        v.step=step;
        paint((L"step"+std::to_wstring(int(step))).c_str());
        check(has(Console::CalCancel) && !has(startId),"wizard exclusivity");
        if(step==CalStep::Wear){press(Console::CalWear);check(action==CalAction::Wear,"wear step");}
        if(step==CalStep::Review){
            check(has(Console::CalSave),"save button");
            press(Console::CalMag);check(action==CalAction::Magnet,"field step");
            fixture.magFresh=false;paint();check(!has(Console::CalMag),"no fresh field");fixture.magFresh=true;
        }
        if(step==CalStep::Field){
            check(has(Console::CalSkip) && !has(Console::CalFinish),"field not ready");
            v.progress=1;paint();
            press(Console::CalFinish);check(action==CalAction::Fit,"field fitting");
        }
        if(step==CalStep::RetryField){press(Console::CalSkip);check(action==CalAction::Skip,"skip field");}
    }
    press(Console::CalCancel);check(action==CalAction::Cancel,"cancel calibration");
    v={};
    auto& t=ui.tracking;
    t.quality=.85f;t.noise=.03f;t.gyroBias={-.015f,.23f,.13f};
    t.field.quality=.76f;
    t.field.matrix[0]=t.field.matrix[4]=t.field.matrix[8]=.02f;
    paint(L"profile");
    check(has(Console::CalReset),"reset control");
    press(Console::BiasOn);press(Console::MountOn);
    check(sent.savedBias && sent.savedMount,"saved component toggles");
    press(Console::Response);paint();press(Console::Magnetic);check(sent.magnetic,"magnetic toggle");
    press(4);paint(L"overview");
    press(Console::Timing);
    ui.diag.submitMs={1.01,2.01,2.76,512};
    paint(L"timing");
    check(ui.page==3 && ui.diagPage==1 && has(logId),"diagnostic tabs");
    DestroyWindow(ui.main);
}
}

int wmain(int argc,wchar_t** argv){
    bool images=argc==2 && !wcscmp(argv[1],L"--images");
    if(argc!=1 && !images)return 2;
    if(images)CreateDirectoryW(L"obj\\panelcheck",nullptr);
    Gdiplus::GdiplusStartupInput input; ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&input,nullptr)!=Gdiplus::Ok)return 3;
    int code=0;
    try {
        Surface canvas;
        for(auto locale:{i18n::Language::Simplified,i18n::Language::Traditional,i18n::Language::English})
            for(bool dark:{false,true})run(canvas,locale,dark,images);
        puts("PASS offscreen tracking, calibration and diagnostics, 3 languages x 2 themes");
    } catch(const std::exception& e){ printf("FAIL %s\n",e.what());code=1; }
    Gdiplus::GdiplusShutdown(token);
    return code;
}
