import AppKit

enum Page: String, CaseIterable, Identifiable {
    case desktop = "空间桌面", layout = "显示排列", tracking = "头部追踪", diagnostics = "实时诊断"
    case capture = "录制", settings = "设置", about = "关于", donate = "捐赠"

    var id: Self { self }
    var icon: String {
        switch self {
        case .desktop: "display"
        case .layout: "square.grid.2x2"
        case .tracking: "eyeglasses"
        case .diagnostics: "waveform.path.ecg.rectangle"
        case .capture: "video"
        case .settings: "gearshape"
        case .about: "info.circle"
        case .donate: "heart"
        }
    }
}

struct ScreenPlan: Codable, Equatable {
    static let names = ["A", "B", "C", "D"]
    static let sizes = [(1920, 1080), (2560, 1440), (3840, 2160)]
    static let rates = [60, 90, 120]
    var width: Int
    var height: Int
    var hz = 120
    var yaw = 0.0, pitch = 0.0, meters = 2.1, distance = 1.5, curve = 0.0

    var sizeName: String { "\(width)×\(height)" }
    func halfAngle(vertical: Bool) -> Double {
        let arc = curve * .pi / 180
        if !vertical && arc > 0 {
            let r = meters / arc, s = sin(arc / 4)
            return atan2(r * sin(arc / 2), distance - 2 * r * s * s) * 180 / .pi
        }
        return atan(0.5 * meters / distance * (vertical ? Double(height) / Double(width) : 1)) * 180 / .pi
    }
}

struct Preferences: Codable, Equatable {
    var count = 1
    var screens = [
        ScreenPlan(width: 3840, height: 2160, meters: 2.4),
        ScreenPlan(width: 2560, height: 1440, yaw: 78),
        ScreenPlan(width: 1920, height: 1080, yaw: -78),
        ScreenPlan(width: 1920, height: 1080, pitch: 49)
    ]
    var positions: [CGPoint] = []
    var syncSpace = true, autoMove = true, preview = false, sbs = false
    var ipd = 64.0, fov = 40.6
    var priority = true, cursor = true, latePose = false
    var tracking = TrackingSettings()
    var audio = true, bothShot = false
    var eye = 0, videoSize = 2, rate = 60
    var theme = 0, language = 0, close = 0, shortcuts = 0
    var autoUpdates = true
    var pair: Bool { sbs && eye == 0 }
    var videoHeight: Int { pair ? 1080 : ScreenPlan.sizes[videoSize].1 }
    var videoFPS: Int { pair ? 60 : rate }
    var active: ArraySlice<ScreenPlan> { screens.prefix(count) }
    func hz(_ i: Int) -> Int { sbs ? 60 : screens[i].hz }

    var scene: GTScene {
        GTScene(planes: active.map {
            GTPlane(yaw: $0.yaw, pitch: $0.pitch, width: $0.meters, distance: $0.distance, curve: $0.curve)
        }, fov: fov, ipd: ipd, prioritizeGT: priority, independentCursor: cursor, latePose: latePose)
    }

    func frames(on fixed: [CGRect], draft: [CGPoint]? = nil) -> [CGRect] {
        let origins = draft ?? positions
        var occupied = fixed
        for (i, screen) in active.enumerated() {
            let size = CGSize(width: screen.width, height: screen.height)
            let origin: CGPoint
            if origins.count == count {
                origin = origins[i]
            } else if i == 2, let edge = occupied.min(by: { $0.minX < $1.minX }) {
                origin = CGPoint(x: edge.minX - size.width, y: edge.minY)
            } else if i == 3, let edge = occupied.min(by: { $0.minY < $1.minY }) {
                origin = CGPoint(x: edge.minX, y: edge.minY - size.height)
            } else {
                let edge = occupied.max(by: { $0.maxX < $1.maxX }) ?? .zero
                origin = CGPoint(x: edge.maxX, y: edge.minY)
            }
            occupied.append(CGRect(origin: origin, size: size))
        }
        return Array(occupied.suffix(count))
    }

    // src/Layout.h anchors A in front, then joins the nearest pair of screens.
    mutating func synchronize(_ frames: [CGRect]) {
        guard syncSpace, frames.count == count else { return }
        screens[0].yaw = 0
        screens[0].pitch = 0
        var placed: Set<Int> = [0]
        while placed.count < count {
            var best = Double.infinity, x = 0.0, y = 0.0, a = 0, b = 0
            for i in frames.indices where placed.contains(i) {
                for j in frames.indices where !placed.contains(j) {
                    let l = frames[i], r = frames[j]
                    let dx = 2 * (r.midX - l.midX) / (l.width + r.width)
                    let dy = 2 * (l.midY - r.midY) / (l.height + r.height)
                    let score = dx * dx + dy * dy
                    if score < best { best = score; a = i; b = j; x = dx; y = dy }
                }
            }
            func span(_ vertical: Bool) -> Double {
                screens[a].halfAngle(vertical: vertical) + screens[b].halfAngle(vertical: vertical) + 2
            }
            let scale = max(abs(x), abs(y), 1)
            screens[b].yaw = (screens[a].yaw + span(false) * x / scale).remainder(dividingBy: 360)
            screens[b].pitch = min(85, max(-85, screens[a].pitch + span(true) * y / scale))
            placed.insert(b)
        }
    }

    static func load() -> Preferences {
        guard let data = UserDefaults.standard.data(forKey: "GTPreferences"),
              let saved = try? JSONDecoder().decode(Self.self, from: data),
              (1...4).contains(saved.count), saved.screens.count == 4,
              ScreenPlan.sizes.indices.contains(saved.videoSize), ScreenPlan.rates.contains(saved.rate),
              (0...2).contains(saved.eye), (0...2).contains(saved.shortcuts),
              (0...5).contains(saved.tracking.axisOrder), (0...4).contains(saved.tracking.reading)
        else { return Preferences() }
        return saved
    }

    func save() {
        if let data = try? JSONEncoder().encode(self) { UserDefaults.standard.set(data, forKey: "GTPreferences") }
    }
}
