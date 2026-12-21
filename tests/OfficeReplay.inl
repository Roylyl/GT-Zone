// Synthetic comparisons with the same input, 15 ms prediction, 100% strength,
// reading hold disabled. Phase lag refers to the simulated report time only.
struct OfficePair {
    Tracker base,current;
    TrackingOptions before{},after{.responsive=true,.guardBias=true};
    bool step(const trace::Frame& frame){
        return base.update(frame,&before,nullptr,15,100) && current.update(frame,&after,nullptr,15,100);
    }
    bool start(){
        for(unsigned n=0;n<warm;++n)if(!step(signal(n)))return false;
        base.anchor=base.yaw();current.anchor=current.yaw();
        return base.sample.biasCalibrated && current.sample.biasCalibrated;
    }
};

static bool officeMotion(){
    OfficePair jitter;
    if(!jitter.start())return false;
    double low[2]={360,360},high[2]={-360,-360};
    for(unsigned n=0;n<1500;++n){
        const float v=1.3f*std::sin(2*XM_PI*12*n*float(dt));
        if(!jitter.step(signal(warm+n,v)))return false;
        if(n<500)continue;
        const double y[]={jitter.base.yaw(),jitter.current.yaw()};
        for(int k=0;k<2;++k){low[k]=std::min(low[k],y[k]);high[k]=std::max(high[k],y[k]);}
    }
    wprintf(L"12Hz oscillation, 1.3 dps peak | displayed yaw p-p %.6f -> %.6f deg\n",
            high[0]-low[0],high[1]-low[1]);
    bool ok=high[1]-low[1]<(high[0]-low[0])*.8;
    for(double speed:{.1,.5,2.,120.}){
        OfficePair pan;
        if(!pan.start())return false;
        double truth=0,phase[2]{},stop=0;
        constexpr unsigned segment=400;
        for(unsigned n=0;n<2*segment+125;++n){
            double v=n<segment?speed:n<segment*2?-speed:0.;
            truth+=v*dt;
            if(!pan.step(signal(warm+n,float(v))))return false;
            if(n<segment){
                phase[0]+=1000*(truth-pan.base.yaw())/speed/segment;
                phase[1]+=1000*(truth-pan.current.yaw())/speed/segment;
            }
            if(n>=segment*2)stop=std::max(stop,std::abs(truth-pan.current.yaw()));
        }
        wprintf(L"%g dps | mean signed pan phase %.3f -> %.3f ms | max post-reversal stop error %.5f deg\n",
                speed,phase[0],phase[1],stop);
        ok &= stop<.025 && (speed<3? std::abs(phase[1])<5.:std::abs(phase[1]-phase[0])<.1);
    }
    return ok;
}

// Generate a physically consistent gravity vector and a body-frame angular
// velocity. The head first rolls slowly, levels, nods, holds, then returns.
// During the hold a real yaw must survive, including at steep pitch.
static bool lookDown(float pitch,unsigned seconds,float pan,bool roll){
    OfficePair p;
    if(!p.start())return false;
    unsigned n=warm;
    float angle=0,bank=0;
    auto run=[&](unsigned frames,float x,float z,float yaw){
        for(unsigned i=0;i<frames;++i){
            const auto q=XMQuaternionRotationRollPitchYaw(XMConvertToRadians(angle),0,XMConvertToRadians(bank));
            const auto g=XMVector3InverseRotate(XMVectorSet(0,1,0,0),q);
            XMFLOAT3 a{};XMStoreFloat3(&a,g);
            auto f=signal(n++);
            const float values[]={a.x*9.81f,a.y*9.81f,a.z*9.81f,
                .14f+x-yaw*a.x,-.22f-yaw*a.y,.08f+z-yaw*a.z};
            std::memcpy(f.report.data()+4,values,sizeof values);
            if(!p.step(f))return false;
            angle+=x*float(dt);bank+=z*float(dt);
        }
        return true;
    };
    if(roll && (!run(1550,0,.16f,0) || !run(25,0,-9.92f,0)))return false;
    if(!run(250,-2*pitch,0,0) || !run(500*seconds,0,0,pan) || !run(250,2*pitch,0,0))return false;
    const double expected=pan*seconds;
    const double immediate=p.current.yaw()-expected;
    if(!run(500,0,0,0))return false;
    const auto& s=p.current.sample;
    const auto a=pose::angles(s.measured);
    wprintf(L"Nod %.0f deg, %u s, yaw target %.2f, slow roll %d | yaw error after 1s %+.5f -> %+.5f deg | pitch %+.4f roll %+.4f\n",
        pitch,seconds,expected,int(roll),p.base.yaw()-expected,p.current.yaw()-expected,a.pitch,a.roll);
    return std::abs(immediate)<.06 && std::abs(p.current.yaw()-expected)<.06 &&
        std::abs(a.pitch)<.1f && std::abs(a.roll)<.1f && std::abs(s.bias.z-.08f)<.002f;
}

static bool slowTiltAtStartup(){
    // A perfectly steady angular velocity has zero variance but gravity
    // moves in the headset frame. Neither tilt axis is a gyro offset.
    const TrackingOptions options{.guardBias=true};
    for(bool roll:{false,true}){
        Tracker p;
        constexpr float speed=.3f;
        for(unsigned n=0;n<1500;++n){
            const auto angle=XMConvertToRadians(float(n*dt*speed));
            const auto q=XMQuaternionRotationRollPitchYaw(roll?0.f:angle,0,roll?angle:0.f);
            const auto g=XMVector3InverseRotate(XMVectorSet(0,9.81f,0,0),q);
            const float values[]={XMVectorGetX(g),XMVectorGetY(g),XMVectorGetZ(g),
                .14f+(roll?0.f:speed),-.22f,.08f+(roll?speed:0.f)};
            auto frame=signal(n);
            std::memcpy(frame.report.data()+4,values,sizeof values);
            if(!p.update(frame,&options,nullptr))return false;
        }
        const auto& b=p.sample.bias;
        if(!p.sample.biasCalibrated || std::abs(b.x-.14f)>.002f ||
           std::abs(b.y+.22f)>.002f || std::abs(b.z-.08f)>.002f)return false;
    }
    return true;
}

static bool biasInterruptions(){
    OfficePair p;
    if(!p.start())return false;
    for(unsigned n=0;n<4000;++n){
        const float rate=n%300<295?.16f:-9.44f;
        auto frame=signal(warm+n,rate);
        if(!p.step(frame))return false;
    }
    if(std::abs(p.current.sample.bias.y+.22f)>.0001f)return false;
    // A packet gap or explicit user calibration must also discard candidates.
    auto& o=p.after;
    o.savedBias=true;
    o.gyroBias={.14f,-.26f,.08f};
    for(unsigned n=0;n<2400;++n)if(!p.step(signal(warm+4100+n)))return false;
    return p.current.sample.bias.y==o.gyroBias.y;
}
