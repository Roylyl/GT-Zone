#pragma once
#include <windows.h>
#include <cfgmgr32.h>
#include <array>
#include <atomic>
#include <cwchar>
#include <string>
#include <thread>

#pragma comment(lib, "cfgmgr32.lib")

namespace gt_tool {
namespace detail {
// Public interface and request layout documented by nomi-san/parsec-vdd,
// docs/PARSEC_VDD_SPECS.md and core/parsec-vdd.h.
inline constexpr GUID adapterInterface{
    0x00b41627, 0x04c4, 0x429e, {0xa2, 0x6e, 0x02, 0x65, 0xcf, 0x50, 0xc8, 0xfa}};
enum class Request : DWORD { attach = 0x22e004, detach = 0x22a008, ping = 0x22a00c, version = 0x22e010 };

struct Handle {
    HANDLE value = nullptr;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};

// Keep the event and buffers private to each request. A slow plug/unplug must
// neither block the watchdog nor cancel any of its outstanding requests.
inline bool request(HANDLE device, Request code, DWORD timeout, DWORD* output = nullptr,
                    unsigned index = 0) noexcept {
    Handle done;
    done.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!done.value) return false;
    OVERLAPPED op{};
    op.hEvent = done.value;
    BYTE input[32]{static_cast<BYTE>(index >> 8), static_cast<BYTE>(index)};
    DWORD count = 0;
    if (!DeviceIoControl(device, static_cast<DWORD>(code), input, sizeof input, output,
                         output ? sizeof(DWORD) : 0, &count, &op)) {
        if (GetLastError() != ERROR_IO_PENDING) return false;
        if (!GetOverlappedResultEx(device, &op, &count, timeout, FALSE)) {
            // Cancellation can race completion. Drain before freeing stack
            // storage and keep the index if an ADD completed in that race.
            CancelIoEx(device, &op);
            if (!GetOverlappedResult(device, &op, &count, TRUE)) return false;
        }
    }
    return !output || count == sizeof(DWORD);
}

inline bool openAdapter(Handle& device) {
    GUID id = adapterInterface;
    for (int attempt = 0; attempt < 3; ++attempt) {
        ULONG length = 0;
        if (CM_Get_Device_Interface_List_SizeW(&length, &id, nullptr,
                CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || length < 2) return false;
        std::wstring paths(length, L'\0');
        const auto result = CM_Get_Device_Interface_ListW(&id, nullptr, paths.data(), length,
                                                         CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
        if (result == CR_BUFFER_SMALL) continue;
        if (result != CR_SUCCESS) return false;
        // VERSION itself requires both access bits. A probe sends no writes
        // to the display configuration and never starts a watchdog.
        for (auto path = paths.c_str(); *path; path += std::wcslen(path) + 1) {
            Handle candidate;
            candidate.value = CreateFileW(path, GENERIC_READ | GENERIC_WRITE,
                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);
            if (candidate.value == INVALID_HANDLE_VALUE) continue;
            DWORD version = 0;
            if (request(candidate.value, Request::version, 1000, &version) &&
                HIWORD(version) == 0 && LOWORD(version) >= 37) { // custom modes require 0.37+
                device.value = candidate.value;
                candidate.value = nullptr;
                return true;
            }
        }
        return false;
    }
    return false;
}
} // namespace detail

inline bool available() noexcept {
    try {
        detail::Handle device;
        return detail::openAdapter(device);
    } catch (...) {
        return false;
    }
}

class Session {
    detail::Handle device_, stop_;
    std::thread watchdog_;
    std::atomic<ULONGLONG> lastPing_{0};
    std::array<bool, 16> owned_{};

    bool ping() noexcept {
        if(!detail::request(device_.value, detail::Request::ping, 250))return false;
        // Never revive an expired handle. Its port numbers may be in use again.
        if(lastPing_.load() && !healthy())return false;
        lastPing_.store(GetTickCount64());
        return true;
    }
    void watch() noexcept {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        unsigned failures=0;
        while(WaitForSingleObject(stop_.value,failures?15:50)==WAIT_TIMEOUT && healthy()){
            if(ping()){failures=0;continue;}
            const auto error=GetLastError();
            if((error!=ERROR_GEN_FAILURE && error!=ERROR_BUSY && error!=ERROR_RETRY &&
                error!=ERROR_OPERATION_ABORTED) || ++failures>=3)break;
        }
        lastPing_.store(0);
    }
public:
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    ~Session() {
        if (!watchdog_.joinable()) return;
        // Each detach can take several seconds. Continue pinging until all
        // our screens are gone, then close this handle without reopening it.
        for (int i = static_cast<int>(owned_.size()) - 1; i >= 0; --i)
            if (owned_[i]) remove(i);
        SetEvent(stop_.value);
        watchdog_.join();
    }

    void start() {
        if (device_.value) throw std::wstring(L"虚拟显示会话已启动");
        if (!detail::openAdapter(device_))
            throw std::wstring(L"无法连接GT-Tool，请在设置中检查驱动");
        stop_.value = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!stop_.value || !ping()) throw std::wstring(L"无法启动虚拟显示驱动心跳");
        try {
            watchdog_ = std::thread(&Session::watch, this);
        } catch (...) {
            lastPing_.store(0);
            throw std::wstring(L"无法启动虚拟显示驱动心跳");
        }
    }

    bool healthy() const noexcept {
        const auto last = lastPing_.load();
        return last != 0 && GetTickCount64() - last < 1500;
    }

    int add() {
        if (!healthy()) throw std::wstring(L"虚拟显示驱动已断开");
        DWORD index = MAXDWORD;
        if (!detail::request(device_.value, detail::Request::attach, 5000, &index) ||
            index >= owned_.size() || owned_[index])
            throw std::wstring(L"创建虚拟屏失败");
        owned_[index] = true;
        return static_cast<int>(index);
    }

    bool remove(int index) noexcept {
        // A lost session may have expired and its IDs may already have been
        // assigned to another client. Never issue a detach on a stale ID.
        if (index < 0 || static_cast<size_t>(index) >= owned_.size() || !owned_[index] || !healthy())
            return false;
        // 0.45 returns ERROR_GEN_FAILURE while a preceding plug/unplug
        // is still settling. Retry that port only on this live handle.
        auto until=GetTickCount64()+4000;
        while(!detail::request(device_.value,detail::Request::detach,5000,nullptr,index)){
            if(GetLastError()!=ERROR_GEN_FAILURE || GetTickCount64()>=until)return false;
            Sleep(100);
            if(!healthy())return false;
        }
        owned_[index] = false;
        return true;
    }
};
} // namespace gt_tool
