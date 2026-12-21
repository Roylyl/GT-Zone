// From the repository root:
// clang++ -O2 -std=c++20 -fobjc-arc -mmacosx-version-min=14 -ImacOS/Tracking macOS/Tests/TrackingProbe.mm -framework IOKit -framework Foundation -framework QuartzCore -o /tmp/GTTrackingProbe && /tmp/GTTrackingProbe
// No device discovery, HID writes, or preferences access. Feed the same input
// callback used by the app. The 500Hz device tick advances independently of
// the host clock so these checks do not need a live pair of glasses.
#include "../Tracking/GTTracking.mm"
#include <cassert>
#include <cstdio>

static void checkArrivalTimes() {
    GTHID h;
    uint8_t report[64]{0x99,0x65};
    const float gravity=9.81f;
    std::memcpy(report+8,&gravity,sizeof gravity);
    auto feed=[&](uint64_t stamp) {
        GTHID::report(&h,kIOReturnSuccess,nullptr,kIOHIDReportTypeInput,0x99,report,sizeof report,stamp);
    };
    mach_timebase_info_data_t base{};
    mach_timebase_info(&base);
    const uint64_t ms=1000000ull*base.denom/base.numer;
    const auto now=mach_absolute_time();
    feed(now-20*ms);
    assert(h.lastValid-h.sample.receivedAt>=std::chrono::milliseconds(19));
    assert(CACurrentMediaTime()-h.info.receivedAt>=.019);
    for (uint64_t invalid : {now-30*ms, uint64_t(0), uint64_t(UINT64_MAX), now-500*ms}) {
        const auto previous=h.info.receivedAt;
        feed(invalid);
        assert(h.sample.receivedAt==h.lastValid && h.info.receivedAt>=previous);
    }
}

int main() {
    checkArrivalTimes();
    GTHID hid;
    assert(!hid.snapshot().tracking);
    assert(!hid.calibrate(int(CalAction::Start)));
    hid.info.connected=true;
    uint32_t tick=0xfffffc00; // cross a device counter wrap
    const auto vertical=XMVector3Normalize(XMVectorSet(.05f,.93f,.37f,0));
    const auto accel=vertical*9.81f;
    const auto bias=XMVectorSet(.05f,-.21f,-.12f,0);
    auto turn=[&](float speed, int frames) {
        const auto gyro=bias-vertical*speed;
        uint8_t bytes[65]{0,0x99,0x65};
        float values[]={accel.x,accel.y,accel.z,gyro.x,gyro.y,gyro.z};
        std::memcpy(bytes+5,values,sizeof values);
        for(int i=0;i<frames;++i) {
            tick+=20;
            std::memcpy(bytes+41,&tick,sizeof tick);
            const int offset=i%3; // leading zero, complete, and separated ID
            GTHID::report(&hid,kIOReturnSuccess,nullptr,kIOHIDReportTypeInput,
                          0x99,bytes+offset,sizeof bytes-offset,0);
        }
        return hid.snapshot();
    };
    const auto still=turn(0,1501);
    assert(still.packets==1501 && still.tracking && still.calibrated && still.still);
    assert(still.generation==1 && still.receivedAt>0);
    GTHIDRecenter(&hid);
    turn(0,5);
    auto check=[&](float yaw) {
        const auto a=turn(0,110);
        std::printf("yaw %.4f, pitch %.4f, roll %.4f\n",a.yaw,a.pitch,a.roll);
        assert(std::abs(a.yaw-yaw)<.05f && std::abs(a.pitch)<.05f && std::abs(a.roll)<.05f);
        const auto p=GTHIDReadPose(&hid);
        assert(p.receivedAt==a.receivedAt);
        pose::Quaternion q;
        XMStoreFloat4(&q,p.rotation);
        assert(std::abs(pose::angles(q).yaw-yaw)<.05f);
    };
    turn(100,200);
    // A 500Hz report sweeps +/-1ms around the existing 6ms lead.
    auto phaseYaw=[&](int ms) {
        return pose::angles(hid.rotation(true,hid.sample.receivedAt+std::chrono::milliseconds(ms))).yaw;
    };
    const auto centerYaw=pose::angles(hid.rotation(false)).yaw;
    assert(std::abs(centerYaw-40.6f)<.05f);
    assert(std::abs(phaseYaw(0)-centerYaw+.1f)<.002f);
    assert(std::abs(phaseYaw(1)-centerYaw)<.002f);
    assert(std::abs(phaseYaw(2)-centerYaw-.1f)<.002f);
    assert(std::abs(phaseYaw(4)-centerYaw)<.002f);
    assert(hid.sample.predictionLeadMs==0); // Never feed display alignment back to fusion.
    auto noAlignment=[&] { assert(std::abs(phaseYaw(0)-phaseYaw(2))<.0001f); };
    check(40);
    noAlignment();
    auto cfg=hid.settings;
    cfg.reverseYaw=true;
    GTHIDConfigure(&hid,cfg);
    check(-40);
    turn(-100,400);
    check(40);
    turn(100,80);
    turn(150,1); noAlignment();
    turn(-100,1); noAlignment();
    turn(0,1); noAlignment();
    cfg.predictionMs=0;
    GTHIDConfigure(&hid,cfg);
    turn(100,80); noAlignment();
    cfg.predictionMs=6;
    GTHIDConfigure(&hid,cfg);
    turn(0,110);
    GTHIDRecenter(&hid);
    check(0);

    assert(hid.calibrate(int(CalAction::Start)));
    assert(turn(0,1300).step==int(CalStep::Wear));
    assert(hid.calibrate(int(CalAction::Wear)));
    assert(turn(0,800).step==int(CalStep::Nod));
    const auto original=hid.snapshot();
    uint8_t bad[64]{0x99,0x65}; // no acceleration
    hid.frame(bad);
    assert(original.packets==hid.snapshot().packets);
    turn(100,80);
    const auto last=GTHIDReadPose(&hid);
    assert(last.receivedAt>0 && std::abs(last.rotation.y)>.1f);
    auto frozen=[&] {
        const auto held=GTHIDReadPose(&hid);
        assert(held.receivedAt==0 && simd_length_squared(held.rotation-last.rotation)==0);
    };
    hid.sample.receivedAt-=std::chrono::seconds(1);
    frozen();
    hid.reset(2);
    frozen();
    assert(!hid.snapshot().tracking && hid.snapshot().step==int(CalStep::Idle));
    hid.info.connected=true;
    const auto fresh=turn(0,1);
    assert(fresh.generation==2 && std::abs(fresh.yaw)<.001f);
    assert(std::abs(GTHIDReadPose(&hid).rotation.y)<.001f);
    // The previous session’s learned gyro bias is intentionally discarded.
    assert(!fresh.calibrated && turn(0,1500).calibrated);
    GTHIDRecenter(&hid);
    check(0);
    std::puts("PASS GT HID timestamps, framing, bias, leveling, phase alignment, turns, axis reversal, recenter, calibration and reconnect");
}
