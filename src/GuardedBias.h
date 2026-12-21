#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

// Estimate a gyro offset only from a continuous quiet interval. Use gravity
// in sensor coordinates. Gravity constrains two axes but cannot observe yaw.
struct GuardedBias {
    DirectX::XMVECTOR sum{},first{},last{},weighted{},firstHalf{};
    float elapsed{},energy{},weight{},startWeight{},endWeight{};
    bool wornLock{};

    void reset(bool newProfile=false) noexcept {
        const bool provisional=wornLock && !newProfile;
        *this=GuardedBias{};
        wornLock=provisional;
    }

    void observe(DirectX::FXMVECTOR gyro,DirectX::FXMVECTOR accel,float length,float dt,
                 DirectX::FXMVECTOR initialUp,DirectX::XMVECTOR& bias,bool& calibrated) noexcept {
        using namespace DirectX;
        const auto gravity=XMVectorScale(accel,1.f/length);
        const auto residual=XMVectorSubtract(gyro,bias);
        const float speed2=XMVectorGetX(XMVector3LengthSq(residual));
        // Once calibrated, never relearn from a bowed/tilted reading posture.
        // A pan, an interrupted HID stream or linear acceleration starts over.
        if(dt<=0 || dt>.012f || std::abs(length-9.81f)>.38f || speed2>25.f ||
           (calibrated && XMVectorGetX(XMVector3Dot(initialUp,gravity))<.94f)){
            reset();return;
        }
        constexpr float duration=2.4f,edge=.3f;
        elapsed+=dt;
        sum=XMVectorAdd(sum,XMVectorScale(gyro,dt));
        if(elapsed<=duration*.5f)firstHalf=XMVectorScale(sum,1.f/elapsed);
        energy+=XMVectorGetX(XMVector3LengthSq(gyro))*dt;
        if(elapsed<=edge){first=XMVectorAdd(first,XMVectorScale(gravity,dt));startWeight+=dt;}
        if(elapsed>duration-edge){last=XMVectorAdd(last,XMVectorScale(gravity,dt));endWeight+=dt;}
        const float t=elapsed-dt*.5f;
        const float w=dt*std::clamp(std::min(t,duration-t)/edge,0.f,1.f);
        weighted=XMVectorAdd(weighted,XMVectorScale(gyro,w));weight+=w;
        if(elapsed<1.f)return;
        auto candidate=XMVectorScale(sum,1.f/elapsed);
        const float variance=energy/elapsed-XMVectorGetX(XMVector3LengthSq(candidate));
        if(variance>1.6f){reset();return;}
        const bool quiet=variance<.06f;
        // A stable rest calibration is more reliable than a later window
        // containing tremor. Never let the latter displace the former.
        if(calibrated && !wornLock && !quiet){reset();return;}
        // A constant slow nod has virtually zero gyro variance. Wait for
        // both gravity endpoints even on the first quiet calibration.
        if(elapsed<duration)return;
        const auto shift=XMVectorSubtract(firstHalf,candidate);
        if(quiet && XMVectorGetX(XMVector3LengthSq(shift))>.012f*.012f){
            reset();return;
        }
        // d(g_body)/dt = g_body x omega. Remove the real tilt observed
        // between two averaged endpoints. Taper the gyro integral at both
        // ends to match the same time window.
        const auto a=XMVector3Normalize(XMVectorScale(first,1.f/startWeight));
        const auto b=XMVector3Normalize(XMVectorScale(last,1.f/endWeight));
        const auto tilt=XMVectorScale(XMVector3Cross(b,a),XMConvertToDegrees(1.f)/weight);
        candidate=XMVectorSubtract(XMVectorScale(weighted,1.f/weight),tilt);
        const auto change=XMVectorSubtract(candidate,bias);
        const float distance=XMVectorGetX(XMVector3Length(change));
        const float heading=std::abs(XMVectorGetX(XMVector3Dot(change,gravity)));
        if(!calibrated && distance<(quiet?.72f:.5f)){
            bias=candidate;
            calibrated=true;
            wornLock=!quiet;
        }else if(calibrated && distance<(quiet?.065f:.20f) && heading<.055f){
            // Do not chase a slow, intentional pan or a single noisy interval.
            bias=XMVectorLerp(bias,candidate,quiet?.5f:.18f);
            if(quiet)wornLock=false;
        }else if(wornLock && !quiet && heading<.18f && distance<.26f){
            // A first window taken while wearing the glasses can be biased
            // by tremor. Limit its influence on subsequent noisy estimates.
            bias=XMVectorLerp(bias,candidate,std::min(.18f,.018f/distance));
        }
        reset();
    }
};
