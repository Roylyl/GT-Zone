// The XAML island is owned by the existing console's STA. All callbacks use
// the same model and actions as the controller, never a second render session.
namespace ui=winrt::Microsoft::UI::Xaml;
namespace ctl=ui::Controls;
namespace media=ui::Media;
class NativePanel {
    Console& app;
    ctl::Grid root;
    ctl::NavigationView nav;
    ctl::StackPanel body;
    ctl::ScrollViewer scroll;
    ctl::TextBlock status,caption;
    ctl::Button start;
    vector<std::function<void()>> updates;
    bool dirty=true,building=false;
    int lastPage=-1;
    wstring signature;
    static bool dark(){return theme::dark;}
    static media::SolidColorBrush brush(unsigned rgb){
        return media::SolidColorBrush(winrt::Windows::UI::Color{255,BYTE(rgb>>16),BYTE(rgb>>8),BYTE(rgb)});
    }
    static auto accent(){return brush(dark()?0x70c5ff:0x0067c0);}
    static auto label(const wstring& value){return winrt::box_value(winrt::hstring(i18n::tr(value)));}
    static void content(ctl::TextBlock const& t,const wstring& value){
        auto s=i18n::tr(value);
        if(t.Text()!=winrt::hstring(s))t.Text(s);
    }
    static ctl::TextBlock text(wstring value,double size=14,bool bold=false){
        ctl::TextBlock t;
        t.FontSize(size);
        if(bold)t.FontWeight(winrt::Windows::UI::Text::FontWeight{600});
        t.VerticalAlignment(ui::VerticalAlignment::Center);
        t.TextWrapping(ui::TextWrapping::Wrap);
        t.Text(i18n::tr(value));
        return t;
    }
    void add(ui::UIElement const& element){body.Children().Append(element);}
    static ctl::StackPanel strip(){
        ctl::StackPanel p;p.Orientation(ctl::Orientation::Horizontal);p.Spacing(8);return p;
    }
    void title(wstring value){
        auto t=text(value,15,true);t.Margin({2,10,0,3});add(t);
    }
    void row(wstring name,ui::UIElement const& control){
        ctl::Border card;
        card.Background(brush(dark()?0x2d2d2d:0xffffff));
        card.BorderBrush(brush(dark()?0x383838:0xe6e6e6));
        card.BorderThickness({1,1,1,1});card.CornerRadius({7,7,7,7});card.Padding({14,3,14,3});
        ctl::Grid grid;grid.MinHeight(34);
        ctl::ColumnDefinition left,right;
        right.Width({1,ui::GridUnitType::Auto});
        grid.ColumnDefinitions().Append(left);grid.ColumnDefinitions().Append(right);
        auto key=text(name);key.Margin({0,0,12,0});
        grid.Children().Append(key);
        ctl::Grid::SetColumn(control.as<ui::FrameworkElement>(),1);
        grid.Children().Append(control);
        card.Child(grid);add(card);
    }
    void live(wstring key,std::function<wstring()> get,bool blue=false){
        auto value=text(L"");value.MaxWidth(390);value.TextAlignment(ui::TextAlignment::Right);
        if(blue)value.Foreground(accent());else value.Opacity(.78);
        row(key,value);
        updates.emplace_back([value,get=std::move(get)]{content(value,get());});
    }
    void refresh(){dirty=true;}
    void action(int id){
        app.click({id,{},{},false});
        refresh();
    }
    ctl::Button button(wstring name,int id,bool primary=false,bool enabled=true){
        ctl::Button b;b.Content(label(name));b.IsEnabled(enabled);
        if(primary){
            auto style=ui::Application::Current().Resources().TryLookup(winrt::box_value(L"AccentButtonStyle"));
            if(style)b.Style(style.as<ui::Style>());
            else { b.Background(accent());b.Foreground(brush(dark()?0x000000:0xffffff)); }
        }
        b.Click([this,id](auto const&,auto const&){if(!building)action(id);});
        return b;
    }
    ctl::ComboBox combo(const vector<wstring>& names,int selection,std::function<void(int)> fn,bool enabled=true){
        ctl::ComboBox box;box.MinWidth(176);box.MaxWidth(330);
        for(auto& s:names)box.Items().Append(label(s));
        box.SelectedIndex(selection);box.IsEnabled(enabled);
        box.SelectionChanged([this,fn=std::move(fn)](auto const& sender,auto const&){
            if(building)return;
            int choice=sender.template as<ctl::ComboBox>().SelectedIndex();
            if(choice>=0){app.message.clear();fn(choice);app.change();refresh();}
        });
        return box;
    }
    ctl::TextBox numberInput(const wstring& initial,bool enabled=true){
        ctl::TextBox t;t.Width(100);t.MaxLength(10);t.IsEnabled(enabled);
        t.Text(initial);
        t.KeyDown([this](auto const&,ui::Input::KeyRoutedEventArgs const& e){
            if(e.Key()==winrt::Windows::System::VirtualKey::Enter){
                e.Handled(true);center.Focus(ui::FocusState::Programmatic);
            }
        });
        return t;
    }
    bool applyNumber(int id,const wstring& s){
        wchar_t* end=nullptr;
        auto v=wcstod(s.c_str(),&end);
        if(end!=s.c_str() && !*end && app.setValue(id,v))return true;
        app.message=app.valueError(id);
        return false;
    }
    ctl::TextBox number(int id,double value,int decimals,bool enabled=true){
        auto initial=fmt(L"%.*f",decimals,value);
        auto t=numberInput(initial,enabled);
        t.LostFocus([this,id,initial](auto const& sender,auto const&){
            if(building)return;
            auto field=sender.template as<ctl::TextBox>();
            wstring s(field.Text());
            if(s==initial)return;
            if(!applyNumber(id,s))field.Text(initial);
            refresh();
        });
        return t;
    }
    ctl::ToggleSwitch toggle(wstring name,int id,bool on,bool enabled=true){
        ctl::ToggleSwitch t;t.OnContent(nullptr);t.OffContent(nullptr);t.MinWidth(0);t.IsOn(on);t.IsEnabled(enabled);
        t.Toggled([this,id](auto const&,auto const&){if(!building)action(id);});row(name,t);
        return t;
    }
    void countPicker(){
        row(L"虚拟屏数量",combo({L"1块虚拟屏",L"2块虚拟屏",L"3块虚拟屏",L"4块虚拟屏"},app.cfg.count()-1,[this](int n){
            app.cfg.number=n+1;app.resetPositions();app.selected=std::min(n,app.selected);
            if(app.cfg.linkSpace)layout::sync(app.layoutModel(),app.cfg.plane);
            app.page=1;
        },!app.running));
    }
    void displayMode(){
        auto choices=strip();
        auto flat=text(L"2D模式"),stereoLabel=text(L"SBS-3D模式");
        (app.cfg.sbs?flat:stereoLabel).Opacity(.65);
        ctl::ToggleSwitch toggle;
        toggle.OnContent(nullptr);toggle.OffContent(nullptr);toggle.MinWidth(0);
        toggle.IsOn(app.cfg.sbs);toggle.IsEnabled(!app.running);
        toggle.Toggled([this](auto const& sender,auto const&){
            if(building || app.running)return;
            app.message.clear();
            app.selectMode(sender.template as<ctl::ToggleSwitch>().IsOn());
            refresh();
        });
        choices.Children().Append(flat);choices.Children().Append(toggle);choices.Children().Append(stereoLabel);
        row(L"显示模式",choices);
        if(app.cfg.sbs){
            auto p=strip();
            ctl::Slider ipd;ipd.Width(250);ipd.Minimum(stereo::minIpdMm);ipd.Maximum(stereo::maxIpdMm);
            ipd.StepFrequency(1);ipd.Value(app.cfg.ipdMm);ipd.IsEnabled(!app.running);
            auto value=text(fmt(L"%dmm",app.cfg.ipdMm));value.Width(56);
            ipd.ValueChanged([this,value](auto const&,auto const& e){
                if(building || app.running)return;
                app.setIpd(int(std::lround(e.NewValue())));
                content(value,fmt(L"%dmm",app.cfg.ipdMm));
            });
            ipd.LostFocus([this](auto const&,auto const&){if(!building)app.persist(true);});
            p.Children().Append(ipd);p.Children().Append(value);
            row(L"瞳距",p);
        }
        if(auto info=app.modeHint()){
            auto hint=text(info,12);
            hint.Margin({14,2,14,0});hint.Opacity(.78);add(hint);
        }
    }
    void home(){
        title(L"连接与输出");
        live(L"眼镜",[this]{return app.gtNote;});
        live(L"GT头部追踪",[this]{return app.sample.liveGT()?fmt(L"追踪中 · %.0fHz",app.sample.hz):wstring(L"等待姿态数据");},true);
        auto items=outputLabels;
        if(!app.hasDesktop)items.resize(1);
        row(L"画面输出",combo(items,app.hasDesktop?int(app.cfg.output):0,[this](int n){
            app.cfg.output=n && app.hasDesktop?OutputMode::Both:OutputMode::GT;
        },!app.running));
        displayMode();
        title(L"工作区");countPicker();
        row(L"分辨率与摆放",button(L"显示排列",2));
        toggle(L"自动将GT窗口移到A屏",Console::autoMoveId,app.autoMove);
        if(app.canRecover())add(button(L"找回窗口",Console::recoverId));
        title(L"画面");
        live(L"虚拟桌面A",[this]{auto d=app.cfg.mode[0];return fmt(L"%d×%d  ·  %uHz",d.width,d.height,app.cfg.refresh(0));});
        live(L"GPU源纹理",[this]{auto& r=app.diag.rates;return app.diag.live?
            fmt(L"%d×%d   →   %d×%d",r.widths[0],r.heights[0],r.outputWidth,r.outputHeight):wstring(L"原始分辨率");});
    }
    #include "WinLayout.inl"
    void slide(wstring name,int value,int max,bool prediction){
        auto p=strip();ctl::Slider slider;slider.Width(250);slider.Maximum(max);slider.StepFrequency(1);
        slider.Value(value);
        auto v=text(fmt(prediction?L"%dms":L"%d%%",value));v.Width(56);
        slider.ValueChanged([this,prediction,v](auto const&,auto const& e){
            if(building)return;
            int n=int(std::lround(e.NewValue()));
            if(prediction)app.cfg.prediction=n;else app.cfg.stability=n;
            content(v,fmt(prediction?L"%dms":L"%d%%",n));app.change();
        });
        p.Children().Append(slider);p.Children().Append(v);row(name,p);
    }
    void tracking(){
        auto p=strip();
        const wchar_t* names[]={L"响应与稳定性",L"轴向校正",L"传感器校准"};
        for(int i=0;i<3;i++)p.Children().Append(button(names[i],Console::Response+i,i==app.trackingPage));
        add(p);
        auto& o=app.tracking;
        if(app.trackingPage==2){wizard();return;}
        if(app.trackingPage==1){
            title(L"轴向校正");
            row(L"轴顺序",combo(orders,app.cfg.axes.order,[this](int n){app.cfg.axes.order=n;}));
            const wchar_t* axes[]={L"偏航 · 向右转头",L"俯仰 · 抬头",L"侧倾 · 向右倾斜"};
            for(int i=0;i<3;i++)toggle(i18n::tr(axes[i])+L"   ·   "+i18n::tr(L"反向"),flipId+i,app.cfg.axes.reverse[i]);
            title(L"佩戴姿态");
            live(L"偏航",[this]{return fmt(L"%+.2f°",app.angles.yaw);},true);
            live(L"俯仰",[this]{return fmt(L"%+.2f°",app.angles.pitch);},true);
            live(L"侧倾",[this]{return fmt(L"%+.2f°",app.angles.roll);},true);
            return;
        }
        title(L"基础设置");
        slide(L"运动预测",app.cfg.prediction,15,true);
        if(!o.reading)slide(L"静止稳像强度",app.cfg.stability,100,false);
        else row(L"静止稳像强度",text(L"由阅读防抖接管"));
        toggle(L"动态稳像",Console::Responsive,o.responsive);
        toggle(L"防止零偏误校准",Console::GuardBias,o.guardBias);
        row(L"水平视场角(°)",number(fovId,app.cfg.fov,1));
        title(L"实验性功能");
        row(L"阅读防抖",combo({L"关闭",L"低",L"中",L"高",L"极强"},o.reading,[this](int i){app.trackAction(Console::ReadOff+i);}));
        toggle(L"阅读保持",Console::Hold,o.reading&&!o.disableHold,o.reading!=0);
        toggle(L"自适应运动预测",Console::Predict,o.adaptivePrediction);
        toggle(L"静止零偏修正",Console::Refine,o.refineBias);
        toggle(L"渲染前取姿态",Console::Late,app.cfg.latePose);
        if(o.field.valid())toggle(L"磁力计防漂移",Console::Magnetic,o.magnetic);
        else row(L"磁力计防漂移",button(L"前往校准",Console::Wizard));
    }
    static ctl::FontIcon icon(const wchar_t* glyph,double size=18){
        ctl::FontIcon i;i.Glyph(glyph);i.FontSize(size);i.Foreground(accent());return i;
    }
    static ctl::PathIcon navIcon(int index){
        // Every silhouette uses the same 20-unit artboard and 1.5-unit outline.
        // Keeping the empty corner points in the bounds prevents PathIcon from
        // stretching the shorter spectacle lenses to fill the whole icon slot.
        static constexpr const wchar_t* paths[]={
            // Desktop
            L"M3.5 2H16.5Q19 2 19 4.5V13Q19 15.5 16.5 15.5H10.75V17H14V18.5H6V17H9.25V15.5H3.5Q1 15.5 1 13V4.5Q1 2 3.5 2Z "
            L"M3.5 3.5Q2.5 3.5 2.5 4.5V13Q2.5 14 3.5 14H16.5Q17.5 14 17.5 13V4.5Q17.5 3.5 16.5 3.5Z",
            // Display arrangement
            L"M3.5 1.5H7Q9 1.5 9 3.5V7Q9 9 7 9H3.5Q1.5 9 1.5 7V3.5Q1.5 1.5 3.5 1.5Z M3 3H7.5V7.5H3Z "
            L"M13 1.5H16.5Q18.5 1.5 18.5 3.5V7Q18.5 9 16.5 9H13Q11 9 11 7V3.5Q11 1.5 13 1.5Z M12.5 3H17V7.5H12.5Z "
            L"M3.5 11H7Q9 11 9 13V16.5Q9 18.5 7 18.5H3.5Q1.5 18.5 1.5 16.5V13Q1.5 11 3.5 11Z M3 12.5H7.5V17H3Z "
            L"M13 11H16.5Q18.5 11 18.5 13V16.5Q18.5 18.5 16.5 18.5H13Q11 18.5 11 16.5V13Q11 11 13 11Z M12.5 12.5H17V17H12.5Z",
            // Tracking, including the two temples and bridge
            L"M1.2 11L2.9 3.7Q3.2 2.4 4.5 2.4H6V3.9H4.4L3.2 8.9Q6.6 7.2 8.8 10.3Q10 9.7 11.2 10.3Q13.4 7.2 16.8 8.9L15.6 3.9H14V2.4H15.5Q16.8 2.4 17.1 3.7L18.8 11C20.6 18.6 10.3 19.5 10.7 11.8Q10 11.3 9.3 11.8C9.7 19.5 -.6 18.6 1.2 11Z "
            L"M2.5 12.6A2.65 2.9 0 1 0 7.8 12.6A2.65 2.9 0 1 0 2.5 12.6Z M12.2 12.6A2.65 2.9 0 1 0 17.5 12.6A2.65 2.9 0 1 0 12.2 12.6Z",
            // Diagnostics
            L"M5 1.5H15Q18.5 1.5 18.5 5V15Q18.5 18.5 15 18.5H5Q1.5 18.5 1.5 15V5Q1.5 1.5 5 1.5Z "
            L"M5 3Q3 3 3 5V15Q3 17 5 17H15Q17 17 17 15V5Q17 3 15 3Z "
            L"M4 9.6H6.5L8.3 4.6L11.4 12L12.6 9.6H16V11H13.5L11.3 15.4L8.3 8.4L7.5 11H4Z",
            // Recording
            L"M4 3.5H11Q14 3.5 14 6.5V7L17.9 4.5Q19 3.9 19 5.3V14.7Q19 16.1 17.9 15.5L14 13V13.5Q14 16.5 11 16.5H4Q1 16.5 1 13.5V6.5Q1 3.5 4 3.5Z "
            L"M4 5Q2.5 5 2.5 6.5V13.5Q2.5 15 4 15H11Q12.5 15 12.5 13.5V6.5Q12.5 5 11 5Z "
            L"M14 8.8L17.5 6.6V13.4L14 11.2Z M5.25 10A2.25 2.25 0 1 0 9.75 10A2.25 2.25 0 1 0 5.25 10Z",
            // Settings
            L"M8 1H12L12.7 3L14 3.6L16 2.8L18.5 6.5L17.2 8.2V11.8L18.5 13.5L16 17.2L14 16.4L12.7 17L12 19H8L7.3 17L6 16.4L4 17.2L1.5 13.5L2.8 11.8V8.2L1.5 6.5L4 2.8L6 3.6L7.3 3Z "
            L"M9 2.5H11L11.5 4L14 5.2L15.5 4.6L16.7 6.4L15.7 7.7V12.3L16.7 13.6L15.5 15.4L14 14.8L11.5 16L11 17.5H9L8.5 16L6 14.8L4.5 15.4L3.3 13.6L4.3 12.3V7.7L3.3 6.4L4.5 4.6L6 5.2L8.5 4Z "
            L"M6.4 10A3.6 3.6 0 1 0 13.6 10A3.6 3.6 0 1 0 6.4 10Z M7.9 10A2.1 2.1 0 1 0 12.1 10A2.1 2.1 0 1 0 7.9 10Z",
            // About
            L"M1 10A9 9 0 1 0 19 10A9 9 0 1 0 1 10Z M2.5 10A7.5 7.5 0 1 0 17.5 10A7.5 7.5 0 1 0 2.5 10Z "
            L"M8.9 6.3A1.1 1.1 0 1 0 11.1 6.3A1.1 1.1 0 1 0 8.9 6.3Z M9.2 8.8H10.8V14.8H9.2Z",
            // Donate
            L"M10 18.5C7 16 1 12 1 7.4C1 2.1 6.5 .3 10 4.3C13.5 .3 19 2.1 19 7.4C19 12 13 16 10 18.5Z "
            L"M10 16.5C6.5 13.7 2.5 10.4 2.5 7.4C2.5 3.2 7 2.6 10 6.8C13 2.6 17.5 3.2 17.5 7.4C17.5 10.4 13.5 13.7 10 16.5Z"
        };
        static_assert(std::size(paths)==std::size(consolePages));
        wstring markup=L"<PathIcon xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' "
            L"Width='18' Height='18' HorizontalAlignment='Center' VerticalAlignment='Center' "
            L"Data='F0 M0 0L0 0 M20 20L20 20 ";
        markup+=paths[index];markup+=L"'/>";
        auto item=ui::Markup::XamlReader::Load(markup).as<ctl::PathIcon>();
        item.Foreground(accent());
        return item;
    }
    static ctl::PathIcon glasses(){
        // Even-odd rings and a short bridge, sized in device independent pixels.
        media::GeometryGroup lenses;
        for(float x:{4.f,14.f})for(float r:{4.f,2.8f}){
            media::EllipseGeometry rim;
            rim.Center({x,5});rim.RadiusX(r);rim.RadiusY(r*.88);
            lenses.Children().Append(rim);
        }
        media::RectangleGeometry bridge;bridge.Rect({8.f,4.4f,2.f,1.2f});
        lenses.Children().Append(bridge);
        ctl::PathIcon i;i.Data(lenses);i.Foreground(accent());return i;
    }
    void wizard(){
        auto& v=app.sample.calibration;
        auto step=v.step;bool idle=step==CalStep::Idle,review=step==CalStep::Review;
        auto& o=app.tracking;
        auto& data=idle?static_cast<const SensorProfile&>(o):v.draft;
        bool field=step==CalStep::Field || step==CalStep::RetryField;
        int stage=idle || step==CalStep::Bias?0:field || review?2:1;
        auto phases=strip();int n=0;
        for(auto s:{L"陀螺仪",L"佩戴姿态",L"磁力计（可选）"}){
            auto item=text(std::to_wstring(n+1)+L"   "+i18n::tr(s),14,true);
            if(stage==n++)item.Foreground(accent());else item.Opacity(.6);
            item.Margin({0,10,18,10});phases.Children().Append(item);
        }
        add(phases);
        ctl::Border surface;surface.CornerRadius({10,10,10,10});surface.Padding({22,18,22,18});
        surface.Background(brush(dark()?0x263441:0xeaf4ff));
        ctl::StackPanel box;box.Spacing(13);
        if(review || field)box.Children().Append(icon(review?L"\uE73E":L"\uE707",36));
        else{
            auto item=glasses();item.Width(56);item.Height(36);box.Children().Append(item);
        }
        auto hint=text(app.calibrationHint(),16,true);
        hint.TextAlignment(ui::TextAlignment::Center);box.Children().Append(hint);
        if(step==CalStep::Bias || step==CalStep::Neutral || step==CalStep::Nod ||
           step==CalStep::Return || step==CalStep::Field){
            ctl::ProgressBar progress;progress.Maximum(1);
            box.Children().Append(progress);
            auto value=text(L"");value.HorizontalAlignment(ui::HorizontalAlignment::Center);
            box.Children().Append(value);
            updates.emplace_back([this,value,progress]{
                const auto& v=app.sample.calibration;
                progress.Value(v.progress);
                content(value,v.step==CalStep::Field?fmt(L"%.1fs   ·   %.1fHz",v.seconds,app.sample.magHz):
                    v.step==CalStep::Return || v.step==CalStep::Nod?fmt(L"%.1f°",v.angle):fmt(L"%.0f%%",v.progress*100));
            });
        }
        auto tools=strip();tools.HorizontalAlignment(ui::HorizontalAlignment::Center);
        auto choice=[&](wstring label,int id,bool primary=false,bool enabled=true){
            tools.Children().Append(button(label,id,primary,enabled));};
        if(idle){
            if(data.valid())choice(L"恢复默认值",Console::CalReset);
            choice(data.valid()?L"重新校准":L"开始校准",Console::CalStart,true,app.sample.liveGT()&&!app.running);
        }else{
            choice(L"取消",Console::CalCancel);
            if(step==CalStep::Wear)choice(L"准备好了",Console::CalWear,true);
            if(step==CalStep::Failed)choice(L"重新校准",Console::CalStart,true);
            if(review){
                choice(L"校准磁力计",Console::CalMag,false,app.sample.magFresh);
                choice(L"保存校准",Console::CalSave,true);
            }else if(field){
                choice(L"跳过",Console::CalSkip);
                if(step==CalStep::Field)choice(L"完成采集",Console::CalFinish,true,app.sample.magFresh && v.progress>=1);
                else choice(L"重试",Console::CalMag,true,app.sample.magFresh);
            }
        }
        box.Children().Append(tools);surface.Child(box);add(surface);
        title(L"传感器");
        row(L"校准质量",text(data.quality?fmt(L"%.0f%%   ·   RMS %.3f°/s",data.quality*100,data.noise):L"—"));
        row(L"陀螺仪零偏",text(data.quality?fmt(L"%+.3f    %+.3f    %+.3f °/s",
            data.gyroBias.x,data.gyroBias.y,data.gyroBias.z):L"—"));
        row(L"磁场校准",text(data.field.valid()?fmt(L"%.0f%%",data.field.quality*100):
            app.sample.magFresh?L"未校准":L"无有效磁场数据"));
        if(idle && data.valid()){
            toggle(L"使用零偏",Console::BiasOn,o.savedBias);
            toggle(L"佩戴姿态",Console::MountOn,o.savedMount);
        }
    }
    void diagnostics(){
        auto p=strip();
        p.Children().Append(button(L"设备与画面",Console::Overview,!app.diagPage));
        p.Children().Append(button(L"追踪与延迟",Console::Timing,app.diagPage!=0));
        p.Children().Append(button(L"打开记录文件夹",logId));add(p);
        if(!app.diagPage){
            title(L"USB与姿态");
            live(L"设备ID与固件",[this]{return app.sample.device;});
            live(L"当前接口",[this]{return app.sample.interfaceName;});
            live(L"最近收包",[this]{return localTimeOf(app.sample)+fmt(L"   ·   %.1fHz",app.sample.hz);},true);
            live(L"姿态状态",[this]{return i18n::tr(app.sample.status)+fmt(L"   ·   %.1f°/s   ·   %llu",app.sample.speedDps,app.sample.packets);});
            live(L"偏航/俯仰/侧倾",[this]{auto a=app.angles;return fmt(L"%+.2f°    %+.2f°    %+.2f°",a.yaw,a.pitch,a.roll);});
            title(L"捕获与输出");
            for(int i=0;i<app.cfg.count();i++){
                live(fmt(L"虚拟屏%c",'A'+i),[this,i]{
                    auto& r=app.diag.rates;
                    if(!app.diag.live || i>=int(app.dest.screens.size()))return wstring(L"—");
                    return fmt(L"%d×%d   ·   %uHz   ·   %.1ffps",r.widths[i],r.heights[i],app.dest.screens[i].hz,r.captureFps[i]);
                });
            }
            live(L"GT输出",[this]{
                auto& r=app.diag.rates;
                return app.diag.live?fmt(L"%d×%d   ·   %uHz   ·   %.1ffps",r.outputWidth,r.outputHeight,app.dest.hz,r.fps):wstring(L"等待启动");
            },true);
            live(L"DXGI呈现",[this]{
                auto& r=app.diag.rates;
                return app.diag.live && r.dxgiFps>=0?fmt(L"%.1ffps",r.dxgiFps):wstring(L"—");
            });
            live(L"渲染调度",[this]{
                auto& r=app.diag.rates;
                return app.diag.live?fmt(L"%s   ·   GPU %+d",r.mmcss?L"MMCSS":r.cpuBoost?L"CPU ↑":L"CPU",r.gpuPriority):wstring(L"—");
            });
            live(L"累计长帧",[this]{return app.diag.live?std::to_wstring(app.diag.rates.stalls):wstring(L"—");});
            if(app.cfg.output==OutputMode::Both)live(L"实屏预览",[this]{return fmt(L"%.1ffps",app.diag.rates.mirrorFps);});
            return;
        }
        title(L"传感器");
        live(L"校准质量",[this]{return app.tracking.valid()?fmt(L"%.0f%%   ·   RMS %.3f°/s",app.tracking.quality*100,app.tracking.noise):wstring(L"未校准");});
        live(L"磁力计",[this]{return i18n::tr(Console::magLabel(app.sample))+fmt(L"   ·   %.1fHz",app.sample.magHz);},true);
        live(L"磁场XYZ",[this]{auto m=app.sample.magRaw;
            return app.sample.magFresh?fmt(L"%+.2f    %+.2f    %+.2f µT",m.x,m.y,m.z):wstring(L"—");});
        live(L"航向偏差/累计修正",[this]{
            auto& s=app.sample;
            return s.magState==mag::Status::Tracking?fmt(L"%+.3f°   /   %+.3f°",s.magError,s.magCorrection):
                fmt(L"—   /   %+.3f°",s.magCorrection);});
        live(L"阅读保持/预测/融合",[this]{auto& s=app.sample;return s.liveGT()?
            i18n::tr(s.hold?L"保持中":L"跟随")+fmt(L"   /   %.2fms   /   %.1fµs",s.leadMs,s.fusionUs):wstring(L"—");});
        title(i18n::tr(L"软件耗时（ms）")+L"     P50 / P95 / P99");
        auto latency=[this](wstring key,LatencySummary Diagnostics::*member){
            live(key,[this,member]{auto t=app.diag.*member;return t.count?
                fmt(L"%.3f   /   %.3f   /   %.3f",t.p50,t.p95,t.p99):wstring(L"—");},true);
        };
        latency(L"HID收包至Present",&Diagnostics::submitMs);
        latency(L"A屏取到新帧至提交",&Diagnostics::desktopMs);
        latency(L"光标取样到提交",&Diagnostics::cursorMs);
        latency(L"Present调用",&Diagnostics::presentMs);
        latency(L"提交间隔",&Diagnostics::intervalMs);
        latency(L"帧等待",&Diagnostics::waitMs);
        latency(L"WGC取帧与提交复制",&Diagnostics::captureMs);
        live(L"渲染前取姿态",[this]{return fmt(L"跳过提交 %u帧",app.diag.rates.skipped);});
    }
    void recordingPage(){
        title(L"截屏与录屏");
        auto captureRow=[this](const wchar_t* format,const wchar_t* shortcut,ctl::Button const& b){
            auto tools=strip();
            auto keys=text(shortcut,12);keys.Opacity(.74);keys.Margin({0,0,8,0});
            b.MinWidth(146);
            tools.Children().Append(keys);tools.Children().Append(b);row(format,tools);
        };
        auto shot=button(L"截屏",Console::shotId);
        auto record=button(L"开始录屏",Console::recordId,true);
        captureRow(L"PNG",L"Ctrl+Alt+A",shot);
        captureRow(L"MP4",L"Ctrl+Alt+S",record);
        auto progress=text(L"");progress.Foreground(accent());row(L"录制状态",progress);
        title(L"画面与声音");
        if(app.cfg.sbs){
            auto eye=combo(recordingEyes,app.cfg.recordingEye,[this](int i){
                app.setVideoChoice(Console::recordingEyeId,i);
            },app.canSwitchCapture());
            row(L"录屏画面",eye);
            updates.emplace_back([this,eye]{eye.IsEnabled(app.canSwitchCapture());});
        }
        auto size=combo(app.videoPair()?vector<wstring>{app.videoSizeLabel()}:recordingSizes,
            app.videoSizeIndex(),[this](int i){app.setVideoChoice(Console::recordingSizeId,i);},app.canSetVideo());
        auto fps=combo(app.videoPair()?vector<wstring>{recordingRates[0]}:recordingRates,
            app.videoRateIndex(),[this](int i){app.setVideoChoice(Console::recordingRateId,i);},app.canSetVideo());
        row(L"录屏分辨率",size);
        row(L"录屏帧率",fps);
        auto sound=toggle(L"录制系统声音",Console::recordAudioId,app.cfg.recordAudio,app.canSwitchAudio());
        auto view=combo(app.cfg.sbs?screenshotViews:vector<wstring>{app.captureViewLabel()},
            app.cfg.sbs && app.cfg.fullSbsCapture,[this](int i){app.setScreenshotView(i);},app.canSwitchCapture());
        row(L"截屏画面",view);
        title(L"保存位置");
        row(L"Windows桌面",button(L"打开桌面",Console::picturesId));
        auto last=text(L"");last.MaxWidth(390);last.IsTextSelectionEnabled(true);
        last.TextAlignment(ui::TextAlignment::Right);row(L"最近保存",last);
        auto error=text(L"",13);error.Margin({14,3,14,0});
        error.Foreground(brush(dark()?0xff998c:0xc42b1c));add(error);
        // Shortcuts and asynchronous file completion also change this page.
        updates.emplace_back([this,shot,record,size,fps,sound,view,progress,last,error]{
            const auto state=app.capturePanelState();
            shot.IsEnabled(state.canShoot);
            record.IsEnabled(state.canRecord);
            size.IsEnabled(app.canSetVideo());
            fps.IsEnabled(app.canSetVideo());
            view.IsEnabled(app.canSwitchCapture());
            sound.IsEnabled(app.canSwitchAudio());
            auto name=winrt::hstring(i18n::tr(state.recordText));
            if(winrt::unbox_value<winrt::hstring>(record.Content())!=name)record.Content(winrt::box_value(name));
            content(progress,state.status);
            if(last.Text()!=winrt::hstring(state.latest))last.Text(state.latest);
            content(error,state.error);
            error.Visibility(state.error.empty()?ui::Visibility::Collapsed:ui::Visibility::Visible);
        });
    }
    void preferences(){
        title(L"显示设置");
        row(L"外观",combo({L"跟随系统",L"浅色模式",L"深色模式"},int(app.appearance),[this](int n){action(themeId+n);}));
        row(L"语言",combo(languageLabels,int(app.language),[this](int n){
            app.language=i18n::Language(n);app.applyLanguage();app.persist(true);
        }));
        toggle(L"GT优先渲染",Console::priorityId,app.cfg.prioritizeGT,!app.running);
        toggle(L"独立渲染光标",Console::cursorId,app.cfg.fastCursor,!app.running);
        title(L"控制台设置");
        row(L"关闭控制台时",combo(closeLabels,int(app.closeAction),[this](int n){app.closeAction=CloseAction(n);app.persist(true);}));
        title(L"虚拟显示驱动");
        row(L"停止后清理驱动内存",combo(cleanupLabels,app.cfg.driverCleanup,[this](int n){
            app.cfg.driverCleanup=n;app.persist(true);
        },!app.running));
        auto actions=strip();
        actions.Children().Append(button(L"检查驱动",checkDriverId,false,!app.driver.checking()));
        actions.Children().Append(button(L"重装驱动",repairDriverId,false,
                                  !app.running && !app.stopping && app.driver.repairable()));
        row(app.driver.label(),actions);
        if(!app.driverNote.empty())add(text(app.driverNote,13));
    }
    void about(){
        title(L"关于GT-Zone");
        row(L"版本",text(L"2.0.0"));row(L"运行架构",text(L"x64    ·    WinUI 3"));
        row(L"软件许可",button(L"MITNC-1.0",licenseId));row(L"项目主页",button(L"Roylyl/GT-Zone",homeId));
        title(L"软件更新");
        toggle(L"自动检查更新",autoUpdateId,app.autoUpdates);
        auto p=strip();p.Children().Append(button(L"检查更新",updateId,false,!app.update.status().busy));
        p.Children().Append(button(L"查看发行说明",releaseId,app.update.status().available));add(p);
        auto state=text(L"");updates.emplace_back([this,state]{content(state,app.update.status().text);});add(state);
        title(L"诊断日志");
        row(!app.journal.ready()?L"日志写入失败":GetTickCount64()<app.exportedUntil?L"已导出日志":L"正在记录",
            button(L"导出日志",exportId));
    }
    static ctl::Image picture(int index,double height){
        auto res=FindResourceW(nullptr,MAKEINTRESOURCEW(201+index),RT_RCDATA);
        if(!res)throw winrt::hresult_error(E_FAIL);
        auto data=static_cast<const uint8_t*>(LockResource(LoadResource(nullptr,res)));
        auto size=SizeofResource(nullptr,res);
        using namespace winrt::Windows::Storage::Streams;
        winrt::com_ptr<::IStream> com;
        com.attach(SHCreateMemStream(data,size));
        IRandomAccessStream src{nullptr};
        winrt::check_hresult(CreateRandomAccessStreamOverStream(com.get(),BSOS_DEFAULT,winrt::guid_of<IRandomAccessStream>(),winrt::put_abi(src)));
        media::Imaging::BitmapImage bitmap;
        bitmap.SetSource(src);
        ctl::Image img;img.Source(bitmap);img.Height(height);img.Stretch(media::Stretch::Uniform);
        return img;
    }
    void donations(){
        title(L"支持GT-Zone");add(text(L"GT-Zone免费使用，捐赠完全自愿。"));
        if(app.zoom>=0){
            auto b=button(paymentNames[app.zoom],dismissId);b.Content(picture(app.zoom,410));
            b.HorizontalAlignment(ui::HorizontalAlignment::Center);add(b);
            add(button(L"关闭",dismissId));return;
        }
        ctl::Grid g;g.ColumnSpacing(10);
        for(int i=0;i<3;i++){
            g.ColumnDefinitions().Append(ctl::ColumnDefinition{});
            ctl::StackPanel block;block.Spacing(12);
            block.Children().Append(text(paymentNames[i],16,true));
            block.Children().Append(picture(i,210));
            block.Children().Append(text(L"点击放大",13));
            auto b=button(paymentNames[i],codeId+i);b.Content(block);b.HorizontalAlignment(ui::HorizontalAlignment::Stretch);
            b.Padding({6,14,6,12});ctl::Grid::SetColumn(b,i);g.Children().Append(b);
        }
        add(g);title(L"PayPal");row(L"RoyRoylyl",button(L"通过PayPal捐赠",paypalId,true));
    }
    void rebuild(){
        building=true;
        root.RequestedTheme(dark()?ui::ElementTheme::Dark:ui::ElementTheme::Light);
        root.Background(brush(dark()?0x202020:0xf3f3f3));
        for(int i=0;i<int(std::size(consolePages));++i){
            auto item=nav.MenuItems().GetAt(i).as<ctl::NavigationViewItem>();
            item.Content(label(consolePages[i]));
            item.Icon().Foreground(accent());
            if(i==app.page)nav.SelectedItem(item);
        }
        updates.clear();body.Children().Clear();
        caption.Text(i18n::tr(consolePages[app.page]));
        switch(app.page){
            case 0:home();break;
            case 1:layoutPage();break;
            case 2:tracking();break;
            case 3:diagnostics();break;
            case 4:recordingPage();break;
            case 5:preferences();break;
            case 6:about();break;
            case 7:donations();break;
        }
        if(lastPage!=app.page)scroll.ChangeView(nullptr,winrt::box_value(0.).as<winrt::Windows::Foundation::IReference<double>>(),nullptr,true);
        lastPage=app.page;
        start.Content(label(app.running?L"停止虚拟屏":L"启动空间桌面"));
        start.IsEnabled(!app.stopping && !app.driver.repairing() && (app.running || (app.hasGT && !app.modeIssue() && app.sample.liveGT() &&
            app.sample.calibration.step==CalStep::Idle)));
        center.Content(label(L"重新居中"));
        building=false;dirty=false;
    }
    ctl::Button center;
public:
    void detach(){
        building=true;
        updates.clear();
        body.Children().Clear();
        root.Children().Clear();
    }
    NativePanel(Console& a,ctl::Grid const& r):app(a),root(r){
        nav.PaneDisplayMode(ctl::NavigationViewPaneDisplayMode::Left);
        nav.OpenPaneLength(212);
        nav.IsSettingsVisible(false);
        nav.IsBackButtonVisible(ctl::NavigationViewBackButtonVisible::Collapsed);
        nav.IsPaneOpen(true);nav.PaneTitle(L"GT-Zone");
        nav.IsTitleBarAutoPaddingEnabled(false);
        for(int i=0;i<int(std::size(consolePages));++i){
            ctl::NavigationViewItem item;
            item.Icon(navIcon(i));
            item.Content(label(consolePages[i]));
            item.Tag(winrt::box_value(i));nav.MenuItems().Append(item);
        }
        nav.ItemInvoked([this](auto const&,ctl::NavigationViewItemInvokedEventArgs const& e){
            if(!building && e.InvokedItemContainer()){
                int n=winrt::unbox_value<int>(e.InvokedItemContainer().Tag());
                app.zoom=-1;action(n+1);
            }
        });
        ctl::Grid contentGrid;contentGrid.Margin({23,18,23,12});contentGrid.RowSpacing(8);
        for(int i=0;i<4;i++){
            ctl::RowDefinition def;
            def.Height({1,i==1?ui::GridUnitType::Star:ui::GridUnitType::Auto});
            contentGrid.RowDefinitions().Append(def);
        }
        caption=text(L"",25,true);contentGrid.Children().Append(caption);
        body.Spacing(3);body.Padding({0,2,12,8});
        scroll.Content(body);scroll.HorizontalScrollMode(ctl::ScrollMode::Disabled);
        ctl::Grid::SetRow(scroll,1);contentGrid.Children().Append(scroll);
        status=text(L"",12);status.MinHeight(20);status.MaxLines(2);
        ctl::Grid::SetRow(status,2);contentGrid.Children().Append(status);
        ctl::Grid footer;
        auto hints=text(L"Ctrl+Alt+P     Ctrl+Alt+R     Ctrl+Alt+Q",12);hints.Opacity(.7);
        footer.SizeChanged([hints](auto const&,ui::SizeChangedEventArgs const& e){
            hints.Visibility(e.NewSize().Width<545?ui::Visibility::Collapsed:ui::Visibility::Visible);
        });
        footer.Children().Append(hints);
        auto buttons=strip();buttons.HorizontalAlignment(ui::HorizontalAlignment::Right);
        center=button(L"重新居中",centerId);
        start=button(L"启动空间桌面",startId,true);start.MinWidth(148);
        buttons.Children().Append(center);buttons.Children().Append(start);footer.Children().Append(buttons);
        ctl::Grid::SetRow(footer,3);contentGrid.Children().Append(footer);
        nav.Content(contentGrid);root.Children().Append(nav);
        tick();
    }
    void tick(){
        if(building)return;
        const auto& s=app.sample;
        auto& cal=s.calibration;
        const bool showCal=app.page==2 && app.trackingPage==2;
        auto key=std::format(L"{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}/{}",
            app.page,app.trackingPage,app.diagPage,app.running,app.stopping,app.hasGT,app.hasDesktop,
            s.liveGT(),int(cal.step),showCal && cal.progress>=1,showCal && s.magFresh,
            dark(),int(i18n::detail::active.load()),app.waiting,app.dest.screens.size(),app.canRecover(),
            app.update.status().busy,app.update.status().available,GetTickCount64()<app.exportedUntil,
            app.layoutDraft.size(),app.gtNote,app.modeIssue()!=nullptr);
        key+=app.driver.checking()?L"/checking":L"/idle";
        if(app.page==5)key+=app.driver.label()+app.driverNote;
        if(app.cfg.sbs)key+=L"/sbs";
        if(app.page==4 && app.cfg.sbs)key+=std::to_wstring(app.cfg.recordingEye);
        if(dirty || signature!=key){signature=key;rebuild();}
        for(auto& update:updates)update();
        auto note=!app.message.empty()?app.message:app.running?app.diag.note:L"";
        if(note.empty())note=s.liveGT()?L"已连接雷鸟GT":L"等待设备连接";
        if(!app.running && app.message.empty() && app.page!=0 && app.modeIssue())note=app.modeIssue();
        if(app.message.empty() && app.running && GetTickCount64()<app.windowNoticeUntil)note=app.windowNotice;
        if(app.message.empty() && !app.layoutDraft.empty())note=L"排列尚未应用";
        if(app.warnFollow && app.running)note=L"检测到空间键，请确认GT仍在Follow模式。";
        if(!app.mapped)note=L"快捷键冲突，可在输出窗口按Esc停止";
        if(app.stopping)note=L"正在停止捕获并移回窗口…";
        content(status,note);
        status.Foreground(app.message.empty()?accent():brush(dark()?0xff998c:0xc42b1c));
    }
};

static std::unique_ptr<NativePanel> native;
static std::unique_ptr<WinUIHost> island;
static void endNative(){
    if(native)try{native->detach();}catch(winrt::hresult_error const&){}
    native.reset();
    if(island){island->stop();island.reset();}
}
static void nativeError(Console& app,winrt::hresult_error const& ex){
    app.journal.event("ui",fmt(L"WinUI 3 0x%08X %s",unsigned(ex.code().value),ex.message().c_str()));
    app.nativeActive=false;endNative();app.invalidate();
}
static bool beginNative(Console& app){
    try{
        island=std::make_unique<WinUIHost>();
        if(!island->start(app.main)){
            app.journal.event("ui",fmt(L"Windows App Runtime unavailable 0x%08X",unsigned(island->error)));
            endNative();return false;
        }
        native=std::make_unique<NativePanel>(app,island->root);
        app.journal.event("ui",L"WinUI 3");
        return true;
    }catch(winrt::hresult_error const& ex){nativeError(app,ex);return false;}
}
static void tickNative(Console& app){
    try{if(native)native->tick();}
    catch(winrt::hresult_error const& ex){nativeError(app,ex);}
}
static void resizeNative(){if(island)island->resize();}
static void focusNative(){if(island)island->focus();}
