import AppKit
import ScreenCaptureKit
import os
import simd

@MainActor
final class GTGraphics {
    var onFailure: ((String) -> Void)?
    var onEscape: (() -> Void)?

    private var generation = UUID()
    private var projection: GTProjection?
    private var metrics: GTMetrics?
    private var gt: GTOutput?
    private var preview: GTOutput?
    private var captures: [(stream: SCStream, output: GTCapture)] = []
    private var resolution: CGSize = .zero
    private var stereo = false
    private var movie: GTMovie?
    private var preparing: UUID?
    private var finishing: Task<URL, Error>?
    private var audioActive = false
    private var configuration: Task<Void, Error>?
    private var badgeTimer: Timer?
    private var captureLimit: Int?
    private var lastBadge = GTRecordingStatus.hidden
    private var failed = false

    var stats: GTGraphicsStats {
        var result = metrics?.read() ?? GTGraphicsStats()
        if let projection, projection.world.withLock({ $0.scene.prioritizeGT }) {
            balanceCapture(result.captureLimit)
        }
        result.captureLimit = captureLimit
        if let video = movie?.state.withLock({ $0 }) {
            result.recording = true
            result.seconds = video.seconds
            result.frames = video.frames
            result.dropped = video.dropped
            result.error = video.error
        }
        return result
    }

    private func newProjection() throws -> GTProjection {
        guard let projection else { throw GTGraphicsError("请先启动空间桌面") }
        return try GTProjection(gpu: projection.gpu, world: projection.world, pose: projection.pose)
    }

    private static func displays(_ ids: [CGDirectDisplayID]) async throws -> [SCDisplay] {
        // NSScreen can see a new virtual display slightly before ScreenCaptureKit.
        for attempt in 0..<12 {
            if attempt > 0 { try await Task.sleep(for: .milliseconds(100)) }
            let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
            let found = ids.compactMap { id in content.displays.first { $0.displayID == id } }
            if found.count == ids.count { return found }
        }
        throw GTGraphicsError("屏幕录制服务未找到本次创建的虚拟屏")
    }

    private func fail(_ message: String, token: UUID) {
        guard token == generation, !failed else { return }
        failed = true
        onFailure?(message)
    }

    func start(gt id: CGDirectDisplayID, preview previewID: CGDirectDisplayID?, screens: [CGDirectDisplayID],
               rates: [Int], sbs: Bool, scene: GTScene, pose: @escaping GTPoseReader) async throws {
        guard projection == nil, captures.isEmpty, (1...4).contains(screens.count),
              rates.count == screens.count, scene.planes.count == screens.count,
              !screens.contains(id), let mode = CGDisplayCopyDisplayMode(id) else {
            throw GTGraphicsError("显示器配置不可用")
        }
        guard !sbs || (mode.pixelWidth == 3840 && mode.pixelHeight == 1080) else {
            throw GTGraphicsError("请将GT切至3840×1080的Full SBS模式")
        }
        let token = UUID()
        generation = token
        failed = false
        let report: (String) -> Void = { [weak self] message in
            Task { @MainActor in self?.fail(message, token: token) }
        }
        let escape: () -> Void = { [weak self] in self?.onEscape?() }
        let hz = sbs ? 60 : min(120, mode.refreshRate > 0 ? Int(mode.refreshRate.rounded()) : 120)
        let readings = GTMetrics(hz: hz, count: screens.count)
        let world = OSAllocatedUnfairLock(initialState: GTWorld(
            scene: scene, latest: Array(repeating: nil, count: screens.count), displays: screens
        ))
        do {
            let available = try await Self.displays(screens)
            let gpu = try await Task.detached(priority: .userInitiated) { try GTGPU() }.value
            guard generation == token else { throw CancellationError() }
            let renderer = try GTProjection(gpu: gpu, world: world, pose: pose)
            self.projection = renderer
            self.metrics = readings
            stereo = sbs
            resolution = CGSize(width: mode.pixelWidth, height: mode.pixelHeight)
            for (i, display) in available.enumerated() {
                try Task.checkCancellation()
                let output = GTCapture(index: i, rate: sbs ? 60 : rates[i], gpu: gpu,
                                       world: world, metrics: readings, fail: report)
                let stream = try output.makeStream(display: display)
                try await stream.startCapture()
                guard token == generation else {
                    try? await stream.stopCapture()
                    throw CancellationError()
                }
                captures.append((stream, output))
            }
            for _ in 0..<100 {
                if world.withLock({ $0.ready }) { break }
                try await Task.sleep(for: .milliseconds(30))
                guard token == generation else { throw CancellationError() }
            }
            guard world.withLock({ $0.ready }) else { throw GTGraphicsError("未收到虚拟屏画面，请检查屏幕录制权限") }
            guard let screen = NSScreen.screens.first(where: { $0.gtID == id }) else {
                throw GTGraphicsError("GT已断开连接")
            }
            gt = GTOutput(screen: screen, display: id, preview: false, resolution: resolution,
                          sbs: sbs, hz: hz, projection: renderer, metrics: readings, escape: escape, failure: report)
            if let previewID, previewID != id, !screens.contains(previewID),
               let monitor = NSScreen.screens.first(where: { $0.gtID == previewID }) {
                let size = CGSize(width: resolution.width / (sbs ? 2 : 1), height: resolution.height)
                preview = GTOutput(screen: monitor, display: previewID, preview: true, resolution: size,
                                   sbs: sbs, hz: hz, projection: try newProjection(), metrics: readings,
                                   escape: escape, failure: report)
            }
        } catch {
            if generation == token { await stop() }
            throw error
        }
    }

    private func updateBadge() {
        let status: GTRecordingStatus
        if let elapsed = movie?.state.withLock({ Int($0.seconds) }) {
            status = .recording(elapsed)
            if badgeTimer == nil {
                let timer = Timer(timeInterval: 0.25, repeats: true) { [weak self] _ in
                    MainActor.assumeIsolated { self?.updateBadge() }
                }
                RunLoop.main.add(timer, forMode: .common)
                badgeTimer = timer
            }
        } else {
            badgeTimer?.invalidate()
            badgeTimer = nil
            status = preparing == nil ? .hidden : .preparing
        }
        if status != lastBadge {
            gt?.showRecording(status)
            lastBadge = status
        }
    }

    private func balanceCapture(_ limit: Int?) {
        let previous = captureLimit
        guard previous != limit, !captures.isEmpty else { return }
        captureLimit = limit
        guard captures.contains(where: {
            let rate = $0.output.rate
            return min(rate, previous ?? rate) != min(rate, limit ?? rate)
        }) else { return }
        let token = generation
        let change = reconfigure(all: true)
        Task {
            do { try await change.value }
            catch {
                // Optional load shedding should never tear down a live desktop.
                if generation == token && captureLimit == limit { captureLimit = previous }
            }
        }
    }

    // Serialize changes to the same SCStream so that a cursor toggle cannot
    // accidentally restore a stale audio setting, or vice versa.
    private func reconfigure(all: Bool) -> Task<Void, Error> {
        let selected = all ? captures : Array(captures.prefix(1))
        let changes = selected.map { ($0.stream, $0.output.configuration(audio: audioActive, limit: captureLimit)) }
        let previous = configuration
        let next = Task {
            _ = await previous?.result
            for (stream, config) in changes { try await stream.updateConfiguration(config) }
        }
        configuration = next
        return next
    }

    func update(_ scene: GTScene) {
        guard let projection, scene.planes.count == captures.count else { return }
        let changed = projection.world.withLock { state in
            let changed = state.scene.independentCursor != scene.independentCursor
            state.scene = scene
            return changed
        }
        gt?.reposition()
        if changed {
            let task = reconfigure(all: true), token = generation
            Task {
                do { try await task.value }
                catch { fail(error.localizedDescription, token: token) }
            }
        }
    }

    func screenshot(both: Bool) async throws -> URL {
        let url = try GTMedia.file("png")
        let eyes: GTEyes = stereo ? (both ? .both : .left) : .mono
        let width = Int(resolution.width) / (eyes == .left ? 2 : 1)
        try await GTMedia.screenshot(to: url, projection: newProjection(), eyes: eyes,
                                     width: width, height: Int(resolution.height))
        gt?.showScreenshot()
        return url
    }

    func startRecording(eye: Int, height: Int, fps: Int, audio: Bool) async throws {
        guard movie == nil, preparing == nil, finishing == nil, let primary = captures.first?.output else {
            throw GTGraphicsError("当前无法开始录屏")
        }
        let token = UUID()
        preparing = token
        updateBadge()
        defer {
            if preparing == token { preparing = nil }
            updateBadge()
        }
        do {
            let eyes: GTEyes = stereo ? (eye == 0 ? .both : eye == 1 ? .left : .right) : .mono
            let session = try GTMovie(url: GTMedia.file("mp4"), projection: newProjection(), eyes: eyes,
                                      height: height, fps: fps, audio: audio)
            if audio {
                audioActive = true
                try await reconfigure(all: false).value
            }
            try Task.checkCancellation()
            guard preparing == token else { throw CancellationError() }
            try session.start()
            movie = session
            if audio { primary.movie.withLock { $0 = session } }
        } catch {
            if preparing == token { await disableAudio() }
            throw error
        }
    }

    private func disableAudio() async {
        captures.first?.output.movie.withLock { $0 = nil }
        if audioActive {
            audioActive = false
            let token = generation
            do { try await reconfigure(all: false).value }
            catch { fail(error.localizedDescription, token: token) }
        }
    }

    func stopRecording() async throws -> URL? {
        if let finishing { return try await finishing.value }
        preparing = nil
        let current = movie
        movie = nil
        updateBadge()
        guard let current else {
            await disableAudio()
            return nil
        }
        let task = Task { try await current.finish() }
        finishing = task
        defer { finishing = nil }
        await disableAudio()
        return try await task.value
    }

    func stop() async {
        generation = UUID()
        badgeTimer?.invalidate()
        badgeTimer = nil
        captureLimit = nil
        lastBadge = .hidden
        _ = try? await stopRecording()
        await preview?.close()
        await gt?.close()
        gt = nil
        preview = nil
        _ = await configuration?.result
        configuration = nil
        for capture in captures { try? await capture.stream.stopCapture() }
        captures.removeAll()
        metrics = nil
        projection = nil
    }
}
