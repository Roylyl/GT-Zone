// Calibration state machine and persistence. No devices or user settings.
#include "Calibration.h"
#include "Camera.h"
#include <cstdio>
#include <limits>

namespace {
using namespace DirectX;
using calibration::Wizard;
using Step=CalStep;
using Action=CalAction;
#define REQUIRE(expr) do { if(!(expr)){ std::printf("FAIL %d %s\n",__LINE__,#expr); return false; } } while(false)

const auto bias=XMVectorSet(.14f,-.22f,.08f,0);
const auto up=XMVectorSet(0,9.81f,0,0);
const auto identity=XMQuaternionIdentity();
constexpr float period=.002f;

void hold(Wizard& w,int n,FXMVECTOR accel=up,FXMVECTOR rotation=identity) {
    for(int i=0;i<n;++i)w.add(bias,accel,rotation,{},period);
}
void prepare(Wizard& w,const mag::Calibration& field={}) {
    w.command(Action::Start,field);
    hold(w,1300);
    w.command(Action::Wear);
    hold(w,800);
}

bool failures() {
    Wizard w;
    w.command(Action::Magnet);
    w.command(Action::Wear);
    REQUIRE(w.view().step==Step::Idle);
    w.command(Action::Start);
    hold(w,500);
    REQUIRE(w.view().step==Step::Bias && w.view().progress>.35f);
    w.add(XMVectorSet(3,0,0,0),up,identity,{},period);
    REQUIRE(w.view().step==Step::Bias && !w.view().progress);
    for(int i=0;i<1300;++i)w.add(XMVectorSet(i%2?1.f:-1.f,0,0,0),up,identity,{},period);
    REQUIRE(w.view().step==Step::Bias); // variance, even with zero mean
    w.command(Action::Cancel);
    REQUIRE(w.view().step==Step::Idle && !w.view().draft.valid());
    w.command(Action::Start);
    hold(w,1500);
    REQUIRE(w.view().step==Step::Wear); // must wait until the glasses are worn
    w.command(Action::Wear);
    hold(w,500);
    w.add(bias,XMVectorZero(),identity,{},period);
    REQUIRE(w.view().step==Step::Neutral && !w.view().progress);
    hold(w,900,XMVectorSet(9.81f,0,0,0));
    REQUIRE(w.view().step==Step::Failed); // on its side
    prepare(w);
    REQUIRE(w.view().step==Step::Nod);
    w.add(bias,up,identity,{},.1f);
    REQUIRE(w.view().step==Step::Failed); // report gap
    prepare(w);
    w.add(bias,up,XMQuaternionRotationRollPitchYaw(0,.4f,0),{},period);
    REQUIRE(w.view().step==Step::Return);
    hold(w,200);
    REQUIRE(w.view().step==Step::Failed); // yaw is not a nod
    prepare(w);
    w.add(bias,up,XMQuaternionRotationRollPitchYaw(1.1f,0,0),{},period);
    REQUIRE(w.view().step==Step::Failed); // excessive excursion
    prepare(w);
    hold(w,18000);
    REQUIRE(w.view().step==Step::Failed); // missing gesture
    return true;
}

bool profile(SensorProfile& out) {
    Wizard w;
    w.command(Action::Start);
    hold(w,1300);
    REQUIRE(w.view().step==Step::Wear);
    REQUIRE(XMVectorGetX(XMVector3Length(XMVectorSubtract(XMLoadFloat3(&w.view().draft.gyroBias),bias)))<.001f);
    w.command(Action::Wear);
    const auto gravity=XMVector3Rotate(up,XMQuaternionRotationRollPitchYaw(.2f,0,0));
    const auto center=XMQuaternionRotationRollPitchYaw(0,.6f,0);
    hold(w,800,gravity,center);
    REQUIRE(w.view().step==Step::Nod);
    for(int i=0;i<=400;++i) {
        auto gesture=XMQuaternionRotationRollPitchYaw(-.36f*sinf(i*XM_PI/400.f),0,0);
        w.add(bias,gravity,XMQuaternionMultiply(gesture,center),{},period);
    }
    REQUIRE(w.view().step==Step::Return);
    hold(w,250,gravity,center);
    REQUIRE(w.view().step==Step::Review && w.view().draft.valid());
    REQUIRE(!w.view().draft.field.valid());
    REQUIRE(std::abs(std::abs(w.view().draft.mount.x)-sinf(.1f))<.001f);
    w.command(Action::Magnet);
    REQUIRE(w.view().step==Step::Field);
    w.command(Action::Fit);
    REQUIRE(w.view().step==Step::RetryField);
    w.command(Action::Skip);
    REQUIRE(w.view().step==Step::Review && w.view().draft.valid());
    w.command(Action::Magnet);
    w.add(bias,up,identity,{},.1f);
    REQUIRE(w.view().step==Step::RetryField);
    w.command(Action::Magnet);
    const auto ambient=XMVectorSet(29,-35,13,0);
    for(int i=0;i<8000;++i){
        float t=i*period;
        auto q=XMQuaternionRotationRollPitchYaw(.55f*sinf(1.4f*t),1.8f*sinf(.6f*t),.53f*sinf(.97f*t));
        XMFLOAT3 raw;
        XMStoreFloat3(&raw,XMVectorAdd(XMVector3InverseRotate(ambient,q),XMVectorSet(-7,8,5,0)));
        w.add(bias,up,q,raw,period);
    }
    w.command(Action::Fit);
    REQUIRE(w.view().step==Step::Review && w.view().draft.field.valid());
    out=w.view().draft;
    w.command(Action::Cancel);
    REQUIRE(w.view().step==Step::Idle && !w.view().draft.valid());
    // Retrying or skipping the optional step must not erase the old fit.
    prepare(w,out.field);
    w.add(bias,up,XMQuaternionRotationRollPitchYaw(-.4f,0,0),{},period);
    hold(w,200);
    w.command(Action::Magnet);
    w.command(Action::Skip);
    REQUIRE(w.view().step==Step::Review && w.view().draft.field.valid());
    return true;
}

bool mountedCamera(){
    // Loading or disabling a saved basis must not carry over the old anchor.
    Camera camera;
    ImuSample s;
    s.tracking=true;s.lastTick=GetTickCount64();s.generation=1;s.worldUp={0,1,0};
    auto view=[&](float angle){
        s.receivedAt=std::chrono::steady_clock::now();
        s.measured=pose::fromAngles({angle,0,0});
        s.x=s.measured.x;s.y=s.measured.y;s.z=s.measured.z;s.w=s.measured.w;
        return pose::angles(camera.read(s));
    };
    view(0);
    REQUIRE(std::abs(view(10).yaw-10)<.01f);
    s.mounted=true;s.mount=pose::fromAngles({0,0,20});
    REQUIRE(std::abs(view(10).yaw)<.01f);
    const auto aligned=view(20);
    REQUIRE(std::abs(aligned.pitch)>3 && aligned.yaw<10);
    s.mounted=false;
    REQUIRE(std::abs(view(20).yaw)<.01f);
    REQUIRE(std::abs(view(25).yaw-5)<.01f);
    return true;
}

bool persistence(const SensorProfile& original) {
    wchar_t dir[MAX_PATH]{},file[MAX_PATH]{};
    const auto length=GetTempPathW(MAX_PATH,dir);
    REQUIRE(length && length<MAX_PATH && GetTempFileNameW(dir,L"gtz",0,file));
    struct Temporary { const wchar_t* path; ~Temporary(){DeleteFileW(path);} } temp{file};
    const std::wstring key=L"GT-样本-A";
    using calibration::load;
    using calibration::save;
    REQUIRE(!load(file,key).valid());
    REQUIRE(!save(file,L"",original));
    REQUIRE(save(file,key,original));
    REQUIRE(!load(file,L"GT-样本-B").valid() && !load(file,L"GT").valid());
    auto restored=load(file,key);
    REQUIRE(restored.valid() && restored.field.valid());
    REQUIRE(restored.gyroBias.y==original.gyroBias.y && restored.mount.x==original.mount.x &&
            restored.field.offset[2]==original.field.offset[2]);
    auto bad=original;
    bad.gyroBias.x=std::numeric_limits<float>::quiet_NaN();
    REQUIRE(!save(file,key,bad));
    bad=original; bad.mount={0,0,0,0};
    REQUIRE(!save(file,key,bad));
    bad=original; bad.field.quality=.15f;
    REQUIRE(!save(file,key,bad) && load(file,key).field.valid());
    auto six=original;
    six.field={};
    REQUIRE(save(file,key,six));
    REQUIRE(load(file,key).valid() && !load(file,key).field.valid());
    { std::ofstream extra(std::filesystem::path(file),std::ios::app|std::ios::binary); extra.put('x'); }
    REQUIRE(!load(file,key).valid());
    { std::ofstream cut(std::filesystem::path(file),std::ios::binary); cut<<"GTZ1"; }
    REQUIRE(!load(file,key).valid());
    REQUIRE(save(file,key,original));
    REQUIRE(DeleteFileW(file) && !load(file,key).valid());
    return true;
}
}

int main() {
    SensorProfile p;
    if(!failures()||!profile(p)||!mountedCamera()||!persistence(p))return 1;
    std::puts("PASS stationary gating, wear, nod, retry/skip, magnetic fit, cancellation, device binding, save/load and reset");
    return 0;
}
