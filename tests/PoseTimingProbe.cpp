// Offline replay of asynchronous report/display clocks. All angles refer
// to the synthetic trajectory; no hardware or display latency is measured.
#include "PoseTiming.h"
#include <cstdio>
#include <limits>
#include <numeric>

namespace {
using Clock=std::chrono::steady_clock;
using namespace DirectX;
constexpr double hz=483.,period=1./hz;
auto timeAt(double seconds){
    return Clock::time_point{}+std::chrono::seconds(5)+
           std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(seconds));
}
PoseSample reading(double at,float speed,float lead=8.f){
    PoseSample p{};
    p.gt=p.connected=p.tracking=true;p.lastTick=1;
    p.samplePeriodMs=float(1000.*period);
    p.receivedAt=timeAt(at);
    p.predictionLeadMs=lead;p.leadVelocity={0,speed,0};
    p.measured=pose::fromAngles({float(speed*at),0,0});
    auto q=pose::fromAngles({float(speed*(at+lead*.001)),0,0});
    p.x=q.x;p.y=q.y;p.z=q.z;p.w=q.w;
    return p;
}
double yaw(const PoseSample& p){
    return 360./3.141592653589793*std::atan2(double(p.y),double(p.w));
}
bool unchanged(PoseSample p,double seconds){
    const auto original=p;
    pose_timing::align(p,timeAt(seconds));
    return p.x==original.x && p.y==original.y && p.z==original.z && p.w==original.w;
}
bool turn(int fps,float speed,bool jitter=false){
    // Evaluate both paths against a continuous pan at the same mean lead.
    const int frames=2*fps;
    double sum=0,raw=0,aligned=0;
    auto receipt=[&](int index){
        return index/hz+(jitter ? .00025+.00015*std::sin(index*.728) : 0.);
    };
    for(int i=0;i<frames;i++){
        const double now=double(i)/fps+.347*period;
        int sample=int(std::floor(now*hz));
        if(receipt(sample)>now)--sample;
        auto p=reading(sample/hz,speed);
        const auto stamp=p.receivedAt=timeAt(receipt(sample));
        const auto anchor=p.measured;
        const double target=(now+.008-period*.5-(jitter?.00025:0.))*speed;
        const double before=std::remainder(yaw(p)-target,360.);
        pose_timing::align(p,timeAt(now));
        if(p.measured.y!=anchor.y || p.measured.w!=anchor.w || p.receivedAt!=stamp)return false;
        const double after=std::remainder(yaw(p)-target,360.);
        sum+=after-before;
        raw+=before*before;aligned+=after*after;
    }
    const double a=std::sqrt(raw/frames),b=std::sqrt(aligned/frames);
    std::printf("483 -> %d Hz, %+.1f deg/s, %s: phase RMS %.6f -> %.6f deg, mean shift %+.6f deg\n",
                fps,speed,jitter?"variable arrival":"ideal clocks",a,b,sum/frames);
    // Exact periodic clocks visit only fps/gcd phases. Their midpoint can
    // differ from half a report by up to half a phase bin.
    const double halfBin=period*.5*std::gcd(fps,int(hz))/fps;
    const double meanBound=(halfBin+(jitter?.00015:0.))*std::abs(speed)+.00001;
    if(std::abs(sum/frames)>meanBound)return false;
    return std::abs(speed)<3 ? a==b : b<a*(jitter?.35:.01);
}
bool fallbacks(){
    const auto base=reading(0,90);
    auto p=base;p.tracking=false;if(!unchanged(p,.002))return false;
    p=base;p.connected=false;if(!unchanged(p,.002))return false;
    p=base;p.still=true;if(!unchanged(p,.002))return false;
    p=base;p.predictionLeadMs=0;if(!unchanged(p,.002))return false;
    p=base;p.samplePeriodMs=0;if(!unchanged(p,.002))return false;
    p=base;p.leadVelocity.y=std::numeric_limits<float>::quiet_NaN();
    if(!unchanged(p,.002))return false;
    if(!unchanged(base,-.001) || !unchanged(base,2*period) || !unchanged(base,.1))return false;
    // Fusion removes trust at a reversal. There must be no retained offset
    // after that report or the first zero-speed report of an abrupt stop.
    p=base;pose_timing::align(p,timeAt(.002));
    p=reading(period,-90);p.leadVelocity={};
    if(!unchanged(p,period+.002) || !unchanged(reading(2*period,0),2*period+.002))return false;
    p=reading(0,300,4);
    const auto old=yaw(p);
    pose_timing::align(p,timeAt(.002));
    if(std::abs((yaw(p)-old)-.15)>.00001)return false;
    p=reading(0,60,1);
    const auto nominal=yaw(p);
    pose_timing::align(p,timeAt(0));
    if(std::abs((nominal-yaw(p))-.021)>.00001)return false;
    // At a 90 degree yaw the headset's local pitch axis is no longer world X.
    p=base;p.leadVelocity={90,0,0};
    auto q=pose::fromAngles({90,0,0});
    p.x=q.x;p.y=q.y;p.z=q.z;p.w=q.w;
    pose_timing::align(p,timeAt(period));
    auto a=pose::angles({p.x,p.y,p.z,p.w});
    return std::abs(a.yaw-90)<.0001 && std::abs(a.pitch+45*period)<.0001 && std::abs(a.roll)<.0001;
}
}
int main(){
    for(int fps:{120,60})for(float speed:{.5f,45.f,120.f,-120.f})
        if(!turn(fps,speed))return 1;
    for(int fps:{120,60})if(!turn(fps,120.f,true))return 1;
    if(!fallbacks()){std::puts("FAIL phase guardrails");return 2;}
    std::puts("PASS timing, local axes, bounds, stop, reversal, timeout, disconnect and prediction off");
    return 0;
}
