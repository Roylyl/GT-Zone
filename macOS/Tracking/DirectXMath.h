#pragma once
// Apple SIMD adapter for the subset of DirectXMath used by the shared GT
// sensor code. Vector storage for the on-disk profile must remain packed.
#include <simd/simd.h>
#include <cmath>

namespace DirectX {
using XMVECTOR = simd_float4;
using FXMVECTOR = XMVECTOR;
struct XMFLOAT3 { float x,y,z; };
struct XMFLOAT4 { float x,y,z,w; };
struct XMFLOAT3X3 { float m[3][3]; };
struct XMFLOAT4X4 {
    float _11,_12,_13,_14, _21,_22,_23,_24, _31,_32,_33,_34, _41,_42,_43,_44;
};
constexpr float XM_PI = 3.14159265358979323846f;
constexpr float XM_PIDIV2 = XM_PI/2.f;
inline float XMConvertToRadians(float x) { return x*(XM_PI/180.f); }
inline float XMConvertToDegrees(float x) { return x*(180.f/XM_PI); }

inline XMVECTOR XMVectorSet(float x,float y,float z,float w) { return {x,y,z,w}; }
inline XMVECTOR XMVectorSetW(FXMVECTOR v,float w) { v.w=w; return v; }
inline XMVECTOR XMVectorZero() { return {}; }
inline XMVECTOR XMLoadFloat3(const XMFLOAT3* v) { return {v->x,v->y,v->z,0}; }
inline XMVECTOR XMLoadFloat4(const XMFLOAT4* v) { return {v->x,v->y,v->z,v->w}; }
inline void XMStoreFloat3(XMFLOAT3* v,FXMVECTOR a) { *v={a.x,a.y,a.z}; }
inline void XMStoreFloat4(XMFLOAT4* v,FXMVECTOR a) { *v={a.x,a.y,a.z,a.w}; }
inline float XMVectorGetX(FXMVECTOR a) { return a.x; }
inline float XMVectorGetY(FXMVECTOR a) { return a.y; }
inline float XMVectorGetZ(FXMVECTOR a) { return a.z; }
inline float XMVectorGetW(FXMVECTOR a) { return a.w; }
inline XMVECTOR XMVectorAdd(FXMVECTOR a,FXMVECTOR b) { return a+b; }
inline XMVECTOR XMVectorSubtract(FXMVECTOR a,FXMVECTOR b) { return a-b; }
inline XMVECTOR XMVectorNegate(FXMVECTOR a) { return -a; }
inline XMVECTOR XMVectorScale(FXMVECTOR a,float x) { return a*x; }
inline XMVECTOR XMVectorMultiply(FXMVECTOR a,FXMVECTOR b) { return a*b; }
inline XMVECTOR XMVectorLerp(FXMVECTOR a,FXMVECTOR b,float t) { return a+(b-a)*t; }
inline XMVECTOR XMVector3Dot(FXMVECTOR a,FXMVECTOR b) { return simd_dot(a.xyz,b.xyz); }
inline XMVECTOR XMVector3LengthSq(FXMVECTOR a) { return simd_length_squared(a.xyz); }
inline XMVECTOR XMVector3Length(FXMVECTOR a) { return simd_length(a.xyz); }
inline XMVECTOR XMVector4LengthSq(FXMVECTOR a) { return simd_length_squared(a); }
inline XMVECTOR XMVector3Normalize(FXMVECTOR a) {
    const float len=simd_length(a.xyz);
    return len>0 ? a/len : XMVectorZero();
}
inline XMVECTOR XMVector3Cross(FXMVECTOR a,FXMVECTOR b) {
    return simd_make_float4(simd_cross(a.xyz,b.xyz),0);
}

inline XMVECTOR XMQuaternionIdentity() { return {0,0,0,1}; }
inline XMVECTOR XMQuaternionNormalize(FXMVECTOR q) { return simd_normalize(q); }
inline XMVECTOR XMQuaternionConjugate(FXMVECTOR q) { return simd_conjugate(simd_quaternion(q)).vector; }
inline XMVECTOR XMQuaternionMultiply(FXMVECTOR a,FXMVECTOR b) {
    // DirectXMath concatenation applies a first and then b.
    return simd_mul(simd_quaternion(b),simd_quaternion(a)).vector;
}
inline XMVECTOR XMQuaternionSlerp(FXMVECTOR a,FXMVECTOR b,float t) {
    return simd_slerp(simd_quaternion(a),simd_quaternion(b),t).vector;
}
inline XMVECTOR XMQuaternionRotationNormal(FXMVECTOR axis,float angle) {
    return simd_quaternion(angle,axis.xyz).vector;
}
inline XMVECTOR XMQuaternionRotationRollPitchYaw(float pitch,float yaw,float roll) {
    const auto y=simd_quaternion(yaw,simd_float3{0,1,0});
    const auto x=simd_quaternion(pitch,simd_float3{1,0,0});
    const auto z=simd_quaternion(roll,simd_float3{0,0,1});
    return simd_mul(simd_mul(y,x),z).vector;
}
inline XMVECTOR XMVector3Rotate(FXMVECTOR a,FXMVECTOR q) {
    return simd_make_float4(simd_act(simd_quaternion(q),a.xyz),0);
}
inline XMVECTOR XMVector3InverseRotate(FXMVECTOR a,FXMVECTOR q) {
    return XMVector3Rotate(a,XMQuaternionConjugate(q));
}
inline simd_float3x3 XMMatrixRotationQuaternion(FXMVECTOR q) { return simd_matrix3x3(simd_quaternion(q)); }
// Rows of DirectX's row-vector transform are columns in SIMD's convention.
inline void XMStoreFloat3x3(XMFLOAT3X3* out,simd_float3x3 m) {
    for(int i=0;i<3;i++)for(int j=0;j<3;j++)out->m[i][j]=m.columns[i][j];
}
inline void XMStoreFloat4x4(XMFLOAT4X4* out,simd_float3x3 m) {
    const auto a=m.columns[0], b=m.columns[1], c=m.columns[2];
    *out={a.x,a.y,a.z,0,b.x,b.y,b.z,0,c.x,c.y,c.z,0,0,0,0,1};
}
} // namespace DirectX
