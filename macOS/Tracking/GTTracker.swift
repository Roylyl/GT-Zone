import Foundation
import simd

struct TrackingSettings: Codable, Equatable {
    var predictionMs = 6.0
    var stability = 65.0
    var reading = 0
    var axisOrder = 0
    var responsive = true
    var guardBias = true
    var hold = true
    var adaptivePrediction = false
    var refineBias = false
    var magnetic = false
    var savedBias = true
    var savedMount = true
    var reverseYaw = false
    var reversePitch = false
    var reverseRoll = false
}

// Raw values follow CalStep and CalAction in src/Tracking.h.
enum CalibrationStep: Int {
    case idle, bias, wear, neutral, nod, returnToCenter, review, field, retryField, failed
}

enum CalibrationAction: Int32 {
    case start = 1, cancel, wear, magnet, fit, skip, save, reset
}

struct TrackingSample {
    var connected = false, tracking = false, hasProfile = false, hasField = false
    var magFresh = false, magTracking = false, holding = false
    var device = "", interfaceName = "", status = "等待设备连接", magStatus = "无有效磁场数据"
    var packets = 0, modeEvents = 0, generation = 0
    var receivedAt = 0.0, hz = 0.0, yaw = 0.0, pitch = 0.0, roll = 0.0, speedDps = 0.0
    var magHz = 0.0, magCorrection = 0.0, magError = 0.0, leadMs = 0.0, fusionUs = 0.0
    var quality = 0.0, noise = 0.0, fieldQuality = 0.0, progress = 0.0, angle = 0.0, seconds = 0.0
    var magRaw = SIMD3<Float>.zero, bias = SIMD3<Float>.zero
    var step = CalibrationStep.idle

    init() {}

    fileprivate init(_ s: GTHIDSample) {
        connected = s.connected
        tracking = s.tracking
        hasProfile = s.hasProfile
        hasField = s.hasField
        holding = s.holding
        packets = Int(s.packets)
        modeEvents = Int(s.modeEvents)
        generation = Int(s.generation)
        receivedAt = s.receivedAt
        hz = s.hz
        yaw = Double(s.yaw)
        pitch = Double(s.pitch)
        roll = Double(s.roll)
        speedDps = Double(s.speedDps)
        magHz = Double(s.magHz)
        magCorrection = Double(s.magCorrection)
        magError = Double(s.magError)
        leadMs = Double(s.leadMs)
        fusionUs = Double(s.fusionUs)
        quality = Double(s.quality)
        noise = Double(s.noise)
        fieldQuality = Double(s.fieldQuality)
        progress = Double(s.progress)
        angle = Double(s.angle)
        seconds = Double(s.seconds)
        magRaw = s.magRaw
        bias = s.bias
        magFresh = s.magFresh
        magTracking = s.magFresh && s.magStatus == 4
        step = CalibrationStep(rawValue: Int(s.step)) ?? .idle

        if connected {
            let model = s.model == 0x40 ? "GT" : s.model == 0x41 ? "GT Max" : "GT系列"
            device = model + " 3941:AF50"
            if s.year > 0 {
                device += String(format: " · %04d-%02d-%02d", s.year, s.month, s.day)
            }
            interfaceName = String(format: "HID · %04X:%04X · %dB", s.usagePage, s.usage, s.size)
        }
        if tracking {
            if s.calibrated {
                status = s.still ? "静止跟踪中" : "姿态跟踪中"
            } else {
                status = s.shortAcquisition ? "跟踪中 · 请静止1秒" : "跟踪中 · 请静止3秒"
            }
        } else {
            switch s.state {
            case 1: status = "等待IMU数据"
            case 2: status = "姿态中断 · 正在重连"
            case 3: status = "未收到有效IMU帧 · 正在重试"
            case 4: status = "HID打开失败"
            case 5: status = "无匹配的传感器报告"
            default: break
            }
        }
        if magFresh {
            switch s.magStatus {
            case 1: magStatus = "无有效磁场数据"
            case 2: magStatus = "未校准"
            case 3: magStatus = "等待磁场稳定"
            case 4: magStatus = "修正中"
            case 5: magStatus = "磁场干扰，已回退六轴"
            default: magStatus = "关闭"
            }
        }
    }
}

// The reader owns a dedicated HID run loop. UI snapshots and the renderer's
// timestamped quaternion are independently sampled under the same lock.
final class GTTracker: @unchecked Sendable {
    private let hid = GTHIDCreate()!
    deinit { GTHIDDestroy(hid) }

    func start() { GTHIDStart(hid) }
    func stop() { GTHIDStop(hid) }
    func recenter() { GTHIDRecenter(hid) }
    func sample() -> TrackingSample { TrackingSample(GTHIDReadSample(hid)) }

    /// Right, up, forward are +X, +Y, +Z. Timestamp is in CACurrentMediaTime seconds.
    func pose() -> (rotation: simd_quatf, receivedAt: Double) {
        let p = GTHIDReadPose(hid)
        return (simd_quatf(vector: p.rotation), p.receivedAt)
    }

    func configure(_ s: TrackingSettings) {
        GTHIDConfigure(hid, GTHIDSettings(
            predictionMs: Int32(min(15, max(0, s.predictionMs.rounded()))),
            stability: Int32(min(100, max(0, s.stability.rounded()))),
            reading: Int32(clamping: s.reading), axisOrder: Int32(clamping: s.axisOrder),
            responsive: s.responsive, guardBias: s.guardBias, hold: s.hold,
            adaptivePrediction: s.adaptivePrediction, refineBias: s.refineBias,
            magnetic: s.magnetic, savedBias: s.savedBias, savedMount: s.savedMount,
            reverseYaw: s.reverseYaw, reversePitch: s.reversePitch, reverseRoll: s.reverseRoll
        ))
    }

    @discardableResult
    func calibrate(_ action: CalibrationAction) -> Bool {
        GTHIDCalibrate(hid, action.rawValue)
    }
}
