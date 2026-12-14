#pragma once
#include <DirectXMath.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

struct ImuSample {
    bool connected{}, tracking{}, gt{};
    std::wstring device, interfaceName, status;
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
    std::chrono::steady_clock::time_point receivedAt{};
    bool liveGT() const {
        return gt && connected && tracking && lastTick &&
            std::chrono::steady_clock::now()-receivedAt<std::chrono::milliseconds(350);
    }
};

class Imu {
public:
    ~Imu();
    void start();
    void stop();
    void setTuning(int predictionMs, int stabilityPercent);
    ImuSample sample() const;
private:
    void run(std::stop_token stop);
    mutable std::mutex mutex_;
    ImuSample state_;
    std::atomic<int> predictionMs_{6}, stabilityPercent_{65};
    std::jthread thread_;
};
