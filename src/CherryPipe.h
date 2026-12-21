#pragma once
#include <windows.h>
#include <algorithm>
#include <string>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>

namespace cherry {
using namespace winrt::Windows::Data::Json;
[[noreturn]] inline void pipeError(std::wstring message, LONG code=0){
    if(code)message+=L" ("+std::to_wstring(code)+L")";
    throw message;
}

// A byte-mode pipe read may contain the start of the next Changed event.
// Keep the tail (including incomplete UTF-8) until the next State request.
inline JsonArray takeState(std::string& data) {
    for (;;) {
        auto end=data.find('\x04');
        if(end==std::string::npos)return nullptr;
        auto envelope=JsonObject::Parse(winrt::to_hstring(data.substr(0,end)));
        data.erase(0,end+1);
        if(envelope.HasKey(L"State"))return envelope.GetNamedArray(L"State");
    }
}

// Cherry 0.4 uses a single UTF-8 JSON message terminated by EOT. An open
// connection can also receive Changed events, which are not State responses.
class Pipe {
    winrt::file_handle pipe_; // CreateFileW returns INVALID_HANDLE_VALUE on failure.
    winrt::handle done_{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    std::string pending_;
    DWORD budget_;
    DWORD io(char* bytes, DWORD length, bool write) {
        OVERLAPPED ov{};
        ov.hEvent = done_.get();
        DWORD n{};
        BOOL ok = write ? WriteFile(pipe_.get(), bytes, length, &n, &ov)
                        : ReadFile(pipe_.get(), bytes, length, &n, &ov);
        if (ok) return n;
        DWORD code = GetLastError();
        if (code == ERROR_IO_PENDING) {
            if (WaitForSingleObject(done_.get(), budget_) != WAIT_OBJECT_0) {
                CancelIoEx(pipe_.get(), &ov);
                GetOverlappedResult(pipe_.get(), &ov, &n, TRUE);
                pipeError(L"虚拟显示驱动响应超时");
            }
            if (GetOverlappedResult(pipe_.get(), &ov, &n, FALSE)) return n;
            code = GetLastError();
        }
        if (!write && code == ERROR_MORE_DATA) return n;
        pipeError(L"虚拟显示驱动通信失败", code);
    }
public:
    explicit Pipe(DWORD budget=3000) : budget_(budget) {
        const wchar_t* path = LR"(\\.\pipe\virtualdisplaydriver)";
        if (!done_) pipeError(L"无法创建通信事件", GetLastError());
        auto open = [path] {
            return CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                               FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        };
        pipe_.attach(open());
        if (!pipe_ && GetLastError() == ERROR_PIPE_BUSY && WaitNamedPipeW(path, (std::min)(budget_,1000UL)))
            pipe_.attach(open());
        if (!pipe_) pipeError(L"无法连接Cherry虚拟显示驱动，请确认virtual-display-rs 0.4已运行", GetLastError());
    }
    DWORD hostId() const noexcept {
        ULONG pid=0, session=0;
        // An indirect display driver runs in a UMDF host in session zero.
        return GetNamedPipeServerSessionId(pipe_.get(), &session) && !session &&
               GetNamedPipeServerProcessId(pipe_.get(), &pid) ? pid : 0;
    }
    void send(std::string bytes) {
        bytes.push_back(4);
        if (io(bytes.data(), static_cast<DWORD>(bytes.size()), true) != bytes.size())
            pipeError(L"虚拟显示驱动写入不完整");
    }
    JsonArray state() {
        send("\"State\"");
        const auto until = GetTickCount64() + budget_;
        do {
            char buf[4096];
            auto n = io(buf, sizeof buf, false);
            if (!n) pipeError(L"虚拟显示驱动已断开");
            pending_.append(buf,n);
            if(auto state=takeState(pending_))return state;
        } while (pending_.size() <= 1024 * 1024 && GetTickCount64() < until);
        pipeError(L"虚拟显示驱动未返回有效状态");
    }
    void update(const wchar_t* command, const JsonArray& data) {
        JsonObject body;
        body.SetNamedValue(command, data);
        send(winrt::to_string(body.Stringify()));
    }
};

} // namespace cherry
