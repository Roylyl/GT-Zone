import SwiftUI

private let macPhrases = [
    "ScreenCaptureKit取帧": ("ScreenCaptureKit frame retrieval", "ScreenCaptureKit取幀"),
    "最小化后，可从菜单栏重新打开。": ("Reopen the console from the menu bar.", "最小化後，可從選單列重新開啟。"),
    "系统权限": ("System permissions", "系統權限"),
    "屏幕与系统音频录制": ("Screen & system audio recording", "螢幕與系統音訊錄製"),
    "辅助功能": ("Accessibility", "輔助使用"),
    "已允许": ("Allowed", "已允許"),
    "打开系统设置": ("Open System Settings", "開啟系統設定"),
    "虚拟显示器": ("Virtual displays", "虛擬螢幕"),
    "不可用": ("Unavailable", "無法使用"),
    "可用": ("Available", "可用"),
    "Mac桌面": ("Mac desktop", "Mac桌面"),
    "请允许屏幕录制后重试。": ("Allow screen recording and retry.", "請允許螢幕錄製後重試。"),
    "请将GT切至Full SBS，并在显示器设置中选择3840×1080。": ("Set GT to Full SBS and select 3840×1080 in Displays.", "請將GT切至Full SBS，並在顯示器設定中選擇3840×1080。"),
    "停止空间桌面": ("Stop desktop", "停止空間桌面"),
    "正在启动…": ("Starting…", "正在啟動…"),
    "正在停止…": ("Stopping…", "正在停止…"),
    "空间桌面运行中": ("Spatial desktop active", "空間桌面執行中"),
    "快捷键不可用": ("Shortcut unavailable", "快速鍵無法使用"),
    "取消": ("Cancel", "取消"),
    "确认": ("Confirm", "確認"),
    "Metal呈现": ("Metal presentation", "Metal呈現"),
    "HID收包至Metal呈现": ("HID to Metal presentation", "HID收包至Metal呈現"),
    "虚拟屏采集上限": ("Desktop capture limit", "虛擬螢幕擷取上限"),
    "显示器设置": ("Display settings", "顯示器設定"),
    "校准操作失败": ("Calibration failed", "校準操作失敗")
]

func L(_ source: String) -> String {
    let language = GTCurrentLanguage()
    if language == 1 || source.isEmpty { return source }
    if let phrase = macPhrases[source] { return language == 2 ? phrase.1 : phrase.0 }
    return GTTranslate(source)
}

struct Heading: View {
    let key: String
    init(_ key: String) { self.key = key }
    var body: some View {
        Text(L(key)).font(.headline).padding(.leading, 3).padding(.top, 11).padding(.bottom, 2)
    }
}

struct SettingRow<Content: View>: View {
    let title: String
    let content: Content
    init(_ title: String, @ViewBuilder content: () -> Content) {
        self.title = title
        self.content = content()
    }

    var body: some View {
        HStack(spacing: 9) {
            Text(L(title)).layoutPriority(1)
            Spacer(minLength: 6)
            content
        }
        .padding(.horizontal, 14).padding(.vertical, 5)
        .frame(maxWidth: .infinity, minHeight: 39)
        .background(Color(nsColor: .textBackgroundColor), in: RoundedRectangle(cornerRadius: 8))
        .overlay(RoundedRectangle(cornerRadius: 8).strokeBorder(.primary.opacity(0.08)))
    }
}

struct ValueRow: View {
    let title: String, value: String
    var accent: Bool
    init(_ title: String, _ value: String, accent: Bool = false) {
        self.title = title
        self.value = value
        self.accent = accent
    }
    var body: some View {
        SettingRow(title) {
            Text(L(value)).monospacedDigit().foregroundStyle(accent ? Color.blue : Color.secondary)
                .multilineTextAlignment(.trailing).textSelection(.enabled)
        }
    }
}

struct SwitchRow: View {
    var title: String
    @Binding var value: Bool
    init(_ title: String, _ value: Binding<Bool>) { self.title = title; _value = value }
    var body: some View {
        SettingRow(title) {
            Toggle(L(title), isOn: $value).toggleStyle(.switch).labelsHidden()
        }
    }
}

struct RangeRow: View {
    let title: String, suffix: String
    @Binding var value: Double
    let range: ClosedRange<Double>
    init(_ title: String, _ value: Binding<Double>, _ range: ClosedRange<Double>, _ suffix: String) {
        self.title = title
        self.range = range
        self.suffix = suffix
        _value = value
    }
    var body: some View {
        SettingRow(title) {
            Slider(value: $value, in: range, step: 1).frame(width: 240).accessibilityLabel(L(title))
            Text("\(Int(value))\(suffix)").monospacedDigit().frame(width: 55, alignment: .leading)
        }
    }
}

struct Choice: View {
    let title: String, options: [String]
    @Binding var value: Int
    var width: CGFloat
    init(_ title: String, _ value: Binding<Int>, _ options: [String], width: CGFloat = 194) {
        self.title = title
        self.options = options
        self.width = width
        _value = value
    }
    var body: some View {
        Picker(L(title), selection: $value) {
            ForEach(options.indices, id: \.self) { index in Text(L(options[index])).tag(index) }
        }.labelsHidden().frame(width: width, alignment: .trailing)
    }
}

struct Tabs: View {
    let items: [String]
    @Binding var value: Int
    init(_ value: Binding<Int>, _ items: [String]) { _value = value; self.items = items }
    var body: some View {
        Picker("", selection: $value) {
            ForEach(items.indices, id: \.self) { index in Text(L(items[index])).tag(index) }
        }.pickerStyle(.segmented).labelsHidden().fixedSize()
    }
}

struct NumberBox: View {
    @Binding var value: Double
    var range: ClosedRange<Double>
    var digits: Int
    @State private var input = ""
    @FocusState private var focused: Bool

    private var formatted: String { String(format: "%.*f", digits, value) }

    var body: some View {
        TextField("", text: $input)
            .monospacedDigit().textFieldStyle(.roundedBorder).frame(width: 78)
            .focused($focused)
            .onAppear { input = formatted }
            .onChange(of: value) { if !focused { input = formatted } }
            .onChange(of: focused) { if !focused { commit() } }
            .onSubmit { commit(); focused = false }
            .onExitCommand { input = formatted; focused = false }
    }

    private func commit() {
        if let number = Double(input.replacingOccurrences(of: ",", with: ".")),
           range.contains(number), digits > 0 || number.rounded() == number {
            let scale = pow(10.0, Double(digits))
            value = (number * scale).rounded() / scale
        } else { NSSound.beep() }
        input = formatted
    }
}
