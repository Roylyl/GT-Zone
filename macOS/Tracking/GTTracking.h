#pragma once
#include <simd/simd.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct GTHID GTHID;
typedef struct {
    int32_t predictionMs, stability, reading, axisOrder;
    bool responsive, guardBias, hold, adaptivePrediction, refineBias;
    bool magnetic, savedBias, savedMount, reverseYaw, reversePitch, reverseRoll;
} GTHIDSettings;

typedef struct {
    simd_float4 rotation;
    double receivedAt;
} GTHIDPose;

typedef struct {
    int32_t state, model, year, month, day, usagePage, usage, size;
    uint64_t packets;
    uint32_t generation, modeEvents;
    bool connected, tracking, calibrated, shortAcquisition, still, holding, magFresh, hasProfile, hasField;
    double receivedAt, hz;
    float yaw, pitch, roll, speedDps, magHz, magCorrection, magError, leadMs, fusionUs;
    simd_float3 magRaw, bias;
    int32_t magStatus, step;
    float quality, noise, fieldQuality, progress, angle, seconds;
} GTHIDSample;

GTHID *GTHIDCreate(void);
void GTHIDDestroy(GTHID *hid);
void GTHIDStart(GTHID *hid);
void GTHIDStop(GTHID *hid);
void GTHIDRecenter(GTHID *hid);
void GTHIDConfigure(GTHID *hid, GTHIDSettings settings);
bool GTHIDCalibrate(GTHID *hid, int32_t action);
GTHIDPose GTHIDReadPose(GTHID *hid);
GTHIDSample GTHIDReadSample(GTHID *hid);

#ifdef __cplusplus
}
#endif
