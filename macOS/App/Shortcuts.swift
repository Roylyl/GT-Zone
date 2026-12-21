import Carbon.HIToolbox
import Foundation

enum Shortcut: UInt32, CaseIterable {
    case panel = 1, center, stop, shot, video

    var code: UInt32 {
        switch self {
        case .panel: UInt32(kVK_ANSI_P)
        case .center: UInt32(kVK_ANSI_R)
        case .stop: UInt32(kVK_ANSI_Q)
        case .shot: UInt32(kVK_ANSI_A)
        case .video: UInt32(kVK_ANSI_S)
        }
    }

    func label(_ mode: Int) -> String {
        guard mode != 2 else { return "" }
        return (mode == 0 ? "⌃⇧" : "⌃⌥") + ["P", "R", "Q", "A", "S"][Int(rawValue) - 1]
    }
}

@MainActor
final class Shortcuts {
    private var handler: EventHandlerRef?
    private var registered: [EventHotKeyRef] = []
    var perform: ((Shortcut) -> Void)?

    func register(mode: Int) -> [String] {
        release()
        guard mode != 2 else { return [] }
        var kind = EventTypeSpec(eventClass: OSType(kEventClassKeyboard), eventKind: UInt32(kEventHotKeyPressed))
        let result = InstallEventHandler(GetApplicationEventTarget(), { _, event, context in
            var id = EventHotKeyID()
            guard let event, let context,
                  GetEventParameter(event, EventParamName(kEventParamDirectObject),
                                    EventParamType(typeEventHotKeyID), nil, MemoryLayout<EventHotKeyID>.size,
                                    nil, &id) == noErr,
                  id.signature == 0x47545A6E, let action = Shortcut(rawValue: id.id)
            else { return OSStatus(eventNotHandledErr) }
            let keys = Unmanaged<Shortcuts>.fromOpaque(context).takeUnretainedValue()
            MainActor.assumeIsolated { keys.perform?(action) }
            return noErr
        }, 1, &kind, Unmanaged.passUnretained(self).toOpaque(), &handler)

        var unavailable: [String] = []
        let modifiers = UInt32(controlKey | (mode == 0 ? shiftKey : optionKey))
        for key in Shortcut.allCases {
            let id = EventHotKeyID(signature: 0x47545A6E, id: key.rawValue)
            var ref: EventHotKeyRef?
            if result == noErr,
               RegisterEventHotKey(key.code, modifiers, id, GetApplicationEventTarget(), 0, &ref) == noErr,
               let ref {
                registered.append(ref)
            } else {
                unavailable.append(key.label(mode))
            }
        }
        return unavailable
    }

    func release() {
        registered.forEach { UnregisterEventHotKey($0) }
        registered.removeAll()
        if let handler { RemoveEventHandler(handler); self.handler = nil }
    }
}
