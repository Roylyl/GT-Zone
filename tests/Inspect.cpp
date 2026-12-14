#include "Topology.h"
#include <cstdio>
int wmain() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    topology::Snapshot s;
    if (!s.read()) return 1;
    for (auto& o:s.outputs)
        wprintf(L"%ls %ls %ld,%ld %ldx%ld %uHz %ls %ls\n%ls\n",o.gdi.c_str(),o.friendly.c_str(),o.rect.left,o.rect.top,o.rect.right-o.rect.left,o.rect.bottom-o.rect.top,o.hz,o.primary?L"primary":L"",o.glasses?L"GT":L"",o.path.c_str());
    for (auto& p:s.paths)
        wprintf(L"source %u target %u modes %u %u\n",p.sourceInfo.id,p.targetInfo.id,p.sourceInfo.modeInfoIdx,p.targetInfo.modeInfoIdx);
    wprintf(L"mirrored: %d\n",s.mirrored());
}
