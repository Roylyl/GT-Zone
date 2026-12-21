// Included by ImuProbe.cpp alongside the production Fusion decoder.
#include "ImuTrace.h"
#include <optional>

namespace playback {
using namespace DirectX;
#include "LegacyFusion.inl"

static TrackingOptions study(int reading=2,bool magnetic=false) {
    TrackingOptions o{};
    o.reading=reading;
    o.refineBias=true;
    o.adaptivePrediction=true;
    o.magnetic=magnetic;
    if(magnetic) {
        // Known synthetic calibration, never applied to captures from users.
        // The synthetic sensor below swaps axes and has a hard-iron offset.
        o.field.matrix[1]=1.f/48; o.field.matrix[3]=-1.f/48; o.field.matrix[8]=1.f/48;
        o.field.offset[0]=-8; o.field.offset[1]=10; o.field.offset[2]=5;
        o.field.quality=1;
    }
    return o;
}

struct Distribution {
    std::vector<double> values;
    void print(const wchar_t* name) {
        if(values.empty())return;
        std::sort(values.begin(),values.end());
        const auto n=values.size();
        auto q=[&](unsigned p){return values[(p*n-1)/100];};
        wprintf(L"%ls P50/P95/P99 %.4f/%.4f/%.4f (n=%zu)\n",name,q(50),q(95),q(99),n);
    }
};

struct Tracker {
    std::optional<Fusion> filter;
    std::optional<LegacyFusion> reference;
    ImuSample sample;
    unsigned generation{};
    double anchor{};
    bool update(const trace::Frame& frame,const TrackingOptions* options,Distribution* timing,int prediction=6,int strength=65) {
        if(generation!=frame.generation) {
            generation=frame.generation;
            if(options)filter.emplace();
            else reference.emplace();
            sample=ImuSample{};
            sample.gt=sample.connected=sample.tracking=true;
            sample.generation=generation;
            anchor=0;
        }
        auto t=Clock::time_point{std::chrono::seconds(1)}+std::chrono::nanoseconds(frame.ns);
        const auto begin=timing?Clock::now():Clock::time_point{};
        bool ok=options?filter->update(frame.report.data(),t,sample,prediction,strength,*options):
                        reference->update(frame.report.data(),t,sample,prediction,strength);
        if(timing)timing->values.push_back(std::chrono::duration<double,std::micro>(Clock::now()-begin).count());
        auto norm=sample.x*sample.x+sample.y*sample.y+sample.z*sample.z+sample.w*sample.w;
        return ok && std::abs(norm-1.f)<0.001f;
    }
    double yaw() const {
        return std::remainder(pose::angles({sample.x,sample.y,sample.z,sample.w}).yaw-anchor,360.);
    }
};

// Alternate the order of the two measurements. Exclude file I/O, generation
// changes, statistics, true-pose generation and angle conversion from timing.
struct Pair {
    Tracker old, now;
    Distribution oldTime, nowTime;
    unsigned n{};
    bool step(const trace::Frame& f,const TrackingOptions& options,bool measure=false) {
        auto legacy=[&]{return old.update(f,nullptr,measure?&oldTime:nullptr);};
        auto current=[&]{return now.update(f,&options,measure?&nowTime:nullptr);};
        return ++n%2 ? legacy()&&current() : current()&&legacy();
    }
    void timing() {
        oldTime.print(L"1.0 Fusion.update CPU wall us");
        nowTime.print(L"1.1 Fusion.update CPU wall us");
    }
};

struct FieldStats {
    unsigned nonzero{}, changes{}, count{};
    XMFLOAT3 last{};
    float low=1e9f, high{};
    void add(const XMFLOAT3& m,bool restart=false) {
        ++count;
        const auto norm=XMVectorGetX(XMVector3Length(XMLoadFloat3(&m)));
        if(!(norm>0 && std::isfinite(norm)))return;
        if(nonzero && !restart && (last.x!=m.x || last.y!=m.y || last.z!=m.z)) ++changes;
        ++nonzero;
        low=std::min(low,norm); high=std::max(high,norm);
        last=m;
    }
    void print(double seconds) const {
        wprintf(L"mag finite nonzero %u/%u | %u changes (%.1f/s over full trace) | raw norm %.3f..%.3f | %ls\n",
            nonzero,count,changes,seconds>0?changes/seconds:0.,nonzero?low:0.f,high,
            changes?L"variable data, requires calibration":L"no varying field observed");
    }
};

// No inferred "stationary" ground truth. These metrics are only enabled by
// the caller for a known stationary fixture, never for a general head trace.
struct Stationary {
    bool started{};
    uint64_t start{},bucket{};
    pose::Quaternion anchor{},level{};
    double peak{},last{};
    float low=360,high=-360;
    Distribution jitter;
    void add(const ImuSample& s,uint64_t ns) {
        pose::Quaternion q{s.x,s.y,s.z,s.w};
        if(!started){
            started=true;
            start=ns;
            anchor=q;
            level=pose::leveling(q,s.worldUp);
        }
        auto yaw=pose::angles(pose::relative(q,anchor,{},level)).yaw;
        peak=std::max(peak,std::abs(double(yaw)));
        last=yaw;
        const auto interval=(ns-start)/1000000000;
        if(interval!=bucket){
            jitter.values.push_back(high-low);
            low=360;high=-360;
            bucket=interval;
        }
        low=std::min(low,yaw);
        high=std::max(high,yaw);
    }
    void print(const wchar_t* name) {
        wprintf(L"%ls | end yaw %+.5f deg, peak abs %.5f deg | ",name,last,peak);
        jitter.print(L"1 s yaw p-p deg");
    }
};

static int fromFile(const wchar_t* path,bool stationary) {
    trace::Reader input;
    if(!input.open(path)){wprintf(L"Invalid or incomplete GTIM v1 capture\n");return 2;}
    wprintf(L"Recorded IMU. Pose differences are NOT tracking error or drift.\n");
    wprintf(L"1.0 vs 1.1 medium reading, adaptive prediction, bias refinement, no compass\n");
    Pair p;
    auto options=study();
    double sq=0, peak=0;
    Tracker prior,guarded;
    TrackingOptions priorOptions{},guardOptions{.responsive=true,.guardBias=true};
    double lock=-1;
    FieldStats field;
    unsigned segments=0;
    trace::Frame frame;
    Stationary baseline,current;
    bool movement=false;
    uint64_t previous=0;
    // Bound measurement storage for multi-hour captures. Decode every frame.
    const auto stride=(input.count()+499999)/500000;
    for(uint64_t i=0;i<input.count();++i) {
        if(!input.read(frame)){wprintf(L"Invalid record %llu\n",i);return 2;}
        const bool restart=frame.generation!=p.old.generation;
        if(restart)++segments;
        if(!p.step(frame,options,i%stride==0)) {wprintf(L"Decoder rejected report %llu\n",i);return 2;}
        if(!prior.update(frame,&priorOptions,nullptr,15,100) ||
           !guarded.update(frame,&guardOptions,nullptr,15,100))return 2;
        if(guarded.sample.biasCalibrated && lock<0)lock=frame.ns/1.e9;
        field.add(p.now.sample.magRaw,restart);
        if(stationary && frame.ns>=3000000000 && p.old.sample.biasCalibrated && p.now.sample.biasCalibrated){
            movement|=frame.ns-previous>100000000 || p.old.sample.speedDps>5 || p.now.sample.speedDps>5;
            baseline.add(p.old.sample,frame.ns);
            current.add(p.now.sample,frame.ns);
        }
        previous=frame.ns;
        auto orientation=[](const ImuSample& s){return XMVectorSet(s.x,s.y,s.z,s.w);};
        const auto diff=XMQuaternionMultiply(orientation(p.old.sample),XMQuaternionConjugate(orientation(p.now.sample)));
        const double sep=2.*XMConvertToDegrees(atan2f(XMVectorGetX(XMVector3Length(diff)),std::abs(XMVectorGetW(diff))));
        sq+=sep*sep;
        peak=std::max(peak,sep);
    }
    wprintf(L"%llu reports | %.3f s | %u connection segments | display separation RMS %.5f deg, peak %.5f deg\n",
        input.count(),frame.ns/1.e9,segments,std::sqrt(sq/input.count()),peak);
    wprintf(L"Final bias lock 1.0 / 1.1: %d / %d | 1.1 bias %.4f %.4f %.4f dps\n",
        p.old.sample.biasCalibrated,p.now.sample.biasCalibrated,p.now.sample.bias.x,
        p.now.sample.bias.y,p.now.sample.bias.z);
    field.print(frame.ns/1.e9);
    auto b=prior.sample.bias,c=guarded.sample.bias;
    wprintf(L"15ms/100%%, stock -> guard, bias in dps (%.4f %.4f %.4f) -> (%.4f %.4f %.4f), first guard lock %.2fs\n",
        b.x,b.y,b.z,c.x,c.y,c.z,lock);
    p.timing();
    if(stationary){
        if(segments!=1||movement||baseline.jitter.values.empty()) {
            wprintf(L"Stationary metrics withheld. Need one continuous static clip with bias lock, no motion and at least 1s after warmup.\n");
            return 2;
        }
        wprintf(L"Assuming a stationary fixture as declared by caller, %.3f s after common warmup.\n",
                (frame.ns-baseline.start)/1.e9);
        baseline.print(L"1.0");
        current.print(L"1.1");
    }
    return 0;
}

constexpr double dt=.002;
static trace::Frame signal(unsigned n,float rate=0,float offset=0, unsigned generation=1) {
    trace::Frame f;
    f.ns=2000000ull*n;
    f.generation=generation;
    auto* bytes=f.report.data();
    bytes[0]=0x99; bytes[1]=0x65; bytes[2]=0x40;
    // Rotate towards the right around vertical. The GT gyro uses -Y for it.
    const float inertial[]={0,9.81f,0,.14f,-.22f-rate-offset,.08f,32.f};
    std::memcpy(bytes+4,inertial,sizeof inertial);
    const uint32_t tick=0xfffff000u+20u*n; // Cross wrap in the quiet preamble.
    std::memcpy(bytes+40,&tick,sizeof tick);
    return f;
}

static void field(trace::Frame& f,unsigned n,float angle=0.f,float gain=1.f) {
    // Independent 50 Hz sample clock with a small deterministic perturbation.
    const auto world=XMVectorScale(XMVector3Normalize(XMVectorSet(.5f,-.7f,.4f,0)),48.f*gain);
    auto q=XMQuaternionRotationRollPitchYaw(0,XMConvertToRadians(-angle),0);
    auto body=XMVector3InverseRotate(world,q);
    const float noise=.012f*sinf(float(n/10)*1.31f);
    const float raw[]={-XMVectorGetY(body)-8.f+noise, XMVectorGetX(body)+10.f-noise, XMVectorGetZ(body)+5.f};
    std::memcpy(f.report.data()+32,raw,8);std::memcpy(f.report.data()+52,raw+2,4);
}

// Each scenario has its own warmup and recenter so previous drift cannot
// masquerade as a tracking error or advantage in the next scenario.
constexpr unsigned warm=1500;
static bool zero(Pair& p,const TrackingOptions& options) {
    for(unsigned i=0;i<warm;++i)if(!p.step(signal(i),options))return false;
    p.old.anchor=p.old.yaw(); p.now.anchor=p.now.yaw();
    return p.old.sample.biasCalibrated && p.now.sample.biasCalibrated;
}

struct Motion {
    double sq{},peak{},stopError{},last{},firstHalf{};
    unsigned count{};
    Distribution lag;
    void add(double angle,double target,double speed,unsigned i,unsigned frames) {
        double error=angle-target;
        sq+=error*error;
        ++count;
        if(i==frames/2)firstHalf=angle;
        if(i==frames)last=angle;
        // Equivalent phase delay only on constant velocity segments. A
        // negative value means prediction led the simulated head motion.
        if(i>10 && speed!=0)lag.values.push_back(1000*error/-speed);
    }
    double rms() const {return std::sqrt(sq/count);}
};

static bool motion(double speed,unsigned frames,bool reverse) {
    Pair p;
    auto options=study();
    if(!zero(p,options))return false;
    Motion a,b;
    double truth=0;
    const unsigned total=reverse?2*frames:frames;
    for(unsigned i=1;i<=total+200;++i) {
        const double v=i<=frames?speed:i<=total?-speed:0.;
        truth+=v*dt;
        if(!p.step(signal(warm+i-1,float(v)),options,true))return false;
        auto record=[&](Motion& m,const Tracker& filter){
            double angle=filter.yaw();
            if(i<=total)m.add(angle,truth,v,i,total);
            // Include the final moving sample and any ensuing overshoot.
            // Also report the post-stop residual starting at the first zero.
            if(i>=total)m.peak=std::max(m.peak,(angle-truth)*(reverse?-1:1));
            if(i>total)m.stopError=std::max(m.stopError,std::abs(angle-truth));
        };
        record(a,p.old);record(b,p.now);
    }
    wprintf(L"%g dps%ls | RMS error at sample %.5f -> %.5f deg | final moving/target %.5f -> %.5f / %.5f deg\n",
        speed,reverse?L" reversal":L"",a.rms(),b.rms(),a.last,b.last,truth);
    if(speed>=5) {
        wprintf(L"peak beyond stop (incl. last lead) %.5f -> %.5f deg | post-stop max abs %.5f -> %.5f deg\n",
            a.peak,b.peak,a.stopError,b.stopError);
        if(!reverse)p.timing();
    }
    if(!reverse){
        a.lag.print(L"1.0 phase-equivalent error ms");
        b.lag.print(L"1.1 phase-equivalent error ms");
    }
    // Insist on continuous progress midway as well as low endpoint error.
    const double midTarget=frames*dt*speed*(reverse?1:.5);
    const double limit=speed<5?.05:1.1;
    return std::abs(b.firstHalf-midTarget)<limit && std::abs(b.last-truth)<limit &&
        b.rms()<limit && b.stopError<.1 && b.peak<limit;
}

static bool braking() {
    Pair p; Tracker fixed;
    auto options=study(),fixedOptions=options;
    fixedOptions.adaptivePrediction=false;
    constexpr unsigned cruise=200,brake=20,lookahead=3;
    constexpr double speed=120.;
    // Ground truth is the exact discrete angular integral. Forecast error
    // compares to a known synthetic pose 6 ms ahead, not display latency.
    auto omega=[](unsigned index){
        if(index<=cruise)return speed;
        if(index>=cruise+brake)return 0.;
        return speed*(cruise+brake-index)/brake;
    };
    constexpr double stop=speed*dt*(cruise+(brake-1)*.5);
    std::array<double,3> peak{},sq{};
    double truth=0;
    for(unsigned i=0;i<warm+cruise+brake+125;++i) {
        const auto n=i+1>warm?i+1-warm:0;
        const auto v=n?omega(n):0.;
        auto frame=signal(i,float(v));
        if(!p.step(frame,options)||!fixed.update(frame,&fixedOptions,nullptr))return false;
        if(i+1==warm){
            p.old.anchor=p.old.yaw();
            p.now.anchor=p.now.yaw();
            fixed.anchor=fixed.yaw();
        }
        if(!n)continue;
        truth+=v*dt;
        if(n<=cruise)continue;
        double future=truth;
        for(unsigned k=1;k<=lookahead;++k)future+=omega(n+k)*dt;
        const double values[]={p.old.yaw(),fixed.yaw(),p.now.yaw()};
        for(unsigned j=0;j<3;++j) {
            peak[j]=std::max(peak[j],values[j]-stop);
            if(n<=cruise+brake)sq[j]+=(values[j]-future)*(values[j]-future);
        }
    }
    wprintf(L"40ms brake | 1.0 / 1.1 fixed / 1.1 adaptive | overshoot %.5f / %.5f / %.5f deg | 6ms forecast RMS %.5f / %.5f / %.5f deg\n",
        peak[0],peak[1],peak[2],std::sqrt(sq[0]/brake),std::sqrt(sq[1]/brake),std::sqrt(sq[2]/brake));
    return peak[2]<peak[1] && peak[2]<.1 && sq[2]<sq[1] && std::abs(p.now.yaw()-stop)<.05;
}

struct Range {
    double low=1e6, high=-1e6;
    void add(double y){ low=std::min(low,y); high=std::max(high,y); }
    double span()const {return high-low;}
};

static bool reading() {
    double base=0, mid=0;
    for(int mode=0;mode<=5;++mode){
        // The final pass isolates adaptive filtering from Reading Hold.
        TrackingOptions options=mode==0?TrackingOptions{}:study(mode==5?2:mode);
        options.reading=mode==5?2:mode;
        options.disableHold=mode==5;
        if(!mode)options.adaptivePrediction=options.refineBias=options.magnetic=false;
        Pair p;
        if(!zero(p,options))return false;
        Range a,b;
        unsigned held=0;
        for(unsigned i=1;i<=1500;++i){
            const auto rate=1.3f*sinf(2*XM_PI*12*i*float(dt));
            if(!p.step(signal(warm+i-1,rate),options))return false;
            if(i>500){
                a.add(p.old.yaw()); b.add(p.now.yaw());
                held+=p.now.sample.hold;
            }
            if(!mode && std::abs(p.old.yaw()-p.now.yaw())>1e-5)return false;
        }
        if(!mode)base=a.span();
        if(mode==2)mid=b.span();
        wprintf(L"12Hz jitter %ls%d | p-p %.5f -> %.5f deg | hold %u/1000\n",
            mode==5?L"no hold ":L"level ",options.reading,a.span(),b.span(),held);
        if((mode==5||!mode)&&held)return false;
        if(mode==2&&!held)return false;
        // Switch to a deliberate slow pan without restarting the filter.
        const double before=p.now.yaw();
        for(unsigned i=0;i<1000;++i) {
            if(!p.step(signal(warm+1500+i,.35f),options))return false;
            if(std::abs(p.now.yaw()-before-(i+1)*dt*.35)>.06)return false;
        }
        options.reading=0;
        if(!p.step(signal(warm+2500),options) || p.now.sample.hold)return false;
    }
    return base>0 && mid<base;
}

static bool drift() {
    Pair p;
    Tracker compass;
    auto six=study(),nine=study(2,true);
    if(!nine.field.valid())return false;
    double a=0,b=0,c=0;
    // 600 s on the desk. Slowly varying gyro bias and a stable magnetic
    // field. The true yaw is zero. All three consume identical raw bytes.
    constexpr unsigned count=warm+600*500;
    Distribution t;
    for(unsigned i=0;i<count;++i){
        const float s=i<warm?0.f:float((i-warm+1)*dt);
        const float residual=.15f*(1-expf(-s/120.f))+.01f*sinf(2*XM_PI*7*s);
        auto f=signal(i,0,residual);
        field(f,i);
        if(!p.step(f,six,i>=warm)||!compass.update(f,&nine,i>=warm?&t:nullptr))return false;
        if(i+1==warm) {
            p.old.anchor=p.old.yaw();
            p.now.anchor=p.now.yaw();
            compass.anchor=compass.yaw();
        }
        if(i>=warm) {
            a=std::max(a,std::abs(p.old.yaw()));
            b=std::max(b,std::abs(p.now.yaw()));
            c=std::max(c,std::abs(compass.yaw()));
        }
    }
    wprintf(L"600s stationary, gyro bias +0.15*(1-exp(-t/120)) dps | 1.0 / 1.1 six / 1.1 calibrated mag\n"
        L"drift final %.5f / %.5f / %.5f deg | peak abs %.5f / %.5f / %.5f deg\n",
        p.old.yaw(),p.now.yaw(),compass.yaw(),a,b,c);
    p.timing(); t.print(L"1.1 with compass Fusion.update CPU wall us");
    return compass.sample.magState==mag::Status::Tracking && c<1 && b<2;
}

static bool interference() {
    Pair p;
    auto options=study(2,true);
    double last=0,maxJump=0,dev=0;
    bool clean=false,strong=false,rotated=false,frozen=false,absent=false,malformed=false;
    for(unsigned i=0;i<6500;++i) {
        auto f=signal(i);
        if(i<2000)field(f,i);
        else if(i<2500)field(f,i,0.f,2.f); // field strength spike
        else if(i<3000)field(f,i,55.f);   // norm and dip unchanged
        else if(i<3500)field(f,3000);    // plausible but stale
        else if(i>=4000)field(f,i);
        else if(i>=3800) {
            // Reject unusable magnetic data without dropping the gyro.
            const uint32_t nan=0x7fc00000;
            std::memcpy(f.report.data()+52,&nan,4);
        } // 3500..3799 is a missing (all zero) field.
        if(!p.step(f,options))return false;
        const auto state=p.now.sample.magState;
        if(i==1900)clean=state==mag::Status::Tracking;
        if(i==2200)strong=state==mag::Status::Disturbed;
        if(i==2700)rotated=state==mag::Status::Disturbed;
        if(i==3400)frozen=state==mag::Status::Unavailable;
        if(i==3700)absent=state==mag::Status::Unavailable;
        if(i==3900)malformed=state==mag::Status::Unavailable;
        if(i==1999) {
            p.now.anchor=p.now.yaw();
            last=0;
        }
        if(i>=2000) {
            maxJump=std::max(maxJump,std::abs(p.now.yaw()-last));
            last=p.now.yaw(); dev=std::max(dev,std::abs(last));
        }
    }
    const bool recovered=p.now.sample.magState==mag::Status::Tracking;
    wprintf(L"compass lock %d | reject strength %d, azimuth %d, stale %d, missing %d, NaN %d | recovered %d | max step %.6f deg, excursion %.5f deg\n",
        clean,strong,rotated,frozen,absent,malformed,recovered,maxJump,dev);
    if(!(clean&&strong&&rotated&&frozen&&absent&&malformed&&recovered&&maxJump<.01&&dev<.2))return false;
    // A legitimate turn in a fixed world field must not be rejected as
    // interference, nor corrected back toward the old heading.
    for(unsigned i=0;i<1000;++i){
        auto f=signal(6500+i,20.f);
        field(f,6500+i,float((i/10)*10+1)*.04f);
        if(!p.step(f,options)||p.now.sample.magState!=mag::Status::Tracking||
           std::abs(p.now.yaw()-(i+1)*.04)>.35)return false;
    }
    options.magnetic=false;
    auto f=signal(7500);
    field(f,7500,40);
    return p.step(f,options) && p.now.sample.magState==mag::Status::Off && std::abs(p.now.yaw()-40)<.35;
}

static bool reconnect() {
    auto options=study(2,true);
    Pair p;
    for(unsigned i=0;i<warm+100;++i) {
        auto f=signal(i,i>=warm?100.f:0.f);
        field(f,i);
        if(!p.step(f,options))return false;
    }
    if(p.now.yaw()<18)return false;
    for(unsigned i=0;i<warm;++i){
        auto f=signal(i,0,0,2);
        f.ns+=uint64_t(warm+600)*2000000;
        field(f,i);
        if(!p.step(f,options))return false;
        if(!i && (std::abs(p.now.yaw())>.001||p.now.sample.magState==mag::Status::Tracking||
                  p.now.sample.hold||p.now.sample.biasCalibrated))return false;
    }
    return p.now.sample.biasCalibrated && p.now.sample.magState==mag::Status::Tracking;
}

static bool coldStart() {
    Pair p;
    auto options=study();
    unsigned acquired=0;
    double peakBiasError=0;
    // A 0.7 s window contains 8.4 periods of this tremor. An estimator
    // that trusts the first partial cycles can manufacture a DC offset.
    for(unsigned i=0;i<4000;++i){
        const float rate=i<2000?1.3f*sinf(2*XM_PI*12*i*float(dt)):0.f;
        if(!p.step(signal(i,rate),options))return false;
        if(p.now.sample.biasCalibrated){
            if(!acquired)acquired=i;
            peakBiasError=std::max(peakBiasError,std::abs(p.now.sample.bias.y+.22));
        }
        if(i==3500){
            p.old.anchor=p.old.yaw();
            p.now.anchor=p.now.yaw();
        }
    }
    wprintf(L"cold start, 4s tremor then rest | bias lock %.3f s | peak accepted Y bias error %.5f dps | last second yaw change %.5f -> %.5f deg\n",
        acquired*dt,peakBiasError,p.old.yaw(),p.now.yaw());
    if(!acquired || acquired>3500 || peakBiasError>.01 || std::abs(p.now.yaw())>.01)return false;
    // Two separated quiet intervals cannot count as one continuous hold.
    Tracker interrupted;
    for(unsigned i=0;i<2250;++i) {
        if(!interrupted.update(signal(i,i>=500 && i<650?40.f:0.f),&options,nullptr))return false;
        if(i<1150 && interrupted.sample.biasCalibrated)return false;
    }
    return interrupted.sample.biasCalibrated && std::abs(interrupted.sample.bias.y+.22f)<.01f;
}

#include "OfficeReplay.inl"
static int suite() {
    wprintf(L"Synthetic 500 Hz. 1.0 vs 1.1 medium reading, adaptive prediction, bias refinement. Both 6 ms/65%%.\n"
            L"Signed phase = (target-display)/speed, includes drift. Negative is lead. CPU timings include clock reads. Neither is motion-to-photon.\n");
    unsigned failures=0;
    auto verify=[&](bool result,const wchar_t* name){
        if(!result)++failures;
        wprintf(L"%ls %ls\n",result?L"PASS":L"FAIL",name);
    };
    verify(coldStart(),L"bias acquisition with initial tremor and interrupted rest");
    verify(reading(),L"reading levels and live release");
    verify(motion(.1,6000,false),L"very slow turn");
    verify(motion(.5,2000,false),L"slow turn");
    verify(motion(120,250,false),L"fast turn and abrupt stop");
    verify(braking(),L"40 ms linear braking");
    verify(motion(100,200,true),L"reversal and stop");
    verify(drift(),L"long stationary drift");
    verify(interference(),L"magnetic disturbance");
    verify(reconnect(),L"simulated connection reset and reacquisition");
    wprintf(L"1.2 office comparison at 15ms/100%%. Synthetic, no optical latency measurement.\n");
    verify(officeMotion(),L"jitter, slow/fast pans, reversal and stop");
    verify(lookDown(35,50,0,true),L"slow roll, nod and return");
    verify(lookDown(60,120,0,true),L"steep nod and return");
    verify(lookDown(35,50,.12f,false),L"preserve slow yaw while looking down");
    verify(slowTiltAtStartup(),L"reject constant nod and roll as startup bias");
    verify(biasInterruptions(),L"interrupted bias windows and saved calibration");
    return failures?1:0;
}
} // namespace playback
