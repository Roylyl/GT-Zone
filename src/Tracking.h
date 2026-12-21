#pragma once
#include "MagHeading.h"
#include "Pose.h"

struct SensorProfile {
    DirectX::XMFLOAT3 gyroBias{};
    DirectX::XMFLOAT4 mount{0,0,0,1};
    float noise{}, quality{};
    mag::Calibration field{};
    bool valid() const {
        using namespace DirectX;
        return quality>=.5f && quality<=1.f && noise>=0 && noise<=.4f &&
            XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&gyroBias)))<2.25f &&
            std::abs(XMVectorGetX(XMVector4LengthSq(XMLoadFloat4(&mount)))-1.f)<.001f &&
            std::abs(mount.w)>.77f && (field.quality==0 || field.valid());
    }
};

struct TrackingOptions : SensorProfile {
    int reading{};
    bool disableHold{}, adaptivePrediction{}, refineBias{}, magnetic{}, savedBias{}, savedMount{};
    bool responsive{}, guardBias{};
};
enum class CalStep { Idle, Bias, Wear, Neutral, Nod, Return, Review, Field, RetryField, Failed };
enum class CalAction { None, Start, Cancel, Wear, Magnet, Fit, Skip };
struct CalView {
    CalStep step{};
    float progress{}, angle{}, seconds{};
    SensorProfile draft{};
};
