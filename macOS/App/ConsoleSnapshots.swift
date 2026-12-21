#if DEBUG
import AppKit

// GT_CONSOLE_SNAPSHOTS=/path/to/folder run from the Debug scheme.
// Only render this window. No USB access, display changes, saved settings or hotkeys.
extension ConsoleModel {
    func snapshots(window: NSWindow, folder: URL) async {
        let cases: [(String, Page, Int)] = [
            ("01-空间桌面-2D", .desktop, 0), ("02-空间桌面-SBS-3D", .desktop, 1),
            ("03-显示排列", .layout, 0), ("04-头部追踪-响应与稳定性", .tracking, 0),
            ("05-头部追踪-轴向校正", .tracking, 1), ("06-头部追踪-传感器校准", .tracking, 2),
            ("07-实时诊断-设备与画面", .diagnostics, 0), ("08-实时诊断-追踪与延迟", .diagnostics, 1),
            ("09-录制-当前视角", .capture, 0), ("10-录制-Full-SBS", .capture, 1),
            ("11-设置", .settings, 0), ("13-关于", .about, 0), ("14-捐赠", .donate, 0),
            ("15-录制-SBS单眼", .capture, 2)
        ]
        window.setContentSize(NSSize(width: 960, height: 785))
        window.center()
        window.makeKeyAndOrderFront(nil)
        NSApp.activate(ignoringOtherApps: true)
        for theme in [1, 2] {
            let output = folder.appending(path: theme == 1 ? "浅色" : "深色")
            do {
                try FileManager.default.createDirectory(at: output, withIntermediateDirectories: true)
                for (name, page, tab) in cases {
                    var choice = Preferences()
                    choice.language = 1
                    choice.theme = theme
                    if page == .layout { choice.count = 4 }
                    if page == .capture || page == .desktop { choice.sbs = tab > 0 }
                    if page == .capture { choice.eye = tab == 2 ? 2 : 0; choice.bothShot = tab == 1 }
                    prefs = choice
                    self.page = page
                    if page == .tracking { trackingTab = tab }
                    if page == .diagnostics { diagnosticTab = tab }
                    try await Task.sleep(for: .milliseconds(350))
                    let file = page == .settings && theme == 2 ? "12-设置" : name
                    let request = folder.appending(path: "window.txt")
                    let path = output.appending(path: file + ".png").path
                    try "\(window.windowNumber)\n\(path)".write(to: request, atomically: true, encoding: .utf8)
                    for _ in 0..<100 {
                        if !FileManager.default.fileExists(atPath: request.path) { break }
                        try await Task.sleep(for: .milliseconds(40))
                    }
                    if FileManager.default.fileExists(atPath: request.path) { return }
                }
            } catch { print(error) }
        }
    }
}
#endif
