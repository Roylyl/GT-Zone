    // The board uses a single coordinate space. GetCurrentPoint(board)
    // removes both the Viewbox scale and the monitor DPI before snapping.
    void displayBoard(const vector<DisplayRequest>& model) {
        ctl::Canvas board;
        board.Width(640);
        board.Height(178);
        RECT bounds{};
        for(auto r:app.physical)UnionRect(&bounds,&bounds,&r);
        for(auto& screen:model){
            auto r=layout::rect(screen);
            UnionRect(&bounds,&bounds,&r);
        }
        const double ratio=std::min(612./std::max(1L,bounds.right-bounds.left),
                                    158./std::max(1L,bounds.bottom-bounds.top));
        const double cx=(bounds.left+bounds.right)*.5,cy=(bounds.top+bounds.bottom)*.5;
        struct Drag {
            int index=-1;
            unsigned pointer{};
            winrt::Windows::Foundation::Point start{};
        };
        auto drag=std::make_shared<Drag>();
        using Sender=winrt::Windows::Foundation::IInspectable;
        using Event=ui::Input::PointerRoutedEventArgs;
        auto tile=[&](RECT r,int i){
            const bool active=i>=0 && i==app.selected;
            const double x=321+(r.left-cx)*ratio,y=90+(r.top-cy)*ratio;
            const double w=std::max(10.,(r.right-r.left)*ratio-2);
            const double h=std::max(10.,(r.bottom-r.top)*ratio-2);
            const auto name=i>=0?wstring(1,wchar_t('A'+i)):
                wstring(EqualRect(&r,&app.gtRect)?L"GT":L"物理屏");
            const auto pixels=fmt(L"%ld×%ld",r.right-r.left,r.bottom-r.top);
            ctl::Border item;
            item.Width(w);item.Height(h);
            item.CornerRadius({7,7,7,7});
            item.Background(brush(active?0x0067C0:i<0?(dark()?0x424448:0xDFE2E7):
                                                     (dark()?0x254667:0xC9E2FA)));
            ctl::Canvas::SetLeft(item,x);ctl::Canvas::SetTop(item,y);
            board.Children().Append(item);
            ctl::StackPanel lines;
            lines.VerticalAlignment(ui::VerticalAlignment::Center);
            lines.IsHitTestVisible(false);
            auto caption=[&](const wstring& value,double size,bool bold){
                auto label=text(value,size,bold);
                label.HorizontalAlignment(ui::HorizontalAlignment::Center);
                label.MaxLines(1);
                if(active)label.Foreground(brush(0xffffff));
                lines.Children().Append(label);
            };
            if(w>18 && h>15)caption(name,std::min(20.,h*.60),true);
            if(w>92 && h>55)caption(pixels,12,false);
            item.Child(lines);
            if(i<0 || app.waiting || app.stopping)return;
            item.ManipulationMode(ui::Input::ManipulationModes::None);
            item.PointerPressed([this,drag,i](const Sender& sender,const Event& e){
                if(drag->index>=0 || app.waiting || app.stopping)return;
                auto target=sender.as<ctl::Border>();
                auto at=e.GetCurrentPoint(target.Parent().as<ctl::Canvas>());
                if(!at.Properties().IsLeftButtonPressed() || !target.CapturePointer(e.Pointer()))return;
                drag->index=i;
                drag->pointer=e.Pointer().PointerId();
                drag->start=at.Position();
                ctl::Canvas::SetZIndex(target,1);
                target.Opacity(.82);
                e.Handled(true);
            });
            item.PointerMoved([drag,i,x,y](const Sender& sender,const Event& e){
                if(drag->index!=i || drag->pointer!=e.Pointer().PointerId())return;
                auto target=sender.as<ctl::Border>();
                auto pt=e.GetCurrentPoint(target.Parent().as<ctl::Canvas>()).Position();
                ctl::Canvas::SetLeft(target,x+pt.X-drag->start.X);
                ctl::Canvas::SetTop(target,y+pt.Y-drag->start.Y);
                e.Handled(true);
            });
            item.PointerReleased([this,drag,i,ratio](const Sender& sender,const Event& e){
                if(drag->index!=i || drag->pointer!=e.Pointer().PointerId())return;
                auto target=sender.as<ctl::Border>();
                auto pt=e.GetCurrentPoint(target.Parent().as<ctl::Canvas>()).Position();
                drag->index=-1;
                target.ReleasePointerCapture(e.Pointer());
                e.Handled(true);
                if(i>=app.cfg.count() || app.waiting || app.stopping){refresh();return;}
                app.selected=i;
                double dx=pt.X-drag->start.X,dy=pt.Y-drag->start.Y;
                if(std::abs(dx)+std::abs(dy)>4){
                    auto draft=app.layoutModel();
                    int left=draft[i].left+int(std::round(dx/ratio));
                    int top=draft[i].top+int(std::round(dy/ratio));
                    if(layout::snap(app.physical,draft,i,left,top,int(10/ratio))){
                        app.layoutDraft=std::move(draft);
                        app.message.clear();
                    }else if(!layout::valid(app.physical,draft))app.message=L"屏幕边缘未相连";
                }
                refresh();
            });
            auto cancel=[this,drag,i](const Sender&,const Event& e){
                if(drag->index!=i || drag->pointer!=e.Pointer().PointerId())return;
                drag->index=-1;
                refresh();
            };
            item.PointerCanceled(cancel);
            item.PointerCaptureLost(cancel);
        };
        for(auto r:app.physical)tile(r,-1);
        for(int i=0;i<int(model.size());++i)tile(layout::rect(model[i]),i);
        ctl::Viewbox view;
        view.Child(board);
        view.Stretch(media::Stretch::Uniform);
        view.MaxHeight(178);
        add(view);
    }

    void sizeRow(const wchar_t* name,int i,int id){
        auto current=[this,i,id]{
            const auto& p=app.cfg.plane[i];
            return std::round(double(id==widthId?p.width:p.distance)*100)/100;
        };
        auto box=numberInput(fmt(L"%.2f",current()));
        box.MinWidth(82);box.Width(92);
        ctl::Slider slider;
        slider.Width(267);
        // Anchor the ticks at zero. Only the first stop maps to 0.20 m.
        slider.Minimum(0);slider.Maximum(maxPlaneCm/100.);
        slider.StepFrequency(planeStep);slider.SmallChange(planeStep);
        slider.IsThumbToolTipEnabled(false);
        slider.Value(current());
        slider.ValueChanged([this,i,id,current,box](auto const& sender,auto const& e){
            if(building || i!=app.selected || i>=app.cfg.count())return;
            // A typed value can fall between ticks. Never quantize it on write-back.
            if(std::abs(e.NewValue()-current())<.00001)return;
            const auto value=Console::snapMeters(e.NewValue());
            app.setPlaneSize(i,id,value);
            box.Text(fmt(L"%.2f",value));
            if(e.NewValue()!=value)sender.template as<ctl::Slider>().Value(value);
        });
        slider.LostFocus([this](auto const&,auto const&){if(!building)app.persist(true);});
        box.LostFocus([this,i,id,current,weak=winrt::make_weak(slider)](auto const& sender,auto const&){
            if(building || i>=app.cfg.count())return;
            auto field=sender.template as<ctl::TextBox>();
            wstring s(field.Text());
            if(s==fmt(L"%.2f",current()))return;
            if(applyNumber(id+i*10,s)){
                if(auto track=weak.get())track.Value(current());
                app.persist(true);
            }
            field.Text(fmt(L"%.2f",current()));
        });
        auto pair=strip();
        pair.Children().Append(slider);pair.Children().Append(box);
        row(name,pair);
    }

    void layoutPage() {
        countPicker();
        const int i=app.selected=std::clamp(app.selected,0,app.cfg.count()-1);
        const int k=i*10;
        const auto model=app.layoutModel();
        displayBoard(model);
        auto actions=strip();
        actions.Children().Append(button(L"重置排列",Console::resetId,false,!app.waiting));
        actions.Children().Append(button(app.cfg.linkSpace?L"同步空间布局  ·  开":L"同步空间布局  ·  关",
                                         Console::linkId,false,!app.waiting));
        actions.Children().Append(button(app.waiting?L"正在应用":L"应用排列",Console::applyId,
                                         true,!app.waiting && !app.layoutDraft.empty()));
        add(actions);

        auto selectedMode=model[i];
        const bool live=app.running && app.layoutDraft.empty() && app.dest.screens.size()==model.size();
        if(live){
            selectedMode.left=app.dest.screens[i].rect.left;
            selectedMode.top=app.dest.screens[i].rect.top;
        }
        const auto state=live?(app.dest.screens[i].primary?L"主屏":L"已生效"):L"计划";
        auto rate=selectedMode.hz?fmt(L"%uHz",selectedMode.hz):L"—";
        auto tabs=strip();
        for(int j=0;j<app.cfg.count();++j){
            auto tab=button(wstring(1,wchar_t('A'+j)),80+j,i==j);
            tab.MinWidth(42);tab.Width(45);
            tabs.Children().Append(tab);
        }
        auto status=text(fmt(L"%s %d×%d  ·  %s  ·  (%d, %d)",state,selectedMode.width,selectedMode.height,
                             rate.c_str(),selectedMode.left,selectedMode.top),13);
        status.VerticalAlignment(ui::VerticalAlignment::Center);
        tabs.Children().Append(status);
        add(tabs);

        auto& mode=app.cfg.mode[i];
        auto& plane=app.cfg.plane[i];
        auto field=[&](int id,double value,int digits,bool enabled=true){
            auto box=number(id+k,value,digits,enabled);
            box.MinWidth(82);box.Width(92);
            return box;
        };
        auto label=[&](const wstring& value){
            auto t=text(value,13);
            t.VerticalAlignment(ui::VerticalAlignment::Center);
            return t;
        };
        int preset=3;
        vector<wstring> sizes;
        for(auto& p:presets){
            if(mode.width==p[0] && mode.height==p[1])preset=int(sizes.size());
            sizes.push_back(fmt(L"%d×%d",p[0],p[1]));
        }
        sizes.push_back(L"自定义");
        auto resolution=strip();
        auto choose=combo(sizes,preset,[this,i](int n){
            if(n<0 || n>=3 || app.running || i>=app.cfg.count())return;
            auto& d=app.cfg.mode[i];
            if(d.width!=presets[n][0] || d.height!=presets[n][1])app.resetPositions();
            d.width=presets[n][0];d.height=presets[n][1];
        },!app.running);
        choose.MinWidth(145);choose.Width(150);
        resolution.Children().Append(choose);
        resolution.Children().Append(field(wideId,mode.width,0,!app.running));
        resolution.Children().Append(label(L"×"));
        resolution.Children().Append(field(highId,mode.height,0,!app.running));
        row(L"桌面分辨率",resolution);

        auto orientation=strip();
        orientation.Children().Append(label(L"左右(°)"));
        orientation.Children().Append(field(yawId,plane.yaw,1));
        orientation.Children().Append(label(L"上下(°)"));
        orientation.Children().Append(field(pitchId,plane.pitch,1));
        row(L"空间角度",orientation);
        sizeRow(L"宽度(m)",i,widthId);
        sizeRow(L"距离(m)",i,distId);
        auto arc=strip();
        ctl::Slider curve;curve.Width(267);curve.Maximum(maxCurve);curve.StepFrequency(1);
        curve.Value(plane.curve);
        auto angle=text(Console::curveLabel(int(plane.curve)));angle.Width(92);
        curve.ValueChanged([this,i,angle](auto const&,auto const& e){
            if(building || i!=app.selected || i>=app.cfg.count())return;
            app.setCurve(i,int(std::lround(e.NewValue())));
            content(angle,Console::curveLabel(int(app.cfg.plane[i].curve)));
        });
        curve.LostFocus([this](auto const&,auto const&){if(!building)app.persist(true);});
        arc.Children().Append(curve);arc.Children().Append(angle);
        row(fmt(L"%c屏水平弧度",'A'+i),arc);
        if(live || app.cfg.sbs)row(L"刷新率",text(rate));
        else {
            vector<wstring> rates;
            int current=0;
            for(auto hz:refreshRates){
                if(hz==mode.hz)current=int(rates.size());
                rates.push_back(fmt(L"%uHz",hz));
            }
            row(L"刷新率",combo(rates,current,[this,i](int n){
                if(!app.running && !app.cfg.sbs && i<app.cfg.count() && n>=0 && n<int(std::size(refreshRates)))
                    app.cfg.mode[i].hz=refreshRates[n];
            },!app.running));
        }
    }
