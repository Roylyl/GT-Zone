#pragma once
#include "Topology.h"

// Acquire before adding virtual monitors and release after removing them.
// A GDI device name can change during hotplug. Re-resolve the GT by its
// monitor device path before restoring, never by a cached DISPLAY number.
class ScopedGTRefresh {
    topology::Output original{};
    DEVMODEW previous{};
    bool changed{};

    static bool current(const topology::Output& gt, DEVMODEW& mode) {
        mode = {};
        mode.dmSize = sizeof(mode);
        return EnumDisplaySettingsExW(gt.gdi.c_str(), ENUM_CURRENT_SETTINGS, &mode, 0) != FALSE;
    }
    static bool sameMode(const DEVMODEW& a, const DEVMODEW& b) {
        return a.dmPelsWidth == b.dmPelsWidth && a.dmPelsHeight == b.dmPelsHeight &&
               a.dmBitsPerPel == b.dmBitsPerPel && a.dmDisplayOrientation == b.dmDisplayOrientation &&
               (a.dmDisplayFlags & DM_INTERLACED) == (b.dmDisplayFlags & DM_INTERLACED);
    }
    static bool supports(const topology::Output& gt, const DEVMODEW& base, unsigned hz) {
        for (DWORD i = 0;; ++i) {
            DEVMODEW mode{};
            mode.dmSize = sizeof(mode);
            if (!EnumDisplaySettingsExW(gt.gdi.c_str(), i, &mode, 0)) return false;
            if (mode.dmDisplayFrequency == hz && sameMode(base, mode)) return true;
        }
    }
    static LONG setRate(const topology::Output& gt, DWORD hz) {
        DEVMODEW change{};
        change.dmSize = sizeof(change);
        change.dmFields = DM_DISPLAYFREQUENCY;
        change.dmDisplayFrequency = hz;
        LONG rc = ChangeDisplaySettingsExW(gt.gdi.c_str(), &change, nullptr, CDS_TEST, nullptr);
        if (rc != DISP_CHANGE_SUCCESSFUL) return rc;
        // No CDS_UPDATEREGISTRY, CDS_SET_PRIMARY or position/resolution fields.
        return ChangeDisplaySettingsExW(gt.gdi.c_str(), &change, nullptr, 0, nullptr);
    }
    bool sameGT(const topology::Snapshot& s, POINT shift = {}) const {
        auto gt = s.gt();
        auto expected = original.rect;
        OffsetRect(&expected, shift.x, shift.y);
        bool primary = original.primary && !shift.x && !shift.y;
        return gt && !s.mirrored() && gt->path == original.path && gt->primary == primary &&
               EqualRect(&gt->rect, &expected);
    }
    bool readRate(unsigned hz) const {
        for (int i = 0; i < 8; ++i) {
            topology::Snapshot s;
            if (s.read() && sameGT(s) && s.gt()->hz == hz) return true;
            if (i < 7) Sleep(60);
        }
        return false;
    }
public:
    ScopedGTRefresh() = default;
    ScopedGTRefresh(const ScopedGTRefresh&) = delete;
    ScopedGTRefresh& operator=(const ScopedGTRefresh&) = delete;
    ~ScopedGTRefresh() { restore(); }

    bool ensure(unsigned hz, std::wstring& error) {
        if (hz != 120) return true;
        topology::Snapshot s;
        if (!s.read() || !s.gt() || s.mirrored() || s.gt()->path.empty()) {
            error = L"无法读取GT独立显示模式，请检查连接和扩展设置。";
            return false;
        }
        auto& gt = *s.gt();
        if (gt.hz == hz) return true;
        if (changed || !gt.hz || !current(gt, previous) || previous.dmDisplayFrequency <= 1) {
            error = L"无法确认GT原刷新率，未切换显示模式。";
            return false;
        }
        if (!supports(gt, previous, hz)) {
            error = L"GT当前分辨率不支持120Hz，请检查眼镜显示模式。";
            return false;
        }
        original = gt;
        LONG rc = setRate(gt, hz);
        if (rc != DISP_CHANGE_SUCCESSFUL) {
            error = L"GT切换到120Hz失败（" + std::to_wstring(rc) + L"）。";
            return false;
        }
        changed = true;
        if (readRate(hz)) return true;
        error = L"Windows未确认GT已切换到120Hz。";
        return false;
    }

    // Once the GT disappears or a different mode is selected, relinquish
    // ownership even if the same device later returns to the same port.
    void observe(const topology::Snapshot& s, POINT shift = {}) {
        if (changed && (!sameGT(s, shift) || s.gt()->hz != 120)) changed = false;
    }
    bool restore() noexcept {
        if (!changed) return true;
        changed = false;
        try {
            topology::Snapshot s;
            if (!s.read()) return false;
            if (!sameGT(s) || s.gt()->hz != 120) return true;
            DEVMODEW mode{};
            if (!current(*s.gt(), mode)) return false;
            if (!sameMode(previous, mode)) return true;
            return setRate(*s.gt(), previous.dmDisplayFrequency) == DISP_CHANGE_SUCCESSFUL &&
                   readRate(original.hz);
        } catch (...) { return false; }
    }
};
