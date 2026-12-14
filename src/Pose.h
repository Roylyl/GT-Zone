#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
namespace pose {
using namespace DirectX;
struct Angles { float yaw{}, pitch{}, roll{}; }; // degrees, right/up/clockwise
struct Calibration {
    int order{};
    bool reverse[3]{};
};
using Quaternion=XMFLOAT4;
constexpr Quaternion identity{0,0,0,1};

inline Quaternion store(FXMVECTOR v) {
    Quaternion result;
    XMStoreFloat4(&result,XMQuaternionNormalize(v));
    return result;
}
inline Quaternion fromAngles(Angles a) {
    return store(XMQuaternionRotationRollPitchYaw(XMConvertToRadians(-a.pitch),XMConvertToRadians(a.yaw),XMConvertToRadians(-a.roll)));
}
inline Angles angles(Quaternion q) {
    auto m=XMMatrixRotationQuaternion(XMLoadFloat4(&q));
    XMFLOAT4X4 v; XMStoreFloat4x4(&v,m);
    return { XMConvertToDegrees(atan2f(v._31,v._33)), XMConvertToDegrees(asinf(std::clamp(v._32,-1.f,1.f))),
             XMConvertToDegrees(atan2f(-v._12,v._22)) };
}
// Map gravity in the centered headset frame to the vertical of the desktop.
// The shortest arc adds no heading twist. Keep this basis fixed across turns.
inline Quaternion leveling(Quaternion anchor, XMFLOAT3 worldUp) {
    auto up=XMVector3InverseRotate(XMLoadFloat3(&worldUp),XMLoadFloat4(&anchor));
    if(!(XMVectorGetX(XMVector3LengthSq(up))>0.5f))return identity;
    up=XMVector3Normalize(up);
    if(XMVectorGetY(up)<0)up=XMVectorNegate(up);
    return store(XMVectorSet(-XMVectorGetZ(up),0,XMVectorGetX(up),1.f+XMVectorGetY(up)));
}
// Rotate just the vector part to conjugate the relative quaternion by the
// leveling transform. Apply user axis overrides in the resulting frame.
inline Quaternion relative(Quaternion raw,Quaternion anchor,Calibration c={},Quaternion level=identity) {
    const auto delta=XMQuaternionMultiply(XMLoadFloat4(&raw),XMQuaternionConjugate(XMLoadFloat4(&anchor)));
    auto axisVector=XMVector3Rotate(delta,XMLoadFloat4(&level));
    const auto q=store(XMVectorSetW(axisVector,XMVectorGetW(delta)));
    static constexpr int map[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
    const float v[]={q.y,-q.x,-q.z}; // yaw, pitch, roll
    auto axis=[&](int i){return (c.reverse[i]?-1.f:1.f)*v[map[std::clamp(c.order,0,5)][i]];};
    return {-axis(1),axis(0),-axis(2),q.w};
}
}
