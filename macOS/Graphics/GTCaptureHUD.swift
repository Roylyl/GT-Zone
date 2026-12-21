import AppKit

enum GTRecordingStatus: Equatable {
    case hidden
    case preparing
    case recording(Int)
}

/// AppKit siblings of the Metal host, one pair per eye. These never enter
/// the desktop textures, screenshot pass or video encoder.
@MainActor
final class GTCaptureHUD {
    private let toast = NSVisualEffectView()
    private let recording = NSVisualEffectView()
    private let title = NSTextField(labelWithString: "")
    private let clock = NSTextField(labelWithString: "")
    private let dot = NSView()
    private var dismiss: Task<Void, Never>?

    init(host: NSView, eye: Int, count: Int) {
        let center = CGFloat(2 * eye + 1) / CGFloat(count)
        for panel in [toast, recording] {
            panel.material = .hudWindow
            panel.blendingMode = .withinWindow
            panel.state = .active
            panel.appearance = NSAppearance(named: .darkAqua)
            panel.wantsLayer = true
            panel.layer?.cornerCurve = .continuous
            panel.layer?.cornerRadius = panel === toast ? 24 : 20
            panel.layer?.masksToBounds = true
            panel.layer?.borderWidth = 1
            panel.layer?.borderColor = NSColor.white.withAlphaComponent(0.18).cgColor
            panel.alphaValue = 0
            panel.translatesAutoresizingMaskIntoConstraints = false
            host.addSubview(panel)
            NSLayoutConstraint(item: panel, attribute: .centerX, relatedBy: .equal, toItem: host,
                               attribute: .centerX, multiplier: center, constant: 0).isActive = true
        }
        for label in [title, clock] {
            label.translatesAutoresizingMaskIntoConstraints = false
            label.textColor = .white
            label.alignment = .center
            label.maximumNumberOfLines = 1
        }
        title.font = .systemFont(ofSize: 18, weight: .semibold)
        let icon = NSImageView()
        icon.translatesAutoresizingMaskIntoConstraints = false
        icon.image = NSImage(systemSymbolName: "checkmark.circle.fill", accessibilityDescription: nil)
        icon.symbolConfiguration = .init(pointSize: 32, weight: .medium)
        icon.contentTintColor = .white
        toast.addSubview(icon)
        toast.addSubview(title)

        clock.font = .monospacedDigitSystemFont(ofSize: 18, weight: .semibold)
        dot.translatesAutoresizingMaskIntoConstraints = false
        dot.wantsLayer = true
        dot.layer?.backgroundColor = NSColor.systemRed.cgColor
        dot.layer?.cornerRadius = 5.5
        recording.addSubview(dot)
        recording.addSubview(clock)

        // Symmetric text padding keeps the timer centered even with the
        // record indicator on its left. The width follows localized text.
        NSLayoutConstraint.activate([
            toast.centerYAnchor.constraint(equalTo: host.centerYAnchor),
            toast.heightAnchor.constraint(equalToConstant: 104),
            toast.widthAnchor.constraint(greaterThanOrEqualToConstant: 116),
            icon.centerXAnchor.constraint(equalTo: toast.centerXAnchor),
            icon.centerYAnchor.constraint(equalTo: toast.centerYAnchor, constant: -14),
            title.centerXAnchor.constraint(equalTo: toast.centerXAnchor),
            title.centerYAnchor.constraint(equalTo: toast.centerYAnchor, constant: 23),
            title.leadingAnchor.constraint(greaterThanOrEqualTo: toast.leadingAnchor, constant: 20),
            recording.topAnchor.constraint(equalTo: host.topAnchor, constant: 22),
            recording.heightAnchor.constraint(equalToConstant: 40),
            clock.centerYAnchor.constraint(equalTo: recording.centerYAnchor),
            clock.centerXAnchor.constraint(equalTo: recording.centerXAnchor),
            clock.leadingAnchor.constraint(equalTo: recording.leadingAnchor, constant: 34),
            dot.trailingAnchor.constraint(equalTo: clock.leadingAnchor, constant: -7),
            dot.centerYAnchor.constraint(equalTo: recording.centerYAnchor),
            dot.widthAnchor.constraint(equalToConstant: 11),
            dot.heightAnchor.constraint(equalToConstant: 11)
        ])
        // When the localized caption fits, use the minimum toast width.
        let compact = toast.widthAnchor.constraint(equalToConstant: 116)
        compact.priority = .defaultLow
        compact.isActive = true
    }

    func setRecording(_ status: GTRecordingStatus) {
        switch status {
        case .hidden:
            fade(recording, to: 0)
            return
        case .preparing:
            clock.stringValue = GTTranslate("准备录屏…")
            dot.isHidden = true
        case let .recording(t):
            clock.stringValue = String(format: "%02d:%02d:%02d", t / 3600, t / 60 % 60, t % 60)
            dot.isHidden = false
        }
        if recording.alphaValue == 0 { fade(recording, to: 1) }
    }

    func showScreenshot() {
        dismiss?.cancel()
        title.stringValue = GTTranslate("已截屏")
        fade(toast, to: 1)
        dismiss = Task { [weak self] in
            try? await Task.sleep(for: .seconds(1))
            guard !Task.isCancelled, let self else { return }
            fade(toast, to: 0)
        }
    }

    private func fade(_ panel: NSView, to opacity: CGFloat) {
        NSAnimationContext.runAnimationGroup { context in
            context.duration = NSWorkspace.shared.accessibilityDisplayShouldReduceMotion ? 0 : 0.16
            context.timingFunction = CAMediaTimingFunction(name: .easeOut)
            panel.animator().alphaValue = opacity
        }
    }
}
