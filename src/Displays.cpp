#include "Displays.h"
#include "Topology.h"
#include "WindowTransfer.h"
#include <dwmapi.h>
#include <roapi.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <utility>

#pragma comment(lib, "windowsapp.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "dwmapi.lib")

namespace {
using namespace winrt::Windows::Data::Json;
using std::wstring;
using std::vector;

struct Apartment {
    HRESULT state = RoInitialize(RO_INIT_MULTITHREADED);
    Apartment() { if (state != RPC_E_CHANGED_MODE) winrt::check_hresult(state); }
    ~Apartment() {
        if (SUCCEEDED(state)) {
            if (state == S_OK) winrt::clear_factory_cache();
            RoUninitialize();
        }
    }
};

[[noreturn]] void fail(wstring text, LONG code = 0) {
    if (code != 0) text += L" (" + std::to_wstring(code) + L")";
    throw text;
}

// Cherry 0.4 uses a single UTF-8 JSON message terminated by EOT. An open
// connection can also receive Changed events, which are not State responses.
class Pipe {
    winrt::file_handle pipe_; // CreateFileW returns INVALID_HANDLE_VALUE on failure.
    winrt::handle done_{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    DWORD io(char* bytes, DWORD length, bool write) {
        OVERLAPPED ov{};
        ov.hEvent = done_.get();
        DWORD n{};
        BOOL ok = write ? WriteFile(pipe_.get(), bytes, length, &n, &ov)
                        : ReadFile(pipe_.get(), bytes, length, &n, &ov);
        if (ok) return n;
        DWORD code = GetLastError();
        if (code == ERROR_IO_PENDING) {
            if (WaitForSingleObject(done_.get(), 3000) != WAIT_OBJECT_0) {
                CancelIoEx(pipe_.get(), &ov);
                GetOverlappedResult(pipe_.get(), &ov, &n, TRUE);
                fail(L"虚拟显示驱动响应超时");
            }
            if (GetOverlappedResult(pipe_.get(), &ov, &n, FALSE)) return n;
            code = GetLastError();
        }
        if (!write && code == ERROR_MORE_DATA) return n;
        fail(L"虚拟显示驱动通信失败", code);
    }
public:
    Pipe() {
        const wchar_t* path = LR"(\\.\pipe\virtualdisplaydriver)";
        if (!done_) fail(L"无法创建通信事件", GetLastError());
        auto open = [path] {
            return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        };
        pipe_.attach(open());
        if (!pipe_ && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(path, 1000))
            pipe_.attach(open());
        if (!pipe_) fail(L"无法连接Cherry虚拟显示驱动，请确认virtual-display-rs 0.4已运行", GetLastError());
    }
    void send(std::string bytes) {
        bytes.push_back(4);
        if (io(bytes.data(), static_cast<DWORD>(bytes.size()), true) != bytes.size())
            fail(L"虚拟显示驱动写入不完整");
    }
    JsonArray state() {
        send("\"State\"");
        std::string data;
        const auto until = GetTickCount64() + 3000;
        do {
            char buf[4096];
            auto n = io(buf, sizeof buf, false);
            if (!n) fail(L"虚拟显示驱动已断开");
            data.append(buf, n);
            for (;;) {
                auto end = data.find('\x04');
                if (end == std::string::npos) break;
                auto envelope = JsonObject::Parse(winrt::to_hstring(data.substr(0, end)));
                if (envelope.HasKey(L"State")) return envelope.GetNamedArray(L"State");
                data.erase(0, end + 1);
            }
        } while (data.size() <= 1024 * 1024 && GetTickCount64() < until);
        fail(L"虚拟显示驱动未返回有效状态");
    }
    void update(const wchar_t* command, const JsonArray& data) {
        JsonObject body;
        body.SetNamedValue(command, data);
        send(winrt::to_string(body.Stringify()));
    }
};

bool hasId(const vector<int>& ids, int id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

vector<int> matching(const JsonArray& state, const wstring& token, const vector<int>& ids) {
    vector<int> result;
    for (auto const& value : state) {
        auto entry = value.GetObject();
        int id = static_cast<int>(entry.GetNamedNumber(L"id"));
        if (hasId(ids, id) && entry.GetNamedString(L"name", L"") == token + std::to_wstring(id))
            result.push_back(id);
    }
    return result;
}

JsonObject definition(int id, const wstring& token, const DisplayRequest& d) {
    JsonArray rates, modes;
    rates.Append(JsonValue::CreateNumberValue(d.hz));
    JsonObject mode;
    mode.SetNamedValue(L"width", JsonValue::CreateNumberValue(d.width));
    mode.SetNamedValue(L"height", JsonValue::CreateNumberValue(d.height));
    mode.SetNamedValue(L"refresh_rates", rates);
    modes.Append(mode);
    JsonObject screen;
    screen.SetNamedValue(L"id", JsonValue::CreateNumberValue(id));
    screen.SetNamedValue(L"name", JsonValue::CreateStringValue(token + std::to_wstring(id)));
    screen.SetNamedValue(L"enabled", JsonValue::CreateBooleanValue(true));
    screen.SetNamedValue(L"modes", modes);
    return screen;
}

// Virtual-display-rs uses CHY0000 for every EDID. Resolve the unique serial
// from the device instance to prevent a concurrent hotplug claiming our screen.
int serialFor(wstring path) {
    if (path.size() < 21 || _wcsnicmp(path.c_str(), LR"(\\?\DISPLAY#CHY0000#)", 20)) return -1;
    auto pos = path.find_last_of(L'#');
    if (pos == wstring::npos || pos <= 20) return -1;
    path = path.substr(4, pos - 4);
    std::replace(path.begin(), path.end(), L'#', L'\\');
    auto key = LR"(SYSTEM\CurrentControlSet\Enum\)" + path + LR"(\Device Parameters)";
    std::array<BYTE, 4096> bytes;
    DWORD n = sizeof bytes;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, key.c_str(), L"EDID", RRF_RT_REG_BINARY, nullptr, bytes.data(), &n)
        != ERROR_SUCCESS || n < 16) return -1;
    int serial{};
    std::memcpy(&serial, bytes.data() + 12, sizeof serial);
    return serial;
}

struct Target {
    size_t index;
    int serial;
    bool embedded;
    bool physical;
    bool glasses;
    DisplayInfo info;
    wstring devicePath;
};

// Evaluate the final arrangement as a whole. A later-numbered display may
// bridge an earlier display to the desktop. Corner-only contact is a gap.
void validateLayout(const vector<RECT>& rects, size_t existing) {
    vector<bool> attached(rects.size(), false);
    for (size_t i = 0; i < existing; ++i) attached[i] = true;
    for (size_t i = existing; i < rects.size(); ++i) {
        for (size_t j = 0; j < i; ++j) {
            RECT overlap{};
            if (IntersectRect(&overlap, &rects[i], &rects[j]))
                fail(L"屏幕" + std::to_wstring(i - existing + 1) + L"与其他显示器重叠，请拖到空白区域");
        }
    }
    for (size_t step = existing; step < rects.size(); ++step) {
        bool progress = false;
        for (size_t i = existing; i < rects.size(); ++i) {
            if (attached[i]) continue;
            const RECT& a = rects[i];
            for (size_t j = 0; j < rects.size(); ++j) {
                if (!attached[j]) continue;
                const RECT& b = rects[j];
                bool horizontal = (a.left == b.right || a.right == b.left) && a.top < b.bottom && b.top < a.bottom;
                bool vertical = (a.top == b.bottom || a.bottom == b.top) && a.left < b.right && b.left < a.right;
                if (horizontal || vertical) {
                    attached[i] = progress = true;
                    break;
                }
            }
        }
        if (!progress) break;
    }
    if (std::find(attached.begin(), attached.end(), false) != attached.end())
        fail(L"请让所有屏幕通过边缘相连，不能留缝或只在角点相接");
}

struct Topology {
    vector<DISPLAYCONFIG_PATH_INFO> paths;
    vector<DISPLAYCONFIG_MODE_INFO> modes;
    vector<Target> active;

    bool read() {
        active.clear();
        UINT32 p{}, m{};
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &p, &m) != ERROR_SUCCESS) return false;
        paths.resize(p);
        modes.resize(m);
        if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &p, paths.data(), &m, modes.data(), nullptr)
            != ERROR_SUCCESS) return false;
        paths.resize(p);
        modes.resize(m);
        vector<DisplayInfo> monitors;
        EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR h, HDC, LPRECT, LPARAM param) -> BOOL {
            MONITORINFOEXW mi{};
            mi.cbSize = sizeof mi;
            if (GetMonitorInfoW(h, &mi)) {
                const RECT& r = mi.rcMonitor;
                reinterpret_cast<vector<DisplayInfo>*>(param)->push_back(
                    {h, mi.szDevice, r, int(r.right - r.left), int(r.bottom - r.top), 0,
                     (mi.dwFlags & MONITORINFOF_PRIMARY) != 0});
            }
            return TRUE;
        }, reinterpret_cast<LPARAM>(&monitors));
        for (size_t i = 0; i < paths.size(); ++i) {
            auto& src = paths[i].sourceInfo;
            auto& out = paths[i].targetInfo;
            DISPLAYCONFIG_SOURCE_DEVICE_NAME name{};
            name.header = { DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof name, src.adapterId, src.id };
            DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
            target.header = { DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof target, out.adapterId, out.id };
            if (DisplayConfigGetDeviceInfo(&name.header) || DisplayConfigGetDeviceInfo(&target.header)) return false;
            auto it = std::find_if(monitors.begin(), monitors.end(), [&](const auto& mi) {
                return mi.name == name.viewGdiDeviceName;
            });
            if (it == monitors.end() || src.modeInfoIdx >= modes.size()) return false;
            auto mode = modes[src.modeInfoIdx].sourceMode;
            if (int(mode.width) != it->width || int(mode.height) != it->height ||
                mode.position.x != it->rect.left || mode.position.y != it->rect.top) return false;
            auto tech = out.outputTechnology;
            bool embedded = topology::isEmbedded(tech);
            int serial = serialFor(target.monitorDevicePath);
            bool physical = serial == -1 && tech != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_WIRED &&
                            tech != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_INDIRECT_VIRTUAL;
            auto info = *it;
            auto rate = out.refreshRate;
            if ((!rate.Numerator || !rate.Denominator) && out.modeInfoIdx < modes.size())
                rate = modes[out.modeInfoIdx].targetMode.targetVideoSignalInfo.vSyncFreq;
            if (rate.Denominator)
                info.hz = unsigned((UINT64(rate.Numerator) + rate.Denominator / 2) / rate.Denominator);
            bool glasses = physical && !embedded &&
                topology::isGlasses(target.monitorDevicePath, target.monitorFriendlyDeviceName);
            active.push_back({i, serial, embedded, physical, glasses, info, target.monitorDevicePath});
        }
        return !active.empty();
    }

    vector<DisplayInfo> find(const vector<int>& ids) const {
        vector<DisplayInfo> result;
        for (int id : ids) {
            auto it = std::find_if(active.begin(), active.end(), [&](const auto& t) { return t.serial == id; });
            if (it == active.end()) return {};
            // A clone path is not an independent screen. Never move its windows or change it.
            for (auto& t : active)
                if (it->index != t.index && t.info.monitor == it->info.monitor) return {};
            result.push_back(it->info);
        }
        return result;
    }

    // Restore transient changes Windows made to unchanged targets, e.g. a
    // higher desktop resolution used by an automatic clone group. Do not
    // reinstate an obsolete topology after a physical hotplug.
    void restore(vector<DISPLAYCONFIG_PATH_INFO>& original,
                 vector<DISPLAYCONFIG_MODE_INFO>& config) const {
        // A stored hotplug profile may turn the previously inactive panel
        // back on as the last virtual monitor disappears.
        bool changed = paths.size() != original.size();
        if (changed) {
            if (original.size()!=1) return;
            for (auto& t:active) {
                if (t.embedded) continue;
                if (!t.glasses || !sameTarget(paths[t.index].targetInfo,original.front().targetInfo)) return;
            }
        }
        for (auto& p : original) {
            auto& out = p.targetInfo;
            auto found = std::find_if(paths.begin(), paths.end(), [&](const auto& path) {
                auto& t = path.targetInfo;
                return t.id == out.id && t.adapterId.HighPart == out.adapterId.HighPart &&
                       t.adapterId.LowPart == out.adapterId.LowPart;
            });
            if (found == paths.end()) return;
            const auto& a = config[p.sourceInfo.modeInfoIdx].sourceMode;
            const auto& b = modes[found->sourceInfo.modeInfoIdx].sourceMode;
            auto current = found->targetInfo.refreshRate;
            if (a.width != b.width || a.height != b.height ||
                a.position.x != b.position.x || a.position.y != b.position.y ||
                UINT64(out.refreshRate.Numerator) * current.Denominator !=
                UINT64(current.Numerator) * out.refreshRate.Denominator) changed = true;
        }
        if (!changed) return;
        for (auto op : { SDC_VALIDATE, SDC_APPLY }) {
            LONG rc = SetDisplayConfig(static_cast<UINT32>(original.size()), original.data(),
                static_cast<UINT32>(config.size()), config.data(), SDC_USE_SUPPLIED_DISPLAY_CONFIG | op);
            if (rc) fail(L"Windows未能恢复原显示模式", rc);
        }
    }

    static bool sameTarget(const DISPLAYCONFIG_PATH_TARGET_INFO& a, const DISPLAYCONFIG_PATH_TARGET_INFO& b) {
        return a.id == b.id && a.adapterId.LowPart == b.adapterId.LowPart &&
               a.adapterId.HighPart == b.adapterId.HighPart;
    }

    // Hotplug can restore a saved Windows profile that disables the laptop
    // panel or clones a new monitor. Rebuild from the original active paths
    // only while all those devices are still connected. Never disable an
    // unrelated output that appeared during setup.
    bool extend(const vector<int>& ids, const vector<RECT>& expected) const {
        constexpr UINT flags = QDC_ALL_PATHS | QDC_VIRTUAL_MODE_AWARE;
        UINT32 n{}, m{};
        if (GetDisplayConfigBufferSizes(flags, &n, &m)) return false;
        vector<DISPLAYCONFIG_PATH_INFO> all(n);
        vector<DISPLAYCONFIG_MODE_INFO> data(m);
        if (QueryDisplayConfig(flags, &n, all.data(), &m, data.data(), nullptr)) return false;
        all.resize(n);
        for (auto& old : active) {
            const auto& out = paths[old.index].targetInfo;
            if (std::none_of(all.begin(), all.end(), [&](const auto& p) {
                return p.targetInfo.targetAvailable && sameTarget(out, p.targetInfo);
            })) return false;
            DISPLAYCONFIG_TARGET_DEVICE_NAME name{};
            name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof name, out.adapterId, out.id};
            if (DisplayConfigGetDeviceInfo(&name.header) || old.devicePath != name.monitorDevicePath) return false;
        }
        for (auto& path : all) {
            if (!(path.flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
            auto& out = path.targetInfo;
            if (std::any_of(paths.begin(), paths.end(), [&](const auto& p) {
                return sameTarget(out, p.targetInfo);
            })) continue;
            // Adding an IddCx screen can reactivate the disabled laptop
            // panel. Restore the user's GT-only choice, never drop a newly
            // connected external monitor.
            if (active.size()==1 && active.front().glasses && topology::isEmbedded(out.outputTechnology))
                continue;
            DISPLAYCONFIG_TARGET_DEVICE_NAME name{};
            name.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof name, out.adapterId, out.id};
            if (DisplayConfigGetDeviceInfo(&name.header) || !hasId(ids, serialFor(name.monitorDevicePath))) return false;
        }
        auto combined = paths;
        auto config = modes;
        for (size_t i = 0; i < ids.size(); ++i) {
            bool found = false;
            for (auto path : all) {
                auto& src = path.sourceInfo;
                auto& out = path.targetInfo;
                if (!out.targetAvailable || out.outputTechnology != DISPLAYCONFIG_OUTPUT_TECHNOLOGY_HDMI) continue;
                if (std::any_of(combined.begin(), combined.end(), [&](const auto& other) {
                    auto& s = other.sourceInfo;
                    return s.adapterId.LowPart == src.adapterId.LowPart &&
                           s.adapterId.HighPart == src.adapterId.HighPart && s.id == src.id;
                })) continue;
                DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
                target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof target, out.adapterId, out.id};
                if (DisplayConfigGetDeviceInfo(&target.header) || serialFor(target.monitorDevicePath) != ids[i]) continue;
                path.flags = DISPLAYCONFIG_PATH_ACTIVE;
                src.modeInfoIdx = static_cast<UINT32>(config.size());
                out.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                out.rotation = DISPLAYCONFIG_ROTATION_IDENTITY;
                out.scaling = DISPLAYCONFIG_SCALING_PREFERRED;
                // The driver advertises one rate. Let Windows choose its exact
                // rational timing while resolving this as-yet unknown target mode.
                out.refreshRate = {};
                out.scanLineOrdering = DISPLAYCONFIG_SCANLINE_ORDERING_UNSPECIFIED;
                DISPLAYCONFIG_MODE_INFO mode{};
                mode.infoType = DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE;
                mode.id = src.id;
                mode.adapterId = src.adapterId;
                const auto& r = expected[i];
                mode.sourceMode.width = r.right - r.left;
                mode.sourceMode.height = r.bottom - r.top;
                mode.sourceMode.pixelFormat = DISPLAYCONFIG_PIXELFORMAT_32BPP;
                mode.sourceMode.position = {r.left, r.top};
                config.push_back(mode);
                combined.push_back(path);
                found = true;
                break;
            }
            if (!found) return false;
        }
        for (auto op : { SDC_VALIDATE, SDC_APPLY }) {
            auto result = SetDisplayConfig(static_cast<UINT32>(combined.size()), combined.data(),
                static_cast<UINT32>(config.size()), config.data(), SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | op);
            if (result) fail(L"Windows无法把虚拟屏切换为独立扩展屏", result);
        }
        return true;
    }

    // Windows may make a newly attached IddCx monitor primary and translate
    // every existing screen. The user's coordinates refer to the pre-attach
    // desktop. Match targets (not GDI numbering) and put them back in the
    // same transaction that positions the new monitors.
    const Target* original(const Target& current, const Topology& before) const {
        const auto& out = paths[current.index].targetInfo;
        for (auto& old : before.active) {
            const auto& prev = before.paths[old.index].targetInfo;
            if (sameTarget(out, prev) && old.devicePath == current.devicePath)
                return &old;
        }
        return nullptr;
    }
    bool complete(const Topology& before, const vector<int>& ids) const {
        if (active.size() != before.active.size() + ids.size() || find(ids).size() != ids.size()) return false;
        return std::all_of(active.begin(), active.end(), [&](const Target& t) {
            return hasId(ids, t.serial) || original(t, before);
        });
    }
    // Only operate on a planning copy. The original Windows modes are needed
    // verbatim when the session ends. The user's layout stays GT-relative.
    void positionGT(POINT at) {
        auto gt = std::find_if(active.begin(), active.end(), [](auto& t){return t.glasses;});
        if (gt == active.end()) fail(L"未找到GT显示器");
        auto& info = gt->info;
        info.rect = {at.x, at.y, at.x + info.width, at.y + info.height};
        modes[paths[gt->index].sourceInfo.modeInfoIdx].sourceMode.position = {at.x, at.y};
    }
    POINT makePrimaryA(vector<RECT>& screens) {
        const POINT shift{-screens.front().left, -screens.front().top};
        for (auto& r : screens) OffsetRect(&r, shift.x, shift.y);
        positionGT(shift);
        return shift;
    }
    bool matches(const Topology& before, const vector<int>& ids, const vector<RECT>& expected) const {
        if (active.size() != before.active.size() + ids.size()) return false;
        for (auto& t : active) {
            if (hasId(ids, t.serial)) continue;
            auto old = original(t, before);
            if (!old || !EqualRect(&t.info.rect, &old->info.rect)) return false;
        }
        auto screens = find(ids);
        return screens.size() == expected.size() &&
            std::equal(screens.begin(), screens.end(), expected.begin(),
                       [](auto& s, auto& r) { return EqualRect(&s.rect, &r); });
    }
    // Compute the coordinates once in the original desktop coordinate system.
    vector<RECT> plan(const vector<int>& ids, const vector<DisplayRequest>& requests) const {
        vector<RECT> occupied;
        for (auto& t : active)
            if (!hasId(ids, t.serial)) occupied.push_back(t.info.rect);
        if (occupied.empty()) fail(L"找不到原有桌面");
        const size_t existing = occupied.size();
        for (size_t i = 0; i < requests.size(); ++i) {
            LONG w = requests[i].width, h = requests[i].height;
            POINTL at{ requests[i].left, requests[i].top };
            if (!requests[i].positioned) {
                auto side = requests[i].side;
                auto edge = [side](RECT r) {
                    switch (side) {
                        case DisplaySide::Left: return -r.left;
                        case DisplaySide::Above: return -r.top;
                        case DisplaySide::Below: return r.bottom;
                        default: return r.right;
                    }
                };
                auto ref = *std::max_element(occupied.begin(), occupied.end(), [&](auto& a, auto& b) {
                    return edge(a) < edge(b);
                });
                at = {ref.right, ref.top};
                if (side == DisplaySide::Left) at.x = ref.left - w;
                if (side == DisplaySide::Above || side == DisplaySide::Below)
                    at = {ref.left, side == DisplaySide::Above ? ref.top - h : ref.bottom};
            }
            constexpr LONG margin = 8192;
            if (at.x < std::numeric_limits<LONG>::min() + margin || at.y < std::numeric_limits<LONG>::min() + margin ||
                at.x > std::numeric_limits<LONG>::max() - w || at.y > std::numeric_limits<LONG>::max() - h)
                fail(L"布局超出Windows桌面坐标范围");
            occupied.push_back({at.x, at.y, at.x + w, at.y + h});
        }
        validateLayout(occupied, existing);
        return {occupied.begin() + existing, occupied.end()};
    }
    void place(const vector<int>& ids, const vector<RECT>& expected, const vector<DisplayRequest>& requests,
               const Topology* before = nullptr) {
        bool changed = false;
        for (auto& t : active) {
            if (hasId(ids, t.serial)) continue;
            const auto* fixed = before ? original(t, *before) : &t;
            if (!fixed) fail(L"启动时原有显示器已更换，请重新确认排列");
            const bool rateChanged = fixed->info.hz && t.info.hz != fixed->info.hz;
            if (before && (!EqualRect(&t.info.rect, &fixed->info.rect) || rateChanged)) {
                auto& path = paths[t.index];
                auto& mode = modes[path.sourceInfo.modeInfoIdx].sourceMode;
                const auto& prev = before->paths[fixed->index];
                const auto& saved = before->modes[prev.sourceInfo.modeInfoIdx].sourceMode;
                mode.position = saved.position;
                if (mode.width != saved.width || mode.height != saved.height || rateChanged) {
                    mode.width = saved.width;
                    mode.height = saved.height;
                    auto index = path.targetInfo.modeInfoIdx;
                    if (index >= modes.size() || prev.targetInfo.modeInfoIdx >= before->modes.size())
                        fail(L"无法还原原有显示器的分辨率，请等待显示稳定后重试");
                    modes[index] = before->modes[prev.targetInfo.modeInfoIdx];
                    path.targetInfo = prev.targetInfo;
                    path.targetInfo.modeInfoIdx = index;
                }
                changed = true;
            }
        }
        for (size_t i = 0; i < ids.size(); ++i) {
            auto it = std::find_if(active.begin(), active.end(), [&](const auto& t){ return t.serial == ids[i]; });
            if (it == active.end()) fail(L"未找到本次创建的虚拟屏");
            auto& path = paths[it->index];
            auto& mode = modes[path.sourceInfo.modeInfoIdx].sourceMode;
            const auto& r = expected[i];
            LONG w = r.right - r.left, h = r.bottom - r.top;
            POINTL at{ r.left, r.top };
            if (mode.position.x != at.x || mode.position.y != at.y) {
                mode.position = at;
                changed = true;
            }
            if (int(mode.width) != w || int(mode.height) != h || it->info.hz != requests[i].hz) {
                mode.width = w;
                mode.height = h;
                path.targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
                path.targetInfo.refreshRate = {requests[i].hz, 1};
                path.targetInfo.scanLineOrdering = DISPLAYCONFIG_SCANLINE_ORDERING_PROGRESSIVE;
                changed = true;
            }
        }
        if (changed) {
            auto apply = [&](UINT32 flags) {
                return SetDisplayConfig(static_cast<UINT32>(paths.size()), paths.data(),
                    static_cast<UINT32>(modes.size()), modes.data(), SDC_USE_SUPPLIED_DISPLAY_CONFIG | flags);
            };
            auto result = apply(SDC_VALIDATE);
            if (result == ERROR_SUCCESS) result = apply(SDC_APPLY);
            if (result != ERROR_SUCCESS) fail(L"Windows拒绝虚拟屏布局或分辨率", result);
        }
    }
};

struct MovePlan {
    HMONITOR destination{};
    vector<HMONITOR> removed, physical;
    struct Pending : WindowTransfer {
        size_t source;
    };
    vector<Pending> pending;
    static BOOL CALLBACK collect(HWND h, LPARAM param) {
        auto& plan = *reinterpret_cast<MovePlan*>(param);
        auto monitor = MonitorFromWindow(h, MONITOR_DEFAULTTONULL);
        auto from = std::find(plan.removed.begin(), plan.removed.end(), monitor);
        if (from != plan.removed.end() && WindowTransfer::eligible(h) &&
            std::none_of(plan.pending.begin(), plan.pending.end(), [h](auto& p){return p.hwnd==h;}))
            plan.pending.push_back({WindowTransfer(h, monitor), size_t(from - plan.removed.begin())});
        return TRUE;
    }
    // Windows can leave a window at its old desktop coordinates after a
    // topology change, completely outside all active monitors. Capture the
    // originating screen and work-area offset before committing the layout.
    void remember(const vector<DisplayInfo>& screens) {
        for (auto& s : screens) removed.push_back(s.monitor);
        if (!EnumWindows(collect, reinterpret_cast<LPARAM>(this))) fail(L"无法记录待移动窗口");
    }
    void follow(const vector<DisplayInfo>& screens) const {
        for (auto& w : pending) {
            auto& s = screens[w.source];
            if (!EqualRect(&w.sourceRect, &s.rect)) w.moveTo(s.monitor);
        }
    }
    wstring run(const Topology& topology, const vector<int>& ids) {
        for (const auto& t : topology.active) {
            if (hasId(ids, t.serial)) {
                auto one = topology.find({t.serial});
                if (!one.empty()) removed.push_back(t.info.monitor);
            } else if (t.physical) {
                physical.push_back(t.info.monitor);
                if (!destination || t.embedded) destination = t.info.monitor;
            }
        }
        if (removed.empty()) return {};
        if (!destination) return L"未找到可接收窗口的物理屏";
        if (!EnumWindows(collect, reinterpret_cast<LPARAM>(this))) return L"未能枚举所有待移回窗口";
        for (auto& w : pending) w.moveTo(destination);
        return confirm();
    }
    // When A was primary, the removal also translates the physical screen.
    // Some windows retain the coordinates of the previous GT work area.
    wstring afterOriginChange(HMONITOR gt) {
        physical = {gt};
        for (auto& w : pending)
            if (w.exists() && !MonitorFromWindow(w.hwnd,MONITOR_DEFAULTTONULL)) w.moveTo(gt);
        return confirm();
    }
    wstring confirm() const {
        // Verify the resulting monitor, not just the return value of an
        // asynchronous call. Share one deadline across all outstanding HWNDs.
        auto deadline = GetTickCount64() + 800;
        for (;;) {
            auto outstanding = std::count_if(pending.begin(),pending.end(), [&](const Pending& p) {
                if (!p.exists()) return false;
                auto m = MonitorFromWindow(p.hwnd, MONITOR_DEFAULTTONULL);
                return std::find(physical.begin(), physical.end(), m) == physical.end();
            });
            if (!outstanding) return {};
            if (GetTickCount64() >= deadline)
                return L"有" + std::to_wstring(outstanding) + L"个窗口未能确认移回物理屏";
            Sleep(20);
        }
    }
};

wstring exceptionText() {
    try { throw; }
    catch (const wstring& s) { return s; }
    catch (const winrt::hresult_error& e) { return e.message().c_str(); }
    catch (...) { return L"Windows虚拟显示操作失败"; }
}
} // namespace

// Snapshot *after* Windows has attached and arranged the virtual screens.
// Differences between "before start" and "running" belong to setup. Changes
// between "running" and "before removal" belong to the user or another app.
struct Displays::RunningDesktop {
    struct Mode {
        wstring path;
        UINT width, height, rotation, scaling, refreshNumerator, refreshDenominator;
        LONG x, y;
        bool operator==(const Mode&) const = default;
    };
    vector<Mode> physical;
    explicit RunningDesktop(const Topology& t) {
        for (auto& a : t.active) {
            if (!a.physical) continue;
            auto& path = t.paths[a.index];
            auto& out = path.targetInfo;
            auto& src = t.modes[path.sourceInfo.modeInfoIdx].sourceMode;
            physical.push_back({a.devicePath, src.width, src.height, UINT(out.rotation), UINT(out.scaling),
                out.refreshRate.Numerator, out.refreshRate.Denominator, src.position.x, src.position.y});
        }
        std::sort(physical.begin(), physical.end(), [](auto& a, auto& b){ return a.path < b.path; });
    }
};

vector<DisplayInfo> Displays::screens() const {
    if (ids_.empty()) return {};
    Topology t;
    return t.read() ? t.find(ids_) : vector<DisplayInfo>{};
}

bool Displays::create(const vector<DisplayRequest>& requests, wstring& error) {
    close();
    error.clear();
    if (!ids_.empty()) { error = cleanupError_; return false; }
    try {
        Apartment init;
        if (requests.empty() || requests.size() > 4) fail(L"请选择1至4块虚拟屏");
        for (const auto& r : requests)
            if (r.width < 320 || r.height < 200 || r.width > 8192 || r.height > 8192)
                fail(L"虚拟屏宽高需在320×200到8192×8192之间");
            else if (r.hz != 60 && r.hz != 90 && r.hz != 120)
                fail(L"虚拟屏支持60Hz、90Hz或120Hz");
        GUID session{};
        winrt::check_hresult(CoCreateGuid(&session));
        wchar_t uuid[40]{};
        StringFromGUID2(session, uuid, 40);
        token_ = L"GT-Zone-" + wstring(uuid) + L"-";

        // Notify replaces the full list. Retain the driver's own JSON for all other clients.
        Pipe pipe;
        auto state = pipe.state();
        vector<int> taken;
        for (auto const& entry : state) taken.push_back(int(entry.GetObject().GetNamedNumber(L"id")));
        vector<int> chosen;
        for (int id = 15; id >= 0 && chosen.size() < requests.size(); --id) {
            if (hasId(taken, id)) continue;
            state.Append(definition(id, token_, requests[chosen.size()]));
            chosen.push_back(id);
        }
        if (chosen.size() != requests.size()) fail(L"Cherry驱动没有足够的空闲接口");
        Topology before;
        if (!before.read()) fail(L"无法获取当前Windows桌面");
        auto expected = before.plan({}, requests);
        originalPaths_ = before.paths;
        originalModes_ = before.modes;
        const bool primaryA = before.active.size() == 1 && before.active.front().glasses;
        const POINT shift = primaryA ? before.makePrimaryA(expected) : POINT{};
        running_.reset();
        ids_ = std::move(chosen);
        pipe.update(L"Notify", state);
        Topology t;
        auto until = GetTickCount64() + 6500;
        bool extended = false;
        while (!t.read() || !t.complete(before, ids_)) {
            if (GetTickCount64() >= until) {
                if (t.find(ids_).size() == ids_.size()) fail(L"无法同时启用原显示器和虚拟屏，正在还原桌面");
                fail(L"没有检测到独立扩展屏，请检查Cherry驱动、分辨率和Windows显示设置");
            }
            if (!extended && GetTickCount64() >= until - 5800) {
                if (matching(pipe.state(), token_, ids_).size() != ids_.size()) fail(L"驱动状态已被其他程序更改");
                extended = before.extend(ids_, expected);
            }
            Sleep(90);
        }
        if (matching(pipe.state(), token_, ids_).size() != ids_.size()) fail(L"驱动状态已被其他程序更改");
        t.place(ids_, expected, requests, &before);
        until = GetTickCount64() + 2000;
        while (!t.read() || !t.matches(before, ids_, expected)) {
            if (GetTickCount64() >= until) fail(L"Windows未按指定坐标或分辨率应用布局，正在还原原桌面");
            Sleep(80);
        }
        const auto actual = t.find(ids_);
        if (primaryA && !actual.front().primary) fail(L"Windows未将虚拟屏A设为主显示器，正在恢复GT");
        for (size_t i = 0; i < actual.size(); ++i) {
            if (actual[i].hz != requests[i].hz)
                fail(L"虚拟屏" + wstring(1, wchar_t('A'+i)) + L"请求" + std::to_wstring(requests[i].hz)
                     + L"Hz，Windows实际为" + std::to_wstring(actual[i].hz) + L"Hz");
        }
        running_ = std::make_shared<RunningDesktop>(t);
        shift_ = shift;
        return true;
    } catch (...) {
        error = exceptionText();
        close();
        if (!cleanupError_.empty()) error += L" · " + cleanupError_;
        if (!cleanupWarning_.empty()) error += L" · " + cleanupWarning_;
        return false;
    }
}

bool Displays::arrange(const vector<DisplayRequest>& requests, wstring& error) {
    error.clear();
    try {
        if (ids_.empty() || requests.size() != ids_.size()) fail(L"请保持运行中的屏幕数量");
        Apartment init;
        if (matching(Pipe{}.state(), token_, ids_).size() != ids_.size())
            fail(L"虚拟屏已断开或属于其他会话");
        Topology initial;
        if (!initial.read()) fail(L"无法读取Windows当前布局");
        auto actual = initial.find(ids_);
        if (actual.size() != ids_.size()) fail(L"虚拟屏不再是独立扩展屏");
        for (size_t i = 0; i < actual.size(); ++i)
            if (actual[i].width != requests[i].width || actual[i].height != requests[i].height ||
                actual[i].hz != requests[i].hz)
                fail(L"在线排列时请保持当前分辨率和刷新率");
        auto planned = initial;
        MovePlan windows;
        windows.remember(actual);
        const bool primaryA = shift_.x || shift_.y;
        auto reference = initial;
        if (primaryA) {
            if (initial.active.size() != ids_.size()+1 || !running_ ||
                RunningDesktop(initial).physical != running_->physical)
                fail(L"物理显示布局已变化，请重新启动空间桌面");
            reference.positionGT({});
        }
        auto expected = reference.plan(ids_, requests);
        const POINT shift = primaryA ? reference.makePrimaryA(expected) : POINT{};
        const auto desktop = RunningDesktop(reference);
        planned.place(ids_, expected, requests, primaryA ? &reference : nullptr);
        auto until = GetTickCount64() + 1500;
        Topology current;
        for (;;) {
            if (current.read()) {
                auto result = current.find(ids_);
                if (result.size() == expected.size() && (!primaryA || result.front().primary) &&
                    std::equal(result.begin(), result.end(), expected.begin(),
                    [](auto& a, auto& b) { return EqualRect(&a.rect, &b); }) &&
                    RunningDesktop(current).physical == desktop.physical) {
                    if (primaryA) {
                        running_ = std::make_shared<RunningDesktop>(current);
                        shift_ = shift;
                    }
                    windows.follow(result);
                    return true;
                }
            }
            if (GetTickCount64() >= until) break;
            Sleep(60);
        }
        if (current.read()) current.restore(initial.paths, initial.modes);
        fail(L"Windows未按指定坐标排列显示器，请检查布局");
    } catch (...) {
        error = exceptionText();
        return false;
    }
}

void Displays::close() noexcept {
    cleanupError_.clear();
    cleanupWarning_.clear();
    if (ids_.empty()) return;
    try {
        Apartment init;
        Pipe pipe;
        auto own = matching(pipe.state(), token_, ids_);
        if (!own.empty()) {
            Topology t;
            bool read = false;
            for (int attempt = 0; attempt < 5; ++attempt) {
                if (t.read()) { read = true; break; }
                Sleep(80);
            }
            bool restore = false;
            MovePlan windows;
            if (read) {
                cleanupWarning_ = windows.run(t, own);
                if ((shift_.x || shift_.y) && windows.destination) {
                    windows.removed = {windows.destination};
                    EnumWindows(MovePlan::collect,reinterpret_cast<LPARAM>(&windows));
                }
                // Recheck after the bounded window move. For a failed start
                // there was no running session and setup must still roll back.
                if (!running_) restore = true;
                else if (t.read()) restore = running_->physical == RunningDesktop(t).physical;
                else cleanupWarning_ += L" 退出前未能复查物理屏设置，已跳过模式恢复";
            } else {
                cleanupWarning_ = L"未能读取退出前显示布局，无法确认窗口位置，已跳过模式恢复";
            }
            // Re-read after moving windows. A disconnected/reused ID must never be removed.
            own = matching(pipe.state(), token_, ids_);
            if (!own.empty()) {
                JsonArray remove;
                for (int id : own) remove.Append(JsonValue::CreateNumberValue(id));
                pipe.update(L"Remove", remove);
                auto until = GetTickCount64() + 4500;
                bool confirmed = false;
                int stable = 0;
                do {
                    Sleep(100);
                    if (!confirmed) confirmed = matching(pipe.state(), token_, ids_).empty();
                    if (confirmed && t.read() &&
                        std::none_of(t.active.begin(), t.active.end(), [&](const auto& m){return hasId(own, m.serial);})) {
                        if (++stable == 3) break;
                    } else stable = 0;
                } while (GetTickCount64() < until);
                if (!confirmed) fail(L"驱动未确认回收本次虚拟屏");
                if (stable < 3) fail(L"Windows仍在切换显示布局");
                if (restore) {
                    t.restore(originalPaths_, originalModes_);
                    if ((shift_.x || shift_.y) && t.read() && t.active.size()==1 &&
                        t.active.front().glasses && t.active.front().info.primary)
                        cleanupWarning_ = windows.afterOriginChange(t.active.front().info.monitor);
                }
            }
        }
        ids_.clear();
        shift_ = {};
    } catch (...) {
        cleanupError_ = exceptionText();
    }
}
