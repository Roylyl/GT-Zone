#include "Imu.h"
#include "Pose.h"
#include "ImuTrace.h"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <fcntl.h>
#include <io.h>

#ifdef GT_ZONE_IMU_REPLAY
// Build this optional standalone probe without linking Imu.cpp separately.
#include "../src/Imu.cpp"
#include "Camera.h"
#include "ImuReplay.inl"

bool turns(const TrackingOptions& options={}) {
    // The GT can be pitched down at recenter. Generate a turn around gravity,
    // not around the Y axis of the tilted IMU. Exercise the full HID decoder.
    const auto vertical = XMVector3Normalize(XMVectorSet(.05f,.93f,.37f,0));
    const auto accel = XMVectorScale(vertical,9.81f);
    const auto bias = XMVectorSet(.05f,-.21f,-.12f,0);
    auto start = Clock::now();
    Fusion f;
    Camera camera;
    ImuSample s;
    s.tracking=true;
    s.generation=1;
    float maxRoll=0, maxPitch=0, maxReturn=0, maxHeading=0;
    unsigned n=0;
    // Both pipelines see three seconds at rest. The refined bias estimator
    // requires two complete quiet windows before a recenter is meaningful.
    constexpr unsigned restingSamples=1501;
    auto run=[&](float speed, int steps) {
        auto gyro=XMVectorSubtract(bias,XMVectorScale(vertical,speed));
        float values[]={XMVectorGetX(accel),XMVectorGetY(accel),XMVectorGetZ(accel),
                        XMVectorGetX(gyro),XMVectorGetY(gyro),XMVectorGetZ(gyro)};
        unsigned char frame[64]{0x99,0x65};
        std::memcpy(frame+4, values, sizeof(values));
        pose::Angles a{};
        for(int i=0;i<steps;++i,++n){
            unsigned tick=20*n;
            std::memcpy(frame+40,&tick,sizeof(tick));
            s.receivedAt=start+std::chrono::milliseconds(n*2);
            if(!f.update(frame,s.receivedAt,s,15,100,options))return pose::Angles{999,999,999};
            s.lastTick=GetTickCount64();
            a=pose::angles(camera.read(s));
            if(n>=restingSamples){
                maxRoll=std::max(maxRoll,fabsf(a.roll));
                maxPitch=std::max(maxPitch,fabsf(a.pitch));
            }
        }
        return a;
    };
    run(0,restingSamples);
    if(!s.biasCalibrated)return false;
    camera.recenter();
    run(0,5);
    for(int i=0;i<6;++i) {
        run(100,200);
        maxHeading=std::max(maxHeading,fabsf(run(0,110).yaw-40));
        run(-100,400);
        maxHeading=std::max(maxHeading,fabsf(run(0,110).yaw+40));
        run(100,200);
        maxReturn=std::max(maxReturn,fabsf(run(0,110).yaw));
    }
    run(100,125);
    camera.recenter();
    run(100,1);
    float afterPrediction=run(0,150).yaw;
    wprintf(L"6 cycles +/-40 deg | max roll %.4f pitch %.4f heading error %.4f return %.4f | moving recenter %.4f\n",
            maxRoll,maxPitch,maxHeading,maxReturn,afterPrediction);
    // New connection and a real clockwise head tilt must not be suppressed.
    ++s.generation;
    s.worldUp={0,1,0};
    s.measured=pose::identity;
    s.x=s.y=s.z=0;s.w=1;
    auto zero=pose::angles(camera.read(s));
    auto lean=pose::fromAngles({0,0,12});
    s.z=lean.z;s.w=lean.w;
    auto tilt=pose::angles(camera.read(s));
    auto flipped=pose::angles(camera.read(s,{0,{false,false,true}}));
    return maxRoll<.05f && maxPitch<.05f && maxHeading<.05f && maxReturn<.05f && fabsf(afterPrediction)<.05f &&
           fabsf(zero.yaw)<.001f && fabsf(tilt.roll-12)<.01f && fabsf(flipped.roll+12)<.01f;
}

int replay() {
    Fusion filtered, reference;
    ImuSample out, raw;
    float start = 0, slow = 0, lead = 0, endLead = 0, peak = 0;
    float low = 100, high = -100, rawLow = 100, rawHigh = -100;
    bool quiet = false;
    auto origin = Clock::now();
    for (unsigned i = 0; i <= 3100; ++i) {
        // Inject bias, a tremor, deliberate slow pan, then fast pan with braking.
        float rate = 0.f;
        if (i > 500 && i <= 1000) rate = 1.3f * sinf(2 * XM_PI * 12 * (i - 500) / 500.f);
        if (i > 1100 && i <= 2600) rate = 0.35f;
        if (i > 2700 && i <= 2900) rate = 100.f;
        if (i > 2900 && i <= 2940) rate = 100.f * (2940 - i) / 40.f;
        const float values[] = {0,9.81f,0,0.14f,-0.22f-rate,0.08f};
        unsigned char frame[64]{0x99,0x65};
        const unsigned tick = 0xfffff000u + 20u*i;
        std::memcpy(frame + 4, values, sizeof(values));
        std::memcpy(frame + 40, &tick, sizeof(tick));
        auto now = origin + std::chrono::milliseconds(i * 2);
        if (!filtered.update(frame, now, out, 6, 65) || !reference.update(frame, now, raw, 0, 0)) return 2;
        const float yaw = pose::angles({out.x,out.y,out.z,out.w}).yaw;
        const float baseline = pose::angles({raw.x,raw.y,raw.z,raw.w}).yaw;
        if (i >= 625 && i <= 1000) {
            low = std::min(low, yaw); high = std::max(high, yaw);
            rawLow = std::min(rawLow, baseline); rawHigh = std::max(rawHigh, baseline);
        }
        if (i == 1100) { quiet = out.biasCalibrated && out.still; start = yaw; }
        if (i == 2699) slow = yaw - start;
        if (i == 2890) lead = yaw - baseline;
        if (i >= 2900) peak = std::max(peak, yaw);
        if (i == 2940) endLead = yaw - baseline;
    }
    const float finalYaw = pose::angles({raw.x,raw.y,raw.z,raw.w}).yaw;
    wprintf(L"still %d | 12Hz jitter peak-to-peak %.4f -> %.4f deg | slow turn %.4f / 1.05 deg\n"
            L"100dps lead %.4f deg | residual on stop %.4f deg | overshoot %.4f deg\n",
            quiet, rawHigh - rawLow, high - low, slow, lead, endLead, peak - finalYaw);
    return quiet && high - low < (rawHigh - rawLow) * .65f && std::abs(slow - 1.05f) < 0.04f &&
           std::abs(lead - 0.6f) < 0.015f && std::abs(endLead) < 0.05f && peak - finalYaw < 0.05f ? 0 : 1;
}
#endif

int wmain(int argc, wchar_t** argv) {
    _setmode(_fileno(stdout), _O_U8TEXT);
#ifdef GT_ZONE_IMU_REPLAY
    if (argc > 1 && wcscmp(argv[1], L"--replay") == 0) {
        if(argc==3 || (argc==4&&!wcscmp(argv[3],L"--stationary")))return playback::fromFile(argv[2],argc==4);
        if(argc!=2)return 2;
        const bool legacy=replay()==0 && turns();
        wprintf(L"%ls legacy IMU regression\n",legacy?L"PASS":L"FAIL");
        const bool upgraded=turns(playback::study());
        wprintf(L"%ls updated recenter regression\n",upgraded?L"PASS":L"FAIL");
        return playback::suite()==0 && legacy && upgraded ? 0 : 1;
    }
#endif
    const bool record=argc>1 && wcscmp(argv[1],L"--record")==0;
    const bool reopen=!record && argc==3 && wcscmp(argv[2],L"--reopen")==0;
    int seconds=record?60:5;
    bool valid=record?(argc==3||argc==4):(argc<=2||reopen);
    if(valid && (record?argc==4:argc>1)) {
        const auto arg=argv[record?3:1];
        wchar_t* end=nullptr;
        seconds=wcstol(arg,&end,10);
        valid=end!=arg && !*end && seconds>=2 && seconds<=86400;
    }
    if(!valid){
        wprintf(L"ImuProbe [seconds [--reopen]] | --record new.gtim [seconds] | --replay [file.gtim [--stationary]]\n"
                L"Use --stationary only for known stationary recordings.\n");
        return 2;
    }
    trace::Writer capture;
    Imu reader;
    if(record) {
        if(!capture.create(argv[2])){
            wprintf(L"Cannot create a new recording. Use an unused, writable path.\n");
            return 2;
        }
        reader.setRawSink([&](const unsigned char* data,trace::Time t,unsigned generation){
            capture.push(data,t,generation);
        });
    }
    reader.start();
    unsigned generation = 0;
    bool continuous = true;
    for (int i = 1; i <= seconds; ++i) {
        Sleep(1000);
        if(record&&!capture.drain()){
            reader.stop();
            wprintf(L"Recording incomplete. Write failure or buffer overflow.\n");
            return 2;
        }
        auto s = reader.sample();
        const auto age = s.lastTick ? GetTickCount64() - s.lastTick : ~0ULL;
        if (i == 1 || s.generation != generation)
            wprintf(L"%ls | %ls\n", s.device.c_str(), s.interfaceName.c_str());
        pose::Quaternion q{s.x, s.y, s.z, s.w};
        auto a = pose::angles(q);
        wprintf(L"%3ds | %ls | #%u %llu packets %.1f Hz | age %llu ms | yaw %+.2f pitch %+.2f roll %+.2f"
                L" | %.2f dps still=%d | mag raw %.3f %.3f %.3f @ %.1f Hz\n",
                i,s.status.c_str(),s.generation,s.packets,s.hz,age,a.yaw,a.pitch,a.roll,s.speedDps,s.still,
                s.magRaw.x,s.magRaw.y,s.magRaw.z,s.magHz);
        fflush(stdout);
        if (i > 1) {
            auto norm = s.x*s.x + s.y*s.y + s.z*s.z + s.w*s.w;
            continuous &= s.tracking && s.hz > 0 && age < 200 && std::abs(norm - 1.f) < 0.001f &&
                          (!generation || generation == s.generation);
        }
        generation = s.generation;
    }
    reader.stop();
    if (record) {
        if(!capture.finish()){
            wprintf(L"Recording incomplete. No reports or write error.\n");
            return 2;
        }
        // Disconnections are valid test data. Generation boundaries are
        // carried by the file rather than treated as a recording failure.
        wprintf(L"Saved %llu GTIM reports to %ls\n",capture.count(),argv[2]);
        return 0;
    }
    if (reopen) {
        auto before = reader.sample();
        reader.start();
        Sleep(1700);
        auto after = reader.sample();
        reader.stop();
        wprintf(L"reopen #%u -> #%u | %llu new packets | %.1f Hz\n", before.generation,
                after.generation, after.packets - before.packets, after.hz);
        continuous &= !before.connected && !before.tracking && after.tracking &&
                      after.generation > before.generation && after.packets > before.packets;
    }
    return continuous ? 0 : 1;
}
