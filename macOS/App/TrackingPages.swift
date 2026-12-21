import SwiftUI
import QuartzCore

extension ConsoleView {
    @ViewBuilder var trackingPage: some View {
        Tabs($model.trackingTab, ["响应与稳定性", "轴向校正", "传感器校准"])
        switch model.trackingTab {
        case 1: axisControls
        case 2: CalibrationPanel(model: model)
        default: responseControls
        }
    }

    @ViewBuilder private var responseControls: some View {
        let reading = model.prefs.tracking.reading > 0
        Heading("基础设置")
        RangeRow("运动预测", $model.prefs.tracking.predictionMs, 0...15, "ms")
        if reading {
            ValueRow("静止稳像强度", "由阅读防抖接管")
        } else {
            RangeRow("静止稳像强度", $model.prefs.tracking.stability, 0...100, "%")
        }
        SwitchRow("动态稳像", $model.prefs.tracking.responsive)
        SwitchRow("防止零偏误校准", $model.prefs.tracking.guardBias)
        SettingRow("水平视场角(°)") {
            NumberBox(value: $model.prefs.fov, range: 20...120, digits: 1)
        }
        Heading("实验性功能")
        SettingRow("阅读防抖") {
            Choice("阅读防抖", $model.prefs.tracking.reading, ["关闭", "低", "中", "高", "极强"])
        }
        SwitchRow("阅读保持", reading ? $model.prefs.tracking.hold : .constant(false))
            .disabled(!reading)
        SwitchRow("自适应运动预测", $model.prefs.tracking.adaptivePrediction)
        SwitchRow("静止零偏修正", $model.prefs.tracking.refineBias)
        SwitchRow("渲染前取姿态", $model.prefs.latePose)
        if model.sample.hasField {
            SwitchRow("磁力计防漂移", $model.prefs.tracking.magnetic)
        } else {
            SettingRow("磁力计防漂移") {
                Button(L("前往校准")) { model.trackingTab = 2 }
            }
        }
    }

    @ViewBuilder private var axisControls: some View {
        Heading("轴向校正")
        SettingRow("轴顺序") {
            Choice("轴顺序", $model.prefs.tracking.axisOrder, [
                "偏航 · 俯仰 · 侧倾", "偏航 · 侧倾 · 俯仰", "俯仰 · 偏航 · 侧倾",
                "俯仰 · 侧倾 · 偏航", "侧倾 · 偏航 · 俯仰", "侧倾 · 俯仰 · 偏航"
            ])
        }
        SwitchRow("偏航 · 向右转头 · 反向", $model.prefs.tracking.reverseYaw)
        SwitchRow("俯仰 · 抬头 · 反向", $model.prefs.tracking.reversePitch)
        SwitchRow("侧倾 · 向右倾斜 · 反向", $model.prefs.tracking.reverseRoll)
        Heading("佩戴姿态")
        ValueRow("偏航", String(format: "%+.2f°", model.sample.yaw), accent: true)
        ValueRow("俯仰", String(format: "%+.2f°", model.sample.pitch), accent: true)
        ValueRow("侧倾", String(format: "%+.2f°", model.sample.roll), accent: true)
    }

    @ViewBuilder var diagnosticsPage: some View {
        HStack(spacing: 8) {
            Tabs($model.diagnosticTab, ["设备与画面", "追踪与延迟"])
            Button(L("打开记录文件夹")) { model.openLogs() }
        }
        if model.diagnosticTab == 0 {
            deviceRows
        } else {
            latencyRows
        }
    }

    @ViewBuilder private var deviceRows: some View {
        let s = model.sample
        Heading("USB与姿态")
        ValueRow("设备ID与固件", s.device)
        ValueRow("当前接口", s.interfaceName)
        ValueRow("最近收包", s.packetTime + String(format: " · %.1fHz", s.hz), accent: true)
        ValueRow("姿态状态", s.status + String(format: " · %.1f°/s · %lld", s.speedDps, s.packets))
        ValueRow("偏航/俯仰/侧倾", String(format: "%+.2f°   %+.2f°   %+.2f°", s.yaw, s.pitch, s.roll))
        Heading("捕获与输出")
        ForEach(0..<model.prefs.count, id: \.self) { index in
            let screen = model.prefs.screens[index]
            let fps = model.stats.captureFPS
            let rate = fps.indices.contains(index) ? fps[index] : 0
            let value = screen.sizeName + String(format: " · %dHz · %.1ffps", model.prefs.hz(index), rate)
            ValueRow("虚拟屏" + ScreenPlan.names[index], model.live ? value : "—")
        }
        if model.live, let gt = model.gt {
            ValueRow("GT输出", String(format: "%d×%d · %dHz · %.1ffps",
                                      gt.width, gt.height, gt.hz, model.stats.fps), accent: true)
        } else {
            ValueRow("GT输出", "等待启动", accent: true)
        }
        ValueRow("Metal呈现", model.live && model.stats.presentedFPS > 0 ? String(format: "%.1ffps", model.stats.presentedFPS) : "—")
        ValueRow("渲染调度", model.live ? "CAMetalDisplayLink · VSync" : "—")
        if model.live, let limit = model.stats.captureLimit {
            ValueRow("虚拟屏采集上限", "\(limit)fps")
        }
        ValueRow("累计长帧", model.live ? String(model.stats.stalls) : "—")
        if model.prefs.preview {
            ValueRow("实屏预览", model.live ? String(format: "%.1ffps", model.stats.mirrorFPS) : "—")
        }
    }

    @ViewBuilder private var latencyRows: some View {
        let s = model.sample
        Heading("传感器")
        ValueRow("校准质量", s.quality > 0 ? s.qualityText : "未校准")
        ValueRow("磁力计", s.magStatus + String(format: " · %.1fHz", s.magHz), accent: true)
        ValueRow("磁场XYZ", s.magFresh ? String(format: "%+.2f   %+.2f   %+.2fµT",
                                              s.magRaw.x, s.magRaw.y, s.magRaw.z) : "—")
        let error = s.magTracking ? String(format: "%+.3f°", s.magError) : "—"
        ValueRow("航向偏差/累计修正", error + String(format: "/%+.3f°", s.magCorrection))
        let hold = s.holding ? "保持中" : "跟随"
        ValueRow("阅读保持/预测/融合", s.tracking ? hold + String(format: "/%.2fms/%.1fµs", s.leadMs, s.fusionUs) : "—")

        Heading("软件耗时（ms）    P50/P95/P99")
        let labels = ["HID收包至Present", "A屏取到新帧至提交", "光标取样到提交", "Present调用",
                      "提交间隔", "帧等待", "ScreenCaptureKit取帧", "HID收包至Metal呈现"]
        ForEach(labels.indices, id: \.self) { index in
            let times = model.stats.latencies
            let value = model.live && times.indices.contains(index) ? times[index] : "—"
            ValueRow(labels[index], value.replacingOccurrences(of: " / ", with: "/"), accent: true)
        }
        ValueRow("渲染前取姿态", String(format: L("跳过提交 %u帧"), UInt32(clamping: model.stats.skipped)))
    }
}

private extension TrackingSample {
    var packetTime: String {
        guard receivedAt > 0 else { return "—" }
        let date = Date(timeIntervalSinceNow: receivedAt - CACurrentMediaTime())
        let parts = Calendar.current.dateComponents([.hour, .minute, .second, .nanosecond], from: date)
        return String(format: "%02d:%02d:%02d.%03d", parts.hour ?? 0, parts.minute ?? 0,
                      parts.second ?? 0, (parts.nanosecond ?? 0) / 1_000_000)
    }

    var qualityText: String { String(format: "%.0f%% · RMS %.3f°/s", quality * 100, noise) }
}

private struct CalibrationPanel: View {
    @Bindable var model: ConsoleModel
    @State private var confirmingReset = false

    private var stage: Int {
        switch model.sample.step {
        case .idle, .bias: 0
        case .review, .field, .retryField: 2
        default: 1
        }
    }

    private var hint: String {
        switch model.sample.step {
        case .idle:
            if model.busy { return "请先停止空间桌面" }
            return model.sample.tracking ? "将眼镜平放在稳固的桌面上" : "等待设备连接"
        case .bias: return "保持眼镜静止，移动会重新计时"
        case .wear: return "戴上眼镜，坐直并平视前方"
        case .neutral: return "保持平视，头部静止"
        case .nod: return "缓慢低头约15°"
        case .returnToCenter: return "回到平视位置，保持静止"
        case .review: return "可以保存，也可以继续校准磁力计"
        case .field: return "远离磁吸设备，缓慢左右转头、点头和左右歪头"
        case .retryField: return "磁场不稳或转动范围不足，请重试"
        case .failed: return "动作偏差过大，请重新校准"
        }
    }

    private var symbol: String {
        switch model.sample.step {
        case .review: "checkmark.circle"
        case .field, .retryField: "location.north.circle"
        default: "eyeglasses"
        }
    }

    var body: some View {
        let s = model.sample
        let stages = ["陀螺仪", "佩戴姿态", "磁力计（可选）"]
        HStack(spacing: 23) {
            ForEach(stages.indices, id: \.self) { i in
                Text("\(i + 1)  " + L(stages[i]))
                    .foregroundStyle(stage == i ? Color.blue : Color.secondary)
            }
        }.font(.headline).padding(.vertical, 10)
        VStack(spacing: 13) {
            Image(systemName: symbol).font(.system(size: 24)).foregroundStyle(.blue)
                .frame(height: 32)
            Text(L(hint)).font(.headline).multilineTextAlignment(.center)
            if [.bias, .neutral, .nod, .returnToCenter, .field].contains(s.step) {
                ProgressView(value: min(1, max(s.progress, 0))).frame(maxWidth: 410)
                Text(progressText).monospacedDigit().foregroundStyle(.secondary)
            }
            HStack(spacing: 8) { actions }.controlSize(.large)
        }
        .frame(maxWidth: .infinity, minHeight: 122)
        .padding(16)
        .background(.blue.opacity(0.09), in: RoundedRectangle(cornerRadius: 10))
        .alert(L("清除已保存的传感器校准？"), isPresented: $confirmingReset) {
            Button(L("取消"), role: .cancel) {}
            Button(L("恢复默认值"), role: .destructive) { model.calibrate(.reset) }
        }
        Heading("传感器")
        ValueRow("校准质量", s.quality > 0 ? s.qualityText : "—")
        ValueRow("陀螺仪零偏", s.quality > 0 ? String(format: "%+.3f   %+.3f   %+.3f°/s",
                                                s.bias.x, s.bias.y, s.bias.z) : "—")
        ValueRow("磁场校准", s.fieldQuality > 0 ? String(format: "%.0f%%", s.fieldQuality * 100)
                 : (s.magFresh ? "未校准" : "无有效磁场数据"))
        if s.step == .idle && s.hasProfile {
            SwitchRow("使用零偏", $model.prefs.tracking.savedBias)
            SwitchRow("佩戴姿态", $model.prefs.tracking.savedMount)
        }
    }

    private var progressText: String {
        let s = model.sample
        switch s.step {
        case .field: return String(format: "%.1fs · %.1fHz", s.seconds, s.magHz)
        case .nod, .returnToCenter: return String(format: "%.1f°", s.angle)
        default: return String(format: "%.0f%%", s.progress * 100)
        }
    }

    @ViewBuilder private var actions: some View {
        let s = model.sample
        if s.step != .idle {
            Button(L("取消")) { model.calibrate(.cancel) }
        }
        switch s.step {
        case .idle, .failed:
            if s.step == .idle && s.hasProfile {
                Button(L("恢复默认值")) { confirmingReset = true }.disabled(model.busy)
            }
            Button(L(s.hasProfile || s.step == .failed ? "重新校准" : "开始校准")) { model.calibrate(.start) }
                .buttonStyle(.borderedProminent).disabled(model.busy || !s.tracking)
        case .wear:
            Button(L("准备好了")) { model.calibrate(.wear) }.buttonStyle(.borderedProminent)
        case .review:
            Button(L("校准磁力计")) { model.calibrate(.magnet) }.disabled(!s.magFresh)
            Button(L("保存校准")) { model.calibrate(.save) }.buttonStyle(.borderedProminent)
        case .field, .retryField:
            Button(L("跳过")) { model.calibrate(.skip) }
            if s.step == .field {
                Button(L("完成采集")) { model.calibrate(.fit) }.buttonStyle(.borderedProminent)
                    .disabled(!s.magFresh || s.progress < 1)
            } else {
                Button(L("重试")) { model.calibrate(.magnet) }.buttonStyle(.borderedProminent)
                    .disabled(!s.magFresh)
            }
        default: EmptyView()
        }
    }
}
