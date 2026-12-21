#import "GTTracking.h"
#import <Foundation/Foundation.h>
#import <IOKit/hid/IOHIDManager.h>
#import <QuartzCore/CAMediaTiming.h>
#include <mach/mach_time.h>
#include <pthread/qos.h>

#include "../../src/Imu.h"
#include "../../src/Calibration.h"
#include "../../src/GuardedBias.h"
#include "../../src/PoseTiming.h"
#include <cstring>

namespace {
using namespace DirectX;
using Clock = std::chrono::steady_clock;
#include "../../src/Fusion.inl"

constexpr auto streamTimeout=std::chrono::milliseconds(250);

// IOKit reports arrival in mach_absolute_time ticks. Only the delay is
// portable between that clock, steady_clock and Core Animation's clock.
std::chrono::nanoseconds deliveryDelay(uint64_t stamp, uint64_t now) {
    if (!stamp || stamp>=now) return {};
    static const double nsPerTick=[] {
        mach_timebase_info_data_t base{};
        mach_timebase_info(&base);
        return double(base.numer)/base.denom;
    }();
    const double ns=(now-stamp)*nsPerTick;
    if (!(ns<std::chrono::duration_cast<std::chrono::nanoseconds>(streamTimeout).count())) return {};
    return std::chrono::nanoseconds(static_cast<int64_t>(ns));
}

int number(IOHIDDeviceRef device, CFStringRef key) {
    auto value = IOHIDDeviceGetProperty(device, key);
    int n = 0;
    if (value && CFGetTypeID(value) == CFNumberGetTypeID())
        CFNumberGetValue((CFNumberRef)value, kCFNumberIntType, &n);
    return n;
}

// Prefer a device serial. Devices without one are identified by the USB
// location, as well as the interface, VID/PID and descriptor revision.
NSString *profileKey(IOHIDDeviceRef device, const GTHIDSample& info) {
    auto value = IOHIDDeviceGetProperty(device, CFSTR(kIOHIDSerialNumberKey));
    NSString *serial = value && CFGetTypeID(value) == CFStringGetTypeID() ? (__bridge NSString *)value : nil;
    int location = number(device, CFSTR(kIOHIDLocationIDKey));
    if (!serial.length && !location) return nil;
    NSString *identity = serial.length ? serial : [NSString stringWithFormat:@"port-%08x",location];
    return [NSString stringWithFormat:@"GTZ1-3941-AF50-%04x-%04x-%04x-%@",
            number(device, CFSTR(kIOHIDVersionNumberKey)),info.usagePage,info.usage,identity];
}

SensorProfile loadProfile(NSString *key) {
    static_assert(std::is_trivially_copyable_v<SensorProfile> && sizeof(SensorProfile)==22*sizeof(float));
    if (!key) return {};
    NSData *data = [NSUserDefaults.standardUserDefaults dataForKey:key];
    SensorProfile profile{};
    if (data.length == sizeof profile) [data getBytes:&profile length:sizeof profile];
    return profile.valid() ? profile : SensorProfile{};
}

// Windows always counts the leading report ID. IOKit omits it for
// unnumbered reports, but requires it in the buffer for numbered ones.
int commandReportID(IOHIDDeviceRef device) {
    const int size = number(device, CFSTR(kIOHIDMaxOutputReportSizeKey));
    if (size < 63 || size > 65) return -1;
    CFArrayRef elements = IOHIDDeviceCopyMatchingElements(device, nullptr, 0);
    int result = -1;
    if (elements) {
        for (CFIndex i=0; i<CFArrayGetCount(elements); ++i) {
            auto element = (IOHIDElementRef)CFArrayGetValueAtIndex(elements,i);
            if (IOHIDElementGetType(element) != kIOHIDElementTypeOutput) continue;
            auto reportID = IOHIDElementGetReportID(element);
            if (reportID == 0x66) { result = 0x66; break; }
            if (!reportID && size >= 64) result = 0;
        }
        CFRelease(elements);
    }
    return result;
}

bool sendCommand(IOHIDDeviceRef device, int reportID, uint8_t command) {
    if (reportID < 0) return false;
    uint8_t report[64]{0x66, command};
    return IOHIDDeviceSetReport(device, kIOHIDReportTypeOutput, reportID, report, sizeof report)
        == kIOReturnSuccess;
}
} // namespace

struct GTHID {
    std::mutex lifecycle, mutex;
    std::jthread worker;
    GTHIDSettings settings{};
    GTHIDSample info{};
    NSString *key = nil;
    SensorProfile profile{};
    TrackingOptions options{};
    Fusion filter;
    ImuSample sample;
    pose::Quaternion anchor=pose::identity, level=pose::identity;
    // As in the Windows camera, keep the last view across a HID outage.
    // reset() discards fusion and the old anchor, but not this display pose.
    pose::Quaternion lastRendered=pose::identity;
    bool pendingCenter=true, leveled=false;

    // These fields belong to the HID run loop, never to the render thread.
    bool removed=false, requested=false, initiallyOff=false;
    Clock::time_point window{}, lastValid{};
    unsigned count=0;

    GTHID() {
        settings.predictionMs=6;
        settings.stability=65;
        settings.responsive=settings.guardBias=settings.hold=true;
        settings.savedBias=settings.savedMount=true;
        apply();
    }

    void apply() {
        const auto old=options;
        static_cast<SensorProfile&>(options)=profile;
        options.reading=std::clamp(settings.reading,0,4);
        options.disableHold=!settings.hold;
        options.responsive=settings.responsive;
        options.guardBias=settings.guardBias;
        options.adaptivePrediction=settings.adaptivePrediction;
        options.refineBias=settings.refineBias;
        options.magnetic=settings.magnetic && profile.field.valid();
        options.savedBias=settings.savedBias && profile.valid();
        options.savedMount=settings.savedMount && profile.valid();
        if (old.savedMount!=options.savedMount) pendingCenter=true;
        if (old.magnetic!=options.magnetic || std::memcmp(&old.field,&options.field,sizeof options.field))
            filter.heading.reset();
    }

    bool calibrate(int action) {
        std::lock_guard lock(mutex);
        // These two commands persist the profile and are outside the shared wizard.
        constexpr int saveProfile = 7, clearProfile = 8;
        if (action==saveProfile || action==clearProfile) {
            if (!key || !info.connected) return false;
            if (action==saveProfile) {
                const auto& v=filter.wizard.view();
                if (!sample.liveGT() || v.step!=CalStep::Review || !v.draft.valid()) return false;
                profile=v.draft;
                NSData *data=[NSData dataWithBytes:&profile length:sizeof profile];
                [NSUserDefaults.standardUserDefaults setObject:data forKey:key];
            } else {
                [NSUserDefaults.standardUserDefaults removeObjectForKey:key];
                profile={};
            }
            settings.savedBias=settings.savedMount=true;
            settings.magnetic=false;
            apply();
            pendingCenter=true;
            action=int(CalAction::Cancel);
        }
        if (action<1 || action>int(CalAction::Skip) ||
            (action!=int(CalAction::Cancel) && !sample.liveGT())) return false;
        filter.wizard.command(static_cast<CalAction>(action),profile.field);
        return true;
    }

    pose::Quaternion rotation(bool forRender, Clock::time_point now=Clock::now()) const {
        if (pendingCenter) return pose::identity;
        PoseSample s=sample;
        if (forRender && settings.predictionMs>0) {
            // Fixed prediction already leads by sample.leadMs. Supply only
            // the rate for the shared zero-mean report phase correction.
            // Fusion stores the newest raw rate in previousRate after update.
            const float speed=s.speedDps;
            if (!settings.adaptivePrediction && !s.still && !sample.hold &&
                speed>9.f && sample.leadMs>0.f && sample.leadMs*speed<1350.f) {
                const auto v=filter.velocity;
                // Require both the current report and the slower 45ms mean to
                // agree with the fast estimate. Reject braking and reversals.
                if (simd_length_squared((filter.previousRate-v).xyz)<.01f*speed*speed &&
                    simd_length_squared((filter.slowVelocity-v).xyz)<.16f*speed*speed) {
                    s.leadVelocity={-v.x,-v.y,v.z};
                    s.predictionLeadMs=sample.leadMs;
                }
            }
            pose_timing::align(s,now);
        }
        pose::Calibration axes{settings.axisOrder,
            {settings.reverseYaw,settings.reversePitch,settings.reverseRoll}};
        return pose::relative({s.x,s.y,s.z,s.w},anchor,axes,level);
    }

    GTHIDSample snapshot() {
        std::lock_guard lock(mutex);
        auto s=info;
        s.tracking=sample.liveGT();
        s.calibrated=sample.biasCalibrated;
        s.shortAcquisition=!options.guardBias && !options.refineBias;
        s.still=sample.still;
        s.holding=sample.hold;
        s.magFresh=sample.magFresh;
        s.hasProfile=profile.valid();
        s.hasField=profile.field.valid();
        s.hz=sample.hz;
        const auto a=pose::angles(s.tracking ? rotation(false) : lastRendered);
        s.yaw=a.yaw; s.pitch=a.pitch; s.roll=a.roll;
        s.speedDps=sample.speedDps;
        s.magHz=sample.magHz;
        s.magCorrection=sample.magCorrection;
        s.magError=sample.magError;
        s.leadMs=sample.leadMs;
        s.fusionUs=sample.fusionUs;
        s.magRaw=XMLoadFloat3(&sample.magRaw).xyz;
        s.magStatus=int(sample.magState);
        const auto& v=filter.wizard.view();
        const auto& visible=v.step==CalStep::Idle?profile:v.draft;
        s.bias=XMLoadFloat3(&visible.gyroBias).xyz;
        s.step=int(v.step);
        s.quality=visible.quality;
        s.noise=visible.noise;
        s.fieldQuality=visible.field.quality;
        s.progress=v.progress; s.angle=v.angle; s.seconds=v.seconds;
        return s;
    }

    void reset(int state) {
        const auto previous=info;
        info={};
        info.generation=previous.generation;
        info.packets=previous.packets;
        info.modeEvents=previous.modeEvents;
        info.state=state;
        sample={};
        filter={};
        pendingCenter=true;
        profile={};
        key=nil;
        apply();
    }

    void frame(const uint8_t *data, uint64_t stamp=0) {
        const auto now=Clock::now();
        const auto receivedAt=CACurrentMediaTime();
        const auto delay=deliveryDelay(stamp,mach_absolute_time());
        std::lock_guard lock(mutex);
        if (data[1]==0xC8) {
            if (data[8]==0x00) {
                info.model=data[21];
                int year=data[36]+256*data[37];
                if (year>=20 && year<100) year+=2000;
                if (year>=2020 && year<=2099 && data[38]>=1 && data[38]<=12 && data[39]>=1 && data[39]<=31) {
                    info.year=year; info.month=data[38]; info.day=data[39];
                }
                initiallyOff=!sample.tracking && !requested && data[22]==0;
            } else if (data[8]==0x08) {
                ++info.modeEvents; // A notification cannot identify Follow/Pinned/Steady.
            }
            return;
        }
        if (data[1]!=0x65 || !filter.update(data,now,sample,settings.predictionMs,settings.stability,options))
            return;
        sample.fusionUs=std::chrono::duration<float,std::micro>(Clock::now()-now).count();
        if (!sample.tracking) {
            ++info.generation;
            window=now;
            count=0;
        }
        sample.gt=sample.tracking=sample.connected=true;
        // Delivery jitter affects the age of the displayed sample, not the
        // integration interval, watchdog, or fusion execution time.
        lastValid=now;
        sample.lastTick=std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count();
        const auto arrival=now-delay;
        const auto mediaArrival=receivedAt-std::chrono::duration<double>(delay).count();
        const bool valid=arrival>sample.receivedAt && mediaArrival>info.receivedAt;
        sample.receivedAt=valid ? arrival : now;
        info.receivedAt=valid ? mediaArrival : receivedAt;
        ++info.packets;
        ++count;
        const double seconds=std::chrono::duration<double>(now-window).count();
        if (seconds>=.75) {
            sample.hz=count/seconds;
            window=now;
            count=0;
        }
        // The anchor never includes prediction. Gravity and mount transforms
        // remain constant across turns, just as in the Windows Camera.
        if (pendingCenter) {
            anchor=sample.measured;
            level=pose::identity;
            pendingCenter=leveled=false;
        }
        if (!leveled && (sample.mounted || sample.worldUp.x || sample.worldUp.y || sample.worldUp.z)) {
            level=sample.mounted?sample.mount:pose::leveling(anchor,sample.worldUp);
            leveled=true;
        }
    }

    static void report(void *context, IOReturn result, void *, IOHIDReportType type,
                       uint32_t reportID, uint8_t *data, CFIndex length, uint64_t stamp) {
        if (result!=kIOReturnSuccess || type!=kIOHIDReportTypeInput) return;
        auto& reader=*static_cast<GTHID *>(context);
        if (length==63 && reportID==0x99) {
            uint8_t expanded[64]{0x99};
            std::memcpy(expanded+1,data,63);
            reader.frame(expanded,stamp);
        } else if (length==64 || length==65) {
            const auto *payload=data+length-64;
            if (payload[0]==0x99) reader.frame(payload,stamp);
        }
    }

    bool listen(IOHIDDeviceRef device, std::stop_token stop) {
        int page=number(device,CFSTR(kIOHIDPrimaryUsagePageKey));
        int size=number(device,CFSTR(kIOHIDMaxInputReportSizeKey));
        bool numbered=false;
        if (size==63) {
            CFArrayRef elements=IOHIDDeviceCopyMatchingElements(device,nullptr,0);
            if (elements) {
                for (CFIndex i=0; i<CFArrayGetCount(elements); ++i) {
                    auto e=(IOHIDElementRef)CFArrayGetValueAtIndex(elements,i);
                    if (IOHIDElementGetReportID(e)==0x99 &&
                        IOHIDElementGetType(e)<=kIOHIDElementTypeInput_ScanCodes) { numbered=true;break; }
                }
                CFRelease(elements);
            }
        }
        if (page<0xFF00 || (size!=64 && size!=65 && !numbered)) {
            std::lock_guard lock(mutex);
            if (!info.state) info.state=5;
            return false;
        }
        if (IOHIDDeviceOpen(device,kIOHIDOptionsTypeNone)!=kIOReturnSuccess) {
            std::lock_guard lock(mutex);
            info.state=4;
            return false;
        }
        {
            std::lock_guard lock(mutex);
            reset(1);
            info.connected=true;
            info.usagePage=page;
            info.usage=number(device,CFSTR(kIOHIDPrimaryUsageKey));
            info.size=size;
            key=profileKey(device,info);
            profile=loadProfile(key);
            apply();
        }

        removed=requested=initiallyOff=false;
        const auto mode=kCFRunLoopDefaultMode;
        auto loop=CFRunLoopGetCurrent();
        uint8_t buffer[65]{};
        IOHIDDeviceRegisterRemovalCallback(device,[](void *context,IOReturn,void *) {
            static_cast<GTHID *>(context)->removed=true;
            CFRunLoopStop(CFRunLoopGetCurrent());
        },this);
        IOHIDDeviceRegisterInputReportWithTimeStampCallback(device,buffer,sizeof buffer,report,this);
        IOHIDDeviceScheduleWithRunLoop(device,loop,mode);
        const int outputID=commandReportID(device);
        lastValid=Clock::now();
        sendCommand(device,outputID,0x00);
        bool owned=false;
        while (!stop.stop_requested() && !removed) {
            @autoreleasepool {
                if (CFRunLoopRunInMode(mode,.05,false)==kCFRunLoopRunFinished) break;
            }
            if (removed || stop.stop_requested()) break;
            const auto gap=Clock::now()-lastValid;
            if (gap<streamTimeout) continue;
            if (sample.tracking || gap>std::chrono::milliseconds(1500)) break;
            if (!requested) {
                requested=true;
                owned=sendCommand(device,outputID,0x01) && initiallyOff;
            }
        }
        // Stop only a stream that was explicitly reported as off at arrival.
        if (owned && !removed) sendCommand(device,outputID,0x02);
        IOHIDDeviceUnscheduleFromRunLoop(device,loop,mode);
        IOHIDDeviceRegisterInputReportWithTimeStampCallback(device,buffer,sizeof buffer,nullptr,nullptr);
        IOHIDDeviceRegisterRemovalCallback(device,nullptr,nullptr);
        IOHIDDeviceClose(device,kIOHIDOptionsTypeNone);
        std::lock_guard lock(mutex);
        const bool active=sample.tracking;
        reset(active?2:3);
        return active;
    }

    void run(std::stop_token stop) {
        // The render queue needs fresh reports within one 2ms sample period.
        // This thread sleeps in the HID run loop between reports.
        pthread_set_qos_class_self_np(QOS_CLASS_USER_INTERACTIVE,0);
        @autoreleasepool {
            auto manager=IOHIDManagerCreate(kCFAllocatorDefault,kIOHIDManagerOptionIndependentDevices);
            if (!manager) {
                std::lock_guard lock(mutex);
                info.state=4;
                return;
            }
            NSDictionary *match=@{@kIOHIDVendorIDKey:@0x3941,@kIOHIDProductIDKey:@0xAF50};
            IOHIDManagerSetDeviceMatching(manager,(__bridge CFDictionaryRef)match);
            auto loop=CFRunLoopGetCurrent();
            IOHIDManagerScheduleWithRunLoop(manager,loop,kCFRunLoopDefaultMode);
            bool opened=false;
            while (!stop.stop_requested()) {
                @autoreleasepool {
                    if (!opened) opened=IOHIDManagerOpen(manager,kIOHIDOptionsTypeNone)==kIOReturnSuccess;
                    if (!opened) {
                        { std::lock_guard lock(mutex); info.state=4; }
                        for (int i=0; i<15 && !stop.stop_requested(); ++i)
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                        continue;
                    }
                    NSSet *devices=CFBridgingRelease(IOHIDManagerCopyDevices(manager));
                    if (!devices.count) {
                        std::lock_guard lock(mutex);
                        info.state=0;
                    }
                    for (id candidate in devices) {
                        if (stop.stop_requested() || listen((__bridge IOHIDDeviceRef)candidate,stop)) break;
                    }
                    // Allow hot-plug notifications to update the next enumeration.
                    for (int i=0;i<8 && !stop.stop_requested();++i) {
                        auto status=CFRunLoopRunInMode(kCFRunLoopDefaultMode,.1,true);
                        if (status==kCFRunLoopRunHandledSource) break;
                        // No run-loop sources if the manager could not open.
                        if (status==kCFRunLoopRunFinished)
                            std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
                }
            }
            IOHIDManagerUnscheduleFromRunLoop(manager,loop,kCFRunLoopDefaultMode);
            IOHIDManagerClose(manager,kIOHIDOptionsTypeNone);
            CFRelease(manager);
        }
        std::lock_guard lock(mutex);
        reset(0);
    }
};

GTHID *GTHIDCreate() { return new GTHID; }
void GTHIDDestroy(GTHID *hid) { GTHIDStop(hid); delete hid; }
void GTHIDStart(GTHID *hid) {
    std::lock_guard lock(hid->lifecycle);
    if (!hid->worker.joinable())
        hid->worker=std::jthread([hid](std::stop_token stop){ hid->run(stop); });
}
void GTHIDStop(GTHID *hid) {
    std::lock_guard lock(hid->lifecycle);
    if (hid->worker.joinable()) {
        hid->worker.request_stop();
        hid->worker.join();
    }
}
void GTHIDRecenter(GTHID *hid) {
    std::lock_guard lock(hid->mutex);
    hid->pendingCenter=true;
}
void GTHIDConfigure(GTHID *hid, GTHIDSettings settings) {
    std::lock_guard lock(hid->mutex);
    hid->settings=settings;
    hid->apply();
}
bool GTHIDCalibrate(GTHID *hid, int32_t action) { return hid->calibrate(action); }
GTHIDPose GTHIDReadPose(GTHID *hid) {
    std::lock_guard lock(hid->mutex);
    const bool live=hid->sample.liveGT();
    if (live) hid->lastRendered=hid->rotation(true);
    return {DirectX::XMLoadFloat4(&hid->lastRendered),live?hid->info.receivedAt:0};
}
GTHIDSample GTHIDReadSample(GTHID *hid) { return hid->snapshot(); }
