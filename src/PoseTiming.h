#pragma once
#include "Imu.h"
#include <algorithm>
#include <cmath>

namespace pose_timing {
// Called once on the render thread's local sample, before recentering/axis
// conversion. The IMU estimator supplies a confidence-weighted rate in head
// space. Never feed the adjusted pose back into fusion, hold or calibration.
inline void align(PoseSample& pose,std::chrono::steady_clock::time_point now) noexcept {
    using namespace DirectX;
    const float period=pose.samplePeriodMs,lead=pose.predictionLeadMs;
    if(!pose.gt || !pose.connected || !pose.tracking || !pose.lastTick || pose.still ||
       !(period>=1.f && period<=4.f && lead>0.f && lead<=15.001f) ||
       now<pose.receivedAt)return;
    const float age=std::chrono::duration<float,std::milli>(now-pose.receivedAt).count();
    if(age>=1.5f*period)return;

    auto rate=XMLoadFloat3(&pose.leadVelocity);
    const float speed=XMVectorGetX(XMVector3Length(rate));
    if(!(speed>3.f && std::isfinite(speed)))return;
    const float moving=std::min((speed-3.f)/6.f,1.f);
    const float fresh=std::min((1.5f*period-age)*2.f/period,1.f);
    // Independent sensor and display clocks sweep the sample age across a
    // report period. Center the phase around its midpoint to avoid adding a
    // second prediction horizon. Fade out on a late or missing report.
    const float limit=std::min({period*.5f,1.25f,lead*.35f,150.f/speed});
    const float offset=std::clamp(age-period*.5f,-limit,limit)*fresh*moving;
    if(offset==0.f)return;
    const auto delta=XMQuaternionRotationNormal(XMVectorScale(rate,1.f/speed),
                                                XMConvertToRadians(speed*offset*.001f));
    const auto q=XMVectorSet(pose.x,pose.y,pose.z,pose.w);
    const auto adjusted=pose::store(XMQuaternionMultiply(delta,q));
    pose.x=adjusted.x;pose.y=adjusted.y;pose.z=adjusted.z;pose.w=adjusted.w;
}
} // namespace pose_timing
