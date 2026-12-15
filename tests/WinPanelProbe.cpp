// Exercise production WinUI pages off-screen, without a device, monitor
// changes, persisted preferences or background checks.
#include "../src/Main.cpp"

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
    bool ok=app.cfg.prioritizeGT;
    app.cfg.number=4;
    for(int i=0;i<4;i++)for(int id:{widthId+i*10,distId+i*10}){
        ok &= app.setValue(id,.2) && !app.setValue(id,.19);
        ok &= app.setValue(id,50.) && !app.setValue(id,50.01);
    }
    app.click({Console::priorityId,{},{},false});
    ok &= !app.cfg.prioritizeGT;
    app.cfg=Settings{};
    app.persist(false);
    ok &= app.cfg.count()==4 && !app.cfg.prioritizeGT;
    for(auto& p:app.cfg.plane)ok &= p.width==50.f && p.distance==50.f;
    app.ini.clear();app.cfg=previous;
    DeleteFileW(path);
    return ok;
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
        puts("PASS screen A-D width/distance 0.2-50 m, bounds, profile reload and render priority");
        app.cfg.number=4;app.physical={{0,0,1920,1080}};app.gtRect=app.physical.front();
        native=std::make_unique<NativePanel>(app,island->root);
        ShowWindow(app.main,SW_SHOWNOACTIVATE);
        pumpFor(250);
        auto nav=island->root.Children().GetAt(0).as<ctl::NavigationView>();
        if(!nav.IsLoaded() || nav.MenuItems().Size()!=7 || nav.ActualWidth()<400)return 3;
        for(int l=1;l<=3;l++){
            i18n::set(i18n::Language(l));theme::apply(l==2?Appearance::Dark:Appearance::Light);
            for(int page=0;page<7;page++){
                app.page=page;
                app.cfg.number=page==1?4:1;
                int count=page==2?3:page==3?2:1;
                for(int sub=0;sub<count;sub++){
                    app.trackingPage=page==2?sub:0;app.diagPage=page==3?sub:0;
                    native->tick();pumpFor(75);
                    if(winrt::unbox_value<int>(nav.SelectedItem().as<ctl::NavigationViewItem>().Tag())!=page)return 4;
                    auto content=nav.Content().as<ctl::Grid>();
                    auto stack=content.Children().GetAt(1).as<ctl::ScrollViewer>().Content().as<ctl::StackPanel>();
                    if(!stack.IsLoaded() || stack.ActualWidth()<250 || stack.Children().Size()<2)return 5;
                    if(screens && ((l==1&&page<=3) || (l==2&&page==4) || (l==3&&(page==2||page==4)))){
                        pumpFor(300);snapshot(island->root,page,sub,l);
                    }
                    if(page==4){
                        auto priority=stack.Children().GetAt(3).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::ToggleSwitch>();
                        if(!priority.IsOn())return 10;
                        priority.IsOn(false);
                        if(app.cfg.prioritizeGT)return 11;
                        priority.IsOn(true);
                        if(!app.cfg.prioritizeGT)return 12;
                    }
                    if(page==2 && !sub){
                        auto read=stack.Children().GetAt(6).as<ctl::Border>().Child().as<ctl::Grid>()
                            .Children().GetAt(1).as<ctl::ComboBox>();
                        read.SelectedIndex(2);
                        if(app.tracking.reading!=2)return 7;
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
            printf("PASS WinUI language %d: seven pages, tracking tabs, wizard and diagnostics\n",l);
        }
    }catch(winrt::hresult_error const& ex){
        printf("WinUI page %d.%d 0x%08X %ls\n",app.page,app.trackingPage,unsigned(ex.code().value),ex.message().c_str());
        rc=6;
    }
    endNative();DestroyWindow(app.main);Gdiplus::GdiplusShutdown(token);
    winrt::uninit_apartment();
    return rc;
}
