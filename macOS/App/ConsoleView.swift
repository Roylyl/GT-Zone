import SwiftUI

struct ConsoleView: View {
    @Bindable var model: ConsoleModel
    @State var donation: String?
    @State var screenAllowed = false
    @State var axAllowed = false

    var body: some View {
        NavigationSplitView {
            List(Page.allCases, selection: $model.page) { page in
                HStack(spacing: 10) {
                    Image(systemName: page.icon)
                        .font(.system(size: 15, weight: .regular))
                        .symbolVariant(.none)
                        .foregroundStyle(Color.blue)
                        .frame(width: 21, height: 22)
                    Text(L(page.rawValue))
                }
                .padding(.vertical, 4)
                .tag(page)
            }
            .listStyle(.sidebar)
            .safeAreaInset(edge: .top, spacing: 0) {
                Text("GT-Zone").font(.headline).frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.leading, 21).padding(.top, 6).padding(.bottom, 10)
            }
            .navigationTitle("GT-Zone")
            .navigationSplitViewColumnWidth(min: 160, ideal: 188, max: 230)
        } detail: {
            VStack(spacing: 0) {
                ScrollView {
                    VStack(alignment: .leading, spacing: 4) {
                        switch model.page ?? .desktop {
                        case .desktop: desktopPage
                        case .layout: layoutPage
                        case .tracking: trackingPage
                        case .diagnostics: diagnosticsPage
                        case .capture: capturePage
                        case .settings: settingsPage
                        case .about: aboutPage
                        case .donate: donatePage
                        }
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.horizontal, 22).padding(.top, 9).padding(.bottom, 18)
                    .disabled(model.transitioning)
                }
                .id(model.page)
                Divider()
                footer
            }
            .background(Color(nsColor: .windowBackgroundColor).overlay(Color.secondary.opacity(0.045)))
            .navigationTitle(L((model.page ?? .desktop).rawValue))
        }
        .frame(minWidth: 825, minHeight: 596)
        .preferredColorScheme(model.prefs.theme == 0 ? nil : model.prefs.theme == 1 ? .light : .dark)
        .id(model.prefs.language)
    }

    private var footer: some View {
        HStack(alignment: .bottom, spacing: 10) {
            VStack(alignment: .leading, spacing: 7) {
                Text(model.status).foregroundStyle(.blue).lineLimit(2).help(model.status)
                let mode = model.prefs.shortcuts
                if mode != 2 {
                    HStack(spacing: 16) {
                        ForEach([Shortcut.panel, .center, .stop], id: \.self) { key in
                            Text(key.label(mode)).help(L(key == .panel ? "显示或隐藏控制台" : key == .center ? "重新居中" : "停止虚拟屏"))
                        }
                    }.font(.callout).foregroundStyle(.secondary)
                }
            }
            Spacer(minLength: 0)
            Button(L("重新居中")) { model.recenter() }.controlSize(.large)
                .disabled(model.transitioning)
            Button {
                if model.live { model.stop() } else { model.start() }
            } label: {
                Text(L(model.busy ? "停止空间桌面" : "启动空间桌面")).frame(minWidth: 112)
            }
            .controlSize(.large).buttonStyle(.borderedProminent)
            .disabled(model.transitioning || (!model.live && !model.ready))
        }
        .padding(.horizontal, 22).padding(.vertical, 13)
    }

    var countRow: some View {
        SettingRow("虚拟屏数量") {
            Choice("虚拟屏数量", Binding(get: { model.prefs.count - 1 }, set: { model.setCount($0 + 1) }),
                   (1...4).map { "\($0)块虚拟屏" }).disabled(model.busy)
        }
    }

    @ViewBuilder private var desktopPage: some View {
        let plan = model.prefs
        let preview = model.previewScreen != nil
        Heading("连接与输出")
        ValueRow("眼镜", model.gt.map { "\($0.width)×\($0.height) · \($0.hz)Hz" } ?? "GT未连接")
        ValueRow("GT头部追踪", model.sample.tracking ?
                 String(format: L("追踪中 · %.0fHz"), model.sample.hz) : "等待姿态数据", accent: true)
        SettingRow("画面输出") {
            Choice("画面输出", Binding(get: { preview && model.prefs.preview ? 1 : 0 },
                                    set: { model.prefs.preview = $0 == 1 }),
                   preview ? ["GT全屏", "GT全屏及实屏预览"] : ["GT全屏"]).disabled(model.busy)
        }
        SettingRow("显示模式") {
            Text(L("2D模式")).foregroundStyle(plan.sbs ? Color.secondary : Color.primary)
            Toggle(L("显示模式"), isOn: $model.prefs.sbs).toggleStyle(.switch).labelsHidden().disabled(model.busy)
            Text(L("SBS-3D模式")).foregroundStyle(plan.sbs ? Color.primary : Color.secondary)
        }
        if plan.sbs { RangeRow("瞳距", $model.prefs.ipd, 50...80, "mm").disabled(model.busy) }
        if let hint = model.modeHint {
            Text(L(hint)).font(.callout).foregroundStyle(.secondary).padding(.leading, 14)
        }
        Heading("工作区")
        countRow
        SettingRow("分辨率与摆放") { Button(L("显示排列")) { model.page = .layout } }
        SwitchRow("自动将GT窗口移到A屏", $model.prefs.autoMove)
        if model.live { Button(L("找回窗口")) { model.displays.recoverWindows() } }
        Heading("画面")
        ValueRow("虚拟桌面A", "\(plan.screens[0].sizeName) · \(plan.hz(0))Hz")
        if model.live, let gt = model.gt {
            ValueRow("GPU源纹理", "\(plan.screens[0].sizeName) → \(gt.width)×\(gt.height)")
        } else { ValueRow("GPU源纹理", "原始分辨率") }
    }

    private var recordingState: String {
        if model.mediaBusy { return model.recording ? "正在保存…" : "准备录屏…" }
        if !model.recording { return model.live ? "已就绪" : "等待空间桌面" }
        let t = Int(model.stats.seconds)
        return String(format: L("录制中 · %02d:%02d:%02d"), t / 3600, t / 60 % 60, t % 60)
            + " · " + String(format: L("录制丢帧%u"), model.stats.dropped)
    }

    @ViewBuilder private var capturePage: some View {
        let plan = model.prefs
        let locked = model.recording || model.mediaBusy
        Heading("截屏与录屏")
        SettingRow("PNG") {
            Text(Shortcut.shot.label(plan.shortcuts)).foregroundStyle(.secondary)
            Button { model.screenshot() } label: { Text(L("截屏")).frame(width: 112) }
                .disabled(!model.live || model.shooting)
        }
        SettingRow("MP4") {
            Text(Shortcut.video.label(plan.shortcuts)).foregroundStyle(.secondary)
            Button { model.toggleRecording() } label: {
                Text(L(model.recording ? "结束录屏" : model.mediaBusy ? "取消" : "开始录屏")).frame(width: 112)
            }.buttonStyle(.borderedProminent).disabled(!model.live || (model.recording && model.mediaBusy))
        }
        ValueRow("录制状态", recordingState, accent: true)
        Heading("画面与声音")
        if plan.sbs {
            SettingRow("录屏画面") {
                Choice("录屏画面", $model.prefs.eye, ["双眼", "左眼", "右眼"]).disabled(locked)
            }
        }
        SettingRow("录屏分辨率") {
            if plan.pair {
                Choice("录屏分辨率", .constant(0), ["Full-SBS · 3840×1080"]).disabled(true)
            } else {
                Choice("录屏分辨率", $model.prefs.videoSize, ["1080p · 1920×1080", "2K · 2560×1440", "4K · 3840×2160"])
                    .disabled(locked)
            }
        }
        SettingRow("录屏帧率") {
            Picker(L("录屏帧率"), selection: plan.pair ? .constant(60) : $model.prefs.rate) {
                ForEach(ScreenPlan.rates, id: \.self) { Text("\($0)fps").tag($0) }
            }.labelsHidden().frame(width: 194, alignment: .trailing).disabled(locked || plan.pair)
        }
        SwitchRow("录制系统声音", $model.prefs.audio).disabled(locked)
        SettingRow("截屏画面") {
            Choice("截屏画面", Binding(get: { plan.sbs && plan.bothShot ? 1 : 0 },
                                  set: { model.prefs.bothShot = $0 == 1 }),
                   plan.sbs ? ["左眼 · 1920×1080", "双眼 · 3840×1080"] : ["当前视角"])
                .disabled(!plan.sbs || locked)
        }
        Heading("保存位置")
        SettingRow("Mac桌面") {
            Button(L("打开桌面")) { NSWorkspace.shared.open(URL.desktopDirectory) }
        }
        ValueRow("最近保存", model.latest?.lastPathComponent ?? "—")
        if !model.mediaError.isEmpty { Text(L(model.mediaError)).foregroundStyle(.red).textSelection(.enabled) }
    }
}
