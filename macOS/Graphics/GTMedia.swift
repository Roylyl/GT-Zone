import AVFoundation
import CoreImage
import Metal
import os

enum GTMedia {
    static func file(_ ext: String) throws -> URL {
        let folder = try FileManager.default.url(for: .desktopDirectory, in: .userDomainMask,
                                                 appropriateFor: nil, create: true)
        let stamp = DateFormatter()
        stamp.locale = Locale(identifier: "en_US_POSIX")
        stamp.dateFormat = "yyyy-MM-dd HH.mm.ss.SSS"
        return folder.appendingPathComponent("GT-Zone \(stamp.string(from: Date())).\(ext)")
    }

    static let attributes: [String: Any] = [
        kCVPixelBufferMetalCompatibilityKey as String: true,
        kCVPixelBufferIOSurfacePropertiesKey as String: [:]
    ]

    static func screenshot(to url: URL, projection: GTProjection, eyes: GTEyes,
                           width: Int, height: Int) async throws {
        guard projection.world.withLock({ $0.ready }) else { throw GTGraphicsError("正在等待桌面画面") }
        var image: CVPixelBuffer?
        guard CVPixelBufferCreate(nil, width, height, kCVPixelFormatType_32BGRA,
                                  attributes as CFDictionary, &image) == kCVReturnSuccess, let image,
              let target = GTTexture(image, cache: projection.gpu.cache)
        else { throw GTGraphicsError("无法分配截图缓冲区") }
        let (command, _) = try projection.render(to: target.texture, eyes: eyes)
        command.commit()
        await command.completed()
        withExtendedLifetime(target) {}
        if let error = command.error { throw error }
        let context = CIContext(mtlDevice: projection.gpu.device)
        try context.writePNGRepresentation(of: CIImage(cvPixelBuffer: image), to: url, format: .BGRA8,
                                           colorSpace: CGColorSpace(name: CGColorSpace.sRGB)!)
    }
}

/// Capture the current head view straight into the encoder's IOSurfaces.
/// The independent clock also permits 90/120fps monocular video on 60Hz SBS.
final class GTMovie: @unchecked Sendable {
    struct State {
        var frames = 0, dropped = 0
        var seconds = 0.0
        var error: String?
    }

    let state = OSAllocatedUnfairLock(initialState: State())
    private let projection: GTProjection
    private let eyes: GTEyes
    private let fps: Int
    private let writer: AVAssetWriter
    private let video: AVAssetWriterInput
    private let audio: AVAssetWriterInput?
    private let adaptor: AVAssetWriterInputPixelBufferAdaptor
    private let queue = DispatchQueue(label: "GT-Zone.movie", qos: .userInitiated)
    private let pending = DispatchGroup()
    private let poolLimit = [kCVPixelBufferPoolAllocationThresholdKey as String: 8] as CFDictionary
    private var timer: DispatchSourceTimer?
    private var startTime = CMTime.invalid
    private var nextFrame = 0
    private var inFlight = 0
    private let renderLimit: Int
    private var failed = false

    init(url: URL, projection: GTProjection, eyes: GTEyes, height: Int, fps: Int, audio: Bool) throws {
        self.projection = projection
        renderLimit = projection.world.withLock { $0.scene.prioritizeGT ? 1 : 3 }
        self.eyes = eyes
        let height = eyes == .both ? 1080 : height
        let width = eyes == .both ? 3840 : height * 16 / 9
        let rate = eyes == .both ? 60 : fps
        guard [1080, 1440, 2160].contains(height), [60, 90, 120].contains(rate) else {
            throw GTGraphicsError("不支持该录屏尺寸或帧率")
        }
        self.fps = rate
        writer = try AVAssetWriter(outputURL: url, fileType: .mp4)
        let settings: [String: Any] = [
            AVVideoCodecKey: AVVideoCodecType.h264, AVVideoWidthKey: width, AVVideoHeightKey: height,
            AVVideoCompressionPropertiesKey: [
                AVVideoAverageBitRateKey: min(120_000_000, width * height * rate / 6),
                AVVideoExpectedSourceFrameRateKey: rate,
                AVVideoAllowFrameReorderingKey: false,
                AVVideoProfileLevelKey: AVVideoProfileLevelH264HighAutoLevel
            ]
        ]
        video = AVAssetWriterInput(mediaType: .video, outputSettings: settings)
        video.expectsMediaDataInRealTime = true
        var attributes = GTMedia.attributes
        attributes[kCVPixelBufferPixelFormatTypeKey as String] = kCVPixelFormatType_32BGRA
        attributes[kCVPixelBufferWidthKey as String] = width
        attributes[kCVPixelBufferHeightKey as String] = height
        adaptor = AVAssetWriterInputPixelBufferAdaptor(assetWriterInput: video, sourcePixelBufferAttributes: attributes)
        guard writer.canAdd(video) else { throw GTGraphicsError("无法配置H.264编码器") }
        writer.add(video)
        if audio {
            let track = AVAssetWriterInput(mediaType: .audio, outputSettings: [
                AVFormatIDKey: kAudioFormatMPEG4AAC, AVSampleRateKey: 48000,
                AVNumberOfChannelsKey: 2, AVEncoderBitRateKey: 192000
            ])
            track.expectsMediaDataInRealTime = true
            guard writer.canAdd(track) else { throw GTGraphicsError("无法配置AAC编码器") }
            writer.add(track)
            self.audio = track
        } else {
            self.audio = nil
        }
    }

    func start() throws {
        guard projection.world.withLock({ $0.ready }) else { throw GTGraphicsError("正在等待桌面画面") }
        guard writer.startWriting() else { throw writer.error ?? GTGraphicsError("无法创建录屏文件") }
        startTime = CMClockGetTime(CMClockGetHostTimeClock())
        writer.startSession(atSourceTime: startTime)
        let timer = DispatchSource.makeTimerSource(queue: queue)
        timer.setEventHandler { [weak self] in
            autoreleasepool { self?.draw() }
        }
        timer.schedule(deadline: .now(), repeating: .nanoseconds(Int(1e9) / fps), leeway: .microseconds(200))
        self.timer = timer
        timer.resume()
    }

    // ScreenCaptureKit audio timestamps and video ticks share the host clock.
    func appendAudio(_ sample: CMSampleBuffer) {
        queue.async { [weak self] in
            guard let self, self.timer != nil, !self.failed, let audio = self.audio,
                  audio.isReadyForMoreMediaData, sample.presentationTimeStamp >= self.startTime else { return }
            if !audio.append(sample) { self.fail(self.writer.error ?? GTGraphicsError("写入系统声音失败")) }
        }
    }

    private func fail(_ error: Error) {
        guard !failed else { return }
        failed = true
        timer?.cancel()
        state.withLock { $0.error = error.localizedDescription }
    }

    private func draw() {
        guard !failed, timer != nil else { return }
        if let error = writer.error { fail(error); return }
        let elapsed = CMClockGetTime(CMClockGetHostTimeClock()) - startTime
        let index = Int((elapsed.seconds * Double(fps)).rounded())
        guard index >= nextFrame else { return }
        let skipped = index - nextFrame
        nextFrame = index + 1
        state.withLock {
            $0.dropped += skipped
            $0.seconds = elapsed.seconds
        }
        var image: CVPixelBuffer?
        guard inFlight < renderLimit, video.isReadyForMoreMediaData, let pool = adaptor.pixelBufferPool,
              CVPixelBufferPoolCreatePixelBufferWithAuxAttributes(nil, pool, poolLimit, &image) == kCVReturnSuccess,
              let image, let target = GTTexture(image, cache: projection.gpu.cache)
        else { state.withLock { $0.dropped += 1 }; return }
        do {
            let (command, _) = try projection.render(to: target.texture, eyes: eyes)
            let time = startTime + CMTime(value: CMTimeValue(index), timescale: CMTimeScale(fps))
            pending.enter()
            inFlight += 1
            command.addCompletedHandler { [self] buffer in
                queue.async { [self] in
                    defer {
                        inFlight -= 1
                        pending.leave()
                    }
                    if let error = buffer.error { fail(error); return }
                    guard !failed, video.isReadyForMoreMediaData else {
                        state.withLock { $0.dropped += 1 }
                        return
                    }
                    if adaptor.append(target.buffer, withPresentationTime: time) {
                        state.withLock { $0.frames += 1 }
                    } else {
                        fail(writer.error ?? GTGraphicsError("视频编码失败"))
                    }
                }
            }
            command.commit()
        } catch { fail(error) }
    }

    func finish() async throws -> URL {
        try await withCheckedThrowingContinuation { continuation in
            queue.async { [self] in
                timer?.cancel()
                timer = nil
                // Drain GPU work before closing either track or recycling any display.
                pending.notify(queue: queue) { [self] in
                    if let message = state.withLock({ $0.error }) {
                        writer.cancelWriting()
                        continuation.resume(throwing: GTGraphicsError(message))
                        return
                    }
                    guard state.withLock({ $0.frames > 0 }) else {
                        writer.cancelWriting()
                        continuation.resume(throwing: GTGraphicsError("没有可保存的录屏画面"))
                        return
                    }
                    video.markAsFinished()
                    audio?.markAsFinished()
                    writer.finishWriting { [writer] in
                        if writer.status == .completed {
                            continuation.resume(returning: writer.outputURL)
                        } else {
                            continuation.resume(throwing: writer.error ?? GTGraphicsError("无法保存录屏"))
                        }
                    }
                }
            }
        }
    }
}
