#if GT_SESSION_PROBE
// Creates temporary extended displays. No GT, microphone, audio capture or on-disk video.
// mkdir -p build && clang -mmacosx-version-min=14 -fobjc-arc -c macOS/Displays/VirtualDisplay.m -o build/VirtualDisplay.o
// swiftc -O -target "$(uname -m)-apple-macosx14.0" -DGT_SESSION_PROBE -import-objc-header macOS/Displays/VirtualDisplay.h macOS/Displays/*.swift macOS/Graphics/*.swift macOS/Tests/SessionProbe.swift build/VirtualDisplay.o -o build/SessionProbe && build/SessionProbe
// Run build/SessionProbe --2d for the mixed-rate 120/90/60/60Hz case.
import AppKit
import QuartzCore
import simd
import ScreenCaptureKit
import os

func GTTranslate(_ text: String) -> String { text }

@main @MainActor
enum SessionProbe {
    static func main() {
        let app = NSApplication.shared
        app.setActivationPolicy(.accessory)
        Task {
            do {
                let initial = DisplaySession().physical
                guard !initial.isEmpty, !initial.contains(where: \.isGT), CGPreflightScreenCaptureAccess() else {
                    throw GTGraphicsError("Only run with no GT and existing screen recording permission.")
                }
                try await runSession(sbs: !CommandLine.arguments.contains("--2d"))
                for _ in 0..<40 {
                    if DisplaySession().physical == initial { print("Original layout restored"); exit(0) }
                    try await Task.sleep(for: .milliseconds(100))
                }
                throw GTGraphicsError("Check monitor layout after display removal")
            } catch { print(error.localizedDescription); exit(1) }
        }
        app.run()
    }

    static func runSession(sbs: Bool) async throws {
        let displays = DisplaySession()
        displays.autoMove = false
        let main = CGMainDisplayID()
        guard let output = GTVirtualDisplay(name: "RayNeo GT-Zone Test", width: sbs ? 3840 : 1920, height: 1080,
                                             hz: sbs ? 60 : 120, serial: sbs ? 0x47545aff : 0x47545afe) else {
            throw GTGraphicsError("Could not create the test output")
        }
        defer { withExtendedLifetime(output) {} }
        for _ in 0..<40 {
            if displays.gt?.id == output.displayID { break }
            try await Task.sleep(for: .milliseconds(100))
        }
        guard let gt = displays.gt, gt.id == output.displayID, main == CGMainDisplayID(), gt.id != main,
              CGDisplayIsInMirrorSet(gt.id) == 0 else {
            throw GTGraphicsError("Test output is not an independent display")
        }
        print("Test output \(gt.width)×\(gt.height) @ \(gt.hz)")
        if let monitor = NSScreen.screens.first(where: { $0.gtID == gt.id }) {
            print("Display link limit", monitor.maximumFramesPerSecond)
        }
        let screens = [(3840,2160), (2560,1440), (1920,1080), (1920,1080)].enumerated().map { i, size in
            DisplayRequest(width: size.0, height: size.1, hz: [120,90,60,60][i])
        }
        let graphics = GTGraphics()
        defer { displays.stop() }
        try await displays.start(screens, sbs: sbs, console: nil)
        let ids = displays.virtualIDs
        let applied = ids.compactMap { CGDisplayCopyDisplayMode($0) }
        print("Sources", applied.map { "\($0.pixelWidth)×\($0.pixelHeight)@\($0.refreshRate)" })
        guard ids.count == 4, main == CGMainDisplayID(), displays.healthy else {
            throw GTGraphicsError("Unexpected source layout")
        }
        var moved = screens
        let frames = try displays.layout(screens)
        moved[3].origin = CGPoint(x: frames[0].minX, y: frames[0].minY - 1080)
        try displays.arrange(moved)
        guard let source = NSScreen.screens.first(where: { $0.gtID == ids[0] }) else {
            throw GTGraphicsError("No A display")
        }
        let pattern = NSWindow(contentRect: source.frame, styleMask: .borderless, backing: .buffered, defer: false)
        pattern.isReleasedWhenClosed = false
        pattern.backgroundColor = .green
        pattern.orderFrontRegardless()
        defer { pattern.close() }
        let scene = GTScene(planes: [0, 75, -75, 150].map {
            GTPlane(yaw: $0, pitch: 0, width: 2.4, distance: 1.5, curve: 80)
        }, fov: 40.6, ipd: 64, prioritizeGT: true, independentCursor: true, latePose: true)
        var failure: String?
        graphics.onFailure = { failure = $0 }
        let reads = OSAllocatedUnfairLock(initialState: 0)
        do {
            try await graphics.start(gt: gt.id, preview: nil, screens: ids,
                                     rates: screens.map { sbs ? 60 : $0.hz }, sbs: sbs, scene: scene) {
                let now = CACurrentMediaTime()
                reads.withLock { $0 += 1 }
                return (simd_quatf(angle: Float(sin(now)) * 0.3, axis: [0,1,0]), now)
            }
            try await Task.sleep(for: .milliseconds(1100))
            _ = graphics.stats
            // Emulate a blocking AX window query. Head motion must continue
            // even while the test application's main thread is unavailable.
            let samples = reads.withLock { $0 }
            blockConsole()
            guard reads.withLock({ $0 }) > samples + 1 else {
                throw GTGraphicsError("Rendering stopped with the console thread")
            }
            try await Task.sleep(for: .milliseconds(2500))
            let stats = graphics.stats
            print("All streams ready. Submitted \(stats.fps) fps, presented \(stats.presentedFPS) fps")
            print("Stalls", stats.stalls, "skipped", stats.skipped, "timing", stats.latencies)
            let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
            guard let display = content.displays.first(where: { $0.displayID == gt.id }),
                  gt.id != CGMainDisplayID(), CGDisplayIsInMirrorSet(gt.id) == 0 else { throw GTGraphicsError("No output") }
            let filter = SCContentFilter(display: display, excludingWindows: [])
            let config = SCStreamConfiguration()
            config.width = gt.width / 10
            config.height = gt.height / 10
            let image = try await SCScreenshotManager.captureImage(contentFilter: filter, configuration: config)
            var pixel = [UInt8](repeating: 0, count: 4)
            pixel.withUnsafeMutableBytes { data in
                let context = CGContext(data: data.baseAddress, width: 1, height: 1, bitsPerComponent: 8, bytesPerRow: 4,
                                        space: CGColorSpaceCreateDeviceRGB(), bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)!
                context.draw(image, in: CGRect(x: 0, y: 0, width: 1, height: 1))
            }
            print("Output test color RGBA", pixel)
            guard pixel[1] > 150, pixel[0] < 100, pixel[2] < 100 else { throw GTGraphicsError("Test pattern not visible") }
            guard stats.fps > 0, failure == nil else { throw GTGraphicsError(failure ?? "No frames") }
        } catch { await graphics.stop(); throw error }
        await graphics.stop()
    }

    private static func blockConsole() { Thread.sleep(forTimeInterval: 0.15) }
}
#endif
