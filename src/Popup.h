#pragma once
#include "Canvas.h"
#include <vector>

namespace theme {
// Keep Windows' popup keyboard navigation and accessibility data. Only the
// item surface is rendered here so explicit theme overrides apply to menus.
class Popup {
    struct Item { std::wstring text; float scale; };
    std::vector<Item> items;
    HMENU menu=CreatePopupMenu();
    HBRUSH brush=CreateSolidBrush(rgb(cardColor));
public:
    Popup(const std::vector<std::wstring>& options,int selected,int disabled,float scale) {
        MENUINFO info{sizeof(info)};
        info.fMask=MIM_BACKGROUND;
        info.hbrBack=brush;
        SetMenuInfo(menu,&info);
        items.reserve(options.size());
        for(int i=0;i<int(options.size());++i){
            items.push_back({i18n::tr(options[i]),scale});
            auto& item=items.back();
            AppendMenuW(menu,MF_STRING|(i==selected?MF_CHECKED:0)|(i==disabled?MF_GRAYED:0),i+1,item.text.c_str());
            MENUITEMINFOW mi{sizeof(mi)};
            mi.fMask=MIIM_FTYPE|MIIM_DATA;mi.fType=MFT_OWNERDRAW;
            mi.dwItemData=reinterpret_cast<ULONG_PTR>(&item);
            SetMenuItemInfoW(menu,i,TRUE,&mi);
        }
    }
    ~Popup(){DestroyMenu(menu);DeleteObject(brush);}
    int show(HWND owner,POINT point){
        return TrackPopupMenu(menu,TPM_LEFTALIGN|TPM_TOPALIGN|TPM_RIGHTBUTTON|TPM_RETURNCMD|TPM_NONOTIFY,
                              point.x,point.y,0,owner,nullptr);
    }
    static bool measure(MEASUREITEMSTRUCT* m){
        if(m->CtlType!=ODT_MENU || !m->itemData)return false;
        const auto& item=*reinterpret_cast<const Item*>(m->itemData);
        float width=0;
        for(auto ch:item.text)width+=ch<256?8.f:14.f;
        m->itemHeight=UINT(34*item.scale);
        m->itemWidth=UINT(std::max(118.f,width+32)*item.scale);
        return true;
    }
    static bool draw(DRAWITEMSTRUCT* d){
        if(d->CtlType!=ODT_MENU || !d->itemData)return false;
        auto& item=*reinterpret_cast<const Item*>(d->itemData);
        auto rc=d->rcItem;
        int state=SaveDC(d->hDC);
        SetViewportOrgEx(d->hDC,rc.left,rc.top,nullptr);
        Canvas c(d->hDC,item.scale);
        int w=int(ceilf((rc.right-rc.left)/item.scale));
        bool disabled=d->itemState&(ODS_GRAYED|ODS_DISABLED);
        bool selected=!disabled && (d->itemState&ODS_SELECTED);
        c.box(0,0,w,34,cardColor);
        if(selected)c.box(3,1,w-6,32,green,6);
        if(d->itemState&ODS_CHECKED)c.symbol(Canvas::Check,8,9,16,teal);
        c.label(30,0,w-39,34,item.text,14,disabled?dim:selected?teal:ink);
        RestoreDC(d->hDC,state);
        return true;
    }
};
}
