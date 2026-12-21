#pragma once
#include "Displays.h"
#include "Renderer.h"
#include <algorithm>
#include <cmath>
#include <climits>

namespace layout {
using std::vector;
inline RECT rect(const DisplayRequest& d){return {d.left,d.top,d.left+d.width,d.top+d.height};}
inline bool touching(RECT a,RECT b) {
    return ((a.right==b.left || b.right==a.left) && a.bottom>b.top && a.top<b.bottom)
        || ((a.bottom==b.top || b.bottom==a.top) && a.right>b.left && a.left<b.right);
}
inline bool valid(const vector<RECT>& fixed,const vector<DisplayRequest>& group){
    vector<RECT> occupied=fixed;
    for(auto& d:group){
        auto r=rect(d);
        for(auto a:occupied){RECT overlap;if(IntersectRect(&overlap,&a,&r))return false;}
        occupied.push_back(r);
    }
    occupied=fixed;
    bool placed[4]{};
    for(size_t pass=0;pass<group.size();++pass)for(size_t i=0;i<group.size();++i){
        if(placed[i])continue;
        auto r=rect(group[i]);
        if(std::any_of(occupied.begin(),occupied.end(),[&](RECT a){return touching(a,r);})){
            placed[i]=true;occupied.push_back(r);
        }
    }
    return occupied.size()==fixed.size()+group.size();
}
inline void automatic(const vector<RECT>& physical,vector<DisplayRequest>& group){
    auto occupied=physical;
    if(occupied.empty())occupied.push_back({0,0,1920,1080});
    for(auto& d:group){
        auto edge=[&](RECT a){switch(d.side){
            case DisplaySide::Left:return -a.left;case DisplaySide::Above:return -a.top;
            case DisplaySide::Below:return a.bottom;default:return a.right;}};
        auto a=*std::max_element(occupied.begin(),occupied.end(),[&](RECT a,RECT b){return edge(a)<edge(b);});
        d.left=d.side==DisplaySide::Right?a.right:d.side==DisplaySide::Left?a.left-d.width:a.left;
        d.top=d.side==DisplaySide::Below?a.bottom:d.side==DisplaySide::Above?a.top-d.height:a.top;
        d.positioned=true;occupied.push_back(rect(d));
    }
}
// Keep the fixed desktop stationary. Try the four edges of every other
// display, including aligned starts, ends and centres. Reject islands.
inline bool snap(const vector<RECT>& fixed,vector<DisplayRequest>& group,int index,int x,int y,int tolerance) {
    auto original=group[index], best=original;
    long long score=LLONG_MAX;
    auto& d=group[index];
    auto test=[&](int left,int top) {
        d.left=left;d.top=top;d.positioned=true;
        long long dx=x-left,dy=y-top;
        auto dist=dx*dx+dy*dy;
        if(dist<score && valid(fixed,group)){score=dist;best=d;}
    };
    auto align=[&](int pos,int lo,int hi,int n) {
        int out=std::clamp(pos,lo-n+1,hi-1),delta=tolerance;
        for(int ref:{lo,hi-n,(lo+hi-n)/2})if(abs(pos-ref)<delta){out=ref;delta=abs(pos-ref);}
        return out;
    };
    auto others=fixed;
    for(int i=0;i<(int)group.size();++i)if(i!=index)others.push_back(rect(group[i]));
    for(auto a:others){
        for(auto top:{align(y,a.top,a.bottom,d.height),int(a.top),int(a.bottom-d.height)}){
            test(a.left-d.width,top);test(a.right,top);
        }
        for(auto left:{align(x,a.left,a.right,d.width),int(a.left),int(a.right-d.width)}){
            test(left,a.top-d.height);test(left,a.bottom);
        }
    }
    d=best;
    return score!=LLONG_MAX && (best.left!=original.left || best.top!=original.top);
}
// Anchor A in front. Link each remaining plane to its nearest placed
// neighbour, using the angular half-widths rather than Windows pixel scales.
inline void sync(const vector<DisplayRequest>& group,Plane* p) {
    p[0].yaw=p[0].pitch=0;
    bool placed[4]={true};
    auto half=[&](int i,bool vertical) {
        const auto& d=group[i];
        const float arc=p[i].arcRadians();
        if(!vertical && arc>0.f){
            const float r=p[i].width/arc;
            const float s=sinf(arc*.25f);
            return 57.29578f*atan2f(r*sinf(arc*.5f),p[i].distance-2*r*s*s);
        }
        return 57.29578f*atanf(0.5f*p[i].width/p[i].distance*(vertical?float(d.height)/d.width:1.f));
    };
    for(int step=1;step<(int)group.size();++step){
        int a=0,b=0;float best=1e9f,dx=0,dy=0;
        for(int i=0;i<(int)group.size();++i)if(placed[i])
            for(int j=0;j<(int)group.size();++j)if(!placed[j]){
                auto l=rect(group[i]),r=rect(group[j]);
                float x=float(r.left+r.right-l.left-l.right)/(group[i].width+group[j].width);
                float y=float(l.top+l.bottom-r.top-r.bottom)/(group[i].height+group[j].height);
                float dist=x*x+y*y;
                if(dist<best){best=dist;a=i;b=j;dx=x;dy=y;}
            }
        float scale=std::max({fabsf(dx),fabsf(dy),1.f});
        p[b].yaw=std::remainder(p[a].yaw+(half(a,false)+half(b,false)+2)*dx/scale,360.f);
        p[b].pitch=std::clamp(p[a].pitch+(half(a,true)+half(b,true)+2)*dy/scale,-85.f,85.f);
        placed[b]=true;
    }
}
}
