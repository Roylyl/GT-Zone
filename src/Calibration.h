#pragma once
#include "Tracking.h"
#ifdef _WIN32
#include <windows.h>
#include <filesystem>
#include <fstream>
#endif

// The stored transform applies only to this HID instance. A new calibration
// remains private to the wizard until the user saves the reviewed result.
namespace calibration {
#ifdef _WIN32
inline bool save(const std::wstring& path,const std::wstring& key,const SensorProfile& p) {
    if(path.empty() || key.empty() || key.size()>1024 || !p.valid())return false;
    auto tmp=path+L".tmp";
    std::ofstream f(std::filesystem::path(tmp),std::ios::binary|std::ios::trunc);
    if(!f)return false;
    f.write("GTZ1",4);
    f.write(reinterpret_cast<const char*>(key.data()),key.size()*sizeof(wchar_t));
    f.write(reinterpret_cast<const char*>(&p),sizeof p);
    f.close();
    if(f && MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))return true;
    DeleteFileW(tmp.c_str());
    return false;
}
inline SensorProfile load(const std::wstring& path,const std::wstring& key) {
    if(path.empty() || key.empty() || key.size()>1024)return {};
    std::ifstream f(std::filesystem::path(path),std::ios::binary);
    SensorProfile p{};
    std::wstring k(key.size(),0);
    std::string header(4,0);
    if(!f.read(header.data(),4) || header!="GTZ1" ||
       !f.read(reinterpret_cast<char*>(k.data()),k.size()*sizeof(wchar_t)) || k!=key ||
       !f.read(reinterpret_cast<char*>(&p),sizeof p) || f.peek()!=EOF || !p.valid())return {};
    return p;
}
#endif

class Wizard {
    using V=DirectX::XMVECTOR;
    CalView v{};
    V sum{},gravity{},neutral{},peak{};
    float seconds{},energy{},settle{},maxAngle{};
    mag::Calibrator fitter;
    void clear(){ seconds=energy=settle=0; gravity=sum=DirectX::XMVectorZero(); v.progress=0; }
    void next(CalStep step){ clear();v.step=step;v.seconds=0; }
public:
    const CalView& view() const {return v;}
    void command(CalAction cmd,const mag::Calibration& saved={}) {
        if(cmd==CalAction::Cancel || cmd==CalAction::Start){
            fitter.reset();v={};maxAngle=0;clear();
            if(cmd==CalAction::Start){v.draft.field=saved;next(CalStep::Bias);}
        }else if(cmd==CalAction::Wear && v.step==CalStep::Wear)next(CalStep::Neutral);
        else if(cmd==CalAction::Magnet && (v.step==CalStep::Review || v.step==CalStep::RetryField)){
            fitter.reset();next(CalStep::Field);
        }else if(cmd==CalAction::Fit && v.step==CalStep::Field){
            auto fit=fitter.finish();
            if(fit.valid()){ v.draft.field=fit;next(CalStep::Review); }
            else next(CalStep::RetryField);
        }else if(cmd==CalAction::Skip && (v.step==CalStep::Field || v.step==CalStep::RetryField)){
            fitter.reset();next(CalStep::Review);
        }
    }
    void add(DirectX::FXMVECTOR dps,DirectX::FXMVECTOR accel,DirectX::FXMVECTOR rotation,
             DirectX::XMFLOAT3 raw,float dt){
        using namespace DirectX;
        if(v.step==CalStep::Idle || v.step==CalStep::Review || v.step==CalStep::Wear ||
           v.step==CalStep::RetryField || v.step==CalStep::Failed)return;
        if(dt<=0 || dt>.03f){
            if(v.step==CalStep::Field)next(CalStep::RetryField);
            else if(v.step==CalStep::Nod || v.step==CalStep::Return)next(CalStep::Failed);
            else clear();
            return;
        }
        v.seconds+=dt;
        if(v.step==CalStep::Field){
            fitter.add(raw,rotation,dt);
            v.progress=fitter.progress();
            if(v.seconds>60)command(CalAction::Fit);
            return;
        }
        const auto norm=[](FXMVECTOR x){return XMVectorGetX(XMVector3Length(x));};
        const float g=norm(accel);
        if(v.step==CalStep::Bias || v.step==CalStep::Neutral){
            const bool zero=v.step==CalStep::Bias;
            const auto rate=XMVectorSubtract(dps,XMLoadFloat3(&v.draft.gyroBias));
            if(std::abs(g-9.81f)>.45f || norm(rate)>(zero?1.5f:4.f)){clear();return;}
            seconds+=dt;
            sum=XMVectorAdd(sum,XMVectorScale(dps,dt));
            gravity=XMVectorAdd(gravity,XMVectorScale(accel,dt));
            energy+=XMVectorGetX(XMVector3LengthSq(dps))*dt;
            v.progress=std::min(1.f,seconds/(zero?2.5f:1.5f));
            if(v.progress<1)return;
            auto mean=XMVectorScale(sum,1.f/seconds);
            if(zero){
                v.draft.noise=std::sqrt(std::max(0.f,energy/seconds-XMVectorGetX(XMVector3LengthSq(mean))));
                if(v.draft.noise>.20f || norm(mean)>.9f){clear();return;}
                XMStoreFloat3(&v.draft.gyroBias,mean);
                v.draft.quality=1.f-1.5f*v.draft.noise;
                next(CalStep::Wear);
            }else{
                if(norm(XMVectorSubtract(mean,XMLoadFloat3(&v.draft.gyroBias)))>1.2f){clear();return;}
                XMFLOAT3 up; XMStoreFloat3(&up,XMVector3Normalize(gravity));up.z=-up.z;
                if(std::abs(up.y)<.72f){next(CalStep::Failed);return;}
                v.draft.mount=pose::leveling(pose::identity,up);
                neutral=rotation;
                next(CalStep::Nod);
            }
            return;
        }
        auto rel=XMQuaternionMultiply(rotation,XMQuaternionConjugate(neutral));
        auto axis=XMVector3Rotate(XMVectorMultiply(rel,XMVectorSet(-1,-1,1,0)),XMLoadFloat4(&v.draft.mount));
        if(XMVectorGetW(rel)<0)axis=XMVectorNegate(axis);
        v.angle=XMConvertToDegrees(2*std::atan2(norm(axis),std::abs(XMVectorGetW(rel))));
        if(v.seconds>35 || v.angle>55){next(CalStep::Failed);return;}
        if(v.angle>maxAngle){maxAngle=v.angle;peak=XMVector3Normalize(axis);}
        if(v.step==CalStep::Nod){
            v.progress=std::min(1.f,v.angle/15.f);
            if(v.angle>=15)next(CalStep::Return);
        }else if(v.step==CalStep::Return){
            v.progress=std::clamp(1.f-v.angle/maxAngle,0.f,1.f);
            if(v.angle>4 || norm(dps)>4){settle=0;return;}
            settle+=dt;
            if(settle<.35f)return;
            // A nod resolves the remaining twist about gravity. Reject yaw,
            // sideways tilt and a badly aligned peak instead of storing them.
            if(std::abs(XMVectorGetX(peak))<.92f || std::abs(XMVectorGetY(peak))>.23f){
                next(CalStep::Failed);return;
            }
            float twist=std::atan(XMVectorGetZ(peak)/XMVectorGetX(peak));
            v.draft.mount=pose::store(XMQuaternionMultiply(XMLoadFloat4(&v.draft.mount),XMQuaternionRotationRollPitchYaw(0,twist,0)));
            v.draft.quality*=std::abs(XMVectorGetX(peak));
            next(v.draft.valid()?CalStep::Review:CalStep::Failed);
        }
    }
};
} // namespace calibration
