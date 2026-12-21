import SwiftUI
import UniformTypeIdentifiers

extension ConsoleView {
    @ViewBuilder var settingsPage: some View {
        Heading("显示设置")
        SettingRow("外观") { Choice("外观", $model.prefs.theme, ["跟随系统", "浅色模式", "深色模式"]) }
        SettingRow("语言") { Choice("语言", $model.prefs.language, ["跟随系统", "简体中文", "繁體中文", "English"]) }
        SwitchRow("GT优先渲染", $model.prefs.priority).disabled(model.busy)
        SwitchRow("独立渲染光标", $model.prefs.cursor).disabled(model.busy)
        Heading("控制台设置")
        SettingRow("关闭控制台时") { Choice("关闭控制台时", $model.prefs.close, ["每次询问", "最小化", "完全退出"]) }
        SettingRow("全局快捷键") { Choice("全局快捷键", $model.prefs.shortcuts, ["Control+Shift", "Control+Option", "关闭"]) }
        Heading("系统权限")
        Group {
            privacyRow("屏幕与系统音频录制", allowed: screenAllowed, pane: "ScreenCapture")
            privacyRow("辅助功能", allowed: axAllowed, pane: "Accessibility")
            SettingRow("虚拟显示器") {
                Text(L(DisplaySession.supported ? "可用" : "不可用")).foregroundStyle(.secondary)
                Button(L("显示器设置")) { open("x-apple.systempreferences:com.apple.Displays-Settings.extension") }
            }
        }
        .onAppear { updateAccess() }
        .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in updateAccess() }
    }

    private func updateAccess() {
        screenAllowed = CGPreflightScreenCaptureAccess()
        axAllowed = AXIsProcessTrusted()
    }

    private func privacyRow(_ name: String, allowed: Bool, pane: String) -> some View {
        SettingRow(name) {
            if allowed { Text(L("已允许")).foregroundStyle(.secondary) }
            Button(L("打开系统设置")) {
                if !allowed {
                    if pane == "ScreenCapture" { _ = CGRequestScreenCaptureAccess() }
                    else { _ = AXIsProcessTrustedWithOptions([kAXTrustedCheckOptionPrompt.takeUnretainedValue() as String: true] as CFDictionary) }
                }
                open("x-apple.systempreferences:com.apple.preference.security?Privacy_" + pane)
            }
        }
    }

    private func open(_ value: String) {
        if let url = URL(string: value) { NSWorkspace.shared.open(url) }
    }

    @ViewBuilder var aboutPage: some View {
        Heading("关于GT-Zone")
        ValueRow("版本", model.version)
        #if arch(arm64)
        ValueRow("运行架构", "arm64 · SwiftUI")
        #else
        ValueRow("运行架构", "x86_64 · SwiftUI")
        #endif
        SettingRow("软件许可") {
            Button("MITNC-1.0") {
                if let file = Bundle.main.url(forResource: "LICENSE", withExtension: nil) {
                    NSWorkspace.shared.open([file], withApplicationAt: URL(filePath: "/System/Applications/TextEdit.app"),
                                            configuration: NSWorkspace.OpenConfiguration(), completionHandler: nil)
                }
            }
        }
        SettingRow("项目主页") { Button("Roylyl/GT-Zone") { open("https://github.com/Roylyl/GT-Zone") } }
        Heading("软件更新")
        SwitchRow("自动检查更新", $model.prefs.autoUpdates)
        HStack {
            Button(L("检查更新")) { model.checkUpdates() }.disabled(model.checking)
            Button(L("查看发行说明")) { open("https://github.com/Roylyl/GT-Zone/releases") }
        }.padding(.top, 4)
        Text(L(model.updateText)).foregroundStyle(.secondary)
        Heading("诊断日志")
        SettingRow(model.exported ? "已导出日志" : (model.log.ready ? "正在记录" : "日志写入失败")) {
            Button(L("导出日志")) {
                do { model.exported = try model.log.export() }
                catch { model.notice = error.localizedDescription }
            }
        }
    }

    @ViewBuilder var donatePage: some View {
        Heading("支持GT-Zone")
        Text(L("GT-Zone免费使用，捐赠完全自愿。")).padding(.bottom, 5)
        HStack(spacing: 10) {
            donationCard("微信支付", "wechat")
            donationCard("支付宝", "alipay")
            donationCard("AlipayHK", "alipayhk")
        }
        .sheet(isPresented: Binding(get: { donation != nil }, set: { if !$0 { donation = nil } })) {
            if let donation, let image = image(donation) {
                VStack {
                    Image(nsImage: image).resizable().scaledToFit().frame(maxWidth: 450, maxHeight: 560)
                    Button(L("关闭")) { self.donation = nil }.keyboardShortcut(.cancelAction)
                }.padding()
            }
        }
        Heading("PayPal")
        SettingRow("RoyRoylyl") {
            Button(L("通过PayPal捐赠")) { open("https://paypal.me/RoyRoylyl") }.buttonStyle(.borderedProminent)
        }
    }

    private func image(_ name: String) -> NSImage? {
        guard let url = Bundle.main.url(forResource: name, withExtension: "jpg", subdirectory: "donation") else { return nil }
        return NSImage(contentsOf: url)
    }

    private func donationCard(_ title: String, _ key: String) -> some View {
        Button {
            donation = key
        } label: {
            VStack(alignment: .leading, spacing: 11) {
                Text(L(title)).font(.headline)
                if let image = image(key) {
                    Image(nsImage: image).resizable().interpolation(.high).scaledToFit()
                        .frame(maxWidth: .infinity).frame(height: 220)
                }
                Text(L("点击放大")).foregroundStyle(.secondary)
            }
            .padding(14).frame(maxWidth: .infinity)
            .background(Color(nsColor: .controlBackgroundColor), in: RoundedRectangle(cornerRadius: 9))
            .overlay(RoundedRectangle(cornerRadius: 9).strokeBorder(.primary.opacity(0.08)))
        }.buttonStyle(.plain)
    }
}

@MainActor
final class Journal {
    let directory = URL.libraryDirectory.appending(path: "Logs/GT-Zone")
    private var file: URL { directory.appending(path: "GT-Zone.csv") }
    private var stream: FileHandle?
    var ready: Bool { stream != nil }

    func start() {
        let fm = FileManager.default
        do {
            try fm.createDirectory(at: directory, withIntermediateDirectories: true)
            if let size = try? file.resourceValues(forKeys: [.fileSizeKey]).fileSize, size > 2_000_000 {
                let previous = directory.appending(path: "GT-Zone.previous.csv")
                if fm.fileExists(atPath: previous.path) { try fm.removeItem(at: previous) }
                try fm.moveItem(at: file, to: previous)
            }
            if !fm.fileExists(atPath: file.path) {
                try Data("time,event,detail\n".utf8).write(to: file, options: .withoutOverwriting)
            }
            stream = try FileHandle(forWritingTo: file)
            try stream?.seekToEnd()
            event("launch", ProcessInfo.processInfo.operatingSystemVersionString)
        } catch { stream = nil }
    }

    func event(_ kind: String, _ detail: String) {
        let quoted = detail.replacingOccurrences(of: "\"", with: "\"\"")
        let line = "\(Date().ISO8601Format()),\(kind),\"\(quoted)\"\n"
        do { try stream?.write(contentsOf: Data(line.utf8)) }
        catch { stream = nil }
    }

    func export() throws -> Bool {
        let save = NSSavePanel()
        save.allowedContentTypes = [.commaSeparatedText]
        save.nameFieldStringValue = "GT-Zone-\(Int(Date().timeIntervalSince1970)).csv"
        guard save.runModal() == .OK, let destination = save.url, destination != file else { return false }
        try Data(contentsOf: file).write(to: destination, options: .atomic)
        return true
    }
}
