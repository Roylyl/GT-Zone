#pragma once
#include <windows.h>
#include <winhttp.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <array>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "windowsapp.lib")

class UpdateCheck {
public:
    struct Status {
        bool busy{}, available{};
        std::wstring text = L"尚未检查更新";
        std::wstring url;
    };

    void start();
    Status status() const {
        std::lock_guard lock(state->mutex);
        return state->value;
    }
private:
    struct State {
        std::mutex mutex;
        Status value;
    };
    std::shared_ptr<State> state = std::make_shared<State>();
};

namespace gt_updates {
using Status = UpdateCheck::Status;
using Version = std::array<unsigned,3>;
constexpr Version current{1,1,0};

// Called on the console timer, including when its window is hidden.
struct Schedule {
    ULONGLONG next{};
    bool due(ULONGLONG now, bool enabled) {
        if (!enabled) { next = 0; return false; }
        if (now < next) return false;
        next = now + 60ULL * 60 * 1000;
        return true;
    }
};

inline std::optional<Version> version(std::wstring_view tag) {
    if (!tag.empty() && (tag.front() == L'V' || tag.front() == L'v')) tag.remove_prefix(1);
    Version out{};
    for (size_t i = 0; i < out.size(); ++i) {
        if (i && !tag.empty() && tag.front() == L'.') tag.remove_prefix(1);
        else if (i) return {};
        size_t digits = 0;
        while (!tag.empty() && tag.front() >= L'0' && tag.front() <= L'9') {
            unsigned d = unsigned(tag.front() - L'0');
            if ((digits && !out[i]) || out[i] > (std::numeric_limits<unsigned>::max() - d) / 10) return {};
            out[i] = out[i] * 10 + d;
            tag.remove_prefix(1);
            ++digits;
        }
        if (!digits) return {};
    }
    if (!tag.empty()) return {};
    return out;
}

inline Status note(std::wstring text) { return {false,false,std::move(text),{}}; }

inline Status response(DWORD code, std::string_view bytes) {
    if (code == 404) return note(L"发行页不可访问（404）");
    if (code == 403) return note(L"GitHub拒绝访问或已限流");
    if (code == 429) return note(L"检查过于频繁，请稍后再试");
    if (code == 408 || code == 504) return note(L"检查更新超时");
    if (code != 200) return note(L"检查失败（" + std::to_wstring(code) + L"）");
    using namespace winrt::Windows::Data::Json;
    JsonArray releases{nullptr};
    if (!JsonArray::TryParse(winrt::to_hstring(bytes), releases)) return note(L"发行信息格式异常");
    std::optional<Version> best;
    std::wstring tag;
    for (const auto& item : releases) {
        if (item.ValueType() != JsonValueType::Object) continue;
        auto release = item.GetObject();
        if (release.GetNamedBoolean(L"draft", true) || release.GetNamedBoolean(L"prerelease", true)) continue;
        auto name = release.GetNamedString(L"tag_name", L"");
        auto v = version(name);
        if (v && (!best || *v > *best)) {
            best = v;
            tag.assign(name.c_str(), name.size());
        }
    }
    if (!best) return note(L"暂无正式版");
    if (*best <= current) return note(L"已是最新版本");
    // Only the validated numeric tag may vary. Never follow URLs from JSON.
    return {false, true, L"发现新版本" + tag, L"https://github.com/Roylyl/GT-Zone/releases/tag/" + tag};
}

struct Internet {
    HINTERNET handle;
    explicit Internet(HINTERNET value) : handle(value) {}
    Internet(const Internet&) = delete;
    Internet& operator=(const Internet&) = delete;
    ~Internet() { if (handle) WinHttpCloseHandle(handle); }
};

inline Status failed(DWORD code = GetLastError()) {
    return note(code == ERROR_WINHTTP_TIMEOUT ? L"检查更新超时" : L"无法连接GitHub");
}

inline Status fetch() {
    auto deadline = GetTickCount64() + 15000;
    Internet session(WinHttpOpen(L"GT-Zone/1.1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle || !WinHttpSetTimeouts(session.handle, 3000, 4000, 4000, 5000)) return failed();
    Internet server(WinHttpConnect(session.handle, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0));
    if (!server.handle) return failed();
    Internet request(WinHttpOpenRequest(server.handle, L"GET", L"/repos/Roylyl/GT-Zone/releases?per_page=100",
                                        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE | WINHTTP_FLAG_REFRESH));
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    if (!request.handle || !WinHttpSetOption(request.handle, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof disable))
        return failed();
    constexpr wchar_t headers[] = L"Accept: application/vnd.github+json\r\nX-GitHub-Api-Version: 2022-11-28\r\n";
    if (!WinHttpSendRequest(request.handle, headers, DWORD(-1), nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.handle, nullptr)) return failed();
    DWORD code{}, length = sizeof code;
    if (!WinHttpQueryHeaders(request.handle, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             nullptr, &code, &length, nullptr)) return failed();
    if (code != 200) return response(code, {});
    std::string bytes;
    char block[16384];
    for (;;) {
        if (GetTickCount64() >= deadline) return failed(ERROR_WINHTTP_TIMEOUT);
        DWORD count{};
        if (!WinHttpReadData(request.handle, block, sizeof block, &count)) return failed();
        if (!count) return response(code, bytes);
        if (bytes.size() + count > 4 * 1024 * 1024) return note(L"发行信息过大");
        bytes.append(block, count);
    }
}
} // namespace gt_updates

inline void UpdateCheck::start() {
    std::lock_guard lock(state->mutex);
    if (state->value.busy) return;
    state->value = {true, false, L"正在检查更新…", {}};
    try {
        // The worker only owns result storage, never a window or the console.
        std::thread([shared = state] {
            Status result;
            try {
                winrt::init_apartment();
                struct Apartment { ~Apartment() { winrt::uninit_apartment(); } } apartment;
                result = gt_updates::fetch();
            } catch (...) {
                result = gt_updates::note(L"检查更新失败");
            }
            std::lock_guard publish(shared->mutex);
            shared->value = std::move(result);
        }).detach();
    } catch (...) {
        state->value = gt_updates::note(L"无法启动更新检查");
    }
}
