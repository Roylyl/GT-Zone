// Synthetic magnetic challenges; no HID, displays or Windows settings involved.
#include "MagHeading.h"
#include <cstdio>
#include <cwchar>
#include <limits>
#ifdef GT_ZONE_MAG_REPLAY
#include "ImuTrace.h"
#include "../src/Imu.cpp"
#endif
using namespace DirectX;

namespace {
constexpr float dt=.002f;
const auto up=XMVectorSet(0,1,0,0);
const auto field=XMVectorSet(27,-36,15,0);
XMVECTOR yaw(float angle) { return XMQuaternionRotationNormal(up,XMConvertToRadians(angle)); }
XMFLOAT3 reading(FXMVECTOR q,FXMVECTOR ambient,int sample,int variant=0) {
    // Independent 50 Hz magnetic samples with fixed offset, swapped axes,
    // unequal gains, small cross-axis sensitivity and deterministic noise.
    XMFLOAT3 b;
    XMStoreFloat3(&b,XMVector3InverseRotate(ambient,q));
    const float t=float(sample%1200);
    float u=-b.y*1.04f+.025f*b.z;
    float v=b.x*.96f;
    float w=b.z+.014f*b.x;
    if(variant) std::swap(u,w);
    return {u-8+.08f*sinf(t*2.8f),v+10+.10f*cosf(t*1.577f),w+5+.10f*cosf(t*3.18f)};
}
enum class Trial { Normal, OtherAxes, Wearing, YawOnly, Small, Poisoned, Stuck };
mag::Calibration fit(Trial trial) {
    mag::Calibrator c;
    XMFLOAT3 raw{};
    for(int i=0;i<8000;++i) {
        const float t=i*dt;
        auto q=XMQuaternionRotationRollPitchYaw(.60f*sinf(t*1.1f),1.7f*sinf(t*.68f),.48f*sinf(t*1.68f));
        if(trial==Trial::Wearing) {
            // Sequential left/right, nod and tilt gestures, then a combined
            // turn, at 100 Hz with ~0.2 units of per-axis magnetic noise.
            const float phase=t*XM_PIDIV2;
            q=XMQuaternionRotationRollPitchYaw(
                (t>=4 && t<8) || t>=12 ? .5f*sinf(phase):0.f,
                t<4 || t>=12 ? 1.1f*sinf(phase):0.f,
                t>=8 ? .42f*sinf(phase):0.f);
        }
        if(trial==Trial::YawOnly) q=yaw(103*sinf(t));
        if(trial==Trial::Small) q=XMQuaternionSlerp(XMQuaternionIdentity(),q,.05f);
        if(i%(trial==Trial::Wearing?5:10)==0) {
            raw=reading(q,field,i/10,trial==Trial::OtherAxes);
            if(trial==Trial::Wearing) {
                raw.x+=.29f*cosf(t*168);
                raw.y+=.22f*sinf(t*241);
                raw.z+=.27f*sinf(t*203);
            }
            if(trial==Trial::Poisoned && i>=3000 && i<5000) raw.y+=17;
            if(trial==Trial::Stuck) raw={1,2,3};
        }
        c.add(raw,q,dt);
        if(i==1000 && c.finish().valid()) return {};
    }
    return c.finish();
}
bool reliableMap(const mag::Calibration& c,bool variant) {
    if(!c.valid()) return false;
    float peak=0;
    for(int i=0;i<400;++i) {
        auto q=XMQuaternionRotationRollPitchYaw(.5f*sinf(.1f*i),i*.018f,.6f*cosf(i*.14f));
        auto world=XMVector3Rotate(c.body(reading(q,field,i,variant)),q);
        float alignment=fabsf(XMVectorGetX(XMVector3Dot(XMVector3Normalize(world),XMVector3Normalize(field))));
        peak=std::max(peak,XMConvertToDegrees(acosf(std::min(1.f,alignment))));
    }
    std::printf("field fit %d: quality %.3f, bias (%.2f, %.2f, %.2f), max angle %.4f deg\n",
        variant,c.quality,c.offset[0],c.offset[1],c.offset[2],peak);
    return peak<.55f && fabsf(c.offset[0]+8)<.35f && fabsf(c.offset[1]-10)<.35f && fabsf(c.offset[2]-5)<.35f;
}

bool track(const mag::Calibration& cal) {
    mag::Heading sensor;
    float drift=0,peak=0,largest=0;
    int disturbed=0;
    XMFLOAT3 raw{};
    mag::Result r;
    constexpr int steps=90000;
    for(int i=0;i<steps;++i) {
        const float t=i*dt;
        const bool changed=i>=15000 && i<18500;
        const bool scaled=i>=30500 && i<31300;
        const bool tilted=i>=51000 && i<52100;
        const bool subtle=i>=70500 && i<72500;
        const bool held=i>=60000 && i<61000;
        const bool motion=i>=38000 && i<42000;
        const float angle=motion?.84f*sinf((t-76)*XM_PI):0.f;
        const auto q=XMQuaternionRotationRollPitchYaw(angle*.15f,angle,angle*.07f);
        if(i%10==0 && !held) {
            auto b=field;
            if(changed) b=XMVector3Rotate(b,yaw(17)); // same field norm and dip
            if(subtle) b=XMVector3Rotate(b,yaw(2));
            if(scaled) b=XMVectorScale(b,1.3f);
            if(tilted) b=XMVector3Rotate(b,XMQuaternionRotationRollPitchYaw(.45f,0,0));
            raw=reading(q,b,i/10);
        }
        drift+=dt*.035f;
        const float rate=motion?fabsf(153.f*cosf((t-76)*XM_PI)):0.f;
        r=sensor.update(raw,XMQuaternionMultiply(q,yaw(drift)),up,dt,rate,cal,true);
        if(changed || scaled || tilted) {
            if(r.status!=mag::Status::Disturbed || r.correctionDeg!=0) return false;
            ++disturbed;
        }
        if(held && i>=60110 && (r.status!=mag::Status::Unavailable || r.correctionDeg!=0)) return false;
        if(subtle && (r.correctionDeg!=0 || (i>=70620 && r.status!=mag::Status::Disturbed))) return false;
        if(rate>55 && r.correctionDeg!=0) return false;
        drift+=r.correctionDeg;
        peak=std::max(peak,fabsf(drift));
        largest=std::max(largest,fabsf(r.correctionDeg));
    }
    std::printf("simulated %.0fs: yaw bias %.3f -> %.4f deg; peak %.4f deg; rejected %d frames, max correction %.6f deg/frame\n",
                steps*dt,steps*dt*.035f,drift,peak,disturbed,largest);
    return r.status==mag::Status::Tracking && fabsf(drift)<.1f && peak<.65f && largest<=.301f*dt;
}
bool fallback(const mag::Calibration& c) {
    mag::Heading h;
    const auto q=yaw(60.f);
    auto raw=reading(q,field,0);
    if(h.update(raw,q,up,dt,0,c,false).status!=mag::Status::Off) return false;
    if(h.update(raw,q,up,dt,0,{},true).status!=mag::Status::Uncalibrated) return false;
    auto malformed=c;
    malformed.matrix[3]=std::numeric_limits<float>::quiet_NaN();
    if(malformed.valid()) return false;
    raw.x=std::numeric_limits<float>::infinity();
    if(h.update(raw,q,up,dt,0,c,true).status!=mag::Status::Unavailable) return false;
    for(int session=0;session<2;++session) {
        h.reset();
        for(int i=0;i<1100;++i) {
            const auto orientation=yaw(float(session)*60.f);
            auto result=h.update(reading(q,field,i/10),orientation,up,dt,0,c,true);
            if(i<620 && result.correctionDeg!=0) return false;
            if(i>850 && result.status!=mag::Status::Tracking) return false;
        }
    }
    // A gradually moving field at startup must settle before it can define
    // the heading anchor. Otherwise a bad reference defeats recovery.
    h.reset();
    for(int i=0;i<2000;++i) {
        auto b=XMVector3Rotate(field,yaw(std::min(1.f,float(i/10)/60.f)*3.8f));
        auto r=h.update(reading(q,b,i/10),q,up,dt,0,c,true);
        if(i<1100 && (r.correctionDeg!=0 || r.status==mag::Status::Tracking)) return false;
        if(i>1650 && r.status!=mag::Status::Tracking) return false;
    }
    return true;
}
}
#ifdef GT_ZONE_MAG_REPLAY
// Hold the six-axis orientation and training reference fixed when reporting
// consistency. The azimuth residual is not a ground-truth yaw measurement.
struct Holdout {
    mag::Calibration profile{};
    XMFLOAT3 reference{},last{};
    std::vector<float> cone,bearing,magnitude;
    unsigned missing{},weak{};
    Fusion active;
    ImuSample sample;
    unsigned frames{},tracking{},disturbed{},unavailable{};
    float maxStep{};

    // Independently enable the production feedback path at the split. Report
    // its applied corrections, without feeding them into the comparison above.
    bool feed(const unsigned char* data,trace::Time time) {
        TrackingOptions cfg{};
        cfg.magnetic=true;
        cfg.field=profile;
        const float prior=sample.magCorrection;
        if(!active.update(data,time,sample,0,0,cfg))return false;
        maxStep=std::max(maxStep,std::abs(sample.magCorrection-prior));
        ++frames;
        tracking+=sample.magState==mag::Status::Tracking;
        disturbed+=sample.magState==mag::Status::Disturbed;
        unavailable+=sample.magState==mag::Status::Unavailable;
        return true;
    }

    void add(XMFLOAT3 raw,FXMVECTOR orientation,FXMVECTOR gravity) {
        if(!mag::detail::usable(raw)){ ++missing; return; }
        if(mag::detail::same(raw,last))return;
        last=raw;
        auto b=XMVector3Rotate(profile.body(raw),orientation);
        const auto a=XMLoadFloat3(&reference);
        const auto length=[](FXMVECTOR x){ return XMVectorGetX(XMVector3Length(x)); };
        const auto angle=[&](FXMVECTOR x,FXMVECTOR y){
            return XMConvertToDegrees(std::atan2(length(XMVector3Cross(x,y)),XMVectorGetX(XMVector3Dot(x,y))));
        };
        magnitude.push_back(100*std::abs(length(b)-1));
        if(length(b)<1.e-5f){ ++weak; return; }
        b=XMVector3Normalize(b);
        cone.push_back(angle(a,b));
        const auto ax=XMVector3Cross(a,gravity), bx=XMVector3Cross(b,gravity);
        if(length(ax)<.28f || length(bx)<.28f){ ++weak; return; }
        bearing.push_back(angle(ax,bx));
    }
    void report() {
        std::printf("held-out magnetic consistency vs 6-axis; missing frames %u, weak horizontal %u\n",missing,weak);
        auto stat=[](const char* unit,std::vector<float>& v){
            if(v.empty())return;
            std::sort(v.begin(),v.end());
            double sum=0;
            for(auto f:v)sum+=f*f;
            const auto p=[&](size_t percentile){return v[(v.size()*percentile-1)/100];};
            std::printf("%s n=%zu RMS %.4f P50 %.4f P95 %.4f P99 %.4f max %.4f\n",
                        unit,v.size(),std::sqrt(sum/v.size()),p(50),p(95),p(99),v.back());
        };
        stat("direction deg",cone);
        stat("azimuth deg",bearing);
        stat("magnitude error %",magnitude);
        std::printf("held-out feedback: %u/%u tracking, %u disturbed, %u missing, %u acquiring; applied %.6f deg, peak step %.6f deg\n",
            tracking,frames,disturbed,unavailable,frames-tracking-disturbed-unavailable,sample.magCorrection,maxStep);
    }
};

mag::Calibration fitClip(const mag::Calibrator& fit,int pct,mag::FitReport& report) {
    const auto cal=fit.finish(&report);
    std::printf("GTIM train %d%%: %u fresh readings, spread %.6f, relative rms %.6f, separation %.6f, quality %.3f, %s\n",
        pct,report.readings,report.spread,report.residual,report.separation,cal.quality,cal.valid()?"accepted":"rejected");
    if(cal.valid()) {
        auto m=cal.matrix;
        const auto deviation=[](const float* row,float projection){
            const auto n=std::sqrt(row[0]*row[0]+row[1]*row[1]+row[2]*row[2]);
            return XMConvertToDegrees(acosf(std::clamp(projection/n,-1.f,1.f)));
        };
        std::printf("row angles from GT (y,-x,z) deg: %.3f %.3f %.3f\n",
                    deviation(m,m[1]),deviation(m+3,-m[3]),deviation(m+6,m[8]));
    }
    return cal;
}

// Dry run on a contiguous GTIM clip. Use time boundaries, never shuffled
// samples. Freeze the first usable profile before seeing the holdout rows.
int checkClip(const wchar_t* path,bool split) {
    uint64_t duration=0;
    if(split) {
        trace::Reader times;
        trace::Frame f;
        if(!times.open(path))return 5;
        for(uint64_t i=0;i<times.count();++i)if(!times.read(f))return 5;
        duration=f.ns;
    }
    trace::Reader reader;
    if(!reader.open(path)) return 5;
    mag::Calibrator c;
    Fusion imu;
    ImuSample s;
    trace::Frame frame{};
    unsigned generation=0,tick=0;
    Holdout eval;
    int pct=split?50:100;
    mag::FitReport report;
    for(uint64_t i=0;i<reader.count();++i) {
        if(!reader.read(frame) || (i && frame.generation!=generation)) return 5;
        generation=frame.generation;
        const auto t=trace::Time{std::chrono::seconds(1)}+std::chrono::nanoseconds(frame.ns);
        const auto* data=frame.report.data();
        if(pct<100 && frame.ns*100>=duration*pct) {
            eval.profile=fitClip(c,pct,report);
            eval.reference=report.reference;
            eval.active=imu;
            eval.last=s.magRaw;
            pct=eval.profile.valid() || pct==80?100:80;
        }
        if(eval.profile.valid() && !eval.feed(data,t))return 5;
        if(!imu.update(data,t,s,0,0)) return 5;
        unsigned now{};
        std::memcpy(&now,data+40,4);
        float interval=i?float(now-tick)*1e-4f:0;
        tick=now;
        if(!s.biasCalibrated) continue;
        const auto q=XMVectorSet(-s.measured.x,-s.measured.y,s.measured.z,s.measured.w);
        if(eval.profile.valid())
            eval.add(s.magRaw,q,XMVectorSet(s.worldUp.x,s.worldUp.y,-s.worldUp.z,0));
        c.add(s.magRaw,q,interval);
    }
    if(split) {
        if(!eval.bearing.empty())eval.report();
        else std::puts("No valid held-out bearing comparison.");
    }
    if(!fitClip(c,100,report).valid())return 6;
    return split && eval.bearing.empty()?7:0;
}
int wmain(int argc,wchar_t** argv) {
    if(argc==2) return checkClip(argv[1],false);
    if(argc==3 && !std::wcscmp(argv[1],L"--split")) return checkClip(argv[2],true);
    if(argc==3 && !std::wcscmp(argv[2],L"--split")) return checkClip(argv[1],true);
    if(argc>1) return 5;
#else
int main() {
#endif
    auto normal=fit(Trial::Normal);
    if(!reliableMap(normal,false) || !reliableMap(fit(Trial::OtherAxes),true) ||
       !reliableMap(fit(Trial::Wearing),false)) return 1;
    for(auto trial:{Trial::YawOnly,Trial::Small,Trial::Poisoned,Trial::Stuck})
        if(fit(trial).valid()) return 2;
    if(!track(normal)) return 3;
    if(!fallback(normal)) return 4;
    std::puts("PASS calibration, coverage, interference, stale data, reconnect and six-axis fallback");
}
