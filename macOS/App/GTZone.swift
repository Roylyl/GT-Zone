import SwiftUI

@main
struct GTZone: App {
    @NSApplicationDelegateAdaptor(Lifecycle.self) private var delegate
    @State private var model = ConsoleModel()

    var body: some Scene {
        Window("GT-Zone", id: "console") {
            ConsoleView(model: model)
                .background(WindowReader { window in delegate.install(window, model: model) })
                .onChange(of: model.prefs.language) { delegate.updateMenu() }
        }
        .defaultSize(width: 940, height: 750)
        .commands {
            CommandGroup(replacing: .appSettings) {
                Button(L("设置")) { delegate.open(); model.page = .settings }
            }
        }
    }
}

private struct WindowReader: NSViewRepresentable {
    var attach: (NSWindow) -> Void
    func makeNSView(context: Context) -> NSView {
        let view = NSView()
        DispatchQueue.main.async { if let window = view.window { attach(window) } }
        return view
    }
    func updateNSView(_ nsView: NSView, context: Context) {}
}

@MainActor
final class Lifecycle: NSObject, NSApplicationDelegate, NSWindowDelegate {
    private var model: ConsoleModel?
    private var status: NSStatusItem?
    private var terminating = false
    private weak var window: NSWindow?

    func install(_ window: NSWindow, model: ConsoleModel) {
        guard self.window !== window else { return }
        self.window = window
        self.model = model
        window.delegate = self
        window.isReleasedWhenClosed = false
        model.showConsole = { [weak self] in self?.open() }
        #if DEBUG
        if let folder = ProcessInfo.processInfo.environment["GT_CONSOLE_SNAPSHOTS"] {
            model.reviewing = true
            model.log.start()
            model.connect(window)
            open()
            Task {
                await model.snapshots(window: window, folder: URL(filePath: folder))
                RunLoop.main.perform { NSApp.terminate(nil) }
            }
            return
        }
        #endif
        model.connect(window)
        status = NSStatusBar.system.statusItem(withLength: NSStatusItem.squareLength)
        let icon = NSImage(systemSymbolName: "eyeglasses", accessibilityDescription: "GT-Zone")
        icon?.isTemplate = true
        status?.button?.image = icon
        status?.button?.toolTip = "GT-Zone"
        status?.button?.target = self
        status?.button?.action = #selector(clicked)
        status?.button?.sendAction(on: [.leftMouseUp, .rightMouseUp])
        updateMenu()
    }

    private var menu = NSMenu()
    func updateMenu() {
        menu = NSMenu()
        menu.addItem(withTitle: L("打开GT-Zone控制台"), action: #selector(open), keyEquivalent: "").target = self
        menu.addItem(.separator())
        menu.addItem(withTitle: L("退出GT-Zone控制台"), action: #selector(quit), keyEquivalent: "").target = self
    }

    @objc private func clicked() {
        if NSApp.currentEvent?.type == .rightMouseUp, let button = status?.button {
            menu.popUp(positioning: nil, at: NSPoint(x: 0, y: button.bounds.minY), in: button)
        } else { open() }
    }

    @objc func open() {
        if let window {
            if window.isMiniaturized { window.deminiaturize(nil) }
            if !NSScreen.screens.contains(where: { $0.visibleFrame.intersects(window.frame) }) { window.center() }
            window.makeKeyAndOrderFront(nil)
        }
        NSApp.activate()
    }
    @objc private func quit() { NSApp.terminate(nil) }

    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        open()
        return false
    }
    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool { false }

    func windowShouldClose(_ sender: NSWindow) -> Bool {
        guard let model, !terminating else { return true }
        var action = model.prefs.close
        if action == 0 {
            let alert = NSAlert()
            alert.messageText = L("关闭控制台？")
            alert.informativeText = model.live ? L("最小化后，空间桌面会继续运行。") : L("最小化后，可从菜单栏重新打开。")
            alert.addButton(withTitle: L("最小化"))
            alert.addButton(withTitle: L("完全退出"))
            alert.addButton(withTitle: L("取消"))
            alert.showsSuppressionButton = true
            alert.suppressionButton?.title = L("不再提示")
            let answer = alert.runModal()
            guard answer != .alertThirdButtonReturn else { return false }
            action = answer == .alertFirstButtonReturn ? 1 : 2
            if alert.suppressionButton?.state == .on { model.prefs.close = action }
        }
        if action == 1 { sender.orderOut(nil) }
        else { quit() }
        return false
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        guard let model else { return .terminateNow }
        if !model.busy {
            model.shutdownIdle()
            return .terminateNow
        }
        if !terminating {
            terminating = true
            Task {
                await model.shutdown()
                sender.reply(toApplicationShouldTerminate: true)
            }
        }
        return .terminateLater
    }
}
