import AppKit
import Observation
import QuartzCore

@MainActor @Observable
final class ConsoleModel {
    enum Phase { case idle, starting, live, stopping }
    var page: Page? = .desktop {
        didSet { if page != .tracking { cancelCalibration() } }
    }
    var trackingTab = 0 {
        didSet { if trackingTab != 2 { cancelCalibration() } }
    }
    var diagnosticTab = 0
    var selection = 0
    var prefs = Preferences.load() {
        didSet { if prefs != oldValue { changed(from: oldValue) } }
    }
    var sample = TrackingSample()
    var stats = GTGraphicsStats()
    var physical: [DisplayInfo] = []
    var gt: DisplayInfo?
    var draft: [CGPoint]?
    var phase = Phase.idle
    var notice = ""
    var conflicts: [String] = []
    var latest: URL?
    var mediaError = ""
    var exported = false
    var recording = false
    var shooting = false
    var checking = false
    var updateText = "尚未检查更新"
    var version: String { Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "2.0.0" }
    var busy: Bool { phase != .idle }
    var live: Bool { phase == .live }
    var transitioning: Bool { phase == .starting || phase == .stopping }
    var mediaBusy: Bool { mediaTask != nil }
    var ready: Bool { gt != nil && sample.tracking && sample.step == .idle && DisplaySession.supported }
    var previewScreen: DisplayInfo? { physical.first { !$0.isGT } }
    var fixed: [CGRect] { physical.map(\.frame) }
    var frames: [CGRect] { prefs.frames(on: fixed, draft: draft) }
    var requests: [DisplayRequest] {
        let rectangles = frames
        return prefs.active.enumerated().map { i, screen in
            DisplayRequest(width: screen.width, height: screen.height, hz: prefs.hz(i), origin: rectangles[i].origin)
        }
    }
    var modeHint: String? {
        if let gt {
            let full = gt.width == 3840 && gt.height == 1080
            if full != prefs.sbs {
                return full ? "请先将GT切回2D模式。" : "请将GT切至Full SBS，并在显示器设置中选择3840×1080。"
            }
        }
        return prefs.sbs ? "请将GT切至Full SBS（3840×1080）。每眼1920×1080，3D输出60Hz。" : nil
    }
    var status: String {
        switch phase {
        case .starting: return L("正在启动…")
        case .stopping: return L("正在停止…")
        case .idle:
            if !notice.isEmpty { return L(notice) }
            if !DisplaySession.supported { return L("虚拟显示器") + " · " + L("不可用") }
            if gt == nil { return L("等待设备连接") }
            return L(sample.tracking ? "已就绪" : "等待GT姿态数据")
        case .live:
            if !conflicts.isEmpty { return L("快捷键不可用") + " · " + conflicts.joined(separator: "  ") }
            if !sample.tracking { return L(sample.status) }
            return L(notice.isEmpty ? "空间桌面运行中" : notice)
        }
    }

    let tracker = GTTracker()
    let displays = DisplaySession()
    let graphics = GTGraphics()
    let keys = Shortcuts()
    let log = Journal()
    weak var window: NSWindow?
    var showConsole: (() -> Void)?
    var reviewing = false
    private var refresh: Timer?
    private var lastCheck = Date.distantPast
    private var lastPoll = 0.0
    private var lastStats = 0.0
    private var settingsWrite: Task<Void, Never>?
    private var displayObserver: NSObjectProtocol?
    private var lastLog = 0.0
    private var startup: Task<Void, Never>?
    private var teardown: Task<Void, Never>?
    private var mediaTask: Task<Void, Never>?
    private var shotTask: Task<Void, Never>?

    init() { applyAppearance() }

    func connect(_ window: NSWindow) {
        self.window = window
        applyAppearance()
        physical = displays.physical
        gt = physical.first(where: \.isGT)
        guard !reviewing, refresh == nil else { return }
        log.start()
        if CommandLine.arguments.contains("--check-permissions") {
            let screen = CGPreflightScreenCaptureAccess(), accessibility = AXIsProcessTrusted()
            log.event("permissions", "screen=\(screen) accessibility=\(accessibility)")
            if !screen || !accessibility { page = .settings }
        }
        tracker.configure(prefs.tracking)
        tracker.start()
        displays.autoMove = prefs.autoMove
        graphics.onEscape = { [weak self] in self?.stop() }
        graphics.onFailure = { [weak self] message in self?.stop(message) }
        keys.perform = { [weak self] action in self?.shortcut(action) }
        displayObserver = NotificationCenter.default.addObserver(
            forName: NSApplication.didChangeScreenParametersNotification, object: nil, queue: .main
        ) { [weak self] _ in
            MainActor.assumeIsolated { self?.refreshScreens() }
        }
        let timer = Timer(timeInterval: 0.2, repeats: true) { [weak self] timer in
            MainActor.assumeIsolated {
                guard let self else { return }
                self.poll()
                let visible = self.window?.occlusionState.contains(.visible) == true
                let fast = visible && (self.page == .tracking || self.page == .diagnostics || self.recording)
                timer.fireDate = Date(timeIntervalSinceNow: fast ? 0.2 : 0.75)
            }
        }
        timer.tolerance = 0.05
        RunLoop.main.add(timer, forMode: .common)
        refresh = timer
        poll()
    }

    func applyAppearance() {
        let language = Locale.preferredLanguages.first ?? "en"
        let automatic = language.hasPrefix("zh") ?
            (language.contains("Hant") || language.contains("TW") || language.contains("HK") || language.contains("MO") ? 2 : 1) : 3
        GTSetLanguage(Int32(prefs.language == 0 ? automatic : prefs.language))
        window?.appearance = prefs.theme == 0 ? nil : NSAppearance(named: prefs.theme == 1 ? .aqua : .darkAqua)
    }

    private func changed(from old: Preferences) {
        if old.theme != prefs.theme || old.language != prefs.language { applyAppearance() }
        guard !reviewing else { return }
        if old.tracking != prefs.tracking { tracker.configure(prefs.tracking) }
        displays.autoMove = prefs.autoMove
        if live {
            if old.screens != prefs.screens || old.fov != prefs.fov || old.latePose != prefs.latePose ||
               old.positions != prefs.positions { graphics.update(prefs.scene) }
            if old.shortcuts != prefs.shortcuts { conflicts = keys.register(mode: prefs.shortcuts) }
        }
        // Sliders change continuously. Update the renderer immediately and
        // coalesce preferences writes until the gesture has settled.
        settingsWrite?.cancel()
        settingsWrite = Task { [weak self] in
            do { try await Task.sleep(for: .milliseconds(300)) } catch { return }
            self?.prefs.save()
            self?.settingsWrite = nil
        }
    }

    private func refreshScreens() {
        guard phase == .idle else { return }
        let screens = displays.physical
        if screens != physical { physical = screens; draft = nil; notice = "" }
        let target = screens.first(where: \.isGT)
        if gt != target { gt = target }
    }

    private func poll() {
        let now = CACurrentMediaTime()
        let next = tracker.sample()
        if sample.tracking != next.tracking {
            log.event("HID", next.status)
            if next.tracking { notice = "" }
        }
        if next.modeEvents > sample.modeEvents && live {
            notice = "检测到空间键，请确认GT仍在Follow模式。"
        }
        if next.connected || sample.connected || next.status != sample.status || next.step != sample.step { sample = next }
        if live && (now - lastStats >= 1 || recording && page == .capture) {
            lastStats = now
            stats = graphics.stats
            if let error = stats.error {
                mediaError = error
                if recording && !mediaBusy { toggleRecording() }
            }
            if recording && !stats.recording && !mediaBusy { recording = false }
            if now - lastLog > 5 {
                lastLog = now
                log.event("render", String(format: "HID %.1f Hz, output %.1f fps, presented %.1f fps, stalls %d",
                                          sample.hz, stats.fps, stats.presentedFPS, stats.stalls)
                          + ", HID to Metal P50/95/99 \(stats.latencies[7]) ms, capture \(stats.captureLimit.map { "\($0) fps" } ?? "native")")
            }
        }
        if now - lastPoll > 0.75 {
            lastPoll = now
            if live && !displays.healthy { stop("GT显示模式已改变，空间桌面已停止。") }
            if prefs.autoUpdates && Date().timeIntervalSince(lastCheck) > 3600 { checkUpdates() }
        }
    }

    func setCount(_ count: Int) {
        guard !busy, (1...4).contains(count), prefs.count != count else { return }
        var plan = prefs
        plan.count = count
        plan.positions = []
        plan.synchronize(plan.frames(on: fixed))
        draft = nil
        selection = min(selection, count - 1)
        prefs = plan
    }

    func resize(_ i: Int, width: Int, height: Int) {
        guard !busy, (320...8192).contains(width), (200...8192).contains(height),
              prefs.screens[i].width != width || prefs.screens[i].height != height else { return }
        var plan = prefs
        plan.screens[i].width = width
        plan.screens[i].height = height
        plan.positions = []
        draft = nil
        plan.synchronize(plan.frames(on: fixed))
        prefs = plan
    }

    func drag(_ index: Int, to origin: CGPoint, tolerance: CGFloat) {
        let boxes = frames
        var positions = boxes.map(\.origin)
        positions[index] = displays.snapped(boxes, index: index, origin: origin, tolerance: tolerance)
        if positions != boxes.map(\.origin) { draft = positions }
    }

    func applyLayout() {
        guard draft != nil, !transitioning else { return }
        do {
            let boxes = try displays.layout(requests)
            if live { try displays.arrange(requests) }
            var plan = prefs
            plan.positions = boxes.map(\.origin)
            plan.synchronize(boxes)
            prefs = plan
            draft = nil
            notice = ""
        } catch { notice = error.localizedDescription }
    }

    func start() {
        guard phase == .idle, ready, let gt else { return }
        if (gt.width == 3840 && gt.height == 1080) != prefs.sbs { notice = modeHint ?? ""; return }
        applyLayout()
        guard draft == nil else { return }
        if !DisplaySession.isValid(fixed + frames) {
            prefs.positions = []
            page = .layout
            notice = "物理显示布局已变化，已恢复自动排列。确认后请重新启动。"
            return
        }
        let alert = NSAlert()
        alert.messageText = L("启动空间桌面")
        alert.informativeText = L(prefs.sbs ? "请确认GT已切换到Full SBS和Follow（随行）模式。" : "请确认GT已切换到2D和Follow（随行）模式。")
        alert.addButton(withTitle: L("确认"))
        alert.addButton(withTitle: L("取消"))
        guard alert.runModal() == .alertFirstButtonReturn else { return }
        guard CGPreflightScreenCaptureAccess() || CGRequestScreenCaptureAccess() else {
            notice = "请允许屏幕录制后重试。"
            page = .settings
            return
        }

        // Match Windows Session::start. The console may have been open
        // before the user put the glasses on, or since a previous session.
        tracker.recenter()
        phase = .starting
        notice = ""
        mediaError = ""
        let target = requests
        log.event("start", "\(prefs.sbs ? "SBS" : "2D") " + target.map { "\($0.width)×\($0.height)@\($0.hz)" }.joined(separator: " "))
        startup = Task {
            defer { startup = nil }
            do {
                try await displays.start(target, sbs: prefs.sbs, console: window)
                try Task.checkCancellation()
                guard let output = displays.gt, output.id == gt.id, tracker.sample().tracking else {
                    throw GTGraphicsError("等待GT姿态数据")
                }
                self.gt = output
                try await graphics.start(gt: output.id, preview: prefs.preview ? previewScreen?.id : nil,
                                         screens: displays.virtualIDs, rates: target.map(\.hz), sbs: prefs.sbs,
                                         scene: prefs.scene, pose: tracker.pose)
                try Task.checkCancellation()
                graphics.update(prefs.scene)
                phase = .live
                conflicts = keys.register(mode: prefs.shortcuts)
                notice = displays.warning ?? ""
                log.event("live", output.name + " \(output.width)×\(output.height)@\(output.hz)")
            } catch {
                if phase != .stopping { stop(error.localizedDescription) }
            }
        }
    }

    func stop(_ reason: String = "") {
        guard phase == .live || phase == .starting else { return }
        phase = .stopping
        keys.release()
        conflicts = []
        startup?.cancel()
        if !recording { mediaTask?.cancel() }
        teardown = Task {
            await startup?.value
            await mediaTask?.value
            await shotTask?.value
            if recording { await finishRecording() }
            await graphics.stop()
            displays.stop()
            stats = GTGraphicsStats()
            phase = .idle
            refreshScreens()
            notice = reason.isEmpty ? (displays.warning ?? "") : reason
            log.event("stop", notice)
            teardown = nil
        }
    }

    func shutdown() async {
        refresh?.invalidate()
        stop()
        await teardown?.value
        shutdownIdle()
    }

    func shutdownIdle() {
        refresh?.invalidate()
        if let displayObserver { NotificationCenter.default.removeObserver(displayObserver) }
        settingsWrite?.cancel()
        if !reviewing && settingsWrite != nil { prefs.save() }
        keys.release()
        tracker.stop()
        log.event("quit", "")
    }

    private func shortcut(_ action: Shortcut) {
        guard live else { return }
        switch action {
        case .panel:
            if let window, window.isVisible && !window.isMiniaturized { window.orderOut(nil) }
            else { showConsole?() }
        case .center: recenter()
        case .stop: stop()
        case .shot: screenshot()
        case .video: toggleRecording()
        }
    }

    func recenter() {
        tracker.recenter()
        notice = ""
        log.event("center", sample.status)
    }

    func calibrate(_ action: CalibrationAction) {
        guard !busy else { return }
        guard tracker.calibrate(action) else { notice = "校准操作失败"; return }
        if action == .save || action == .reset {
            prefs.tracking.magnetic = false
            prefs.tracking.savedBias = true
            prefs.tracking.savedMount = true
            tracker.configure(prefs.tracking)
        }
        sample = tracker.sample()
        notice = ""
    }

    private func cancelCalibration() {
        if sample.step != .idle { calibrate(.cancel) }
    }

    func screenshot() {
        guard live, !shooting else { return }
        shooting = true
        mediaError = ""
        shotTask = Task {
            defer { shotTask = nil; shooting = false }
            do {
                latest = try await graphics.screenshot(both: prefs.sbs && prefs.bothShot)
                log.event("png", latest?.lastPathComponent ?? "")
            } catch { mediaError = error.localizedDescription }
        }
    }

    func toggleRecording() {
        guard live else { return }
        if let mediaTask {
            if !recording { mediaTask.cancel() }
            return
        }
        mediaError = ""
        mediaTask = Task {
            defer { mediaTask = nil }
            if recording { await finishRecording(); return }
            do {
                try await graphics.startRecording(eye: prefs.sbs ? prefs.eye : 0, height: prefs.videoHeight,
                                                  fps: prefs.videoFPS, audio: prefs.audio)
                recording = true
                log.event("video", "\(prefs.videoHeight)p · \(prefs.videoFPS)fps")
            } catch is CancellationError { return }
            catch { mediaError = error.localizedDescription }
        }
    }

    private func finishRecording() async {
        defer { recording = false }
        do {
            if let url = try await graphics.stopRecording() { latest = url; log.event("mp4", url.lastPathComponent) }
        } catch { mediaError = error.localizedDescription; log.event("error", mediaError) }
    }

    func openLogs() { NSWorkspace.shared.open(log.directory) }

    func checkUpdates() {
        guard !checking else { return }
        checking = true
        lastCheck = Date()
        updateText = "正在检查更新…"
        Task {
            defer { checking = false }
            do {
                let url = URL(string: "https://api.github.com/repos/Roylyl/GT-Zone/releases/latest")!
                let (data, response) = try await URLSession.shared.data(for: URLRequest(url: url, timeoutInterval: 15))
                guard (response as? HTTPURLResponse)?.statusCode == 200,
                      let json = try JSONSerialization.jsonObject(with: data) as? [String: Any],
                      let tag = json["tag_name"] as? String else { updateText = "检查更新失败"; return }
                let number = tag.trimmingCharacters(in: CharacterSet(charactersIn: "vV"))
                updateText = version.compare(number, options: .numeric) == .orderedAscending ?
                    "发现新版本 \(tag)" : "已是最新版本"
            } catch { updateText = "无法连接GitHub" }
        }
    }
}
