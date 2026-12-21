#pragma once
#include <windows.h>
#include "DriverPolicy.h"
#include "GTToolSession.h"
#include <memory>
#include <string>
#include <vector>

enum class DisplaySide { Right, Left, Above, Below };

struct DisplayRequest {
    int width, height;
    DisplaySide side = DisplaySide::Right;
    bool positioned = false;
    int left = 0, top = 0; // Pixels relative to the original desktop, before A can become primary.
    unsigned hz = 120;
};

struct DisplayInfo {
    HMONITOR monitor{};
    std::wstring name;
    RECT rect{};
    int width{}, height{};
    unsigned hz{};
    bool primary{};
};

// Called serially by the session owner. Re-query screens() after WM_DISPLAYCHANGE.
class Displays {
public:
    Displays() = default;
    Displays(const Displays&) = delete;
    Displays& operator=(const Displays&) = delete;
    ~Displays() { close(); }

    bool create(const std::vector<DisplayRequest>& requests, std::wstring& error);
    // Move the active screens without replacing any driver monitors or modes.
    bool arrange(const std::vector<DisplayRequest>& requests, std::wstring& error);
    void close() noexcept;
    bool healthy() const noexcept { return adapter_ && adapter_->healthy(); }
    std::vector<DisplayInfo> screens() const;
    const driver_cleanup::Retirement& retirement() const { return retirement_; }
    POINT desktopShift() const { return shift_; }
    const std::wstring& cleanupError() const { return cleanupError_; }
    const std::wstring& cleanupWarning() const { return cleanupWarning_; }

private:
    driver_cleanup::Retirement retirement_{};
    struct RunningDesktop;
    std::shared_ptr<const RunningDesktop> running_;
    POINT shift_{};
    std::vector<int> ids_;
    std::unique_ptr<gt_tool::Session> adapter_;
    bool configured_{};
    std::wstring cleanupError_, cleanupWarning_;
    std::vector<DISPLAYCONFIG_PATH_INFO> originalPaths_;
    std::vector<DISPLAYCONFIG_MODE_INFO> originalModes_;
    std::vector<std::wstring> originalDevices_;
};
