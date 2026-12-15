#pragma once
#include <windows.h>
#include "Imu.h"
#include "Pose.h"

class Camera {
    std::mutex guard;
    unsigned generation{};
    pose::Quaternion anchor=pose::identity, level=pose::identity, last=pose::identity;
    std::chrono::steady_clock::time_point earliest{};
    bool pending=true, leveled=false, registered=false;
public:
    void recenter(){
        std::lock_guard lock(guard);
        earliest=std::chrono::steady_clock::now();
        pending=true;
        last=pose::identity;
    }
    pose::Quaternion read(const ImuSample& s,pose::Calibration c={},std::chrono::steady_clock::time_point* usedAt=nullptr){
        if(usedAt)*usedAt={};
        std::lock_guard lock(guard);
        // The UI and renderer may deliver snapshots in opposite order.
        if(!s.tracking || !s.lastTick || GetTickCount64()-s.lastTick>=350 || s.receivedAt<earliest)
            return last;
        earliest=s.receivedAt;
        if(usedAt)*usedAt=s.receivedAt;
        if(registered!=s.mounted || (registered && (level.x!=s.mount.x || level.y!=s.mount.y ||
            level.z!=s.mount.z || level.w!=s.mount.w))){
            registered=s.mounted;
            pending=true;
        }
        if(generation!=s.generation || pending) {
            anchor=s.measured; // Never bake a predicted turn into the reference.
            generation=s.generation;
            pending=leveled=false;
            level=pose::identity;
        }
        if(!leveled && (s.mounted || s.worldUp.x || s.worldUp.y || s.worldUp.z)) {
            level=s.mounted?s.mount:pose::leveling(anchor,s.worldUp);
            leveled=true;
        }
        last=pose::relative({s.x,s.y,s.z,s.w},anchor,c,level);
        return last;
    }
};
