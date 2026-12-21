#pragma once
#include <windows.h>
#include <ktmw32.h>
#include <cstring>
#include <cwchar>

#pragma comment(lib,"Advapi32.lib")
#pragma comment(lib,"KtmW32.lib")

namespace gt_registry {
struct Key {
    HKEY h{};
    Key()=default;
    Key(const Key&)=delete;
    Key& operator=(const Key&)=delete;
    void close(){if(h)RegCloseKey(h);h=nullptr;}
    ~Key(){close();}
};

// Open one component at a time. Never follow a registry link while running
// as the installer or service. Test probes may also use read-only handles.
inline DWORD open(Key& key,HKEY parent,const wchar_t* name,HANDLE tx=nullptr) {
    constexpr REGSAM access=KEY_QUERY_VALUE|KEY_WOW64_64KEY;
    auto rc=tx?RegOpenKeyTransactedW(parent,name,REG_OPTION_OPEN_LINK,access,&key.h,tx,nullptr)
              :RegOpenKeyExW(parent,name,REG_OPTION_OPEN_LINK,access,&key.h);
    if(rc)return rc;
    DWORD size{};
    rc=RegQueryValueExW(key.h,L"SymbolicLinkValue",nullptr,nullptr,nullptr,&size);
    if(rc==ERROR_FILE_NOT_FOUND)return ERROR_SUCCESS;
    return rc==ERROR_SUCCESS?ERROR_ACCESS_DENIED:rc;
}

// Each component is marked only on REG_CREATED_NEW_KEY. A pre-existing
// empty key is the user's, even if its child was created by the application.
class Branch {
    static constexpr wchar_t marker[]=L"GT-Zone.CreatedKey.v1";
    static constexpr REGSAM writeAccess=KEY_QUERY_VALUE|KEY_SET_VALUE|KEY_WOW64_64KEY;
    const wchar_t *parentName,*leafName;
    Key software,parent;

    DWORD acquire(Key& key,HKEY base,const wchar_t* name,bool create){
        auto rc=open(key,base,name,tx);
        if(rc!=ERROR_FILE_NOT_FOUND || !create)return rc;
        DWORD disposition{};
        rc=RegCreateKeyTransactedW(base,name,0,nullptr,0,writeAccess,nullptr,
                                   &key.h,&disposition,tx,nullptr);
        if(rc)return rc;
        if(disposition!=REG_CREATED_NEW_KEY)return ERROR_BUSY;
        return RegSetValueExW(key.h,marker,0,REG_SZ,reinterpret_cast<const BYTE*>(name),
                              DWORD((wcslen(name)+1)*sizeof(wchar_t)));
    }
    DWORD prune(Key& key,HKEY base,const wchar_t* name){
        if(!key.h)return ERROR_SUCCESS;
        wchar_t stamp[32]{};
        DWORD type{},size=sizeof(stamp);
        auto rc=RegQueryValueExW(key.h,marker,nullptr,&type,reinterpret_cast<BYTE*>(stamp),&size);
        if(rc==ERROR_FILE_NOT_FOUND || rc==ERROR_MORE_DATA)return ERROR_SUCCESS;
        if(rc)return rc;
        if(type!=REG_SZ || size!=(wcslen(name)+1)*sizeof(wchar_t) || std::memcmp(stamp,name,size))
            return ERROR_SUCCESS;
        // Drop our marker even if a different program added data. Only
        // delete the key when there are no values (including the default)
        // and no subkeys. Do all of this in the same registry transaction.
        Key change;
        rc=RegOpenKeyTransactedW(key.h,L"",0,writeAccess,&change.h,tx,nullptr);
        if(rc)return rc;
        rc=RegDeleteValueW(change.h,marker);
        if(rc)return rc;
        DWORD children{},values{};
        rc=RegQueryInfoKeyW(change.h,nullptr,nullptr,nullptr,&children,nullptr,nullptr,
                            &values,nullptr,nullptr,nullptr,nullptr);
        if(rc || children || values)return rc;
        change.close();
        key.close();
        return RegDeleteKeyTransactedW(base,name,KEY_WOW64_64KEY,0,tx,nullptr);
    }
public:
    HANDLE tx{INVALID_HANDLE_VALUE};
    Key leaf;
    Branch(const wchar_t* parentName,const wchar_t* leafName):parentName(parentName),leafName(leafName){}
    ~Branch(){if(tx!=INVALID_HANDLE_VALUE)CloseHandle(tx);}
    DWORD begin(bool create){
        auto rc=open(software,HKEY_LOCAL_MACHINE,L"SOFTWARE");
        if(rc)return rc;
        tx=CreateTransaction(nullptr,nullptr,0,0,0,5000,nullptr);
        if(tx==INVALID_HANDLE_VALUE)return GetLastError();
        rc=acquire(parent,software.h,parentName,create);
        if(!rc)rc=acquire(leaf,parent.h,leafName,create);
        return rc==ERROR_FILE_NOT_FOUND && !create?ERROR_SUCCESS:rc;
    }
    DWORD commit(bool clean){
        if(clean){
            if(auto rc=prune(leaf,parent.h,leafName))return rc;
            if(auto rc=prune(parent,software.h,parentName))return rc;
        }
        return CommitTransaction(tx)?ERROR_SUCCESS:GetLastError();
    }
};
} // namespace gt_registry
