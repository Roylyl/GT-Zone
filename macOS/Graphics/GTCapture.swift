import Metal
import QuartzCore
import ScreenCaptureKit
import os

struct GTGraphicsStats {
    var fps = 0.0, presentedFPS = -1.0, mirrorFPS = 0.0, seconds = 0.0
    var captureFPS: [Double] = []
    var stalls = 0, skipped = 0, dropped = 0, frames = 0
    var recording = false
    var latencies = Array(repeating: "—", count: 8)
    var captureLimit: Int?
    var error: String?
}

/// Limit the rate of new desktop textures, never the display or HID rate.
/// One missed refresh sheds preview work immediately. Only sustained
/// pressure changes the SCStreams, with a longer recovery to avoid flapping.
struct GTCaptureBudget {
    private var busy = 0, stable = 0
    private(set) var limit: Int?

    mutating func update(fps: Double, presented: Double, target: Double, stallsPerSecond: Double) {
        let rate = presented > 0 ? min(fps, presented) : fps
        if rate < target * 0.94 || stallsPerSecond > target * 0.035 {
            busy += 1
            stable = 0
            if busy >= 2 {
                limit = target > 60 && limit == nil ? 60 : 30
                busy = 0
            }
        } else if rate >= target * 0.97 && stallsPerSecond <= target * 0.02 {
            busy = 0
            stable += 1
            if stable >= 8 {
                limit = target > 60 && limit == 30 ? 60 : nil
                stable = 0
            }
        } else {
            busy = 0
            stable = 0
        }
    }
}

/// Count new frames independently of display submissions. Static desktops can
/// legitimately have zero source FPS while the user continues to turn.
final class GTMetrics {
    private struct Window {
        var stats = GTGraphicsStats()
        var start = CACurrentMediaTime()
        var previous = 0.0, desktop = 0.0, resumePreview = 0.0
        var counters = Array(repeating: 0, count: 7)
        var timing = Array(repeating: [Double](), count: 8)
        var priorStalls = 0
        var budget = GTCaptureBudget()

        mutating func record(_ index: Int, _ value: Double) {
            if value > 0 && timing[index].count < 360 { timing[index].append(value * 1000) }
        }
    }

    private let snapshot = OSAllocatedUnfairLock(initialState: Window())
    private let interval: Double
    private let count: Int

    init(hz: Int, count: Int) {
        self.interval = 1 / Double(max(1, hz))
        self.count = count
    }

    func captured(_ index: Int) { snapshot.withLock { $0.counters[index] += 1 } }
    func presented(at time: Double, receivedAt: Double) {
        snapshot.withLock {
            $0.counters[5] += 1
            if receivedAt > 0 { $0.record(7, time - receivedAt) }
        }
    }
    func mirrored() { snapshot.withLock { $0.counters[6] += 1 } }
    var previewAllowed: Bool { snapshot.withLock { CACurrentMediaTime() >= $0.resumePreview } }
    func skipped(_ count: Int = 1) {
        snapshot.withLock {
            $0.stats.skipped += count
            $0.resumePreview = CACurrentMediaTime() + 0.1
        }
    }

    func submitted(_ timing: GTProjection.Timing, wait: Double, before: Double, after: Double) {
        snapshot.withLock { window in
            window.counters[4] += 1
            let delta = before - window.previous
            if window.previous > 0 && delta > 1.5 * interval {
                window.stats.stalls += 1
                window.resumePreview = after + 0.1
            }
            let source = timing.desktop > window.desktop ? before - timing.desktop : 0
            if timing.receivedAt > 0 { window.record(0, before - timing.receivedAt) }
            window.record(1, source)
            if timing.cursor > 0 { window.record(2, before - timing.cursor) }
            window.record(3, after - before)
            if window.previous > 0 { window.record(4, delta) }
            window.record(5, wait)
            window.record(6, timing.collect)
            window.desktop = timing.desktop
            window.previous = before
        }
    }

    func read() -> GTGraphicsStats {
        let now = CACurrentMediaTime()
        let samples = snapshot.withLock { window -> [[Double]]? in
            let elapsed = now - window.start
            guard elapsed >= 1 else { return nil }
            let rates = window.counters.map { Double($0) / elapsed }
            window.stats.fps = rates[4]
            window.stats.presentedFPS = rates[5] > 0 ? rates[5] : -1
            window.stats.mirrorFPS = rates[6]
            window.stats.captureFPS = Array(rates.prefix(count))
            if window.previous > 0 {
                window.budget.update(fps: rates[4], presented: rates[5], target: 1 / interval,
                                     stallsPerSecond: Double(window.stats.stalls - window.priorStalls) / elapsed)
                window.stats.captureLimit = window.budget.limit
            }
            window.priorStalls = window.stats.stalls
            let samples = window.timing
            window.timing = Array(repeating: [], count: samples.count)
            window.counters = Array(repeating: 0, count: 7)
            window.start = now
            return samples
        }
        // Sorting and formatting on the console thread must not block render
        // submission, presentation callbacks, or ScreenCaptureKit producers.
        if let samples {
            let latencies = samples.map { series in
                guard !series.isEmpty else { return "—" }
                let sorted = series.sorted()
                return [50, 95, 99].map {
                    String(format: "%.2f", sorted[(sorted.count - 1) * $0 / 100])
                }.joined(separator: "/")
            }
            snapshot.withLock { $0.stats.latencies = latencies }
        }
        return snapshot.withLock { $0.stats }
    }
}

final class GTCapture: NSObject, SCStreamOutput, SCStreamDelegate {
    let movie = OSAllocatedUnfairLock<GTMovie?>(initialState: nil)
    private let index: Int
    let rate: Int
    private let gpu: GTGPU
    private let world: OSAllocatedUnfairLock<GTWorld>
    private let metrics: GTMetrics
    private let fail: (String) -> Void

    init(index: Int, rate: Int, gpu: GTGPU, world: OSAllocatedUnfairLock<GTWorld>,
         metrics: GTMetrics, fail: @escaping (String) -> Void) {
        self.index = index
        self.rate = rate
        self.gpu = gpu
        self.world = world
        self.metrics = metrics
        self.fail = fail
    }

    func configuration(audio: Bool, limit: Int? = nil) -> SCStreamConfiguration {
        let display = world.withLock { $0.displays[index] }
        let mode = CGDisplayCopyDisplayMode(display)
        let config = SCStreamConfiguration()
        config.width = mode?.pixelWidth ?? CGDisplayPixelsWide(display)
        config.height = mode?.pixelHeight ?? CGDisplayPixelsHigh(display)
        config.minimumFrameInterval = CMTime(value: 1, timescale: CMTimeScale(min(rate, limit ?? rate)))
        config.pixelFormat = kCVPixelFormatType_32BGRA
        config.colorSpaceName = CGColorSpace.sRGB
        config.queueDepth = 4
        config.showsCursor = world.withLock { !$0.scene.independentCursor }
        config.capturesAudio = index == 0 && audio
        config.sampleRate = 48000
        config.channelCount = 2
        return config
    }

    func makeStream(display: SCDisplay) throws -> SCStream {
        let filter = SCContentFilter(display: display, excludingWindows: [])
        let stream = SCStream(filter: filter, configuration: configuration(audio: false), delegate: self)
        let queue = DispatchQueue(label: "GT-Zone.capture.\(index)", qos: .userInitiated)
        try stream.addStreamOutput(self, type: .screen, sampleHandlerQueue: queue)
        if index == 0 { try stream.addStreamOutput(self, type: .audio, sampleHandlerQueue: queue) }
        return stream
    }

    func stream(_ stream: SCStream, didStopWithError error: Error) {
        fail(error.localizedDescription)
    }

    func stream(_ stream: SCStream, didOutputSampleBuffer sampleBuffer: CMSampleBuffer, of type: SCStreamOutputType) {
        guard sampleBuffer.isValid, sampleBuffer.dataReadiness == .ready else { return }
        if type == .audio {
            movie.withLock { $0 }?.appendAudio(sampleBuffer)
            return
        }
        guard type == .screen, let image = sampleBuffer.imageBuffer,
              let attachments = CMSampleBufferGetSampleAttachmentsArray(sampleBuffer, createIfNecessary: false)
                as? [[SCStreamFrameInfo: Any]],
              let status = attachments.first?[.status] as? Int,
              status == SCFrameStatus.complete.rawValue || status == SCFrameStatus.started.rawValue,
              let surface = GTTexture(image, cache: gpu.cache) else { return }
        world.withLock { $0.replace(surface, at: index) }
        metrics.captured(index)
    }
}
