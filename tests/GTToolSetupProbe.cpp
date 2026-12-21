// No administrator privileges or PnP changes. Mode tests use a private
// registry root for this process and never write the system's display modes.
#include "../src/GTToolSetup.h"
#include <cstdio>
#include <cassert>

// Exercise both ownership trees against the private root. Check a value
// without children separately: RegDeleteKey can silently delete such a key.
template<class Start,class Stop>
static DWORD checkCleanup(HKEY root,const wchar_t* parent,const wchar_t* child,Start start,Stop stop){
    using gt_modes::detail::Key;
    auto create=[&](const wchar_t* name){
        Key k;
        return RegCreateKeyExW(root,name,0,nullptr,0,KEY_ALL_ACCESS,nullptr,&k.h,nullptr);
    };
    auto contents=[&](const wchar_t* name,int keys,DWORD values=0){
        Key k;
        auto rc=RegOpenKeyExW(root,name,0,KEY_READ,&k.h);
        if(keys<0)return rc==ERROR_FILE_NOT_FOUND;
        DWORD children{},entries{};
        return !rc && !RegQueryInfoKeyW(k.h,nullptr,nullptr,nullptr,&children,nullptr,nullptr,
                                        &entries,nullptr,nullptr,nullptr,nullptr) &&
               children==DWORD(keys) && entries==values;
    };
    enum Case { fresh,parentOnly,bothExist,otherValue,otherChild };
    for(auto scenario:{fresh,parentOnly,bothExist,otherValue,otherChild}){
        DWORD rc{};
        if(scenario==parentOnly && (rc=create(parent)))return rc;
        if(scenario==bothExist && (rc=create(child)))return rc;
        if((rc=start()))return rc;
        DWORD user=42;
        const auto subkey=std::wstring(child)+L"\\ThirdParty";
        if(scenario==otherValue && (rc=RegSetKeyValueW(root,child,L"user",REG_DWORD,&user,sizeof user)))return rc;
        if(scenario==otherChild && (rc=create(subkey.c_str())))return rc;
        if((rc=stop()) || (rc=stop()))return rc;
        // No internal markers may remain on retained keys.
        bool ok=contents(parent,scenario==fresh?-1:scenario==parentOnly?0:1) &&
                contents(child,scenario==fresh || scenario==parentOnly?-1:scenario==otherChild?1:0,
                         scenario==otherValue?1:0);
        if(scenario==otherChild)ok &= contents(subkey.c_str(),0);
        if(scenario==otherValue){
            DWORD bytes=sizeof user;
            user=0;
            ok &= !RegGetValueW(root,child,L"user",RRF_RT_REG_DWORD,nullptr,&user,&bytes) && user==42;
        }
        if(!ok){
            wprintf(L"Unexpected registry contents under %ls in case %d\n",parent,int(scenario));
            return ERROR_INVALID_DATA;
        }
        if(scenario!=fresh && (rc=RegDeleteTreeW(root,parent)))return rc;
    }
    return 0;
}

static DWORD modeTest(){
    using namespace gt_modes;
    using namespace gt_modes::detail;
    wchar_t path[128]{};
    swprintf_s(path,LR"(Software\GT-Zone-ModeTest-%lu-%llu)",GetCurrentProcessId(),GetTickCount64());
    HKEY root{};
    DWORD created{};
    DWORD rc=RegCreateKeyExW(HKEY_CURRENT_USER,path,0,nullptr,0,KEY_ALL_ACCESS,nullptr,&root,&created);
    if(rc)return rc;
    if(created!=REG_CREATED_NEW_KEY){RegCloseKey(root);return ERROR_ALREADY_EXISTS;}
    struct Sandbox{
        HKEY root;
        const wchar_t* path;
        ~Sandbox(){
            RegOverridePredefKey(HKEY_LOCAL_MACHINE,nullptr);
            RegCloseKey(root);
            RegDeleteTreeW(HKEY_CURRENT_USER,path);
        }
    } sandbox{root,path};
    if((rc=RegOverridePredefKey(HKEY_LOCAL_MACHINE,root)))return rc;
    wchar_t service[]=L"test",modes[]=L"modes",a[]=L"3840x2160x120",b[]=L"2560x1440x90",
            c[]=L"1920x1080x120",d[]=L"3840x1440x120",sbs[]=L"3840x2160x60";
    LPWSTR args[]={service,modes,a,b,c,d};
    Key software;
    if((rc=RegCreateKeyExW(root,L"SOFTWARE",0,nullptr,0,KEY_ALL_ACCESS,nullptr,&software.h,nullptr)))return rc;
    // An interrupted write must not publish even an empty parent.
    {
        gt_registry::Branch transaction(L"Parsec",L"vdd");
        if((rc=transaction.begin(true)))return rc;
    }
    Key check;
    if(open(check,software.h,L"Parsec")!=ERROR_FILE_NOT_FOUND)return ERROR_INVALID_DATA;
    if((rc=checkCleanup(root,LR"(SOFTWARE\Parsec)",LR"(SOFTWARE\Parsec\vdd)",
                        [&]{return configure(3,args);},[]{return gt_modes::restore();})))return rc;
    if((rc=checkCleanup(root,LR"(SOFTWARE\GT-Zone)",gt_setup::key,
                        []{return gt_setup::saveOwner(gt_setup::Owner{});},[]{return gt_setup::forget();})))return rc;
    Key vdd;
    if((rc=RegCreateKeyExW(root,LR"(SOFTWARE\Parsec\vdd)",0,nullptr,0,KEY_ALL_ACCESS,nullptr,&vdd.h,nullptr)))return rc;
    DWORD user=42;
    if((rc=RegSetKeyValueW(vdd.h,L"0",L"user",REG_DWORD,&user,sizeof user)))return rc;
    if((rc=configure(6,args)))return rc;
    auto verify=[&](DWORD index,Mode expected){
        Key k;
        Mode mode{};
        bool ours{};
        return !open(k,vdd.h,names[index]) && !inspect(k.h,index,mode,ours) && ours && mode==expected;
    };
    if(!verify(1,{3840,2160,120}) || !verify(2,{2560,1440,90}) ||
       !verify(3,{1920,1080,120}) || !verify(4,{3840,1440,120}))return ERROR_INVALID_DATA;
    args[2]=d;
    if((rc=configure(3,args)))return rc;
    if(!verify(4,{3840,1440,120}))return ERROR_INVALID_DATA;
    args[2]=sbs;
    if((rc=configure(3,args)) || (rc=restore()))return rc;
    DWORD left{},bytes=sizeof user;
    user=0;
    if(RegQueryInfoKeyW(vdd.h,nullptr,nullptr,nullptr,&left,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr) ||
       left!=1 || RegGetValueW(vdd.h,L"0",L"user",RRF_RT_REG_DWORD,nullptr,&user,&bytes) || user!=42)
        return ERROR_INVALID_DATA;
    return 0;
}

int wmain(int argc,wchar_t** argv){
    using namespace gt_setup;
    winrt::init_apartment();
    assert(oemName(L"oem0.inf") && oemName(L"OEM1234.INF"));
    for(auto bad:{L"oem.inf",L"oem-7.inf",L"oem0.dll",L"..\\oem7.inf",L"other.inf"})
        assert(!oemName(bad));
    assert(failure(20)!=absent && failure(22)!=reboot && failure(0)!=ready);
    assert(hardware[std::size(hardware)-1]==0 && hardware[std::size(hardware)-2]==0);
    if(argc==2 && !wcscmp(argv[1],L"--inspect")){
        Adapter a;
        auto status=a.find();
        if(status==ready){
            auto name=a.property(DEVPKEY_Device_DriverInfPath);
            wchar_t store[MAX_PATH]{};
            auto known=storePath(name.c_str(),store);
            wprintf(L"%ls inf=%ls version=%ls compatible=%d idle=%d store=%ls\n",a.id,name.c_str(),
                a.property(DEVPKEY_Device_DriverVersion).c_str(),a.compatible(),a.responding(true),
                known?store:L"(unknown)");
            Owner owner{};
            auto read=readOwner(owner);
            wprintf(L"Ownership record=%ld match=%d staged=%u\n",read,!read && a.matches(owner),owner.staged);
            assert(!a.matches(Owner{}));
        }
        auto result=inspect();
        wprintf(L"Detection=%lu\n",result);
        return result;
    }
    if(auto error=modeTest()){
        wprintf(L"FAIL isolated mode test %lu\n",error);
        return error;
    }
    wprintf(L"PASS package names, hardware IDs, isolated 4-mode configuration, SBS reset, user slots and registry ownership cleanup\n");
    return 0;
}
