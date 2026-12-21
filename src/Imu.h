#pragma once
#include <DirectXMath.h>
#include <atomic>
#include <functional>
#include "Tracking.h"
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

struct PoseSample {
    bool connected{}, tracking{}, gt{};
    double hz{};
    unsigned long long packets{}, lastTick{}; // Host GetTickCount64 timestamp of the last valid IMU report.
    float x{}, y{}, z{}, w{1}; // Display pose, including any prediction.
    DirectX::XMFLOAT4 measured{0,0,0,1}; // Head to world, before display smoothing and prediction.
    DirectX::XMFLOAT3 worldUp{}; // Fixed per connection. Zero until gravity is observable.
    unsigned generation{};     // A new connection establishes a new orientation origin.
    unsigned modeEvents{};     // Spatial button notifications. Does not identify the active mode.
    bool biasCalibrated{};
    bool still{};
    float speedDps{};
    DirectX::XMFLOAT3 leadVelocity{}; // Trusted local angular velocity in DirectX coordinates (deg/s).
    float samplePeriodMs{}, predictionLeadMs{};
    std::chrono::steady_clock::time_point receivedAt{};
    bool mounted{};
    DirectX::XMFLOAT4 mount{0,0,0,1};
    bool liveGT() const {
        return gt && connected && tracking && lastTick &&
            std::chrono::steady_clock::now()-receivedAt<std::chrono::milliseconds(350);
    }
};

struct ImuSample : PoseSample {
    std::wstring device, interfaceName, status, deviceKey;
    DirectX::XMFLOAT3 magRaw{}, bias{};
    mag::Status magState{};
    float magCorrection{}, magError{}, magStrength{}, magHz{}, leadMs{}, fusionUs{};
    bool hold{}, magFresh{};
    CalView calibration{};
};

class Imu {
public:
    ~Imu();
    void start();
    void stop();
    void setTuning(int predictionMs, int stabilityPercent);
    ImuSample sample() const;
    ImuSample poseSample() const;
    void configure(const TrackingOptions& options, const std::wstring& deviceKey = {});
    void calibrate(CalAction action);
    using RawSink=std::function<void(const unsigned char*,std::chrono::steady_clock::time_point,unsigned)>;
    void setRawSink(RawSink sink) { if(!thread_.joinable()) rawSink_=std::move(sink); }
private:
    void run(std::stop_token stop);
    mutable std::mutex mutex_;
    ImuSample state_;
    RawSink rawSink_;
    TrackingOptions options_;
    std::wstring deviceKey_;
    CalAction action_{};
    std::atomic<unsigned> revision_{};
    std::atomic<int> predictionMs_{6}, stabilityPercent_{65};
    std::jthread thread_;
};
