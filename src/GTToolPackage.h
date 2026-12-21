#pragma once
// Only the elevated GT-Zone helper may invoke the pinned Parsec package.
// Device ownership and inactivity are checked by the caller before either
// vendor script is run: both operate on every Root\Parsec\VDA device.
#include <windows.h>
#include <winrt/base.h>
#include <shlobj.h>
#include <winhttp.h>
#include <wincrypt.h>
#include <wintrust.h>
#include <softpub.h>
#include <bcrypt.h>
#include <string>
#include <string_view>
#include <vector>

#pragma comment(lib,"winhttp.lib")
#pragma comment(lib,"wintrust.lib")
#pragma comment(lib,"crypt32.lib")
#pragma comment(lib,"bcrypt.lib")

namespace gt_package {
namespace detail {
inline constexpr wchar_t arp[]=LR"(SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\ParsecVDD)";
inline constexpr wchar_t packageName[]=LR"(\GT-Tool-Package.exe)";
inline constexpr char installer[]="E23332448FDAF5AA017CB308DB5EF6855FAC526A7DED05D80C039404126D5362";
inline constexpr char remover[]="1E30A0C0FB30C1B09007ABE48909FE05EFB055DBC0A917F4F29D37635319F243";
inline constexpr DWORD packageSize=517256;
// WinHTTP and WinINet both use 12029 (ERROR_INTERNET_CANNOT_CONNECT).
inline constexpr DWORD offline=ERROR_WINHTTP_CANNOT_CONNECT;

inline bool directory(const std::wstring& path){
    DWORD attr=GetFileAttributesW(path.c_str());
    return attr!=INVALID_FILE_ATTRIBUTES &&
        (attr&(FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))==FILE_ATTRIBUTE_DIRECTORY;
}
struct Paths {
    std::wstring helper, vendor;
    bool init(){
        PWSTR folder{};
        if(FAILED(SHGetKnownFolderPath(FOLDERID_ProgramFilesX64,0,nullptr,&folder)))return false;
        std::wstring base(folder);
        CoTaskMemFree(folder);
        helper=base+LR"(\GT-Zone Driver Helper)";
        vendor=base+LR"(\Parsec Virtual Display Driver)";
        wchar_t actual[MAX_PATH]{};
        DWORD n=GetModuleFileNameW(nullptr,actual,MAX_PATH);
        return n && n<MAX_PATH && directory(base) && directory(helper) &&
            !_wcsicmp(actual,(helper+L"\\GTZoneDriver.exe").c_str());
    }
};

inline bool signedByParsec(HANDLE file,const std::wstring& path){
    WINTRUST_FILE_INFO info{sizeof(info)};
    info.pcwszFilePath=path.c_str();
    info.hFile=file;
    WINTRUST_DATA trust{sizeof(trust)};
    trust.dwUIChoice=WTD_UI_NONE;
    trust.dwUnionChoice=WTD_CHOICE_FILE;
    trust.pFile=&info;
    trust.dwStateAction=WTD_STATEACTION_VERIFY;
    trust.dwProvFlags=WTD_CACHE_ONLY_URL_RETRIEVAL;
    GUID policy=WINTRUST_ACTION_GENERIC_VERIFY_V2;
    bool ok=WinVerifyTrust(nullptr,&policy,&trust)==ERROR_SUCCESS;
    if(ok){
        auto data=WTHelperProvDataFromStateData(trust.hWVTStateData);
        auto signer=data?WTHelperGetProvSignerFromChain(data,0,FALSE,0):nullptr;
        auto leaf=signer?WTHelperGetProvCertFromChain(signer,0):nullptr;
        wchar_t name[128]{};
        ok=leaf && leaf->pCert && CertGetNameStringW(leaf->pCert,CERT_NAME_SIMPLE_DISPLAY_TYPE,
            0,nullptr,name,128)>1 && !wcscmp(name,L"Parsec Cloud, Inc.");
    }
    trust.dwStateAction=WTD_STATEACTION_CLOSE;
    WinVerifyTrust(nullptr,&policy,&trust);
    return ok;
}

// Hold the same file open, excluding writes and replacement until launch.
inline DWORD verify(const std::wstring& path,std::string_view expected,winrt::file_handle& lock,bool executable){
    winrt::file_handle file{CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    if(!file)return GetLastError();
    BY_HANDLE_FILE_INFORMATION info{};
    if(!GetFileInformationByHandle(file.get(),&info))return GetLastError();
    if((info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
       info.nNumberOfLinks!=1 || info.nFileSizeHigh || !info.nFileSizeLow || info.nFileSizeLow>1024*1024)
        return ERROR_INVALID_IMAGE_HASH;
    std::vector<BYTE> bytes(info.nFileSizeLow);
    DWORD count{};
    if(!ReadFile(file.get(),bytes.data(),info.nFileSizeLow,&count,nullptr))return GetLastError();
    BYTE digest[32]{};
    if(count!=info.nFileSizeLow || expected.size()!=64 ||
       BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,bytes.data(),count,digest,sizeof digest)<0)
        return ERROR_INVALID_IMAGE_HASH;
    constexpr char digits[]="0123456789ABCDEF";
    for(unsigned i=0;i<32;++i)
        if(digits[digest[i]>>4]!=expected[2*i] || digits[digest[i]&15]!=expected[2*i+1])
            return ERROR_INVALID_IMAGE_HASH;
    if(executable && !signedByParsec(file.get(),path))return DWORD(TRUST_E_SUBJECT_NOT_TRUSTED);
    lock=std::move(file);
    return ERROR_SUCCESS;
}

struct Internet {
    HINTERNET h{};
    ~Internet(){if(h)WinHttpCloseHandle(h);}
};
inline DWORD fetch(std::vector<BYTE>& bytes){
    Internet session{WinHttpOpen(L"GT-Zone Driver Setup",WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,WINHTTP_NO_PROXY_BYPASS,0)};
    if(!session.h || !WinHttpSetTimeouts(session.h,6000,10000,10000,15000))return offline;
    Internet host{WinHttpConnect(session.h,L"builds.parsec.app",INTERNET_DEFAULT_HTTPS_PORT,0)};
    if(!host.h)return offline;
    Internet request{WinHttpOpenRequest(host.h,L"GET",L"/vdd/parsec-vdd-0.45.0.0.exe",nullptr,
        WINHTTP_NO_REFERER,WINHTTP_DEFAULT_ACCEPT_TYPES,WINHTTP_FLAG_SECURE|WINHTTP_FLAG_REFRESH)};
    DWORD disable=WINHTTP_DISABLE_REDIRECTS|WINHTTP_DISABLE_COOKIES;
    if(!request.h || !WinHttpSetOption(request.h,WINHTTP_OPTION_DISABLE_FEATURE,&disable,sizeof disable) ||
       !WinHttpSendRequest(request.h,nullptr,0,nullptr,0,0,0) ||
       !WinHttpReceiveResponse(request.h,nullptr))return offline;
    DWORD status{},size=sizeof status;
    if(!WinHttpQueryHeaders(request.h,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,
        nullptr,&status,&size,nullptr) || status!=200)return offline;
    bytes.resize(packageSize+1);
    DWORD total{};
    const auto start=GetTickCount64();
    while(total<=packageSize){
        DWORD n{};
        if(GetTickCount64()-start>60000 || !WinHttpReadData(request.h,bytes.data()+total,
            packageSize+1-total,&n))return offline;
        if(!n)break;
        total+=n;
    }
    return total==packageSize?ERROR_SUCCESS:(total<packageSize?offline:ERROR_INVALID_IMAGE_HASH);
}

inline DWORD prepare(const Paths& paths,winrt::file_handle& lock){
    auto cache=paths.helper+packageName;
    auto result=verify(cache,installer,lock,true);
    if(result!=ERROR_FILE_NOT_FOUND && result!=ERROR_INVALID_IMAGE_HASH)return result;
    std::vector<BYTE> bytes;
    if(auto code=fetch(bytes))return code;
    // A fresh file in the protected folder prevents following a pre-existing
    // hard link. Only publish the download after verifying its complete image.
    wchar_t temp[MAX_PATH]{};
    if(!GetTempFileNameW(paths.helper.c_str(),L"GTP",0,temp))return GetLastError();
    struct Cleanup{const wchar_t* name;~Cleanup(){if(name)DeleteFileW(name);}} cleanup{temp};
    winrt::file_handle file{CreateFileW(temp,GENERIC_WRITE,0,nullptr,
        OPEN_EXISTING,FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
    if(!file)return GetLastError();
    DWORD written{};
    if(!WriteFile(file.get(),bytes.data(),packageSize,&written,nullptr))return GetLastError();
    if(written!=packageSize)return ERROR_WRITE_FAULT;
    file.close();
    if(auto code=verify(temp,installer,file,true))return code;
    file.close();
    if(!MoveFileExW(temp,cache.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        return GetLastError();
    cleanup.name=nullptr;
    return verify(cache,installer,lock,true);
}

inline DWORD run(const std::wstring& exe,const std::wstring& args,const std::wstring& cwd){
    std::wstring command=L"\""+exe+L"\" "+args;
    STARTUPINFOW si{sizeof(si)};
    PROCESS_INFORMATION pi{};
    if(!CreateProcessW(exe.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,
                       nullptr,cwd.c_str(),&si,&pi))return GetLastError();
    CloseHandle(pi.hThread);
    winrt::handle process{pi.hProcess};
    if(WaitForSingleObject(process.get(),INFINITE)!=WAIT_OBJECT_0)return GetLastError();
    DWORD code{};
    return GetExitCodeProcess(process.get(),&code)?code:GetLastError();
}

inline bool registered(const wchar_t* value,const std::wstring& expected){
    wchar_t actual[512]{};
    DWORD bytes=sizeof actual;
    return RegGetValueW(HKEY_LOCAL_MACHINE,arp,value,RRF_RT_REG_SZ|RRF_SUBKEY_WOW6464KEY,
        nullptr,actual,&bytes)==ERROR_SUCCESS && !_wcsicmp(actual,expected.c_str());
}
} // namespace detail

inline DWORD download(){
    detail::Paths paths;
    if(!paths.init())return ERROR_ACCESS_DENIED;
    winrt::file_handle lock;
    return detail::prepare(paths,lock);
}
inline DWORD install(){
    detail::Paths paths;
    if(!paths.init())return ERROR_ACCESS_DENIED;
    winrt::file_handle lock;
    if(auto code=detail::prepare(paths,lock))return code;
    return detail::run(paths.helper+detail::packageName,L"/S",paths.helper);
}

inline DWORD uninstall(){
    using namespace detail;
    Paths paths;
    if(!paths.init())return ERROR_ACCESS_DENIED;
    const auto& dir=paths.vendor;
    auto exe=dir+L"\\uninstall.exe";
    if(!directory(dir) || !directory(dir+L"\\driver") ||
       !registered(L"DisplayVersion",L"0.45.0.0") ||
       !registered(L"InstallLocation",dir) ||
       !registered(L"UninstallString",L"\""+exe+L"\""))return ERROR_INVALID_DATA;
    winrt::file_handle lock;
    if(auto code=verify(exe,remover,lock,true))return code;
    // The signed uninstaller delegates to these files. Pin them as well.
    {
        winrt::file_handle script,tool,inf;
        if(auto code=verify(dir+L"\\vdduninstall.bat",
            "8F503E40A32959D9D2EE5A9E2A3DA627F6ED158E6C87C47EF17F1E5D74F47B9A",script,false))return code;
        if(auto code=verify(dir+L"\\nefconw.exe",
            "CF746D1B0BBB713993D4A90DCCD774C78D9FFF8C2BA5A054B6C8F56C77E1EEE1",tool,true))return code;
        if(auto code=verify(dir+L"\\driver\\mm.inf",
            "34DA9FF45C13577631F67E33D11B8A26E3D22CA685D00C388B6122A795800588",inf,false))return code;
    }
    // NSIS _?= disables async self-copy; it must be last and unquoted.
    DWORD result=run(exe,L"/S _?="+dir,paths.helper);
    if(result && result!=ERROR_SUCCESS_REBOOT_REQUIRED)return result;
    HKEY key{};
    auto status=RegOpenKeyExW(HKEY_LOCAL_MACHINE,arp,0,KEY_READ|KEY_WOW64_64KEY,&key);
    if(status==ERROR_SUCCESS){RegCloseKey(key);return result?result:ERROR_INSTALL_FAILURE;}
    if(status!=ERROR_FILE_NOT_FOUND)return status;
    lock.close();
    if(!DeleteFileW(exe.c_str()) && GetLastError()!=ERROR_FILE_NOT_FOUND)return GetLastError();
    RemoveDirectoryW(dir.c_str()); // Only if empty.
    return result;
}
} // namespace gt_package
