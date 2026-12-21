#pragma once
#include "GTToolRegistry.h"

namespace gt_modes {
namespace detail {
struct Mode {
    DWORD width{},height{},hz{};
    bool operator==(const Mode&) const = default;
    bool valid() const {
        return width>=320 && width<=8192 && height>=200 && height<=8192 &&
               (hz==60 || hz==90 || hz==120);
    }
};

// Only decimal digits and two literal separators. No signs, whitespace,
// numeric prefixes, suffixes or service-supplied registry names.
inline bool parse(const wchar_t* s,Mode& m) {
    auto decimal=[&](DWORD& n) {
        if(!s || *s<L'0' || *s>L'9')return false;
        n=0;
        do {
            n=n*10+DWORD(*s++-L'0');
            if(n>8192)return false;
        }while(*s>=L'0' && *s<=L'9');
        return true;
    };
    return decimal(m.width) && *s++==L'x' && decimal(m.height) &&
           *s++==L'x' && decimal(m.hz) && !*s && m.valid();
}

using gt_registry::Key;
using gt_registry::open;

// The marker belongs to the new slot, not to the service installation.
// Removing a slot also removes its provenance, even across app upgrades.
constexpr wchar_t marker[]=L"GT-Zone.CreatedMode.v1";
struct Stamp { DWORD slot; Mode mode; };
constexpr const wchar_t* names[]={L"0",L"1",L"2",L"3",L"4"};
struct Slot {
    Key key;
    Mode mode{};
    bool owned{};
};

inline DWORD inspect(HKEY key,DWORD index,Mode& m,bool& owned) {
    owned=false;
    m={};
    DWORD children{},values{};
    auto rc=RegQueryInfoKeyW(key,nullptr,nullptr,nullptr,&children,nullptr,nullptr,
                             &values,nullptr,nullptr,nullptr,nullptr);
    if(rc)return rc;
    auto read=[&](const wchar_t* name,DWORD type,void* out,DWORD length)->DWORD{
        DWORD actual{},size=length;
        auto status=RegQueryValueExW(key,name,nullptr,&actual,static_cast<BYTE*>(out),&size);
        if(status==ERROR_FILE_NOT_FOUND || status==ERROR_MORE_DATA)return ERROR_NOT_FOUND;
        if(status)return status;
        return actual==type && size==length?ERROR_SUCCESS:ERROR_NOT_FOUND;
    };
    // Partial modes, unknown types, added values and child keys all belong
    // to the user. A complete matching mode may still satisfy a request.
    Mode current{};
    DWORD err=read(L"width",REG_DWORD,&current.width,sizeof(DWORD));
    if(!err)err=read(L"height",REG_DWORD,&current.height,sizeof(DWORD));
    if(!err)err=read(L"hz",REG_DWORD,&current.hz,sizeof(DWORD));
    if(err)return err==ERROR_NOT_FOUND?ERROR_SUCCESS:err;
    if(!current.valid())return ERROR_SUCCESS;
    m=current;
    if(children || values!=4)return ERROR_SUCCESS;
    Stamp original{};
    err=read(marker,REG_BINARY,&original,sizeof(original));
    if(err)return err==ERROR_NOT_FOUND?ERROR_SUCCESS:err;
    owned=original.slot==index && original.mode==current;
    return ERROR_SUCCESS;
}

inline DWORD write(HKEY key,DWORD index,Mode m) {
    auto put=[&](const wchar_t* name,DWORD type,const void* value,DWORD bytes){
        return RegSetValueExW(key,name,0,type,static_cast<const BYTE*>(value),bytes);
    };
    const Stamp stamp{index,m};
    auto rc=put(L"width",REG_DWORD,&m.width,sizeof(DWORD));
    if(!rc)rc=put(L"height",REG_DWORD,&m.height,sizeof(DWORD));
    if(!rc)rc=put(L"hz",REG_DWORD,&m.hz,sizeof(DWORD));
    if(!rc)rc=put(marker,REG_BINARY,&stamp,sizeof(stamp));
    return rc;
}

inline DWORD apply(const Mode* modes,DWORD n) {
    gt_registry::Branch branch(L"Parsec",L"vdd");
    auto rc=branch.begin(n!=0);
    if(rc)return rc;
    auto& vdd=branch.leaf;
    if(!vdd.h)return branch.commit(true);

    Slot slots[5];
    Mode next[5]{};
    for(DWORD i=0;i<5;++i){
        auto& slot=slots[i];
        rc=open(slot.key,vdd.h,names[i],branch.tx);
        if(rc==ERROR_FILE_NOT_FOUND)continue;
        if(rc)return rc;
        rc=inspect(slot.key.h,i,slot.mode,slot.owned);
        if(rc)return rc;
    }
    // Prefer a user's exact match, then our previous slot. Reserve all
    // matches before allocating; a full registry must leave the old set intact.
    bool found[4]{};
    for(DWORD k=0;k<n;++k){
        for(DWORD i=0;i<5;++i)
            if(!slots[i].owned && slots[i].mode==modes[k])found[k]=true;
        for(DWORD i=0;i<5 && !found[k];++i)
            if(slots[i].owned && slots[i].mode==modes[k]){
                next[i]=modes[k];
                found[k]=true;
            }
    }
    for(DWORD k=0;k<n;++k){
        if(found[k])continue;
        DWORD i=0;
        while(i<5 && (next[i].width || (slots[i].key.h && !slots[i].owned)))++i;
        if(i==5)return ERROR_DISK_FULL;
        next[i]=modes[k];
    }

    // Slot updates and parent cleanup commit together. On failure, the
    // transaction also rolls back any keys just created for this request.
    constexpr REGSAM access=KEY_QUERY_VALUE|KEY_SET_VALUE|KEY_WOW64_64KEY;
    for(DWORD i=0;i<5;++i){
        auto& slot=slots[i];
        if(slot.key.h && !slot.owned)continue;
        if(next[i]==slot.mode)continue;
        Key change;
        if(!slot.key.h){
            DWORD disposition{};
            rc=RegCreateKeyTransactedW(vdd.h,names[i],0,nullptr,0,access,nullptr,
                                       &change.h,&disposition,branch.tx,nullptr);
            if(rc)return rc;
            if(disposition!=REG_CREATED_NEW_KEY)return ERROR_BUSY;
        }else{
            // Reopen the pinned, link-checked object, not a caller's path.
            rc=RegOpenKeyTransactedW(slot.key.h,L"",0,access,&change.h,branch.tx,nullptr);
            if(rc)return rc;
            Mode check{};
            bool owned{};
            rc=inspect(change.h,i,check,owned);
            if(rc)return rc;
            if(!owned || check!=slot.mode)return ERROR_BUSY;
        }
        if(next[i].width)rc=write(change.h,i,next[i]);
        else rc=RegDeleteKeyTransactedW(vdd.h,names[i],KEY_WOW64_64KEY,0,branch.tx,nullptr);
        if(rc)return rc;
    }
    for(auto& slot:slots)slot.key.close();
    return branch.commit(!n);
}
} // namespace detail

inline DWORD configure(DWORD count,LPWSTR* args) {
    if(count<3 || count>6 || !args || !args[0] || !*args[0] ||
       !args[1] || std::wcscmp(args[1],L"modes"))return ERROR_INVALID_PARAMETER;
    detail::Mode modes[4]{};
    DWORD n=0;
    for(DWORD i=2;i<count;++i){
        detail::Mode mode{};
        if(!detail::parse(args[i],mode))return ERROR_INVALID_PARAMETER;
        // The stock 60 Hz modes don't need a custom slot.
        if(mode.hz==60 && ((mode.width==1920 && mode.height==1080) ||
             (mode.width==2560 && mode.height==1440) || (mode.width==3840 && mode.height==2160)))continue;
        DWORD k=0;
        while(k<n && modes[k]!=mode)++k;
        if(k==n)modes[n++]=mode;
    }
    return detail::apply(modes,n);
}

inline DWORD restore(){return detail::apply(nullptr,0);}
} // namespace gt_modes
