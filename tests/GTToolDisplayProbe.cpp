// Explicit integration test: creates real extended displays then restores.
#include "Displays.h"
#include "Topology.h"
#include <cstdio>
#include <winrt/base.h>

int wmain(int argc,wchar_t** argv){
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc!=3)return 2;
    unsigned hz=_wtoi(argv[1]),count=_wtoi(argv[2]);
    if(!count || count>4)return 2;
    topology::Snapshot before;
    if(!before.read() || before.mirrored())return 3;
    for(auto& o:before.outputs)if(topology::isCherry(o.path))return 4;
    std::vector<DisplayRequest> modes={{3840,2160},{2560,1440},{1920,1080},{1920,1200}};
    modes.resize(count);
    for(unsigned i=0;i<count;i++)modes[i].hz=hz==120 && i==1?90:hz;
    if(count==4 && hz==120){modes[3].width=2200;modes[3].height=1280;}
    Displays displays;
    std::wstring error;
    bool ok=displays.create(modes,error);
    if(!ok)printf("create error: %s\n",winrt::to_string(error).c_str());
    topology::Snapshot during;
    if(during.read())for(auto& o:during.outputs)
        printf(" %s  %ld x %ld @%u\n",winrt::to_string(o.path).c_str(),o.rect.right-o.rect.left,o.rect.bottom-o.rect.top,o.hz);
    auto actual=displays.screens();
    ok &= actual.size()==count;
    if(ok)for(unsigned i=0;i<count;i++){
        printf(" %c %dx%d @%u\n",'A'+i,actual[i].width,actual[i].height,actual[i].hz);
        ok &= actual[i].width==modes[i].width && actual[i].height==modes[i].height && actual[i].hz==modes[i].hz;
    }
    displays.close();
    topology::Snapshot after;
    bool restored=after.read() && after.outputs.size()==before.outputs.size();
    for(const auto& a:before.outputs)restored &= std::any_of(after.outputs.begin(),after.outputs.end(),[&](const auto& b){
        return a.path==b.path && a.hz==b.hz && a.primary==b.primary && EqualRect(&a.rect,&b.rect);
    });
    printf("Restored=%d error=%s warning=%s\n",restored,winrt::to_string(displays.cleanupError()).c_str(),
            winrt::to_string(displays.cleanupWarning()).c_str());
    return ok && restored && displays.cleanupError().empty() && displays.cleanupWarning().empty()?0:1;
}
