#if GT_GRAPHICS_PROBE
// swiftc -parse-as-library -DGT_GRAPHICS_PROBE macOS/Graphics/*.swift -o /tmp/gt-graphics && /tmp/gt-graphics
import AVFoundation
import ImageIO
import Metal
import os
import simd

func GTTranslate(_ text: String) -> String { text }

@main
enum GTGraphicsProbe {
    static func image(_ gpu: GTGPU, width: Int, height: Int) throws -> GTTexture {
        var buffer: CVPixelBuffer?
        guard CVPixelBufferCreate(nil, width, height, kCVPixelFormatType_32BGRA,
                                  GTMedia.attributes as CFDictionary, &buffer) == kCVReturnSuccess,
              let buffer, let texture = GTTexture(buffer, cache: gpu.cache) else {
            throw GTGraphicsError("测试纹理创建失败")
        }
        return texture
    }

    static func read(_ image: GTTexture, x: Int, y: Int) -> UInt32 {
        CVPixelBufferLockBaseAddress(image.buffer, .readOnly)
        defer { CVPixelBufferUnlockBaseAddress(image.buffer, .readOnly) }
        return CVPixelBufferGetBaseAddress(image.buffer)!.load(
            fromByteOffset: y * CVPixelBufferGetBytesPerRow(image.buffer) + x * 4, as: UInt32.self
        )
    }

    static func tone(at time: CMTime) throws -> CMSampleBuffer {
        let format = AVAudioFormat(standardFormatWithSampleRate: 48000, channels: 2)!
        let audio = AVAudioPCMBuffer(pcmFormat: format, frameCapacity: 4800)!
        audio.frameLength = 4800
        for channel in 0...1 {
            for i in 0..<4800 { audio.floatChannelData![channel][i] = sin(Float(i) * .pi / 60) * 0.1 }
        }
        var timing = CMSampleTimingInfo(duration: CMTime(value: 1, timescale: 48000),
                                        presentationTimeStamp: time, decodeTimeStamp: .invalid)
        var sample: CMSampleBuffer?
        guard CMSampleBufferCreate(allocator: nil, dataBuffer: nil, dataReady: true,
                                    makeDataReadyCallback: nil, refcon: nil,
                                    formatDescription: format.formatDescription, sampleCount: 4800,
                                    sampleTimingEntryCount: 1, sampleTimingArray: &timing,
                                    sampleSizeEntryCount: 0, sampleSizeArray: nil, sampleBufferOut: &sample) == noErr,
              let sample, CMSampleBufferSetDataBufferFromAudioBufferList(
                sample, blockBufferAllocator: nil, blockBufferMemoryAllocator: nil, flags: 0,
                bufferList: audio.audioBufferList) == noErr else { throw GTGraphicsError("测试声音创建失败") }
        return sample
    }

    static func main() async throws {
        var budget = GTCaptureBudget()
        func sample(_ count: Int, fps: Double) {
            for _ in 0..<count {
                budget.update(fps: 120, presented: fps, target: 120, stallsPerSecond: 0)
            }
        }
        sample(1, fps: 85)
        precondition(budget.limit == nil)
        sample(1, fps: 85)
        precondition(budget.limit == 60)
        sample(2, fps: 90)
        precondition(budget.limit == 30)
        sample(7, fps: 120)
        precondition(budget.limit == 30)
        sample(1, fps: 120)
        precondition(budget.limit == 60)
        sample(8, fps: 120)
        precondition(budget.limit == nil)
        print("GT priority capture limits and recovery passed")
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: false)
        defer { try? FileManager.default.removeItem(at: folder) }
        let gpu = try GTGPU()
        let source = try image(gpu, width: 3840, height: 2160)
        CVPixelBufferLockBaseAddress(source.buffer, [])
        for y in 0..<2160 {
            let pixels = CVPixelBufferGetBaseAddress(source.buffer)!
                .advanced(by: CVPixelBufferGetBytesPerRow(source.buffer) * y).assumingMemoryBound(to: UInt32.self)
            for x in 0..<3840 {
                pixels[x] = y < 300 ? 0xff00ff00 : (x < 1920 ? 0xffff0000 : 0xff0000ff)
            }
        }
        CVPixelBufferUnlockBaseAddress(source.buffer, [])
        let plane = GTPlane(yaw: 0, pitch: 0, width: 2, distance: 2, curve: 0)
        let scene = GTScene(planes: [plane], fov: 90, ipd: 64, prioritizeGT: true,
                            independentCursor: false, latePose: true)
        let world = OSAllocatedUnfairLock(initialState: GTWorld(scene: scene, latest: [source], displays: []))
        let yaw = OSAllocatedUnfairLock(initialState: Float(0))
        let projection = try GTProjection(gpu: gpu, world: world, pose: {
            (simd_quatf(angle: yaw.withLock { $0 }, axis: [0, 1, 0]), 0)
        })
        let target = try image(gpu, width: 3840, height: 1080)
        func render(_ eyes: GTEyes) async throws {
            let (command, _) = try projection.render(to: target.texture, eyes: eyes)
            command.commit()
            await command.completed()
            if let error = command.error { throw error }
        }
        try await render(.both)
        precondition(read(target, x: 960, y: 540) == 0xffff0000)
        precondition(read(target, x: 2880, y: 540) == 0xff0000ff)
        precondition(read(target, x: 990, y: 300) == 0xff00ff00)
        precondition(read(target, x: 100, y: 540) == 0xff000000)
        world.withLock { $0.scene.planes[0].curve = 92 }
        yaw.withLock { $0 = 0.25 }
        try await render(.mono)
        precondition(read(target, x: 1920, y: 540) == 0xff0000ff)
        yaw.withLock { $0 = -0.25 }
        try await render(.mono)
        precondition(read(target, x: 1920, y: 540) == 0xffff0000)
        print("Metal 4K source, yaw, flat/curved projection, SBS disparity passed")
        let png = folder.appendingPathComponent("probe.png")
        try await GTMedia.screenshot(to: png, projection: projection, eyes: .left, width: 1920, height: 1080)
        let shot = CGImageSourceCreateImageAtIndex(CGImageSourceCreateWithURL(png as CFURL, nil)!, 0, nil)!
        precondition(shot.width == 1920 && shot.height == 1080)
        print("PNG 1920×1080 passed")
        for eye in [GTEyes.both, .right, .mono] {
            let url = folder.appendingPathComponent("\(eye).mp4")
            let height = eye == .right ? 1440 : 2160
            let rate = eye == .mono ? 60 : 120
            let movie = try GTMovie(url: url, projection: projection, eyes: eye, height: height, fps: rate, audio: true)
            try movie.start()
            let start = CMClockGetTime(CMClockGetHostTimeClock())
            for i in 0..<6 {
                movie.appendAudio(try tone(at: start + CMTime(value: CMTimeValue(i), timescale: 10)))
                try await Task.sleep(for: .milliseconds(100))
            }
            let asset = AVURLAsset(url: try await movie.finish())
            let video = try await asset.loadTracks(withMediaType: .video)
            let audio = try await asset.loadTracks(withMediaType: .audio)
            precondition(video.count == 1 && audio.count == 1)
            let size = try await video[0].load(.naturalSize)
            let actual = try await video[0].load(.nominalFrameRate)
            precondition(size.width == (eye == .both ? 3840 : CGFloat(height * 16 / 9)))
            precondition(size.height == (eye == .both ? 1080 : CGFloat(height)))
            let state = movie.state.withLock { $0 }
            print("\(eye) MP4 \(size) \(actual)fps, \(state.frames) frames, dropped \(state.dropped), AAC passed")
        }
    }
}
#endif
