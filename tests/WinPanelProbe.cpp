// Exercise production WinUI pages off-screen, without a device, monitor
// changes, persisted preferences or background checks.
#include "../src/Main.cpp"
#include "CapturePipeline.h"

static void pumpFor(unsigned ms){
    auto start=GetTickCount64();
    MSG m{};
    do {
        while(PeekMessageW(&m,nullptr,0,0,PM_REMOVE)){TranslateMessage(&m);DispatchMessageW(&m);}
        MsgWaitForMultipleObjectsEx(0,nullptr,8,QS_ALLINPUT,MWMO_INPUTAVAILABLE);
    }while(GetTickCount64()-start<ms);
}

// Optional local screenshot export renders the actual visual tree without
// reading pixels from other applications or connecting to a headset.
static void snapshot(ctl::Grid const& root, int page, int sub, int language){
    auto awaitUI=[](auto const& op){
        auto deadline=GetTickCount64()+2500;
        while(op.Status()==winrt::Windows::Foundation::AsyncStatus::Started &&
            GetTickCount64()<deadline)pumpFor(5);
        return op.GetResults();
    };
    media::Imaging::RenderTargetBitmap r;
    awaitUI(r.RenderAsync(root));
    auto buffer=awaitUI(r.GetPixelsAsync());
    if(r.PixelWidth()<=0 || r.PixelHeight()<=0)throw winrt::hresult_error(E_FAIL);
    Gdiplus::Bitmap b(r.PixelWidth(),r.PixelHeight(),r.PixelWidth()*4,PixelFormat32bppPARGB,buffer.data());
    CLSID png{};
    CLSIDFromString(L"{557cf406-1a04-11d3-9a73-0000f81ef32e}",&png);
    auto path=fmt(L"obj\\winui-%d-%d-%d.png",language,page,sub);
    if(b.Save(path.c_str(),&png,nullptr)!=Gdiplus::Ok)throw winrt::hresult_error(E_FAIL);
}

// Exercise the same editor and profile path for all four screens in a
// disposable file. Never read or change the user's saved desktop.
static bool checkPreferences(Console& app){
    wchar_t folder[MAX_PATH]{},path[MAX_PATH]{};
    if(!GetTempPathW(MAX_PATH,folder) || !GetTempFileNameW(folder,L"gtz",0,path))return false;
    app.ini=path;
    const auto previous=app.cfg;
    const auto previousTracking=app.tracking;
    bool ok=app.cfg.prioritizeGT && app.cfg.driverCleanup==1;
    ok &= app.cfg.fastCursor && app.tracking.responsive && app.tracking.guardBias;
    ok &= !app.cfg.sbs && !app.cfg.fullSbsCapture && app.cfg.ipdMm==stereo::defaultIpdMm;
    app.click({Console::fullSbsCaptureId,{},{},false});
    ok &= !app.cfg.fullSbsCapture;
    constexpr unsigned savedHz[]={120,90,60,120};
    constexpr int savedCurves[]={0,55,113,180};
    app.persist(false);
    ok &= app.cfg.recordAudio;
    ok &= app.videoHeight()==2160 && app.videoFps()==60 && app.canSetVideo() && !app.cfg.recordingEye;
    app.setVideoChoice(Console::recordingEyeId,1);
    ok &= !app.cfg.recordingEye;
    app.setVideoChoice(Console::recordingSizeId,1);
    app.setVideoChoice(Console::recordingRateId,1);
    ok &= app.videoHeight()==1440 && app.videoFps()==90;
    app.click({Console::recordAudioId,{},{},false});
    ok &= !app.cfg.recordAudio;
    app.cfg.number=4;
    for(int i=0;i<4;++i){
        ok &= app.cfg.plane[i].curve==0;
        app.cfg.mode[i].hz=savedHz[i];
        app.setCurve(i,savedCurves[i]);
    }
    app.setCurve(0,-1);app.setCurve(3,181);
    auto ratesMatch=[&](bool sbs){
        const auto requests=app.cfg.requests();
        const auto layout=app.layoutModel();
        if(app.cfg.sbs!=sbs || requests.size()!=4 || layout.size()!=4)return false;
        for(int i=0;i<4;++i){
            const unsigned expected=sbs?60u:savedHz[i];
            if(app.cfg.plane[i].curve!=savedCurves[i])return false;
            if(app.cfg.mode[i].hz!=savedHz[i] || requests[i].hz!=expected || layout[i].hz!=expected)
                return false;
        }
        return true;
    };
    ok &= ratesMatch(false);
    app.hasGT=true;app.gtRect={-659,-1080,3181,0};
    ok &= app.modeIssue()!=nullptr;
    app.selectMode(true);
    app.setVideoChoice(Console::recordingSizeId,0);
    app.setVideoChoice(Console::recordingRateId,2);
    ok &= !app.canSetVideo() && app.videoHeight()==1080 && app.videoFps()==60;
    ok &= app.videoSizeLabel()==L"Full-SBS · 3840×1080";
    app.setVideoChoice(Console::recordingEyeId,2);
    ok &= app.canSetVideo() && app.videoHeight()==1440 && app.videoFps()==90 && !app.cfg.fullSbsCapture;
    app.setScreenshotView(1);
    ok &= app.cfg.fullSbsCapture;
    ok &= !app.modeIssue() && !app.modeHint();
    ok &= ratesMatch(true);
    app.gtSignalWidth=1920;app.gtSignalHeight=1080;
    ok &= app.modeIssue()!=nullptr;
    app.gtSignalWidth=app.gtSignalHeight=0;
    app.gtRect={0,0,1920,1080};ok &= app.modeIssue()!=nullptr;
    app.hasGT=false;app.gtRect={};
    app.setIpd(1);ok &= app.cfg.ipdMm==stereo::minIpdMm;
    app.setIpd(100);ok &= app.cfg.ipdMm==stereo::maxIpdMm;
    app.setIpd(67);
    app.running=true;
    app.selectMode(false);app.setIpd(61);
    app.click({Console::cursorId,{},{},false});
    ok &= app.cfg.fastCursor;
    ok &= app.cfg.sbs && app.cfg.ipdMm==67;
    app.running=false;
    // Applying the effective 60 Hz layout must not overwrite 2D preferences.
    app.physical={{0,0,1920,1080}};
    app.layoutDraft=app.layoutModel();
    app.applyLayout();
    ok &= app.layoutDraft.empty() && ratesMatch(true);
    app.physical.clear();
    for(int i=0;i<4;i++)for(int id:{widthId+i*10,distId+i*10}){
        ok &= app.setValue(id,.2) && !app.setValue(id,.19);
        ok &= app.setValue(id,50.) && !app.setValue(id,50.01);
    }
    for(int i=0;i<=100;++i)ok &= Console::snapMeters(i*.5)==(i==0?.2:i*.5);
    for(int i=0;i<4;++i){
        app.selected=i;
        app.slider=widthSliderId;app.setSlider({490,0});
        app.slider=distSliderId;app.setSlider({490+346,0});
        ok &= app.cfg.plane[i].width==.2f && app.cfg.plane[i].distance==50.f;
        app.slider=0;
        ok &= app.setValue(widthId+i*10,2.35+i);
    }
    app.selected=0;
    app.click({Console::priorityId,{},{},false});
    ok &= !app.cfg.prioritizeGT;
    app.click({Console::cursorId,{},{},false});
    app.click({Console::Responsive,{},{},false});
    app.click({Console::GuardBias,{},{},false});
    ok &= !app.cfg.fastCursor && !app.tracking.responsive && !app.tracking.guardBias;
    app.cfg=Settings{};
    app.tracking=previousTracking;
    app.persist(false);
    ok &= !app.cfg.fastCursor && !app.tracking.responsive && !app.tracking.guardBias;
    ok &= app.cfg.count()==4 && !app.cfg.prioritizeGT && app.cfg.sbs && app.cfg.ipdMm==67;
    ok &= !app.cfg.recordAudio && app.cfg.fullSbsCapture && app.captureViewLabel()==wstring(L"双眼 · 3840×1080");
    ok &= app.cfg.recordingEye==2 && app.videoHeight()==1440 && app.videoFps()==90;
    app.setVideoChoice(Console::recordingEyeId,0);
    ok &= app.videoHeight()==1080 && app.videoFps()==60 && app.cfg.fullSbsCapture;
    ok &= ratesMatch(true);
    app.selectMode(false);
    ok &= app.cfg.fullSbsCapture && !app.canSwitchCapture() && app.captureViewLabel()==wstring(L"当前视角");
    ok &= app.videoHeight()==1440 && app.videoFps()==90;
    ok &= ratesMatch(false);
    app.cfg=Settings{};
    app.persist(false);
    ok &= ratesMatch(false);
    for(int i=0;i<4;++i)ok &= app.cfg.plane[i].width==float(2.35+i) && app.cfg.plane[i].distance==50.f;
    for(int mode:{0,2,1}){
        app.cfg.driverCleanup=mode;
        app.persist(true);
        app.cfg.driverCleanup=(mode+1)%3;
        app.persist(false);
        ok &= app.cfg.driverCleanup==mode;
    }
    WritePrivateProfileStringW(L"GT-Zone",L"recordingHeight",L"1200",path);
    WritePrivateProfileStringW(L"GT-Zone",L"recordingEye",L"3",path);
    WritePrivateProfileStringW(L"GT-Zone",L"recordingFps",L"144",path);
    app.persist(false);
    ok &= app.videoHeight()==2160 && app.videoFps()==60 && !app.cfg.recordingEye;
    app.ini.clear();app.cfg=previous;app.tracking=previousTracking;
    DeleteFileW(path);
    return ok;
}

// Export the real WinUI views, with no user settings, personal paths or
// session history. Expand only the off-screen window to fit long pages.
static void handoffScreens(Console& app,ctl::NavigationView const& nav,UINT dpi){
    i18n::set(i18n::Language(1));
    theme::apply(Appearance::Light);
    app.refreshTopology();
    CreateDirectoryW(L"obj\\panel-log",nullptr);
    app.journal.start(L"obj\\panel-log");
    auto resize=[&](int h){
        SetWindowPos(app.main,nullptr,0,0,MulDiv(W,dpi,96),MulDiv(h,dpi,96),
                     SWP_NOMOVE|SWP_NOACTIVATE|SWP_NOZORDER);
        resizeNative();
        pumpFor(90);
    };
    for(int page=0;page<int(std::size(consolePages));++page){
        app.click({page+1,{},{},false});
        app.cfg.number=page==1?4:1;
        auto count=(page==2||page==4)?3:(page==0||page==3||page==5)?2:1;
        for(int sub=0;sub<count;sub++){
            app.trackingPage=page==2?sub:0;
            app.diagPage=page==3?sub:0;
            app.cfg.sbs=(page==0||page==4)&&sub;
            app.cfg.fullSbsCapture=page==4 && sub==1;
            app.cfg.recordingEye=page==4 && sub==2?2:0;
            const bool dark=page==5 && sub;
            app.appearance=dark?Appearance::Dark:Appearance::System;
            theme::apply(dark?Appearance::Dark:Appearance::Light);
            while(app.driver.checking()){app.pollDriver();pumpFor(15);}
            native->tick();resize(H);
            auto scroll=nav.Content().as<ctl::Grid>().Children().GetAt(1).as<ctl::ScrollViewer>();
            if(scroll.ScrollableHeight()>0)resize(H+int(ceil(scroll.ScrollableHeight()))+8);
            scroll.ChangeView(nullptr,winrt::box_value(0.).as<winrt::Windows::Foundation::IReference<double>>(),nullptr,true);
            pumpFor(350);
            if(scroll.ScrollableHeight()>1)throw winrt::hresult_error(E_BOUNDS);
            snapshot(island->root,page,sub,1);
        }
    }
    puts("PASS WinUI handoff: all eight pages, tabs, SBS and dark settings");
}

int main(int argc,char** argv){
    bool screens=argc==2 && std::string_view(argv[1])=="--screens";
    setvbuf(stdout,nullptr,_IONBF,0);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Gdiplus::GdiplusStartupInput input;ULONG_PTR token{};
    Gdiplus::GdiplusStartup(&token,&input,nullptr);
    Console app;
    auto dpi=GetDpiForSystem();
    app.main=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"STATIC",L"GT-Zone offscreen",
        WS_POPUP|WS_CLIPCHILDREN,-8000,-8000,MulDiv(W,dpi,96),MulDiv(H,dpi,96),nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
    if(!app.main)return 1;
    int rc=0;
    try{
        island=std::make_unique<WinUIHost>();
        if(!island->start(app.main)){printf("WinUI error %08X\n",unsigned(island->error));return 2;}
        if(!checkPreferences(app))return 9;
        puts("PASS A-D 60 Hz SBS lock, 2D rates and curvature after layout and reload, geometry, priority, cleanup, signal and IPD");
        app.cfg.number=4;app.physical={{0,0,1920,1080}};app.gtRect=app.physical.front();
        native=std::make_unique<NativePanel>(app,island->root);
        ShowWindow(app.main,SW_SHOWNOACTIVATE);
        pumpFor(250);
        auto nav=island->root.Children().GetAt(0).as<ctl::NavigationView>();
        if(!nav.IsLoaded() || nav.MenuItems().Size()!=8 || nav.ActualWidth()<400)return 3;
        if(argc==2 && std::string_view(argv[1])=="--handoff")handoffScreens(app,nav,dpi);
        else for(int l=1;l<=3;l++){
            i18n::set(i18n::Language(l));theme::apply(l==2?Appearance::Dark:Appearance::Light);
            for(int page=0;page<int(std::size(consolePages));page++){
                app.click({page+1,{},{},false});
                if(app.page!=page)return 37;
                app.cfg.number=page==1?4:1;
                int count=page==2?3:page==3?2:1;
                for(int sub=0;sub<count;sub++){
                    app.trackingPage=page==2?sub:0;app.diagPage=page==3?sub:0;
                    native->tick();pumpFor(75);
                    if(winrt::unbox_value<int>(nav.SelectedItem().as<ctl::NavigationViewItem>().Tag())!=page)return 4;
                    auto content=nav.Content().as<ctl::Grid>();
                    auto stack=content.Children().GetAt(1).as<ctl::ScrollViewer>().Content().as<ctl::StackPanel>();
                    if(!stack.IsLoaded() || stack.ActualWidth()<250 || stack.Children().Size()<2)return 5;
                    auto refreshControl=[&]{
                        auto rows=stack.Children();
                        return rows.GetAt(rows.Size()-1).as<ctl::Border>().Child().as<ctl::Grid>().Children().GetAt(1);
                    };
                    if(screens && ((l==1&&page<=4) || (l==2&&page==5) || (l==3&&(page==2||page==5)))){
                        pumpFor(300);snapshot(island->root,page,sub,l);
                    }
                    if(page==0){
                        auto strip=[&](unsigned index){
                            return stack.Children().GetAt(index).as<ctl::Border>().Child().as<ctl::Grid>()
                                .Children().GetAt(1).as<ctl::StackPanel>().Children();
                        };
                        auto mode=[&]{return strip(4).GetAt(1).as<ctl::ToggleSwitch>();};
                        auto distance=[&]{return strip(5).GetAt(0).as<ctl::Slider>();};
                        if(mode().IsOn() || !mode().IsEnabled())return 15;
                        const auto output=app.cfg.output;
                        mode().IsOn(true);
                        native->tick();pumpFor(75);
                        if(!app.cfg.sbs || !mode().IsOn() || app.cfg.output!=output)return 16;
                        auto ipd=distance();
                        if(ipd.Minimum()!=stereo::minIpdMm || ipd.Maximum()!=stereo::maxIpdMm ||
                           ipd.Value()!=stereo::defaultIpdMm || !ipd.IsEnabled())return 17;
                        if(screens){pumpFor(300);snapshot(island->root,page,1,l);}
                        ipd.Value(67);
                        if(app.cfg.ipdMm!=67 || strip(5).GetAt(1).as<ctl::TextBlock>().Text()!=L"67mm")return 18;
                        ipd.Value(stereo::defaultIpdMm);
                        app.running=true;native->tick();
                        if(mode().IsEnabled() || distance().IsEnabled())return 19;
                        app.running=false;native->tick();
                        app.page=1;native->tick();
                        auto locked=refreshControl().try_as<ctl::TextBlock>();
                        if(!locked || locked.Text()!=L"60Hz")return 21;
                        app.page=0;native->tick();
                        mode().IsOn(false);native->tick();
                        if(app.cfg.sbs || app.cfg.output!=output || mode().IsOn())return 20;
                    }
                    if(page==1){
                        auto picker=refreshControl().try_as<ctl::ComboBox>();
                        if(!picker || !picker.IsEnabled() || picker.Items().Size()!=3 || picker.SelectedIndex()!=2)return 22;
                        auto layoutStrip=[&](unsigned fromEnd){
                            auto rows=stack.Children();
                            return rows.GetAt(rows.Size()-fromEnd).as<ctl::Border>().Child().as<ctl::Grid>()
                                .Children().GetAt(1).as<ctl::StackPanel>().Children();
                        };
                        auto arc=[&]{return layoutStrip(2);};
                        auto sizeSlider=[&](unsigned n){return layoutStrip(n).GetAt(0).as<ctl::Slider>();};
                        auto sizeBox=[&](unsigned n){return layoutStrip(n).GetAt(1).as<ctl::TextBox>();};
                        for(unsigned n:{4u,3u}){
                            auto track=sizeSlider(n);auto box=sizeBox(n);
                            auto& value=n==4?app.cfg.plane[0].width:app.cfg.plane[0].distance;
                            if(track.StepFrequency()!=.5 || track.SmallChange()!=.5 || track.Maximum()!=50)return 49;
                            track.Value(0);
                            if(value!=.2f || box.Text()!=L"0.20")return 50;
                            track.Value(4.5);
                            if(value!=4.5f || box.Text()!=L"4.50")return 51;
                            auto type=[&](const wchar_t* s){
                                box.Focus(ui::FocusState::Programmatic);pumpFor(15);
                                box.Text(s);
                                track.Focus(ui::FocusState::Programmatic);pumpFor(15);
                            };
                            type(L"2.35");
                            if(value!=2.35f || std::abs(track.Value()-2.35)>.00001)return 52;
                            type(L"50.01");
                            if(value!=2.35f || box.Text()!=L"2.35" || app.message.empty())return 53;
                            track.Value(n==4?7.5:3.);
                        }
                        auto curve=[&]{return arc().GetAt(0).as<ctl::Slider>();};
                        auto label=[&]{return arc().GetAt(1).as<ctl::TextBlock>().Text();};
                        if(curve().Minimum()!=0 || curve().Maximum()!=180 || curve().StepFrequency()!=1 ||
                           curve().Value()!=0 || label()!=winrt::hstring(i18n::tr(L"平面")))return 31;
                        curve().Value(92);
                        if(app.cfg.plane[0].curve!=92 || label()!=L"92°")return 32;
                        app.selected=3;app.running=true;native->tick();
                        if(!curve().IsEnabled() || curve().Value()!=0)return 33;
                        sizeSlider(4).Value(50);sizeSlider(3).Value(2.5);
                        if(app.cfg.plane[3].width!=50.f || app.cfg.plane[3].distance!=2.5f ||
                           app.cfg.plane[0].width!=7.5f || app.cfg.plane[0].distance!=3.f)return 54;
                        curve().Value(180);
                        if(app.cfg.plane[3].curve!=180 || app.cfg.plane[0].curve!=92 || label()!=L"180°")return 34;
                        curve().Value(0);
                        app.selected=0;app.running=false;native->tick();
                        if(curve().Value()!=92 || sizeBox(4).Text()!=L"7.50" || sizeBox(3).Text()!=L"3.00")return 35;
                        curve().Value(0);
                        if(app.cfg.plane[0].curve!=0 || label()!=winrt::hstring(i18n::tr(L"平面")))return 36;
                    }
                    auto toggleAt=[&](unsigned index){
                        return stack.Children().GetAt(index).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::ToggleSwitch>();
                    };
                    if(page==4){
                        if(!Console::captureNotice(S_OK,S_OK,0).empty())return 47;
                        auto notice=Console::captureNotice(E_FAIL,E_ACCESSDENIED,17);
                        if(notice.find(i18n::tr(L"系统声音不可用，仅录画面"))==wstring::npos ||
                           notice.find(L"0x80004005")==wstring::npos || notice.find(L"17")==wstring::npos)return 48;
                        auto control=[&](unsigned index){
                            return stack.Children().GetAt(index).as<ctl::Border>().Child().as<ctl::Grid>()
                                .Children().GetAt(1);
                        };
                        auto captureButton=[&](unsigned index){
                            return control(index).as<ctl::StackPanel>().Children().GetAt(1).as<ctl::Button>();
                        };
                        auto eye=[&]{return control(5).as<ctl::ComboBox>();};
                        auto resolution=[&]{return control(5+app.cfg.sbs).as<ctl::ComboBox>();};
                        auto fps=[&]{return control(6+app.cfg.sbs).as<ctl::ComboBox>();};
                        auto sound=[&]{return toggleAt(7+app.cfg.sbs);};
                        auto view=[&]{return control(8+app.cfg.sbs).as<ctl::ComboBox>();};
                        auto selected=[](ctl::ComboBox const& box){return winrt::unbox_value<winrt::hstring>(box.SelectedItem());};
                        if(captureButton(1).IsEnabled() || captureButton(2).IsEnabled() ||
                           view().IsEnabled() || !control(10).as<ctl::Button>().IsEnabled())return 38;
                        if(!sound().IsOn() || !sound().IsEnabled() ||
                           resolution().Items().Size()!=3 || resolution().SelectedIndex()!=2 ||
                           fps().Items().Size()!=3 || fps().SelectedIndex()!=0)return 43;
                        sound().IsOn(false);native->tick();
                        if(app.cfg.recordAudio || sound().IsOn())return 44;
                        app.running=true;app.diag.live=true;native->tick();
                        auto checkMono=[&]{
                            for(int i:{2,0,1})for(int j:{0,2,1}){
                                if(!resolution().IsEnabled() || !fps().IsEnabled())return false;
                                resolution().SelectedIndex(i);fps().SelectedIndex(j);native->tick();
                                if(app.videoHeight()!=unsigned(presets[i][1]) || app.videoFps()!=refreshRates[j] ||
                                   resolution().SelectedIndex()!=i || fps().SelectedIndex()!=j)return false;
                            }
                            return true;
                        };
                        if(!checkMono())return 69;
                        {
                            gt_capture::Pipeline flat;
                            flat.attach(app.session.capture,false,120,true);
                            app.captureAction(Console::recordId);native->tick();
                            if(!app.session.capture.preparing() || resolution().IsEnabled() || fps().IsEnabled())return 71;
                            app.setVideoChoice(Console::recordingSizeId,0);
                            app.setVideoChoice(Console::recordingRateId,2);
                            if(app.videoHeight()!=1440 || app.videoFps()!=90)return 72;
                            flat.stop();native->tick();
                        }
                        app.diag.live=false;
                        app.cfg.sbs=true;app.running=true;native->tick();
                        if(captureButton(1).IsEnabled() || captureButton(2).IsEnabled() || !view().IsEnabled() ||
                           selected(view())!=winrt::hstring(i18n::tr(L"左眼 · 1920×1080")))return 39;
                        if(!eye().IsEnabled() || eye().Items().Size()!=3 || eye().SelectedIndex()!=0 ||
                           resolution().IsEnabled() || fps().IsEnabled() || resolution().Items().Size()!=1 ||
                           fps().Items().Size()!=1 || selected(resolution())!=L"Full-SBS · 3840×1080" ||
                           selected(fps())!=L"60fps")return 73;
                        app.diag.live=true;native->tick();
                        if(captureButton(1).IsEnabled() || captureButton(2).IsEnabled())return 55;
                        gt_capture::Pipeline recording;
                        recording.attach(app.session.capture,false,60,true);
                        native->tick();
                        if(!captureButton(1).IsEnabled() || !captureButton(2).IsEnabled())return 40;
                        if(!sound().IsEnabled() || sound().IsOn())return 45;
                        sound().IsOn(true);native->tick();
                        if(!app.cfg.recordAudio || app.cfg.fullSbsCapture)return 46;
                        for(int side:{1,2}){
                            eye().SelectedIndex(side);native->tick();
                            if(app.cfg.recordingEye!=unsigned(side) || eye().SelectedIndex()!=side ||
                               selected(eye())!=winrt::hstring(i18n::tr(recordingEyes[side])) ||
                               app.cfg.fullSbsCapture || !checkMono())return 75;
                        }
                        view().SelectedIndex(1);native->tick();
                        if(!app.cfg.fullSbsCapture || !sound().IsOn() || app.cfg.recordingEye!=2 ||
                           selected(view())!=winrt::hstring(i18n::tr(L"双眼 · 3840×1080")))return 41;
                        app.captureAction(Console::recordId);native->tick();
                        if(!app.session.capture.preparing() || view().IsEnabled() || eye().IsEnabled() ||
                           resolution().IsEnabled() || fps().IsEnabled() ||
                           sound().IsEnabled() || !captureButton(2).IsEnabled())return 56;
                        app.setVideoChoice(Console::recordingEyeId,0);
                        if(app.cfg.recordingEye!=2)return 76;
                        recording.pause();native->tick();
                        if(captureButton(1).IsEnabled() || captureButton(2).IsEnabled())return 57;
                        app.stopping=true;native->tick();
                        if(captureButton(1).IsEnabled() || captureButton(2).IsEnabled() || view().IsEnabled())return 42;
                        recording.stop();
                        app.cfg.recordingEye=0;
                        app.diag.live=app.stopping=app.running=app.cfg.sbs=app.cfg.fullSbsCapture=false;
                        native->tick();
                        if(resolution().SelectedIndex()!=1 || fps().SelectedIndex()!=1)return 74;
                        resolution().SelectedIndex(2);fps().SelectedIndex(0);native->tick();
                    }
                    if(page==5){
                        while(app.driver.checking()){app.pollDriver();pumpFor(15);}
                        native->tick();pumpFor(60);
                        auto driverActions=stack.Children().GetAt(9).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::StackPanel>().Children();
                        if(driverActions.Size()!=2 || !driverActions.GetAt(0).as<ctl::Button>().IsEnabled() ||
                           driverActions.GetAt(1).as<ctl::Button>().IsEnabled()!=app.driver.repairable())return 68;
                        auto priority=toggleAt(3);
                        if(!priority.IsOn())return 10;
                        priority.IsOn(false);
                        if(app.cfg.prioritizeGT)return 11;
                        priority.IsOn(true);
                        if(!app.cfg.prioritizeGT)return 12;
                        auto cursor=toggleAt(4);
                        if(!cursor.IsOn() || !cursor.IsEnabled())return 23;
                        cursor.IsOn(false);
                        if(app.cfg.fastCursor)return 24;
                        cursor.IsOn(true);
                        if(!app.cfg.fastCursor)return 25;
                        auto cleanup=stack.Children().GetAt(8).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::ComboBox>();
                        if(cleanup.Items().Size()!=3 || cleanup.SelectedIndex()!=1)return 13;
                        for(int mode:{0,2,1}){
                            cleanup.SelectedIndex(mode);
                            if(app.cfg.driverCleanup!=mode)return 14;
                        }
                        app.running=true;native->tick();
                        if(toggleAt(4).IsEnabled())return 26;
                        app.running=false;native->tick();
                    }
                    if(page==2 && !sub){
                        auto responsive=toggleAt(4),guard=toggleAt(5);
                        if(!responsive.IsOn() || !guard.IsOn())return 27;
                        auto read=stack.Children().GetAt(8).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::ComboBox>();
                        read.SelectedIndex(2);
                        if(app.tracking.reading!=2)return 7;
                        responsive.IsOn(false);
                        if(app.tracking.responsive || !app.tracking.guardBias || app.tracking.reading!=2)return 28;
                        guard.IsOn(false);
                        if(app.tracking.guardBias || app.tracking.reading!=2)return 29;
                        responsive.IsOn(true);guard.IsOn(true);
                        if(!app.tracking.responsive || !app.tracking.guardBias)return 30;
                        read.SelectedIndex(0);
                        if(app.tracking.reading!=0)return 8;
                    }
                    if(page==2 && sub==2){
                        for(auto step:{CalStep::Bias,CalStep::Wear,CalStep::Neutral,CalStep::Nod,CalStep::Return,
                                CalStep::Field,CalStep::RetryField,CalStep::Review,CalStep::Failed,CalStep::Idle}){
                            app.sample.calibration.step=step;native->tick();pumpFor(10);
                        }
                    }
                }
            }
            printf("PASS WinUI language %d: eight pages, 9 presets for 2D/left/right, fixed Full-SBS, capture gating, IPD, audio, cursor, stabilization and diagnostics\n",l);
        }
    }catch(winrt::hresult_error const& ex){
        printf("WinUI page %d.%d 0x%08X %ls\n",app.page,app.trackingPage,unsigned(ex.code().value),ex.message().c_str());
        rc=6;
    }
    endNative();DestroyWindow(app.main);Gdiplus::GdiplusShutdown(token);
    winrt::uninit_apartment();
    return rc;
}
