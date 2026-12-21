import AppKit
import Metal
import QuartzCore
import os

private final class GTWindow: NSWindow {
    var escape: (() -> Void)?
    override var canBecomeKey: Bool { true }
    override func cancelOperation(_ sender: Any?) { escape?() }
}

/// Schedule on the output layer's display, independently of SwiftUI, AX
/// window routing and the other output. The callback already owns a drawable:
/// no second wait for nextDrawable(), and no queue of stale head poses.
private final class GTFramePump: NSObject, CAMetalDisplayLinkDelegate, @unchecked Sendable {
    private struct State {
        var loop: CFRunLoop?
        var stopped = false
        var visible = true
    }
    private let state = OSAllocatedUnfairLock(initialState: State())
    private let exited = DispatchGroup()
    private let inFlight = DispatchSemaphore(value: 1)
    private let renderBudget = OSAllocatedUnfairLock(initialState: 0.005)
    private let prioritizeGT: Bool
    private let interval: Double
    private static let ticksPerSecond: Double = {
        var timebase = mach_timebase_info_data_t()
        mach_timebase_info(&timebase)
        return 1e9 * Double(timebase.denom) / Double(timebase.numer)
    }()
    private let projection: GTProjection
    private let eyes: GTEyes
    private let mirror: Bool
    private let metrics: GTMetrics
    private let failure: (String) -> Void
    private var lastCommit = 0.0
    private var nextPreview = 0.0

    init(layer: CAMetalLayer, rate: Float, projection: GTProjection, eyes: GTEyes, mirror: Bool,
         metrics: GTMetrics, failure: @escaping (String) -> Void) {
        self.projection = projection
        self.eyes = eyes
        self.mirror = mirror
        prioritizeGT = projection.world.withLock { $0.scene.prioritizeGT }
        interval = 1 / Double(rate)
        self.metrics = metrics
        self.failure = failure
        super.init()
        exited.enter()
        let worker = Thread { [self] in
            autoreleasepool {
                let link = CAMetalDisplayLink(metalLayer: layer)
                link.preferredFrameLatency = 1
                link.preferredFrameRateRange = CAFrameRateRange(minimum: rate, maximum: rate, preferred: rate)
                link.delegate = self
                link.add(to: .current, forMode: .default)
                let run = state.withLock { state in
                    state.loop = CFRunLoopGetCurrent()
                    return !state.stopped
                }
                if run { CFRunLoopRun() }
                link.invalidate()
                state.withLock { $0.loop = nil }
            }
            exited.leave()
        }
        worker.name = mirror ? "GT-Zone.preview" : "GT-Zone.display"
        worker.qualityOfService = mirror ? .userInitiated : .userInteractive
        worker.start()
    }

    func setVisible(_ visible: Bool) { state.withLock { $0.visible = visible } }

    func drain() async {
        let loop = state.withLock { state in
            state.stopped = true
            return state.loop
        }
        if let loop {
            // The stop can arrive just before the worker enters CFRunLoopRun.
            CFRunLoopPerformBlock(loop, CFRunLoopMode.defaultMode.rawValue) { CFRunLoopStop(CFRunLoopGetCurrent()) }
            CFRunLoopWakeUp(loop)
        }
        await withCheckedContinuation { done in exited.notify(queue: .main) { done.resume() } }
    }

    func metalDisplayLink(_ link: CAMetalDisplayLink, needsUpdate update: CAMetalDisplayLink.Update) {
        guard state.withLock({ !$0.stopped && $0.visible }) else { return }
        autoreleasepool {
            do { try draw(update.drawable, deadline: update.targetTimestamp) }
            catch { failure(error.localizedDescription) }
        }
    }

    private func draw(_ drawable: CAMetalDrawable, deadline: Double) throws {
        let now = CACurrentMediaTime()
        if mirror && prioritizeGT {
            guard now >= nextPreview, metrics.previewAllowed else { return }
            nextPreview = now + 1.0 / 60 - 0.001
        } else if prioritizeGT {
            // targetTimestamp is the submission deadline, distinct from the
            // later presentation timestamp. Use spare time BEFORE sampling
            // the pose, without spinning or extending the prediction horizon.
            let slack = deadline - now - renderBudget.withLock { $0 }
            if slack > 0.00035 && slack < interval {
                mach_wait_until(mach_absolute_time() + UInt64(slack * Self.ticksPerSecond))
            }
        }
        // Like the one-frame Windows swap chain, never queue a second
        // render behind an unfinished one. Retry with fresh input next sync.
        guard inFlight.wait(timeout: .now()) == .success else {
            if !mirror { metrics.skipped() }
            return
        }
        var committed = false
        defer { if !committed { inFlight.signal() } }
        let start = CACurrentMediaTime()
        let (command, timing) = try projection.render(to: drawable.texture, eyes: eyes)
        if !mirror {
            drawable.addPresentedHandler { [metrics, receivedAt = timing.receivedAt] surface in
                if surface.presentedTime > 0 { metrics.presented(at: surface.presentedTime, receivedAt: receivedAt) }
            }
        }
        command.addCompletedHandler { [failure, inFlight, renderBudget, mirror, prioritizeGT] buffer in
            inFlight.signal()
            if prioritizeGT && !mirror {
                // Allow for scheduling jitter. Increase the reserve immediately
                // under load, then slowly move the sample closer to scanout.
                let elapsed = (buffer.gpuEndTime > start ? buffer.gpuEndTime : CACurrentMediaTime()) - start
                renderBudget.withLock { budget in
                    budget = min(0.017, max(0.0025, budget * 0.985, elapsed * 1.5 + 0.001))
                }
            }
            if let error = buffer.error { failure(error.localizedDescription) }
        }
        let before = CACurrentMediaTime()
        command.present(drawable)
        command.commit()
        committed = true
        let after = CACurrentMediaTime()
        if mirror { metrics.mirrored() }
        else { metrics.submitted(timing, wait: lastCommit > 0 ? start - lastCommit : 0, before: before, after: after) }
        lastCommit = after
    }
}

@MainActor
final class GTOutput: NSObject {
    private let pump: GTFramePump
    private let window: GTWindow
    private let projection: GTProjection
    private let mirror: Bool
    private let display: CGDirectDisplayID
    private var badges: [GTCaptureHUD] = []
    private var lastCursor: NSCursor?
    private var cursorTimer: Timer?

    init(screen: NSScreen, display: CGDirectDisplayID, preview: Bool, resolution: CGSize,
         sbs: Bool, hz: Int, projection: GTProjection, metrics: GTMetrics,
         escape: @escaping () -> Void, failure: @escaping (String) -> Void) {
        self.projection = projection
        self.mirror = preview
        self.display = display
        var frame = screen.frame
        if preview {
            let work = screen.visibleFrame
            let width = min(960, work.width * 0.7)
            let height = width * resolution.height / resolution.width
            frame = CGRect(x: work.midX - width / 2, y: work.midY - height / 2, width: width, height: height)
        }
        window = GTWindow(contentRect: frame, styleMask: preview ? [.titled, .miniaturizable, .resizable] : .borderless,
                          backing: .buffered, defer: false)
        window.isReleasedWhenClosed = false
        window.escape = escape
        window.hasShadow = preview
        window.backgroundColor = .black
        if preview {
            window.title = "GT-Zone"
            window.contentAspectRatio = resolution
        } else {
            window.level = .screenSaver
            window.collectionBehavior = [.canJoinAllSpaces, .fullScreenAuxiliary, .stationary, .ignoresCycle]
            window.setFrame(frame, display: false)
        }
        let view = NSView(frame: CGRect(origin: .zero, size: frame.size))
        let metal = CAMetalLayer()
        metal.device = projection.gpu.device
        metal.pixelFormat = .bgra8Unorm
        metal.colorspace = CGColorSpace(name: CGColorSpace.sRGB)
        metal.maximumDrawableCount = 3
        // The link paces rendering. Vsync also has to be enabled at scanout
        // so the compositor cannot flip halfway through a head movement.
        metal.displaySyncEnabled = true
        metal.drawableSize = resolution
        // Keep the HUD as a sibling of the Metal host. Layer-hosting views
        // cannot reliably composite ordinary AppKit subviews.
        let host = NSView(frame: view.bounds)
        host.autoresizingMask = [.width, .height]
        host.layer = metal
        host.wantsLayer = true
        view.wantsLayer = true
        view.addSubview(host)
        window.contentView = view
        let eyes: GTEyes = sbs ? (preview ? .left : .both) : .mono
        let rate = Float(min(hz, max(1, screen.maximumFramesPerSecond)))
        window.orderFrontRegardless()
        pump = GTFramePump(layer: metal, rate: rate, projection: projection, eyes: eyes,
                           mirror: preview, metrics: metrics, failure: failure)
        super.init()
        if preview {
            NotificationCenter.default.addObserver(self, selector: #selector(previewVisibility),
                name: NSWindow.didChangeOcclusionStateNotification, object: window)
            previewVisibility()
        } else {
            let count = sbs ? 2 : 1
            for i in 0..<count {
                badges.append(GTCaptureHUD(host: view, eye: i, count: count))
            }
            refreshCursor()
            let timer = Timer(timeInterval: 1.0 / 30, repeats: true) { [weak self] _ in
                MainActor.assumeIsolated { self?.refreshCursor() }
            }
            timer.tolerance = 0.004
            RunLoop.main.add(timer, forMode: .common)
            cursorTimer = timer
            NotificationCenter.default.addObserver(self, selector: #selector(displayLayoutChanged),
                name: NSApplication.didChangeScreenParametersNotification, object: nil)
        }
    }

    @objc private func previewVisibility() {
        pump.setVisible(!window.isMiniaturized && window.occlusionState.contains(.visible))
    }

    func showRecording(_ status: GTRecordingStatus) {
        for badge in badges { badge.setRecording(status) }
    }

    func showScreenshot() {
        for badge in badges { badge.showScreenshot() }
    }

    // Sample the bitmap on AppKit's thread. The render thread samples its
    // position at each display/recording tick even when ScreenCaptureKit is idle.
    private func refreshCursor() {
        guard projection.world.withLock({ $0.scene.independentCursor }) else { return }
        let cursor = NSCursor.currentSystem ?? NSCursor.arrow
        guard cursor != lastCursor, let cgImage = cursor.image.cgImage(forProposedRect: nil, context: nil, hints: nil)
        else { return }
        let width = cgImage.width, height = cgImage.height
        let info = CGBitmapInfo.byteOrder32Little.rawValue | CGImageAlphaInfo.premultipliedFirst.rawValue
        guard let bitmap = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: width * 4,
                                     space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: info),
              let data = bitmap.data else { return }
        bitmap.draw(cgImage, in: CGRect(x: 0, y: 0, width: width, height: height))
        let descriptor = MTLTextureDescriptor.texture2DDescriptor(pixelFormat: .bgra8Unorm,
                                                                  width: width, height: height, mipmapped: false)
        guard let texture = projection.gpu.device.makeTexture(descriptor: descriptor) else { return }
        texture.replace(region: MTLRegionMake2D(0, 0, width, height), mipmapLevel: 0,
                        withBytes: data, bytesPerRow: width * 4)
        let pointer = GTPointer(texture: texture, size: cursor.image.size, hotSpot: cursor.hotSpot)
        projection.world.withLock { $0.pointer = pointer }
        lastCursor = cursor
    }

    @objc private func displayLayoutChanged() {
        let ids = projection.world.withLock { $0.displays }
        let bounds = ids.map(CGDisplayBounds)
        projection.world.withLock { $0.bounds = bounds }
        reposition()
    }

    func reposition() {
        guard !mirror, let screen = NSScreen.screens.first(where: { $0.gtID == display }) else { return }
        if window.frame != screen.frame { window.setFrame(screen.frame, display: true) }
    }

    func close() async {
        NotificationCenter.default.removeObserver(self)
        cursorTimer?.invalidate()
        cursorTimer = nil
        badges.removeAll()
        await pump.drain()
        window.close()
    }
}

extension NSScreen {
    var gtID: CGDirectDisplayID? {
        (deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value
    }
}
