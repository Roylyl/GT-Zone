import SwiftUI

extension ConsoleView {
    @ViewBuilder var layoutPage: some View {
        let i = model.selection
        let plan = model.prefs
        let screen = plan.screens[i]
        countRow
        DisplayBoard(model: model).frame(height: 164).padding(.vertical, 4)
        HStack {
            Button(L("重置排列")) { model.draft = plan.frames(on: model.fixed, draft: []).map(\.origin) }
            Button(L(plan.syncSpace ? "同步空间布局  ·  开" : "同步空间布局  ·  关")) {
                var updated = plan
                updated.syncSpace.toggle()
                if model.draft == nil { updated.synchronize(model.frames) }
                model.prefs = updated
            }
            Button(L("应用排列")) { model.applyLayout() }.buttonStyle(.borderedProminent).disabled(model.draft == nil)
        }
        HStack(spacing: 14) {
            Tabs($model.selection, Array(ScreenPlan.names.prefix(plan.count)))
            let actual = model.live && model.draft == nil && model.displays.virtualIDs.indices.contains(i)
            let bounds = actual ? CGDisplayBounds(model.displays.virtualIDs[i]) : model.frames[i]
            let state = actual ? (bounds.origin == .zero ? "主屏" : "已生效") : "计划"
            Text(verbatim: "\(L(state))\(screen.sizeName) · \(plan.hz(i))Hz · (\(Int(bounds.minX)), \(Int(bounds.minY)))")
                .monospacedDigit().foregroundStyle(.secondary)
        }.padding(.vertical, 3)
        Group {
            resolution(i, screen)
            SettingRow("空间角度") {
                Text(L("左右(°)"))
                NumberBox(value: $model.prefs.screens[i].yaw, range: -180...180, digits: 1)
                Text(L("上下(°)"))
                NumberBox(value: $model.prefs.screens[i].pitch, range: -85...85, digits: 1)
            }
            metric("宽度(m)", $model.prefs.screens[i].meters)
            metric("距离(m)", $model.prefs.screens[i].distance)
            SettingRow(String(format: L("%c屏水平弧度"), 65 + i)) {
                Slider(value: $model.prefs.screens[i].curve, in: 0...180, step: 1)
                    .frame(maxWidth: 262).accessibilityLabel(L("水平弧度"))
                Text(screen.curve == 0 ? L("平面") : "\(Int(screen.curve))°").monospacedDigit()
                    .frame(width: 78, alignment: .leading)
            }
            SettingRow("刷新率") {
                if plan.sbs || model.live { Text("\(plan.hz(i))Hz").foregroundStyle(.secondary) }
                else {
                    Picker(L("刷新率"), selection: $model.prefs.screens[i].hz) {
                        ForEach(ScreenPlan.rates, id: \.self) { Text("\($0)Hz").tag($0) }
                    }.labelsHidden().frame(width: 194, alignment: .trailing)
                }
            }
        }.id(i)
    }

    private func metric(_ key: String, _ value: Binding<Double>) -> some View {
        SettingRow(key) {
            Slider(value: Binding(get: { value.wrappedValue }, set: {
                value.wrappedValue = min(50, max(0.2, ($0 * 2).rounded() / 2))
            }), in: 0.2...50)
            .frame(maxWidth: 262).accessibilityLabel(L(key))
            NumberBox(value: value, range: 0.2...50, digits: 2)
        }
    }

    private func resolution(_ index: Int, _ screen: ScreenPlan) -> some View {
        let names = ScreenPlan.sizes.map { "\($0.0)×\($0.1)" }
        let preset = Binding<Int>(get: { names.firstIndex(of: screen.sizeName) ?? names.count }, set: { n in
            guard n < names.count else { return }
            let size = ScreenPlan.sizes[n]
            model.resize(index, width: size.0, height: size.1)
        })
        return SettingRow("桌面分辨率") {
            Choice("桌面分辨率", preset, names + ["自定义"], width: 150)
            NumberBox(value: Binding(get: { Double(screen.width) }, set: {
                model.resize(index, width: Int($0), height: model.prefs.screens[index].height)
            }), range: 320...8192, digits: 0)
            Text("×")
            NumberBox(value: Binding(get: { Double(screen.height) }, set: {
                model.resize(index, width: model.prefs.screens[index].width, height: Int($0))
            }), range: 200...8192, digits: 0)
        }.disabled(model.busy)
    }
}

private struct DisplayBoard: View {
    var model: ConsoleModel
    @GestureState private var offset: CGSize = .zero

    var body: some View {
        GeometryReader { proxy in
            let frames = model.frames
            let bounds = (model.fixed + frames).reduce(CGRect.null) { $0.union($1) }
            let scale = min(proxy.size.width / bounds.width, proxy.size.height / bounds.height)
            ZStack {
                ForEach(model.physical) { display in
                    tile(display.isGT ? "GT" : L("物理屏"), "\(display.width)×\(display.height)",
                         display.frame, scale: scale, index: nil)
                        .position(center(display.frame, in: proxy.size, bounds: bounds, scale: scale))
                }
                ForEach(frames.indices, id: \.self) { i in
                    let frame = frames[i]
                    let selected = i == model.selection
                    tile(ScreenPlan.names[i], model.prefs.screens[i].sizeName, frame, scale: scale, index: i)
                        .position(center(frame, in: proxy.size, bounds: bounds, scale: scale))
                        .offset(selected ? offset : .zero)
                        .zIndex(selected ? 1 : 0)
                        .onTapGesture { model.selection = i }
                        .gesture(DragGesture(minimumDistance: 3, coordinateSpace: .named("board"))
                            .updating($offset) { value, state, _ in state = value.translation }
                            .onChanged { _ in model.selection = i }
                            .onEnded { drag in
                                let origin = CGPoint(x: frame.minX + drag.translation.width / scale,
                                                     y: frame.minY + drag.translation.height / scale)
                                model.drag(i, to: origin, tolerance: 9 / scale)
                            })
                }
            }.coordinateSpace(name: "board")
        }
    }

    private func center(_ frame: CGRect, in size: CGSize, bounds: CGRect, scale: CGFloat) -> CGPoint {
        CGPoint(x: size.width / 2 + (frame.midX - bounds.midX) * scale,
                y: size.height / 2 + (frame.midY - bounds.midY) * scale)
    }

    private func tile(_ name: String, _ dimensions: String, _ rect: CGRect, scale: CGFloat, index: Int?) -> some View {
        let selected = index == model.selection
        let width = max(2, rect.width * scale - 2), height = max(2, rect.height * scale - 2)
        return VStack(spacing: 2) {
            Text(name).font(.title3.weight(.semibold))
            if width >= 96 && height >= 53 { Text(dimensions).font(.caption).monospacedDigit() }
        }
        .lineLimit(1).minimumScaleFactor(0.45)
        .frame(width: width, height: height)
        .foregroundStyle(selected ? Color.white : Color.primary)
        .background(index == nil ? Color.secondary.opacity(0.16) : selected ? Color.blue : Color.blue.opacity(0.21),
                    in: RoundedRectangle(cornerRadius: 7))
        .clipped().help("\(name) · \(dimensions)")
    }
}
