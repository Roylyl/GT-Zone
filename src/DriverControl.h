#pragma once
#include "GTToolStatus.h"
#include "AppLocale.h"
#include <shlobj.h>
#include <shellapi.h>
#include <future>

// PnP enumeration, IPC and waiting for UAC all stay off the UI thread.
class DriverControl {
    struct Answer {gt_setup::Status status;DWORD code{};};
    std::future<Answer> pending;
    bool installing{};
    gt_setup::Status status;
    static DWORD elevate(HWND parent){
        PWSTR folder{};
        if(FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64,KF_FLAG_DEFAULT,nullptr,&folder)))
            return ERROR_PATH_NOT_FOUND;
        std::wstring dir=folder;
        CoTaskMemFree(folder);
        dir+=L"\\GT-Zone Driver Helper";
        const auto file=dir+L"\\GTZoneDriver.exe";
        for(const auto& path:{dir,file}){
            auto attrs=GetFileAttributesW(path.c_str());
            if(attrs==INVALID_FILE_ATTRIBUTES || (attrs&FILE_ATTRIBUTE_REPARSE_POINT))return ERROR_FILE_NOT_FOUND;
        }
        SHELLEXECUTEINFOW request{sizeof(request)};
        request.hwnd=parent;request.lpVerb=L"runas";request.lpFile=file.c_str();
        request.lpDirectory=dir.c_str();request.nShow=SW_HIDE;
        request.fMask=SEE_MASK_NOCLOSEPROCESS|SEE_MASK_NOASYNC|SEE_MASK_FLAG_NO_UI;
        request.lpParameters=L"--repair-driver";
        if(!ShellExecuteExW(&request))return GetLastError();
        winrt::handle process(request.hProcess);
        DWORD result{};
        if(!process || WaitForSingleObject(process.get(),INFINITE)!=WAIT_OBJECT_0 ||
           !GetExitCodeProcess(process.get(),&result))return ERROR_GEN_FAILURE;
        return result;
    }
public:
    bool checking() const {return pending.valid();}
    bool repairing() const {return checking() && installing;}
    bool missing() const {return status.result==gt_setup::absent;}
    bool repairable() const {
        return !checking() && (missing() || status.result==gt_setup::ready ||
            status.result==gt_setup::offline || status.result==gt_setup::needsRepair);
    }
    void start(HWND parent,bool repair=false){
        if(checking() || (repair && !repairable()))return;
        installing=repair;
        try {
            pending=std::async(std::launch::async,[parent,repair]{
                winrt::init_apartment();
                const auto code=repair?elevate(parent):0;
                return Answer{gt_setup::queryStatus(),code};
            });
        } catch(...) { status={gt_setup::unknown}; }
    }
    // Call only from the console thread. A completed repair is always followed
    // by a fresh query from the user's normal, non-elevated session.
    bool poll(DWORD& code,bool& repair){
        using namespace std::chrono_literals;
        if(!checking() || pending.wait_for(0ms)!=std::future_status::ready)return false;
        repair=installing;
        try {
            auto answer=pending.get();status=answer.status;code=answer.code;
            if(repair && !code && status.result!=gt_setup::ready)code=status.result;
        } catch(...) { status={gt_setup::unknown};code=ERROR_GEN_FAILURE; }
        return true;
    }
    std::wstring label() const {
        using namespace gt_setup;
        if(checking())return i18n::tr(installing?L"正在重装…":L"正在检查…");
        auto title=status.name;
        if(!status.version.empty())title+=L" "+status.version;
        if(!title.empty())title+=L" · ";
        switch(status.result){
            case ready:return title+i18n::tr(L"运行正常");
            case absent:return i18n::tr(L"未安装");
            case incompatible:return i18n::tr(L"版本不兼容或设备冲突");
            case offline:return title+i18n::tr(L"未响应");
            case needsRepair:return title+i18n::tr(L"需要修复");
            default:return i18n::tr(L"状态未知");
        }
    }
    static const wchar_t* resultText(DWORD code){
        using namespace gt_setup;
        switch(code){
            case ready:return L"驱动已重装";
            case ERROR_CANCELLED:return L"已取消重装";
            case ERROR_PATH_NOT_FOUND:case ERROR_FILE_NOT_FOUND:return L"请重新运行GT-Zone安装包";
            case busy:return L"请先关闭其他虚拟屏，再重装驱动";
            case reboot:return L"请重启电脑完成驱动安装";
            case trustError:return L"Windows未信任驱动签名";
            case 28:return L"无法下载GT-Tool，请检查网络后重试";
            case incompatible:case absent:case changed:return L"设备状态已改变，请重新检查驱动";
            default:return L"驱动重装失败，请查看日志";
        }
    }
};
