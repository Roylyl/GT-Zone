    const wchar_t* calibrationHint() const {
        auto step=sample.calibration.step;
        bool connected=sample.liveGT();
        const wchar_t* hint=L"将眼镜平放在稳固的桌面上";
        switch(step){
            case CalStep::Bias:hint=L"保持眼镜静止，移动会重新计时";break;
            case CalStep::Wear:hint=L"戴上眼镜，坐直并平视前方";break;
            case CalStep::Neutral:hint=L"保持平视，头部静止";break;
            case CalStep::Nod:hint=L"缓慢低头约15°";break;
            case CalStep::Return:hint=L"回到平视位置，保持静止";break;
            case CalStep::Review:hint=L"可以保存，也可以继续校准磁力计";break;
            case CalStep::Field:hint=L"远离磁吸设备，缓慢左右转头、点头和左右歪头";break;
            case CalStep::RetryField:hint=L"磁场不稳或转动范围不足，请重试";break;
            case CalStep::Failed:hint=L"动作偏差过大，请重新校准";break;
            default:if(running)hint=L"请先停止空间桌面";else if(!connected)hint=L"等待设备连接";break;
        }
        return hint;
    }
// Layout, hit testing and data binding for the native settings pages.
    static const wchar_t* magLabel(const ImuSample& s){
        if(!s.magFresh)return L"无有效磁场数据";
        switch(s.magState){
            case mag::Status::Tracking:return L"修正中";
            case mag::Status::Disturbed:return L"磁场干扰，已回退六轴";
            case mag::Status::Unavailable:return L"无有效磁场数据";
            case mag::Status::Uncalibrated:return L"未校准";
            case mag::Status::Acquiring:return L"等待磁场稳定";
            default:return L"关闭";
        }
    }
    vector<DisplayRequest> layoutModel()const{
        if(!layoutDraft.empty())return layoutDraft;
        vector<DisplayRequest> ds(cfg.mode,cfg.mode+cfg.count());
        if(dest.screens.size()==ds.size()){
            for(int i=0;i<cfg.count();++i){
                auto& r=dest.screens[i].rect;
                ds[i].left=r.left-dest.desktopShift.x;
                ds[i].top=r.top-dest.desktopShift.y;
                ds[i].positioned=true;
                ds[i].width=r.right-r.left;ds[i].height=r.bottom-r.top;
                ds[i].hz=dest.screens[i].hz;
            }
        }else if(!ds[0].positioned || !layout::valid(physical,ds))layout::automatic(physical,ds);
        return ds;
    }
    void resetPositions(){
        layoutDraft.clear();
        for(auto& d:cfg.mode)d.positioned=false;
    }
    void applyLayout(){
        if(layoutDraft.empty())return;
        if(!layout::valid(physical,layoutDraft)){message=L"请将屏幕边缘相连，并避免重叠。";return;}
        if(running){waiting=true;session.arrange(layoutDraft);}
        else{
            std::copy(layoutDraft.begin(),layoutDraft.end(),cfg.mode);
            if(cfg.linkSpace)layout::sync(layoutDraft,cfg.plane);
            layoutDraft.clear();message.clear();persist(true);
        }
    }
    void diagram(Canvas& c,int offset){
        auto all=layoutModel();
        RECT bounds{};
        auto fit=[&](RECT r){UnionRect(&bounds,&bounds,&r);};
        for(auto r:physical)fit(r);
        for(auto& d:all)fit(layout::rect(d));
        diagramScale=std::min(620.f/std::max(1L,bounds.right-bounds.left),157.f/std::max(1L,bounds.bottom-bounds.top));
        int centerX=579+offset,centerY=181;
        auto tile=[&](RECT r,int i){
            auto cx=(bounds.left+bounds.right)/2,cy=(bounds.top+bounds.bottom)/2;
            int x=centerX+int(roundf((r.left-cx)*diagramScale)), y=centerY+int(roundf((r.top-cy)*diagramScale));
            int w=std::max(10,int(roundf((r.right-r.left)*diagramScale))),h=std::max(10,int(roundf((r.bottom-r.top)*diagramScale)));
            if(i>=0)hits.push_back({100+i,c.rect(x,y,w,h),L"",false});
            bool active=i>=0 && i==selected;
            if(i==moving && moving>=0){x+=int((mouse.x-origin.x)/scale);y+=int((mouse.y-origin.y)/scale);}
            c.fade(x+1,y+1,w-2,h-2,std::min({9,(w-2)/2,(h-2)/2}),active?0x3D9DFF:i<0?tone(0xE8EBF1,0x484952):tone(0xDCEFFF,0x344F73),
                active?0x096DDC:i<0?tone(0xD4D9E4,0x36373E):tone(0xBED8FA,0x293F5A));
            wstring name=i<0?(EqualRect(&r,&gtRect)?L"GT":L"物理屏"):wstring(1,wchar_t('A'+i));
            if(h>=16 && w>15)c.label(x,y-(h>57&&w>92?8:0),w,h,name,std::min(22,h-3),active?white:ink,600,DT_CENTER);
            if(h>57&&w>92)c.label(x,y+h/2+7,w,21,fmt(L"%ld×%ld",r.right-r.left,r.bottom-r.top),12,active?white:dim,400,DT_CENTER);
        };
        for(auto r:physical)tile(r,-1);
        for(int i=0;i<cfg.count();++i)if(i!=moving)tile(layout::rect(all[i]),i);
        if(moving>=0)tile(layout::rect(all[moving]),moving);
    }
    void startDrag(int i,POINT pos){
        if(waiting || stopping)return;
        selected=moving=i;mouse=origin=pos;SetCapture(main);invalidate();
    }
    void endDrag(POINT pt){
        if(moving<0)return;
        auto ds=layoutModel();
        auto& d=ds[moving];float s=scale*diagramScale;
        int dx=pt.x-origin.x,dy=pt.y-origin.y;
        if(abs(dx)+abs(dy)>4){
            if(layout::snap(physical,ds,moving,d.left+int(roundf(dx/s)),d.top+int(roundf(dy/s)),int(10/diagramScale))){
                layoutDraft=std::move(ds);message.clear();
            }else if(!layout::valid(physical,ds))message=L"屏幕边缘未相连";
        }
        moving=-1;ReleaseCapture();invalidate();
    }
    int offsetX()const{return collapsed?-58:0;}
    void setSlider(POINT pt){
        float val=std::clamp((pt.x/scale-(490+offsetX()))/346.f,0.f,1.f);
        if(slider==90)cfg.prediction=int(roundf(15*val));
        if(slider==91)cfg.stability=int(roundf(100*val));
        change();
    }
    void paint(HDC dc) {
        Canvas c(dc,scale);hits.clear();sample=session.imu.sample();
        int ox=offsetX(),x=212+ox,w=728,sw=collapsed?62:184;
        c.box(0,0,W,H,bg);c.box(0,0,sw,H,side);c.box(sw-1,0,1,H,border);
        const wchar_t* titles[]={L"空间桌面",L"显示排列",L"头部追踪",L"实时诊断",L"设置",L"关于",L"捐赠"};
        hits.push_back({9,c.rect(10,8,42,36),{},false});
        if(hover==9)c.box(10,8,42,36,highlight,7);
        c.symbol(Canvas::Sidebar,21,16,21,sidebarBlue);
        if(!collapsed){
            c.icon(19,54,34);
            c.label(61,51,122,39,L"GT-Zone",18,ink,600);
        }
        for(int i=0;i<int(std::size(titles));++i){
            int y=(collapsed?58:107)+i*48;
            hits.push_back({1+i,c.rect(10,y,sw-20,43),{},false});
            if(page==i || hover==i+1)c.box(10,y,sw-20,43,page==i?tone(0xD7E2EF,0x2B425D):highlight,9);
            c.sidebarIcon(i,collapsed?18:20,y+9);
            if(!collapsed)c.label(53,y,119,43,titles[i],14,ink,page==i?600:400);
            if(i==5 && update.status().available)c.box(sw-24,y+17,8,8,teal,4);
        }
        bool connected=sample.liveGT();
        c.box(23,H-34,8,8,connected?0x10A37F:0x9298A4,4);
        if(!collapsed)c.label(39,H-44,136,27,connected?L"已连接雷鸟GT":L"等待设备连接",12,dim);
        c.label(x,20,w,35,titles[page],21,ink,600);
        auto heading=[&](int y,const wstring& name){c.label(x+10,y,w-20,24,name,14,ink,600);};
        auto card=[&](int y,int h){c.box(x,y,w,h,border,12);c.box(x+1,y+1,w-2,h-2,cardColor,11);};
        auto line=[&](int y){c.box(x+15,y,w-30,1,border);};
        auto row=[&](int y,const wstring& name,const wstring& value=L"",Color color=dim){
            c.label(x+16,y,209,49,name,14);
            c.label(x+224,y,w-241,49,value,14,color,400,DT_RIGHT);
        };
        auto option=[&](int id,int y,const wstring& label,bool enabled=true){
            button(c,id,x+w-266,y+7,250,35,label,cardColor,ink,enabled,false,true);
        };
        auto toggle=[&](int id,int y,bool on){
            int a=x+w-54;
            c.switchControl(a,y+14,on);
            hits.push_back({id,c.rect(a-8,y+3,55,43),{},false});
        };
        auto tabs=[&](int y){
            for(int i=0;i<cfg.count();++i)button(c,80+i,x+16+55*i,y,49,31,wstring(1,wchar_t('A'+i)),selected==i?teal:light,selected==i?white:ink);
        };
        auto& d=cfg.mode[selected];auto& p=cfg.plane[selected];auto& r=diag.rates;
        const wchar_t* shortcuts[]={L"Ctrl+Alt+P",L"Ctrl+Alt+R",L"Ctrl+Alt+Q"};
        int k=selected*10;
        if(page==0){
            heading(73,L"连接与输出");
            card(104,153);
            row(105,L"眼镜",gtNote,hasGT?teal:dim);line(155);
            row(156,L"GT头部追踪",connected?fmt(L"追踪中 · %.0fHz",sample.hz):L"等待姿态数据",connected?teal:dim);line(206);
            row(207,L"画面输出");option(outId,207,outputLabels[int(cfg.output)],!running);
            heading(289,L"工作区");
            card(320,154);
            row(321,L"虚拟屏数量");option(twoId,321,fmt(L"%d块扩展屏",cfg.count()),!running);line(371);
            row(372,L"分辨率与摆放");
            button(c,2,x+w-138,379,122,35,L"显示排列",light,teal);line(422);
            row(423,L"自动将GT窗口移到A屏");
            button(c,recoverId,x+w-192,430,120,35,L"找回窗口",light,teal,canRecover());
            toggle(autoMoveId,423,autoMove);
            heading(490,L"画面");
            card(521,93);
            wstring stages[]={fmt(L"%d×%d",cfg.mode[0].width,cfg.mode[0].height),
                diag.live?fmt(L"%d×%d",r.widths[0],r.heights[0]):L"原始分辨率",
                L"GT 3DoF",diag.live?fmt(L"%d×%d",r.outputWidth,r.outputHeight):outputLabels[int(cfg.output)]};
            const wchar_t* names[]={L"虚拟桌面A",L"GPU源纹理",L"视角",L"画面输出"};
            for(int i=0;i<4;++i){
                c.label(x+8+180*i,536,170,24,names[i],12,dim,400,DT_CENTER);
                c.label(x+8+180*i,562,170,28,stages[i],15,ink,600,DT_CENTER);
                if(i<3)c.symbol(Canvas::Arrow,x+174+180*i,554,19,0x8A98A9);
            }
        }else if(page==1){
            button(c,twoId,x+w-172,20,172,35,fmt(L"%d块虚拟屏",cfg.count()),light,ink,!running,false,true);
            card(73,257);diagram(c,ox);line(288);
            button(c,resetId,x+11,293,109,31,L"重置排列",cardColor,teal,!waiting);
            button(c,linkId,x+132,293,196,31,cfg.linkSpace?L"同步空间布局  ·  开":L"同步空间布局  ·  关",cfg.linkSpace?green:cardColor,teal,!waiting);
            button(c,applyId,x+w-125,293,112,31,waiting?L"正在应用":L"应用排列",teal,white,!layoutDraft.empty()&&!waiting);
            card(345,260);
            tabs(356);
            auto positions=layoutModel();auto m=positions[selected];
            bool applied=running && layoutDraft.empty() && dest.screens.size()==positions.size();
            if(applied){m.left=dest.screens[selected].rect.left;m.top=dest.screens[selected].rect.top;}
            auto rate=m.hz?fmt(L"%uHz",m.hz):L"—";
            auto state=applied?(dest.screens[selected].primary?L"主屏":L"已生效"):L"计划";
            c.label(x+245,354,w-260,35,fmt(L"%s %d×%d  ·  %s  ·  (%d, %d)",state,m.width,m.height,rate.c_str(),m.left,m.top),13,dim,400,DT_RIGHT);
            line(398);row(400,L"桌面分辨率");
            wstring mode=L"自定义";
            for(auto& sz:presets)if(d.width==sz[0]&&d.height==sz[1])mode=fmt(L"%d×%d",d.width,d.height);
            button(c,resId+k,x+298,407,183,35,mode,light,ink,!running,false,true);
            button(c,wideId+k,x+494,407,95,35,std::to_wstring(d.width),light,ink,!running,true);
            c.label(x+589,407,26,35,L"×",14,dim,400,DT_CENTER);
            button(c,highId+k,x+615,407,95,35,std::to_wstring(d.height),light,ink,!running,true);
            line(450);row(451,L"空间角度");
            c.label(x+280,451,89,49,L"左右(°)",13,dim);
            button(c,yawId+k,x+366,458,118,35,fmt(L"%.1f",p.yaw),light,ink,true,true);
            c.label(x+512,451,81,49,L"上下(°)",13,dim);
            button(c,pitchId+k,x+592,458,118,35,fmt(L"%.1f",p.pitch),light,ink,true,true);
            line(501);row(502,L"尺寸与距离");
            c.label(x+280,502,82,49,L"宽度(m)",13,dim);
            button(c,widthId+k,x+366,509,118,35,fmt(L"%.2f",p.width),light,ink,true,true);
            c.label(x+512,502,81,49,L"距离(m)",13,dim);
            button(c,distId+k,x+592,509,118,35,fmt(L"%.2f",p.distance),light,ink,true,true);
            line(552);row(553,L"刷新率");
            button(c,refreshId+k,x+592,560,118,35,applied?rate:fmt(L"%uHz",d.hz),light,ink,!running,false,true);
        }else if(page==2){
            const wchar_t* sub[]={L"响应与稳定性",L"轴向校正",L"传感器校准"};
            for(int i=0;i<3;++i)button(c,Response+i,x+w-478+160*i,20,154,35,sub[i],
                trackingPage==i?green:light,trackingPage==i?teal:ink);
            if(trackingPage==0){
            heading(73,L"基础设置");
            card(104,171);
            for(int i=0;i<2;++i){
                int y=105+i*59;
                c.label(x+16,y,200,58,i?L"静止稳像强度":L"运动预测",14);
                int a=490+ox,n=i?cfg.stability:cfg.prediction;
                if(i && tracking.reading){
                    c.label(x+240,y,w-257,58,L"由阅读防抖接管",14,dim,400,DT_RIGHT);line(y+58);continue;
                }
                int pos=int(346.f*n/(i?100:15));
                c.box(a,y+27,346,4,border,2);
                if(pos>3)c.box(a,y+27,pos,4,teal,2);
                c.box(a+pos-10,y+20,20,21,0xBEC6D0,10);
                c.box(a+pos-10,y+19,20,20,0xDFE2E7,10);
                c.box(a+pos-9,y+20,18,18,white,9);
                hits.push_back({90+i,c.rect(a-10,y+6,366,46),{},false});
                c.label(a+356,y,75,58,fmt(i?L"%d%%":L"%dms",n),14,dim,500,DT_RIGHT);line(y+58);
            }
            row(224,L"水平视场角(°)");
            button(c,fovId,x+w-134,231,118,35,fmt(L"%.1f",cfg.fov),light,ink,true,true);
            heading(286,L"实验性功能");
            card(316,301);
            row(317,L"阅读防抖");
            const wchar_t* levels[]={L"关闭",L"低",L"中",L"高",L"极强"};
            for(int i=0;i<5;i++)button(c,ReadOff+i,x+w-426+i*83,325,78,33,levels[i],
                tracking.reading==i?teal:light,tracking.reading==i?white:ink);
            line(366);row(367,L"阅读保持",tracking.reading?L"":L"先开启阅读防抖");
            if(tracking.reading)toggle(Hold,367,!tracking.disableHold);
            line(416);row(417,L"自适应运动预测");toggle(Predict,417,tracking.adaptivePrediction);
            line(466);row(467,L"静止零偏修正");toggle(Refine,467,tracking.refineBias);
            line(516);row(517,L"渲染前取姿态");toggle(Late,517,cfg.latePose);
            line(566);row(567,L"磁力计防漂移");
            if(tracking.field.valid())toggle(Magnetic,567,tracking.magnetic);
            else button(c,Wizard,x+w-181,574,165,34,L"前往校准",green,teal);
            }else if(trackingPage==1){
            heading(73,L"轴向校正");
            card(104,201);
            row(105,L"轴顺序");option(axisId,105,orders[cfg.axes.order]);line(155);
            float a[]={angles.yaw,angles.pitch,angles.roll};
            const wchar_t* axes[]={L"偏航 · 向右转头",L"俯仰 · 抬头",L"侧倾 · 向右倾斜"};
            for(int i=0;i<3;++i){
                int y=157+i*49;
                c.label(x+16,y,240,49,axes[i],14);
                c.label(x+275,y,146,49,fmt(L"%+.2f°",a[i]),16,teal,500,DT_RIGHT,true);
                c.label(x+w-206,y,127,49,L"反向",14,dim,400,DT_RIGHT);
                toggle(flipId+i,y,cfg.axes.reverse[i]);
                if(i<2)line(y+48);
            }
            heading(333,L"佩戴姿态");
            card(364,180);
            c.attitude(x+w/2,435,angles.roll,false);
            c.label(x+8,494,w-16,32,fmt(L"%+.1f°     %+.1f°     %+.1f°",angles.yaw,angles.pitch,angles.roll),16,teal,500,DT_CENTER);
            }else{
                const auto& v=sample.calibration;
                auto step=v.step;
                bool idle=step==CalStep::Idle,review=step==CalStep::Review;
                bool magnetic=step==CalStep::Field || step==CalStep::RetryField;
                auto& data=idle?static_cast<const SensorProfile&>(tracking):v.draft;
                const wchar_t* phases[]={L"陀螺仪",L"佩戴姿态",L"磁力计（可选）"};
                int stage=idle || step==CalStep::Bias?0:magnetic || review?2:1;
                for(int i=0;i<3;i++){
                    int left=x+i*w/3;
                    c.box(left+9,80,25,25,stage==i?teal:light,13);
                    c.label(left+9,80,25,25,std::to_wstring(i+1),13,stage==i?white:dim,600,DT_CENTER);
                    c.label(left+43,78,w/3-48,29,phases[i],14,stage==i?ink:dim,500);
                }
                card(124,299);
                c.attitude(x+w/2,193,magnetic?v.seconds*20:step==CalStep::Return || step==CalStep::Nod?v.angle:0,magnetic);
                auto hint=calibrationHint();
                c.label(x+10,253,w-20,34,hint,16,ink,600,DT_CENTER);
                bool movingStep=step==CalStep::Bias || step==CalStep::Neutral ||
                    step==CalStep::Nod || step==CalStep::Return || step==CalStep::Field;
                if(movingStep){
                    int length=w-212;
                    c.box(x+58,312,length,6,border,3);
                    int progress=int(length*v.progress);
                    if(progress>3)c.box(x+58,312,progress,6,teal,3);
                    auto amount=step==CalStep::Nod || step==CalStep::Return?fmt(L"%.1f°",v.angle):
                        magnetic?fmt(L"%.1fs",v.seconds):fmt(L"%.0f%%",v.progress*100);
                    c.label(x+w-145,297,102,35,amount,14,dim,500,DT_CENTER);
                }else if(review || idle){
                    c.label(x+16,292,w-32,30,data.valid()?fmt(L"校准质量 %.0f%%",data.quality*100):L"未校准",14,teal,500,DT_CENTER);
                }
                int right=x+w-180;
                auto action=[&](int id,int left,const wchar_t* title,bool enabled=true,bool primary=true){
                    button(c,id,left,361,158,38,title,primary?teal:light,primary?white:ink,enabled);
                };
                if(idle){
                    action(CalStart,right,data.valid()?L"重新校准":L"开始校准",connected&&!running);
                    if(data.valid())action(CalReset,x+22,L"恢复默认值",true,false);
                }else{
                    action(CalCancel,x+22,L"取消",true,false);
                    if(step==CalStep::Wear)action(CalWear,right,L"准备好了");
                    if(step==CalStep::Failed)action(CalStart,right,L"重新校准");
                    if(review || magnetic){
                        bool fit=step==CalStep::Field;
                        action(review?CalMag:CalSkip,right-178,review?L"校准磁力计":L"跳过",!review||sample.magFresh,false);
                        action(review?CalSave:fit?CalFinish:CalMag,right,review?L"保存校准":fit?L"完成采集":L"重试",
                            review || (sample.magFresh && (!fit || v.progress>=1.f)));
                    }
                }
                card(445,153);
                row(446,L"陀螺仪零偏",data.quality?fmt(L"%+.3f   %+.3f   %+.3f °/s",data.gyroBias.x,data.gyroBias.y,data.gyroBias.z):L"—");
                line(496);row(497,L"佩戴姿态",idle && data.valid()?L"":review?L"已校准":L"—");
                if(idle && data.valid()){
                    toggle(MountOn,497,tracking.savedMount);
                    button(c,BiasOn,x+200,454,145,33,tracking.savedBias?L"已使用":L"使用零偏",tracking.savedBias?green:light,teal);
                }
                line(547);row(548,L"磁场校准",data.field.valid()?fmt(L"%.0f%%",data.field.quality*100):
                    sample.magFresh?L"未校准":L"无有效磁场数据");
            }
        }else if(page==3){
            button(c,Overview,x+w-459,20,132,35,L"设备与画面",diagPage?light:green,diagPage?ink:teal);
            button(c,Timing,x+w-321,20,171,35,L"追踪与延迟",diagPage?green:light,diagPage?teal:ink);
            button(c,logId,x+w-144,20,144,35,L"打开记录文件夹",light,teal);
            if(diagPage){
                heading(73,L"传感器");card(103,251);
                auto fieldName=magLabel(sample);
                row(104,L"校准质量",tracking.valid()?fmt(L"%.0f%%   ·   RMS %.3f°/s",tracking.quality*100,tracking.noise):L"未校准");
                line(153);row(154,L"磁力计",i18n::tr(fieldName)+fmt(L"   ·   %.1fHz",sample.magHz),
                    sample.magState==mag::Status::Disturbed?red:dim);
                line(203);const auto m=sample.magRaw;
                row(204,L"磁场XYZ",sample.magFresh?fmt(L"%+.2f    %+.2f    %+.2f µT",m.x,m.y,m.z):L"—");
                line(253);row(254,L"航向偏差/累计修正",sample.magState==mag::Status::Tracking?
                    fmt(L"%+.3f°   /   %+.3f°",sample.magError,sample.magCorrection):fmt(L"—   /   %+.3f°",sample.magCorrection));
                line(303);row(304,L"阅读保持/预测/融合",connected?i18n::tr(sample.hold?L"保持中":L"跟随")+
                    fmt(L"   /   %.2fms   /   %.1fµs",sample.leadMs,sample.fusionUs):L"—");
                heading(373,L"软件耗时（ms）");card(404,212);
                const wchar_t* columns[]={L"P50",L"P95",L"P99"};
                for(int i=0;i<3;++i)c.label(x+w-397+i*130,405,110,36,columns[i],13,dim,500,DT_RIGHT);
                c.label(x+16,405,250,36,fmt(L"跳过提交 %u帧",r.skipped),13,dim);
                const wchar_t* names[]={L"HID收包至Present",L"Present调用",L"帧等待",L"WGC取帧与提交复制",L"提交间隔"};
                LatencySummary values[]={diag.submitMs,diag.presentMs,diag.waitMs,diag.captureMs,diag.intervalMs};
                for(int i=0;i<5;++i){
                    auto& t=values[i];int top=442+34*i;
                    line(top);c.label(x+16,top,282,34,names[i],14);
                    double ms[]={t.p50,t.p95,t.p99};
                    for(int j=0;j<3;++j)c.label(x+w-397+130*j,top,110,34,t.count?fmt(L"%.3f",ms[j]):L"—",14,teal,500,DT_RIGHT,true);
                }
            }else{
            heading(72,L"USB与姿态");
            card(101,213);
            row(102,L"设备ID与固件",sample.device);line(151);
            row(152,L"当前接口",sample.interfaceName);line(201);
            row(202,L"最近收包",localTimeOf(sample));line(251);
            const wchar_t* labels[]={L"更新率",L"偏航",L"俯仰",L"侧倾",L"角速度",L"运动状态"};
            wstring values[]={fmt(L"%.1f Hz",sample.hz),fmt(L"%+.2f°",angles.yaw),fmt(L"%+.2f°",angles.pitch),fmt(L"%+.2f°",angles.roll),
                fmt(L"%.1f°/s",sample.speedDps),!connected?L"未连接":sample.still?L"静止":L"运动"};
            for(int i=0;i<6;++i){
                c.label(x+16+i*119,256,113,22,labels[i],12,dim);
                c.label(x+16+i*119,277,113,26,values[i],14,ink,500);
            }
            heading(331,L"捕获与输出");
            card(361,257);
            for(int i=0;i<4;++i){
                int y=363+39*i;
                unsigned hz=i<int(dest.screens.size())?dest.screens[i].hz:0;
                c.label(x+16,y,146,39,fmt(L"虚拟屏%c",'A'+i),14);
                c.label(x+168,y,164,39,r.widths[i]?fmt(L"%d×%d",r.widths[i],r.heights[i]):L"—",14,dim);
                c.label(x+344,y,106,39,hz?fmt(L"%uHz",hz):L"—",14,dim);
                c.label(x+451,y,w-467,39,i<cfg.count()&&diag.live?fmt(L"捕获 %.1ffps",r.captureFps[i]):L"—",14,dim,500,DT_RIGHT);
                line(y+38);
            }
            auto outputHz=dest.hz?fmt(L"  ·  %uHz",dest.hz):L"";
            auto extra=cfg.output==OutputMode::Both?
                (dest.desktop?fmt(L"实屏 %.1ffps",r.mirrorFps):wstring(L"实屏已断开")):
                wstring(r.waitable?L"低延迟队列":L"常规队列");
            row(519,L"GT输出",diag.live?fmt(L"%d×%d%s  ·  渲染 %.1ffps  ·  %s",r.outputWidth,r.outputHeight,outputHz.c_str(),r.fps,extra.c_str()):L"等待启动",teal);line(568);
            row(568,L"姿态状态",fmt(L"%s   ·   %llu包   ·   %s",sample.status.c_str(),sample.packets,sample.biasCalibrated?L"零偏已校准":L"等待静止"));
            }
        }else if(page==4){
            heading(73,L"显示设置");
            card(104,304);
            const wchar_t* names[]={L"跟随系统",L"浅色模式",L"深色模式"};
            for(int i=0;i<3;++i){
                int a=x+w*(2*i+1)/6-88;
                bool selected=int(appearance)==i;
                hits.push_back({themeId+i,c.rect(a-9,121,194,155),{},false});
                if(selected || hover==themeId+i){
                    c.box(a-5,127,186,111,selected?teal:dim,12);
                    c.box(a-3,129,182,107,cardColor,10);
                }
                c.preview(a,132,Appearance(i));
                c.label(a-6,246,188,28,names[i],14,selected?teal:ink,selected?600:400,DT_CENTER);
            }
            line(289);
            row(298,L"语言");option(languageId,298,languageLabels[int(language)]);
            line(347);row(348,L"GT优先渲染");
            if(!running)toggle(priorityId,348,cfg.prioritizeGT);
            else c.switchControl(x+w-54,362,cfg.prioritizeGT);
            heading(442,L"控制台设置");
            card(473,63);
            row(480,L"关闭控制台时");option(closeActionId,480,closeLabels[int(closeAction)]);
        }else if(page==5){
            heading(73,L"关于GT-Zone");
            card(104,199);
            row(105,L"版本",L"1.1.0");line(154);
            row(155,L"运行架构",L"x64");line(204);
            auto link=[&](int id,int y,const wchar_t* key,const wchar_t* value){
                row(y,key);
                hits.push_back({id,c.rect(x+w-208,y,195,48),{},false});
                c.label(x+w-212,y,176,49,value,14,teal,500,DT_RIGHT);
                c.symbol(Canvas::External,x+w-31,y+16,16,teal);
            };
            link(licenseId,205,L"开源许可",L"MIT");line(254);
            link(homeId,255,L"项目主页",L"Roylyl/GT-Zone");
            heading(324,L"软件更新");
            card(355,142);
            row(356,L"自动检查更新");toggle(autoUpdateId,356,autoUpdates);line(405);
            auto state=update.status();
            button(c,updateId,x+16,418,163,34,L"检查更新",light,ink,!state.busy);
            button(c,releaseId,x+189,418,145,34,L"查看发行说明",state.available?green:light,state.available?teal:ink);
            c.label(x+17,459,w-33,27,state.text,13,state.available?teal:dim);
            heading(518,L"诊断日志");
            card(549,59);
            bool recording=journal.ready();
            c.box(x+17,574,8,8,recording?0x10A37F:red,4);
            c.label(x+34,550,w-200,57,!recording?L"日志写入失败":GetTickCount64()<exportedUntil?L"已导出日志":L"正在记录",14,recording?ink:red);
            button(c,exportId,x+w-149,561,133,35,L"导出日志",green,teal);
        }else if(page==6){
            heading(73,L"支持GT-Zone");
            card(104,375);
            c.label(x+17,108,w-34,46,L"GT-Zone免费使用，捐赠完全自愿。",14,dim);
            int bw=(w-56)/3;
            for(int i=0;i<3;++i){
                int a=x+16+i*(bw+12);
                hits.push_back({codeId+i,c.rect(a,155,bw,306),{},false});
                c.box(a,155,bw,306,hover==codeId+i?teal:border,9);
                c.box(a+1,156,bw-2,304,light,8);
                c.label(a,158,bw,42,paymentNames[i],16,ink,600,DT_CENTER);
                codes[i].draw(c,i,a+8,201,bw-16,217);
                c.label(a,419,bw,41,L"点击放大",13,hover==codeId+i?teal:dim,400,DT_CENTER);
            }
            heading(504,L"PayPal");card(535,66);
            c.label(x+16,536,245,64,L"RoyRoylyl",15,ink);
            button(c,paypalId,x+w-199,549,182,38,L"通过PayPal捐赠",teal,white);
        }
        wstring note=!message.empty()?message:running?diag.note:L"";
        if(message.empty() && running && GetTickCount64()<windowNoticeUntil)note=windowNotice;
        if(message.empty()&&!layoutDraft.empty())note=L"排列尚未应用";
        if(warnFollow&&running)note=L"检测到空间键，请确认GT仍在Follow模式。";
        if(stopping)note=L"正在停止捕获并移回窗口…";
        c.label(x+2,623,w-4,29,note,12,!message.empty()?red:dim);
        c.box(sw,H-65,W-sw,1,border);
        if(mapped){
            const wchar_t* actions[]={L"控制台",L"居中",L"停止"};
            for(int i=0;i<3;++i){
                int a=x+i*134;
                c.box(a,H-45,76,25,border,6);
                c.box(a+1,H-44,74,23,cardColor,5);
                c.label(a,H-45,76,25,shortcuts[i],12,dim,500,DT_CENTER);
                c.label(a+83,H-45,45,25,actions[i],12,dim);
            }
        }else c.label(x,H-52,408,38,L"快捷键冲突，可在输出窗口按Esc停止",12,red);
        button(c,centerId,x+416,H-51,117,37,L"重新居中",cardColor,ink);
        button(c,startId,x+547,H-52,181,39,running?L"停止虚拟屏":L"启动空间桌面",running?rose:teal,running?red:white,!stopping && (running || (hasGT && connected && sample.calibration.step==CalStep::Idle)));
        if(zoom>=0){
            hits.clear();hits.push_back({dismissId,c.rect(0,0,W,H),{},false});
            c.shade(W,H);
            c.box((W-486)/2,29,486,666,cardColor,16);
            c.label((W-486)/2+23,37,370,41,paymentNames[zoom],17,ink,600);
            c.symbol(Canvas::Cross,(W+486)/2-42,47,21,dim);
            expanded[zoom].draw(c,zoom,(W-440)/2,86,440,583);
        }
    }
