#pragma once
#include <windows.h>
#include <winternl.h>
#include <cstddef>
#include <cstring>
#include <memory>
#include <new>

namespace driver_memory {
struct Sample {
    DWORD pid{};
    unsigned long long created{}, commit{}, working{}; // FILETIME, bytes, bytes
    explicit operator bool() const noexcept { return pid && created; }
};

// A standard user cannot open the UMDF host even for limited queries on
// some machines. Take one system snapshot at session boundaries only. The
// caller supplies the pipe server PID, never a process chosen by its size.
inline Sample read(DWORD pid) noexcept {
    if (!pid) return {};
    static const auto query = reinterpret_cast<decltype(&NtQuerySystemInformation)>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation"));
    if (!query) return {};

    using Info = SYSTEM_PROCESS_INFORMATION;
    constexpr ULONG limit = 32 * 1024 * 1024;
    constexpr ULONG slack = 128 * 1024;
    ULONG capacity = 1024 * 1024;
    for (int retry = 0; retry < 4; ++retry) {
        std::unique_ptr<BYTE[]> data(new (std::nothrow) BYTE[capacity]);
        if (!data) return {};
        ULONG used{};
        auto status = query(SystemProcessInformation, data.get(), capacity, &used);
        if (ULONG(status) == 0xc0000004u) { // STATUS_INFO_LENGTH_MISMATCH
            if (used > limit - slack || used < capacity) return {};
            capacity = used + slack;
            continue;
        }
        if (status < 0 || used > capacity) return {};
        for (ULONG pos = 0; used - pos >= sizeof(Info); ) {
            const auto& row = *reinterpret_cast<const Info*>(data.get() + pos);
            const auto next = row.NextEntryOffset;
            if (next && (next < sizeof(Info) || next > used - pos || next % alignof(Info))) return {};
            if (reinterpret_cast<ULONG_PTR>(row.UniqueProcessId) == pid) {
                constexpr wchar_t expected[] = L"WUDFHost.exe";
                const auto& name = row.ImageName;
                const auto base = reinterpret_cast<ULONG_PTR>(data.get() + pos);
                const auto offset = reinterpret_cast<ULONG_PTR>(name.Buffer) - base;
                const auto bytes = next ? next : used - pos;
                if (name.Length != sizeof(expected) - sizeof(wchar_t) ||
                    offset > bytes - name.Length || offset % alignof(wchar_t) ||
                    CompareStringOrdinal(name.Buffer, name.Length / sizeof(wchar_t),
                                         expected, -1, TRUE) != CSTR_EQUAL) return {};
                // Windows 11 x64: CreateTime is at byte 32 inside the SDK's
                // reserved prefix. Reject an unexpected layout or timestamp.
                static_assert(offsetof(Info, ImageName) == 56);
                Sample result{pid};
                std::memcpy(&result.created, data.get() + pos + 32, sizeof(result.created));
                FILETIME now{};
                GetSystemTimeAsFileTime(&now);
                const auto current = (ULONGLONG(now.dwHighDateTime) << 32) | now.dwLowDateTime;
                if (result.created < 125911584000000000ull || result.created > current) return {};
                result.commit = row.PagefileUsage; // private commit, not the working set
                result.working = row.WorkingSetSize;
                return result;
            }
            if (!next) break;
            pos += next;
        }
        break;
    }
    return {};
}
} // namespace driver_memory
