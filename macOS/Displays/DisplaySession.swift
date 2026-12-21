import AppKit
import ApplicationServices

struct DisplayRequest: Equatable {
    var width: Int
    var height: Int
    var hz: Int
    var origin: CGPoint? = nil
}

struct DisplayInfo: Equatable, Identifiable {
    let id: CGDirectDisplayID
    let name: String
    let frame: CGRect
    let width: Int
    let height: Int
    let hz: Int
    let isGT: Bool
    let isMain: Bool

    @MainActor fileprivate static func read(_ screen: NSScreen) -> Self? {
        let id = screen.gtDisplayID
        guard id != 0, let mode = CGDisplayCopyDisplayMode(id) else { return nil }
        let label = screen.localizedName
        let model = label.uppercased().filter { $0.isLetter || $0.isNumber }
        // EDID TCL03D4 and the fallback names used by src/Topology.h.
        let gt = (CGDisplayVendorNumber(id) == 0x506c && CGDisplayModelNumber(id) == 0x03d4)
            || model.contains("TCL03D4") || model.contains("RAYNEO") || model.contains("SMARTGLASSES")
        return Self(id: id, name: label, frame: CGDisplayBounds(id),
                    width: mode.pixelWidth, height: mode.pixelHeight,
                    hz: Int(mode.refreshRate.rounded()), isGT: gt, isMain: id == CGMainDisplayID())
    }
}

private extension NSScreen {
    var gtDisplayID: CGDirectDisplayID {
        (deviceDescription[NSDeviceDescriptionKey("NSScreenNumber")] as? NSNumber)?.uint32Value ?? 0
    }
}

private struct DisplayError: LocalizedError {
    let errorDescription: String?
    init(_ message: String) { errorDescription = message }
}

@MainActor
final class DisplaySession {
    static var supported: Bool { GTVirtualDisplay.supported }
    private var initial: [DisplayInfo] = []
    private var owned: [GTVirtualDisplay] = []
    private var modes: [DisplayRequest] = []
    private var refreshChange: (old: CGDisplayMode, new: CGDisplayMode)?
    private var generation = 0
    private weak var console: NSWindow?
    private var initialConsole: CGRect?
    private var initialWindows: [AXUIElement: CGRect] = [:]
    private var askedForAccessibility = false
    private var router: Timer?
    private(set) var warning: String?
    var autoMove = true

    private var live: [DisplayInfo] { NSScreen.screens.compactMap(DisplayInfo.read) }
    // Coordinates for the layout editor stay in the original coordinate system
    // even when macOS changes the origin to the top left of virtual display A.
    var physical: [DisplayInfo] { initial.isEmpty ? live : initial }
    var virtualIDs: [CGDirectDisplayID] { owned.map(\.displayID) }
    var gt: DisplayInfo? {
        let original = initial.first(where: \.isGT)
        return live.first { $0.isGT && (original == nil || original?.id == $0.id) }
    }
    var healthy: Bool {
        guard let gt, let original = initial.first(where: \.isGT),
              gt.width == original.width, gt.height == original.height,
              CGDisplayIsInMirrorSet(gt.id) == 0, !owned.isEmpty, modes.count == owned.count else { return false }
        let expectedRate = refreshChange.map { Int($0.new.refreshRate.rounded()) } ?? original.hz
        return gt.hz == expectedRate && zip(virtualIDs, modes).allSatisfy { id, requested in
            guard CGDisplayIsActive(id) != 0, CGDisplayIsInMirrorSet(id) == 0,
                  let mode = CGDisplayCopyDisplayMode(id) else { return false }
            return mode.pixelWidth == requested.width && mode.pixelHeight == requested.height &&
                (mode.refreshRate == 0 || Int(mode.refreshRate.rounded()) == requested.hz)
        }
    }

    // Test connectivity by shared edges. A corner alone cannot carry the cursor.
    nonisolated static func isValid(_ frames: [CGRect]) -> Bool {
        guard !frames.isEmpty, frames.allSatisfy({ !$0.isEmpty && $0 == $0.integral &&
            $0.minX >= -1_000_000 && $0.minY >= -1_000_000 && $0.maxX <= 1_000_000 && $0.maxY <= 1_000_000
        }) else { return false }
        var connected: Set<Int> = [0]
        for index in frames.indices {
            for other in frames.indices.prefix(index) {
                if !frames[index].intersection(frames[other]).isEmpty { return false }
            }
        }
        var pending = [0]
        while let i = pending.popLast() {
            for j in frames.indices where !connected.contains(j) {
                let edge = frames[i].intersection(frames[j])
                if !edge.isNull && (edge.width > 0 || edge.height > 0) {
                    connected.insert(j)
                    pending.append(j)
                }
            }
        }
        return connected.count == frames.count
    }

    func layout(_ requests: [DisplayRequest]) throws -> [CGRect] {
        guard (1...4).contains(requests.count) else { throw DisplayError("请选择1至4块虚拟屏。") }
        let fixed = physical.map(\.frame)
        var frames = fixed
        for item in requests {
            guard (320...8192).contains(item.width), (200...8192).contains(item.height),
                  [60, 90, 120].contains(item.hz) else { throw DisplayError("虚拟屏分辨率或刷新率无效。") }
            let right = frames.max { $0.maxX < $1.maxX } ?? .zero
            let origin = item.origin ?? CGPoint(x: right.maxX, y: right.minY)
            frames.append(CGRect(origin: origin, size: CGSize(width: item.width, height: item.height)))
        }
        guard Self.isValid(frames) else { throw DisplayError("屏幕边缘需相接，不能重叠、留缝或仅角点接触。") }
        return Array(frames.dropFirst(fixed.count))
    }

    func snapped(_ frames: [CGRect], index: Int, origin: CGPoint, tolerance: CGFloat = 48) -> CGPoint {
        guard frames.indices.contains(index) else { return origin }
        var others = frames
        let moving = others.remove(at: index)
        others += physical.map(\.frame)
        var result = moving.origin
        var best = CGFloat.infinity
        func test(_ x: CGFloat, _ y: CGFloat) {
            let distance = hypot(x - origin.x, y - origin.y)
            let point = CGPoint(x: x, y: y)
            if distance < best && Self.isValid(others + [CGRect(origin: point, size: moving.size)]) {
                result = point
                best = distance
            }
        }
        func align(_ value: CGFloat, _ lo: CGFloat, _ hi: CGFloat, _ length: CGFloat) -> [CGFloat] {
            let guides = [lo, hi - length, ((lo + hi - length) / 2).rounded()]
            let closest = guides.min { abs(value - $0) < abs(value - $1) } ?? lo
            let offset = min(max(value.rounded(), lo - length + 1), hi - 1)
            return [abs(value - closest) < tolerance ? closest : offset, lo, hi - length]
        }
        for r in others {
            for y in align(origin.y, r.minY, r.maxY, moving.height) {
                test(r.minX - moving.width, y)
                test(r.maxX, y)
            }
            for x in align(origin.x, r.minX, r.maxX, moving.width) {
                test(x, r.minY - moving.height)
                test(x, r.maxY)
            }
        }
        return result
    }

    private func targetMode(_ target: DisplayInfo, sbs: Bool, highest: Int) throws -> CGDisplayMode? {
        let fullSBS = target.width == 3840 && target.height == 1080
        guard fullSBS == sbs else {
            throw DisplayError(sbs ? "请将GT切至Full SBS，并在系统设置中选择3840×1080。" : "请先将GT切回2D模式。")
        }
        let rate = sbs ? 60 : 120
        guard (sbs || highest == 120) && target.hz != rate else { return nil }
        // Only change the refresh rate. The glasses control Follow and SBS.
        let options = CGDisplayCopyAllDisplayModes(target.id, nil) as? [CGDisplayMode]
        guard let mode = options?.first(where: {
            $0.pixelWidth == target.width && $0.pixelHeight == target.height &&
            $0.width == Int(target.frame.width) && $0.height == Int(target.frame.height) &&
            Int($0.refreshRate.rounded()) == rate
        }) else { throw DisplayError("GT当前分辨率不支持\(rate)Hz，请检查眼镜显示模式。") }
        return mode
    }

    // WindowServer may initially select a scaled 1080p mode even when a
    // virtual display advertises 4K. Resolve the unscaled mode before placing
    // adjacent displays so macOS does not close a perceived gap in the layout.
    private func sourceModes() throws -> [(CGDirectDisplayID, CGDisplayMode)] {
        let options = [kCGDisplayShowDuplicateLowResolutionModes as String: true] as CFDictionary
        return try zip(virtualIDs, modes).map { id, request in
            let choices = CGDisplayCopyAllDisplayModes(id, options) as? [CGDisplayMode] ?? []
            guard let selected = choices.first(where: {
                $0.width == request.width && $0.height == request.height &&
                $0.pixelWidth == request.width && $0.pixelHeight == request.height &&
                ($0.refreshRate == 0 || Int($0.refreshRate.rounded()) == request.hz)
            }) else {
                #if GT_SESSION_PROBE
                print("Available", id, choices.map { [$0.width, $0.height, $0.pixelWidth, $0.pixelHeight, Int($0.refreshRate)] })
                #endif
                throw DisplayError("macOS未提供\(request.width)×\(request.height)@\(request.hz)Hz模式。")
            }
            return (id, selected)
        }
    }

    private func configure(origins: [(CGDirectDisplayID, CGPoint)], mode: CGDisplayMode? = nil,
                           sources: [(CGDirectDisplayID, CGDisplayMode)] = []) throws {
        var config: CGDisplayConfigRef?
        guard CGBeginDisplayConfiguration(&config) == .success, let config else {
            throw DisplayError("无法开始显示配置。")
        }
        if let mode, let id = initial.first(where: \.isGT)?.id,
           CGConfigureDisplayWithDisplayMode(config, id, mode, nil) != .success {
            CGCancelDisplayConfiguration(config)
            throw DisplayError("无法切换GT刷新率。")
        }
        for (id, source) in sources {
            if CGConfigureDisplayWithDisplayMode(config, id, source, nil) != .success {
                CGCancelDisplayConfiguration(config)
                throw DisplayError("无法设置虚拟屏分辨率或刷新率。")
            }
        }
        for (id, point) in origins {
            guard let x = Int32(exactly: point.x), let y = Int32(exactly: point.y),
                  CGConfigureDisplayOrigin(config, id, x, y) == .success else {
                CGCancelDisplayConfiguration(config)
                throw DisplayError("无法设置显示器位置。")
            }
        }
        // kCGConfigureForAppOnly is zero. Never persist the temporary setup.
        let result = CGCompleteDisplayConfiguration(config, CGConfigureOption())
        guard result == .success else { throw DisplayError("应用显示配置失败（\(result.rawValue)）。") }
    }

    private func positions(_ frames: [CGRect]) -> [(CGDirectDisplayID, CGPoint)] {
        let origin = initial.count == 1 ? frames[0].origin : .zero
        var positions = zip(virtualIDs, frames).map { id, frame in
            (id, CGPoint(x: frame.minX - origin.x, y: frame.minY - origin.y))
        }
        if initial.count == 1 { positions.append((initial[0].id, CGPoint(x: -origin.x, y: -origin.y))) }
        return positions
    }

    private func waitForScreens(_ token: Int, until ready: () -> Bool) async throws {
        for _ in 0..<60 {
            try Task.checkCancellation()
            guard token == generation else { throw CancellationError() }
            if ready() { return }
            try await Task.sleep(for: .milliseconds(50))
        }
        throw DisplayError("macOS未启用所选的扩展屏、分辨率或刷新率。")
    }

    func start(_ requests: [DisplayRequest], sbs: Bool, console: NSWindow?) async throws {
        guard initial.isEmpty else { throw DisplayError("空间桌面已经启动。") }
        guard Self.supported else { throw DisplayError("当前系统不支持虚拟显示器。") }
        let snapshot = live
        guard let target = snapshot.first(where: \.isGT), let oldMode = CGDisplayCopyDisplayMode(target.id) else {
            throw DisplayError("未检测到GT，请检查直连和扩展显示设置。")
        }
        guard snapshot.count == NSScreen.screens.count, CGDisplayIsInMirrorSet(target.id) == 0 else {
            throw DisplayError("请将GT设为独立扩展显示器。")
        }
        let frames = try layout(requests)
        let mode = try targetMode(target, sbs: sbs, highest: requests.map(\.hz).max() ?? 0)
        initial = snapshot
        let token = generation
        self.console = console
        warning = nil
        if snapshot.count == 1 {
            // Changing the primary screen translates global coordinates. Save
            // local placements before WindowServer has any chance to move them.
            initialConsole = console?.frame
            if AXIsProcessTrusted() {
                initialWindows = WindowTransfer.frames().filter { target.frame.intersects($0.value) }
            }
        }
        modes = requests.map {
            DisplayRequest(width: $0.width, height: $0.height, hz: sbs ? 60 : $0.hz)
        }
        do {
            for (index, request) in modes.enumerated() {
                let label = ["A", "B", "C", "D"][index]
                guard let display = GTVirtualDisplay(name: "GT-Zone \(label)", width: UInt32(request.width),
                                                     height: UInt32(request.height), hz: UInt32(request.hz),
                                                     serial: 0x47545a01 + UInt32(index)) else {
                    throw DisplayError("无法创建虚拟屏\(label)。")
                }
                owned.append(display)
            }
            try await waitForScreens(token) {
                virtualIDs.allSatisfy { CGDisplayIsOnline($0) != 0 && CGDisplayCopyDisplayMode($0) != nil }
            }
            guard snapshot.allSatisfy({ CGDisplayIsActive($0.id) != 0 }), gt?.id == target.id else {
                throw DisplayError("物理显示器已变更，请重新启动。")
            }
            let origins = positions(frames)
            try configure(origins: origins, mode: mode, sources: sourceModes())
            if let mode { refreshChange = (oldMode, mode) }
            try await waitForScreens(token) {
                let primary = snapshot.count == 1 ? virtualIDs.first : snapshot.first(where: \.isMain)?.id
                return healthy && primary == CGMainDisplayID() &&
                    origins.allSatisfy { id, point in
                        CGDisplayBounds(id).origin == point && NSScreen.screens.contains { $0.gtDisplayID == id }
                    }
            }
            beginRouting(onlyGT: snapshot.count == 1)
        } catch {
            #if GT_SESSION_PROBE
            print("Setup:", snapshot, "Expected:", frames, "Live:", live)
            print("IDs:", virtualIDs, "Main:", CGMainDisplayID(), "Healthy:", healthy)
            for id in virtualIDs {
                print(id, CGDisplayIsActive(id), CGDisplayIsInMirrorSet(id), CGDisplayBounds(id), CGDisplayCopyDisplayMode(id)?.refreshRate ?? -1)
            }
            #endif
            if generation == token { stop() }
            throw error
        }
    }

    func arrange(_ requests: [DisplayRequest]) throws {
        let frames = try layout(requests)
        guard healthy, requests.count == modes.count, zip(requests, modes).allSatisfy({
            $0.width == $1.width && $0.height == $1.height
        }) else { throw DisplayError("请先停止空间桌面，再更改屏幕数量或分辨率。") }
        let origins = positions(frames)
        let old = origins.map { ($0.0, CGDisplayBounds($0.0).origin) }
        try configure(origins: origins)
        if !origins.allSatisfy({ CGDisplayBounds($0.0).origin == $0.1 }) {
            try configure(origins: old)
            throw DisplayError("macOS未采用此排列，请检查物理显示器设置。")
        }
    }

    func stop() {
        guard !initial.isEmpty else { return }
        generation += 1
        router?.invalidate()
        router = nil
        let ids = virtualIDs
        let remaining = live.filter { !ids.contains($0.id) }
        if let destination = remaining.first(where: { $0.isMain && !$0.isGT })
            ?? remaining.first(where: { !$0.isGT }) ?? remaining.first {
            transfer(from: ids, to: destination.id, restore: destination.isGT && initial.count == 1)
        }

        // Restore changes only while we still own them. Leave a user's later
        // manual changes or a replacement display at the same port alone.
        if let target = gt, CGDisplayIsInMirrorSet(target.id) == 0 {
            var origins: [(CGDirectDisplayID, CGPoint)] = []
            if initial.count == 1, remaining.count == 1, CGMainDisplayID() == ids.first {
                let offset = target.frame.origin
                origins.append((target.id, .zero))
                for id in ids where CGDisplayIsActive(id) != 0 {
                    let frame = CGDisplayBounds(id)
                    origins.append((id, CGPoint(x: frame.minX - offset.x, y: frame.minY - offset.y)))
                }
            }
            var mode: CGDisplayMode?
            if let change = refreshChange,
               CGDisplayCopyDisplayMode(target.id)?.ioDisplayModeID == change.new.ioDisplayModeID {
                mode = change.old
            }
            if mode != nil || !origins.isEmpty {
                do { try configure(origins: origins, mode: mode) }
                catch { warning = "未能恢复原显示设置。\(error.localizedDescription)" }
            }
        }
        owned.removeAll()
        modes.removeAll()
        refreshChange = nil
        initialWindows.removeAll()
        initialConsole = nil
        initial.removeAll()
        console = nil
    }
}

private extension DisplaySession {
    func beginRouting(onlyGT: Bool) {
        if !AXIsProcessTrusted() {
            warning = "请在“隐私与安全性→辅助功能”中允许GT-Zone移动其他应用的窗口。"
        }
        if onlyGT, let a = virtualIDs.first, let gt {
            // WindowServer can place existing windows on any newly attached
            // display. This one-time recovery is independent of autoMove.
            transfer(from: [gt.id] + virtualIDs.dropFirst(), to: a, startup: true)
        } else if autoMove, let gt, let a = virtualIDs.first {
            transfer(from: [gt.id], to: a)
        }
        router = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated {
                guard let self, self.autoMove, NSEvent.pressedMouseButtons == 0,
                      let gt = self.gt, let a = self.virtualIDs.first,
                      CGDisplayIsActive(a) != 0 else { return }
                self.transfer(from: [gt.id], to: a, automatic: true)
            }
        }
    }

    func transfer(from ids: [CGDirectDisplayID], to destination: CGDirectDisplayID,
                  startup: Bool = false, restore: Bool = false, automatic: Bool = false) {
        guard !ids.isEmpty, let target = NSScreen.screens.first(where: { $0.gtDisplayID == destination }) else { return }
        let work = target.visibleFrame
        if let console, startup || ids.contains(console.screen?.gtDisplayID ?? 0) {
            if restore, let frame = initialConsole {
                console.setFrameOrigin(CGPoint(x: target.frame.minX + frame.minX, y: target.frame.minY + frame.minY))
            } else {
                console.setFrameOrigin(CGPoint(x: max(work.minX, work.midX - console.frame.width / 2),
                                               y: min(work.maxY - console.frame.height, work.midY - console.frame.height / 2)))
            }
        }
        guard AXIsProcessTrusted() else { return }
        // AX and CoreGraphics use the top left of the main display. AppKit
        // uses the bottom left. Do not multiply by the Retina backing scale.
        let destinationRect = CGRect(x: work.minX, y: CGDisplayBounds(CGMainDisplayID()).height - work.maxY,
                                     width: work.width, height: work.height)
        let sources = ids.compactMap { CGDisplayIsActive($0) != 0 ? CGDisplayBounds($0) : nil }
        guard !sources.isEmpty else { return }

        // Limit recurring AX queries to applications with a visible window on GT.
        let candidates = automatic ? WindowTransfer.visibleOwners(on: sources) : nil
        if candidates?.isEmpty == true { return }
        for (window, frame) in WindowTransfer.frames(candidates: candidates) {
            if (startup || restore), let saved = initialWindows[window] {
                let targetOrigin = CGDisplayBounds(destination).origin
                let desired = CGPoint(x: targetOrigin.x + saved.minX, y: targetOrigin.y + saved.minY)
                WindowTransfer.move(window, frame: frame, origin: desired, target: destinationRect)
            } else if let source = sources.first(where: { $0.contains(CGPoint(x: frame.midX, y: frame.midY)) }) {
                let desired = CGPoint(x: destinationRect.minX + frame.minX - source.minX,
                                      y: destinationRect.minY + frame.minY - source.minY)
                WindowTransfer.move(window, frame: frame, origin: desired, target: destinationRect)
            }
        }
    }
}

extension DisplaySession {
    func recoverWindows() {
        guard let gt, let a = virtualIDs.first else { return }
        if !AXIsProcessTrusted() && !askedForAccessibility {
            askedForAccessibility = true
            let options = [kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String: true]
            _ = AXIsProcessTrustedWithOptions(options as CFDictionary)
        } else if AXIsProcessTrusted() {
            warning = nil
        }
        transfer(from: [gt.id], to: a)
    }
}

private enum WindowTransfer {
    static func visibleOwners(on sources: [CGRect]) -> Set<pid_t> {
        let entries = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements],
                                                 kCGNullWindowID) as? [[String: Any]] ?? []
        var owners: Set<pid_t> = []
        for entry in entries {
            guard entry[kCGWindowLayer as String] as? Int == 0,
                  let pid = entry[kCGWindowOwnerPID as String] as? pid_t, pid != getpid(),
                  let bounds = entry[kCGWindowBounds as String] as? [String: CGFloat],
                  let x = bounds["X"], let y = bounds["Y"], let width = bounds["Width"], let height = bounds["Height"]
            else { continue }
            if sources.contains(where: { $0.contains(CGPoint(x: x + width / 2, y: y + height / 2)) }) {
                owners.insert(pid)
            }
        }
        return owners
    }

    @MainActor static func frames(candidates: Set<pid_t>? = nil) -> [AXUIElement: CGRect] {
        var result: [AXUIElement: CGRect] = [:]
        for app in NSWorkspace.shared.runningApplications
        where app.activationPolicy == .regular && app.processIdentifier != getpid() &&
            (candidates?.contains(app.processIdentifier) ?? true) {
            read(pid: app.processIdentifier, into: &result)
        }
        return result
    }

    private static func read(pid: pid_t, into result: inout [AXUIElement: CGRect]) {
        let application = AXUIElementCreateApplication(pid)
        AXUIElementSetMessagingTimeout(application, 0.08)
        var value: CFTypeRef?
        guard AXUIElementCopyAttributeValue(application, kAXWindowsAttribute as CFString, &value) == .success,
              let windows = value as? [AXUIElement] else { return }
        let keys = [kAXSubroleAttribute, kAXPositionAttribute, kAXSizeAttribute, "AXFullScreen"] as CFArray
        for window in windows {
            AXUIElementSetMessagingTimeout(window, 0.08)
            var values: CFArray?
            guard AXUIElementCopyMultipleAttributeValues(window, keys, [], &values) == .success,
                  let list = values as? [AnyObject], list.count == 4,
                  let role = list[0] as? String, role == kAXStandardWindowSubrole || role == kAXDialogSubrole,
                  list[3] as? Bool != true,
                  CFGetTypeID(list[1]) == AXValueGetTypeID(),
                  CFGetTypeID(list[2]) == AXValueGetTypeID() else { continue }
            var origin = CGPoint.zero
            var size = CGSize.zero
            guard AXValueGetValue(list[1] as! AXValue, .cgPoint, &origin),
                  AXValueGetValue(list[2] as! AXValue, .cgSize, &size) else { continue }
            result[window] = CGRect(origin: origin, size: size)
        }
    }

    static func move(_ window: AXUIElement, frame: CGRect, origin: CGPoint, target: CGRect) {
        // Keep the offset where possible, without hiding the title bar.
        var position = CGPoint(x: max(target.minX, min(target.maxX - frame.width, origin.x)),
                               y: max(target.minY, min(target.maxY - frame.height, origin.y)))
        if position != frame.origin, let point = AXValueCreate(.cgPoint, &position) {
            AXUIElementSetAttributeValue(window, kAXPositionAttribute as CFString, point)
        }
    }
}
