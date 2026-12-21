#include "Imu.h"
#include "Calibration.h"
#include "GuardedBias.h"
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
    USHORT revision{};

    Port(HANDLE handle, bool write) : hid(handle), writable(write) {}

    bool matches(bool gt) {
        HIDD_ATTRIBUTES attributes{};
        attributes.Size = sizeof(attributes);
        if (!event.value || !HidD_GetAttributes(hid, &attributes) ||
            attributes.VendorID != (gt ? 0x3941 : 0x1BBB) || attributes.ProductID != 0xAF50) return false;
        revision=attributes.VersionNumber;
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

#include "Fusion.inl"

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

ImuSample Imu::poseSample() const {
    std::lock_guard lock(mutex_);
    ImuSample result;
    static_cast<PoseSample&>(result)=state_;
    return result;
}

void Imu::configure(const TrackingOptions& options,const std::wstring& key) {
    std::lock_guard lock(mutex_);
    options_=options;
    deviceKey_=key;
    ++revision_;
}
void Imu::calibrate(CalAction action) {
    std::lock_guard lock(mutex_);
    action_=action;
    ++revision_;
}

void Imu::run(std::stop_token stop) {
    ImuSample s = sample();
    auto publish = [&] {
        std::lock_guard lock(mutex_);
        state_ = s;
    };
    // One blocking overlapped read at a time. The publication path has no
    // logging, calibration file I/O, UI messages or full HID path copies.
    auto publishPose=[&]{
        std::lock_guard lock(mutex_);
        static_cast<PoseSample&>(state_)=s;
        state_.magRaw=s.magRaw;state_.magState=s.magState;state_.magCorrection=s.magCorrection;
        state_.magError=s.magError;state_.magStrength=s.magStrength;state_.magHz=s.magHz;
        state_.leadMs=s.leadMs;state_.fusionUs=s.fusionUs;state_.hold=s.hold;
        state_.magFresh=s.magFresh;state_.bias=s.bias;state_.calibration=s.calibration;
        if(state_.status!=s.status)state_.status=s.status;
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
            s.deviceKey=device.path+L"@"+std::to_wstring(port.revision);
            s.connected = true;
            s.gt = device.gt;
            s.biasCalibrated = false;
            s.status = L"等待IMU数据";
            publish();
            Fusion filter;
            TrackingOptions opts{};
            unsigned current=~0u;
            {
                std::lock_guard lock(mutex_);
                action_=CalAction::None;
            }
            bool gotPose = false, requested = false, initiallyOff = false, owned = false;
            // The device can be streaming already, including when the glasses
            // themselves use the IMU. Never disable a pre-existing stream.
            port.send(0x00);
            auto lastValid = Clock::now(), window = lastValid;
            unsigned count = 0;
            while (!stop.stop_requested()) {
                if(current!=revision_.load(std::memory_order_acquire)){
                    std::lock_guard lock(mutex_);
                    current=revision_.load(std::memory_order_relaxed);
                    const auto& o=options_;
                    if(o.magnetic!=opts.magnetic || std::memcmp(&o.field,&opts.field,sizeof(o.field)))
                        filter.heading.reset();
                    opts=o;
                    if(!device.gt || deviceKey_!=s.deviceKey || !o.valid()){
                        opts.savedBias=opts.savedMount=opts.magnetic=false;
                        static_cast<SensorProfile&>(opts)={};
                    }
                    filter.wizard.command(action_,opts.field);
                    action_=CalAction::None;
                }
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
                            stabilityPercent_.load(std::memory_order_relaxed),opts)) {
                        s.fusionUs=std::chrono::duration<float,std::micro>(Clock::now()-now).count();
                        if (!gotPose) {
                            gotPose = true;
                            ++s.generation;
                            window = now;
                        }
                        lastValid = now;
                        if(rawSink_)rawSink_(frame,now,s.generation);
                        ++s.packets;
                        ++count;
                        s.tracking = true;
                        s.lastTick = GetTickCount64();
                        s.receivedAt = now;
                        s.status = !s.biasCalibrated ? (opts.refineBias || opts.guardBias?L"跟踪中 · 请静止3秒":L"跟踪中 · 请静止1秒") :
                                   s.still ? L"静止跟踪中" : L"姿态跟踪中";
                        double elapsed = std::chrono::duration<double>(now - window).count();
                        if (elapsed >= 0.75) {
                            s.hz = count / elapsed;
                            window = now;
                            count = 0;
                        }
                        publishPose();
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
            s.calibration={};s.magState=mag::Status::Unavailable;
            s.magHz=s.magStrength=s.magError=s.magCorrection=s.leadMs=s.fusionUs=0;
            s.magRaw={};s.magFresh=s.hold=s.biasCalibrated=s.mounted=false;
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
