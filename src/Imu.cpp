#include "Imu.h"
#include <windows.h>
#include <cfgmgr32.h>
extern "C" {
#include <hidsdi.h>
}
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <cwctype>
#include <vector>

#pragma comment(lib, "hid.lib")
#pragma comment(lib, "cfgmgr32.lib")

namespace {
using namespace DirectX;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Report = std::array<unsigned char, 65>;

struct Handle {
    explicit Handle(HANDLE h) : value(h) {}
    HANDLE value;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

struct Candidate {
    std::wstring path, interfaceId;
    bool gt;
    int priority;
};

std::vector<Candidate> devices() {
    GUID hid{};
    HidD_GetHidGuid(&hid);
    ULONG count = 0;
    constexpr auto flags = CM_GET_DEVICE_INTERFACE_LIST_PRESENT;
    if (CM_Get_Device_Interface_List_SizeW(&count, &hid, nullptr, flags) != CR_SUCCESS || !count) return {};
    std::vector<wchar_t> names(count);
    if (CM_Get_Device_Interface_ListW(&hid, nullptr, names.data(), count, flags) != CR_SUCCESS) return {};

    std::vector<Candidate> result;
    for (auto p = names.data(); *p; p += wcslen(p) + 1) {
        std::wstring upper(p);
        for (auto& c : upper) c = static_cast<wchar_t>(std::towupper(c));
        const bool gt = upper.find(L"VID_3941&PID_AF50") != std::wstring::npos;
        if (!gt && upper.find(L"VID_1BBB&PID_AF50") == std::wstring::npos) continue;
        const auto pos = upper.find(L"&MI_");
        auto id = pos == std::wstring::npos ? L"单接口" : upper.substr(pos + 1, 5);
        // Older GT descriptors expose the sensor on MI_05. Single-interface
        // firmware does not have an MI component in its Windows HID path.
        const int rank = pos == std::wstring::npos || id == (gt ? L"MI_05" : L"MI_00") ? 0 : 1;
        result.push_back({p, id, gt, (gt ? 0 : 2) + rank});
    }
    std::stable_sort(result.begin(), result.end(),
        [](const auto& a, const auto& b) { return a.priority < b.priority; });
    return result;
}

enum class Result { ok, timeout, failed };

struct Port {
    HANDLE hid;
    Handle event{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    HIDP_CAPS caps{};
    bool writable;

    Port(HANDLE handle, bool write) : hid(handle), writable(write) {}

    bool matches(bool gt) {
        HIDD_ATTRIBUTES attributes{};
        attributes.Size = sizeof(attributes);
        if (!event.value || !HidD_GetAttributes(hid, &attributes) ||
            attributes.VendorID != (gt ? 0x3941 : 0x1BBB) || attributes.ProductID != 0xAF50) return false;
        PHIDP_PREPARSED_DATA parsed{};
        if (!HidD_GetPreparsedData(hid, &parsed)) return false;
        auto status = HidP_GetCaps(parsed, &caps);
        HidD_FreePreparsedData(parsed);
        if (status != HIDP_STATUS_SUCCESS || caps.UsagePage < 0xFF00 ||
            (caps.InputReportByteLength != 64 && caps.InputReportByteLength != 65)) return false;
        writable = writable && (caps.OutputReportByteLength == 64 || caps.OutputReportByteLength == 65);
        return true;
    }

    Result io(Report& report, bool write) {
        OVERLAPPED op{};
        op.hEvent = event.value;
        DWORD bytes = 0;
        const auto length = write ? caps.OutputReportByteLength : caps.InputReportByteLength;
        BOOL ok = write ? WriteFile(hid, report.data(), length, &bytes, &op)
                        : ReadFile(hid, report.data(), length, &bytes, &op);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            ok = GetOverlappedResultEx(hid, &op, &bytes, write ? 200 : 100, FALSE);
            if (!ok) {
                auto err = GetLastError();
                // The OVERLAPPED structure and buffer must outlive the I/O.
                CancelIoEx(hid, &op);
                ok = GetOverlappedResult(hid, &op, &bytes, TRUE);
                if (!ok && err == WAIT_TIMEOUT) return Result::timeout;
            }
        }
        return ok && bytes == length ? Result::ok : Result::failed;
    }

    bool send(unsigned char command) {
        if (!writable) return false;
        Report data{};
        // Windows includes an extra report-ID byte on unnumbered HID reports.
        auto* payload = data.data() + caps.OutputReportByteLength - 64;
        payload[0] = 0x66;
        payload[1] = command;
        return io(data, true) == Result::ok;
    }
};

struct Fusion {
    XMVECTOR rotation = XMQuaternionIdentity();
    XMVECTOR visible = XMQuaternionIdentity();
    XMVECTOR up = XMVectorZero(), bias = XMVectorZero(), sum = XMVectorZero();
    XMVECTOR quietSum = XMVectorZero();
    unsigned quietWindows{};
    XMVECTOR velocity = XMVectorZero(), slowVelocity = XMVectorZero();
    float weight{}, energy{}, quietTime{}, shortEnergy{};
    bool calibrated{}, haveUp{}, still{};
    Clock::time_point previous{}, baseline{};
    unsigned previousTick{}, baseTick{};
    double tickSeconds = 0.0001;

    float interval(Clock::time_point now, unsigned tick) {
        if (previous == Clock::time_point{}) {
            previous = baseline = now;
            baseTick = previousTick = tick;
            return 0;
        }
        const double wall = std::chrono::duration<double>(now - previous).count();
        const double elapsed = std::chrono::duration<double>(now - baseline).count();
        const auto delta = tick - previousTick; // Unsigned subtraction handles timer wrap.
        previous = now;
        previousTick = tick;
        if (elapsed >= 0.25) {
            if (tick != baseTick) {
                const double scale = elapsed / (tick - baseTick);
                for (double unit : {0.001, 0.0001, 0.00001, 0.000001}) {
                    if (std::abs(scale - unit) < unit * 0.2) tickSeconds = unit;
                }
            }
            baseline = now;
            baseTick = tick;
        }
        double dt = delta * tickSeconds;
        if (dt < 0.0001 || dt > 0.03) dt = wall;
        return dt > 0 && dt <= 0.03 ? static_cast<float>(dt) : 0.f;
    }

    void learnBias(FXMVECTOR dps, float accel, float dt) {
        const auto residual = XMVectorSubtract(dps, bias);
        // A worn headset can vibrate even when the wearer is facing straight
        // ahead. Reject sustained turns using the window mean, and use its
        // variance to reject movement that averages to zero.
        if (dt > 0 && std::abs(accel - 9.81f) < 0.45f &&
            XMVectorGetX(XMVector3LengthSq(residual)) < 16.f) {
            sum = XMVectorAdd(sum, XMVectorScale(dps, dt));
            energy += XMVectorGetX(XMVector3LengthSq(dps)) * dt;
            weight += dt;
            if (weight < (calibrated ? 0.85f : 0.7f)) return;
            auto mean = XMVectorScale(sum, 1.f / weight);
            const auto variance = energy / weight - XMVectorGetX(XMVector3LengthSq(mean));
            const auto offset = XMVectorGetX(XMVector3Length(XMVectorSubtract(mean, bias)));
            // A single worn-headset window can contain a small nod. Let
            // several quiet windows refine the estimate instead of rejecting
            // all future updates when one axis is initially off by 0.1 dps.
            const bool resting = variance < 0.07f;
            if (variance < 2.6f && (resting || still)) {
                if (!calibrated && offset < (resting ? 0.72f : 0.42f)) {
                    bias = mean;
                    calibrated = true;
                } else if (calibrated && variance < 1.3f && offset < 0.30f) {
                    quietSum = XMVectorAdd(quietSum, mean);
                    if (++quietWindows == 3) {
                        const auto candidate = XMVectorScale(quietSum, 1.f / 3.f);
                        if (XMVectorGetX(XMVector3Length(XMVectorSubtract(candidate, bias))) < 0.20f)
                            bias = XMVectorLerp(bias, candidate, 0.4f);
                        quietWindows = 0;
                        quietSum = XMVectorZero();
                    }
                }
            }
        }
        weight = energy = 0;
        sum = XMVectorZero();
    }

    XMVECTOR stabilize(FXMVECTOR rate, float dt, float strength, float predictionMs, ImuSample& state) {
        const float active = XMVectorGetX(XMVector3Length(rate));
        if (dt <= 0.f || dt > 0.015f) {
            velocity = slowVelocity = XMVectorZero();
            shortEnergy = quietTime = 0.f;
            still = false;
            visible = rotation;
        }
        velocity = XMVectorLerp(velocity, rate, dt / (dt + 0.003f));
        const float slowAlpha = dt / (dt + 0.045f);
        slowVelocity = XMVectorLerp(slowVelocity, rate, slowAlpha);
        shortEnergy += slowAlpha * (active * active - shortEnergy);
        const float slow = XMVectorGetX(XMVector3Length(slowVelocity));
        const float speed = XMVectorGetX(XMVector3Length(velocity));
        if (active > 5.5f || speed > 3.8f || slow > 2.1f || shortEnergy > 9.f) {
            still = false;
            quietTime = 0.f;
        } else if (!still) {
            quietTime = slow < 1.2f && shortEnergy < 4.f ? quietTime + dt : 0.f;
            still = quietTime >= 0.095f;
        }
        state.still = still;
        state.speedDps = speed;

        // Only the displayed pose is smoothed. There is no rate dead zone:
        // even sustained sub-degree turns keep advancing the underlying pose.
        const float ratio = speed / (still ? 3.5f : 4.5f);
        const float r2 = ratio * ratio;
        const float tau = strength * (still ? 0.055f : 0.014f) / (1.f + r2 * r2);
        if (tau <= 0.0001f || dt <= 0.f) visible = rotation;
        else visible = XMQuaternionNormalize(XMQuaternionSlerp(visible, rotation, dt / (tau + dt)));
        if (still || predictionMs <= 0.f || speed <= 3.f || dt <= 0.f || dt > 0.015f) return visible;

        // Project only velocity that the newest gyro report still supports.
        // A stop or direction reversal cancels the lead on that very report.
        const auto direction = XMVectorScale(velocity, 1.f / speed);
        const float sustained = std::clamp(XMVectorGetX(XMVector3Dot(rate, direction)), 0.f, speed);
        const float fade = std::clamp((sustained - 3.f) / 8.f, 0.f, 1.f);
        const float lead = std::min(1.5f, predictionMs * 0.001f * sustained * fade);
        const auto delta = XMQuaternionRotationNormal(direction, XMConvertToRadians(lead));
        return XMQuaternionNormalize(XMQuaternionMultiply(delta, visible));
    }

    bool update(const unsigned char* frame, Clock::time_point now, ImuSample& state,
                int predictionMs, int stabilityPercent) {
        float raw[6];
        unsigned tick;
        std::memcpy(raw, frame + 4, sizeof(raw));
        std::memcpy(&tick, frame + 40, sizeof(tick));
        for (float v : raw) if (!std::isfinite(v) || std::abs(v) > 4096) return false;
        const auto accel = XMVectorSet(raw[0], raw[1], raw[2], 0);
        const float length = XMVectorGetX(XMVector3Length(accel));
        if (length < 0.1f || length > 160) return false;
        auto dps = XMVectorSet(raw[3], raw[4], raw[5], 0);
        const float dt = interval(now, tick);
        learnBias(dps, length, dt);
        const auto rate = XMVectorSubtract(dps, bias);
        auto omega = XMVectorScale(rate, XM_PI / 180.f);

        // Learn the gravity direction in the initial head frame. A cross
        // product corrects tilt drift without imposing any magnetic heading.
        if (std::abs(length - 9.81f) < 0.45f) {
            const auto measured = XMVectorScale(accel, 1.f / length);
            if (!haveUp) {
                up = XMVector3Rotate(measured, rotation);
                haveUp = true;
            }
            const auto estimated = XMVector3InverseRotate(up, rotation);
            if (XMVectorGetX(XMVector3Dot(measured, estimated)) > 0.96f) {
                const auto error = XMVector3Cross(measured, estimated);
                // Acceleration in a fast turn also includes the motion of the
                // glasses around the neck. Give gravity less weight then.
                const float speed2 = XMVectorGetX(XMVector3LengthSq(rate));
                omega = XMVectorAdd(omega, XMVectorScale(error, 0.65f / (1.f + speed2 / 625.f)));
            }
        }
        const auto increment = XMQuaternionNormalize(XMVectorSetW(XMVectorScale(omega, 0.5f * dt), 1));
        rotation = XMQuaternionNormalize(XMQuaternionMultiply(increment, rotation));
        const auto output = stabilize(rate, dt, stabilityPercent * 0.01f, static_cast<float>(predictionMs), state);
        // Reflect the sensor's right-handed frame across Z for DirectX's
        // forward +Z camera. The vector part of a quaternion is an axial vector.
        state.x = -XMVectorGetX(output);
        state.y = -XMVectorGetY(output);
        state.z = XMVectorGetZ(output);
        state.w = XMVectorGetW(output);
        state.measured = {-XMVectorGetX(rotation), -XMVectorGetY(rotation),
                           XMVectorGetZ(rotation), XMVectorGetW(rotation)};
        // Unlike angular velocity, acceleration is a polar vector.
        state.worldUp = {XMVectorGetX(up), XMVectorGetY(up), -XMVectorGetZ(up)};
        state.biasCalibrated = calibrated;
        return true;
    }
};

std::wstring deviceLabel(bool gt, const unsigned char* info = nullptr) {
    std::wstring result = gt ? L"GT系列 3941:AF50" : L"Air系列 1BBB:AF50";
    if (!info) return result;
    if (gt && info[21] == 0x40) result = L"GT 3941:AF50";
    if (gt && info[21] == 0x41) result = L"GT Max 3941:AF50";
    int year = info[36] + 256 * info[37];
    if (year >= 20 && year < 100) year += 2000;
    if (year >= 2020 && year <= 2099 && info[38] >= 1 && info[38] <= 12 && info[39] >= 1 && info[39] <= 31) {
        wchar_t version[32];
        swprintf_s(version, L" · %04d-%02d-%02d", year, info[38], info[39]);
        result += version;
    }
    return result;
}
} // namespace

Imu::~Imu() { stop(); }

void Imu::setTuning(int predictionMs, int stabilityPercent) {
    predictionMs_.store(std::clamp(predictionMs, 0, 15), std::memory_order_relaxed);
    stabilityPercent_.store(std::clamp(stabilityPercent, 0, 100), std::memory_order_relaxed);
}

void Imu::start() {
    if (thread_.joinable()) return;
    thread_ = std::jthread([this](std::stop_token token) { run(token); });
}

void Imu::stop() {
    if (!thread_.joinable()) return;
    thread_.request_stop();
    thread_.join();
}

ImuSample Imu::sample() const {
    std::lock_guard lock(mutex_);
    return state_;
}

void Imu::run(std::stop_token stop) {
    ImuSample s = sample();
    auto publish = [&] {
        std::lock_guard lock(mutex_);
        state_ = s;
    };
    std::condition_variable_any wake;
    std::mutex idle;
    while (!stop.stop_requested()) {
        auto candidates = devices();
        if (candidates.empty()) {
            s.device.clear();
            s.interfaceName.clear();
            s.status = L"等待眼镜接入";
            publish();
        }
        for (const auto& device : candidates) {
            if (stop.stop_requested()) break;
            s.device = deviceLabel(device.gt);
            s.interfaceName = L"HID " + device.interfaceId;
            auto open = [&](DWORD access) {
                return CreateFileW(device.path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            };
            auto file = open(GENERIC_READ | GENERIC_WRITE);
            const bool writable = file != INVALID_HANDLE_VALUE;
            Handle h(writable ? file : open(GENERIC_READ));
            if (h.value == INVALID_HANDLE_VALUE) {
                s.status = L"HID打开失败 · " + std::to_wstring(GetLastError());
                publish();
                continue;
            }
            Port port(h.value, writable);
            if (!port.matches(device.gt)) {
                s.status = L"无匹配的传感器报告";
                publish();
                continue;
            }
            wchar_t detail[48];
            swprintf_s(detail, L" · %04X:%04X · %uB", port.caps.UsagePage, port.caps.Usage,
                       port.caps.InputReportByteLength);
            s.interfaceName += detail;
            s.connected = true;
            s.gt = device.gt;
            s.biasCalibrated = false;
            s.status = L"等待IMU数据";
            publish();
            Fusion filter;
            bool gotPose = false, requested = false, initiallyOff = false, owned = false;
            // The device can be streaming already, including when the glasses
            // themselves use the IMU. Never disable a pre-existing stream.
            port.send(0x00);
            auto lastValid = Clock::now(), window = lastValid;
            unsigned count = 0;
            while (!stop.stop_requested()) {
                Report input;
                const auto result = port.io(input, false);
                if (result == Result::failed) break;
                const auto now = Clock::now();
                auto* frame = input.data() + port.caps.InputReportByteLength - 64;
                if (result == Result::ok && frame[0] == 0x99) {
                    if (frame[1] == 0xC8 && frame[8] == 0x00) {
                        s.device = deviceLabel(device.gt, frame);
                        initiallyOff = !gotPose && !requested && frame[22] == 0;
                        publish();
                    } else if (device.gt && frame[1] == 0xC8 && frame[8] == 0x08) {
                        ++s.modeEvents;
                        publish();
                    } else if (frame[1] == 0x65 && filter.update(frame, now, s,
                            predictionMs_.load(std::memory_order_relaxed),
                            stabilityPercent_.load(std::memory_order_relaxed))) {
                        if (!gotPose) {
                            gotPose = true;
                            ++s.generation;
                            window = now;
                        }
                        lastValid = now;
                        ++s.packets;
                        ++count;
                        s.tracking = true;
                        s.lastTick = GetTickCount64();
                        s.receivedAt = now;
                        s.status = !s.biasCalibrated ? L"跟踪中 · 请静止1秒" :
                                   s.still ? L"静止跟踪中" : L"姿态跟踪中";
                        double elapsed = std::chrono::duration<double>(now - window).count();
                        if (elapsed >= 0.75) {
                            s.hz = count / elapsed;
                            window = now;
                            count = 0;
                        }
                        publish();
                    }
                }
                if (now - lastValid < 250ms) continue;
                if (gotPose || now - lastValid > 1500ms) break;
                if (!requested) {
                    requested = true;
                    owned = port.send(0x01) && initiallyOff;
                }
            }
            if (owned) port.send(0x02);
            s.connected = s.tracking = false;
            s.still = false;
            s.speedDps = 0;
            s.hz = 0;
            s.status = gotPose ? L"姿态中断 · 正在重连" : L"未收到有效IMU帧 · 正在重试";
            publish();
            if (gotPose) break;
        }
        std::unique_lock lock(idle);
        wake.wait_for(lock, stop, 850ms, [] { return false; });
    }
    s.status = L"已停止";
    s.connected = s.tracking = false;
    s.hz = 0;
    publish();
}
