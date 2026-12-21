#if GT_DISPLAY_PROBE
// From macOS/Displays:
// clang -fobjc-arc -c VirtualDisplay.m -o /tmp/GTDisplay.o
// swiftc -DGT_DISPLAY_PROBE -import-objc-header VirtualDisplay.h DisplaySession.swift ../Tests/LayoutProbe.swift /tmp/GTDisplay.o -o /tmp/gt-display && /tmp/gt-display
import AppKit

/// Pure layout and read-only compatibility checks. Does not attach a display.
@main
enum LayoutProbe {
    @MainActor static func main() throws {
        let fixed = CGRect(x: 0, y: 0, width: 2560, height: 1600)
        let a = CGRect(x: 2560, y: 0, width: 3840, height: 2160)
        let b = CGRect(x: 6400, y: 0, width: 2560, height: 1440)
        let c = CGRect(x: -1920, y: 0, width: 1920, height: 1080)
        let d = CGRect(x: 0, y: -1080, width: 1920, height: 1080)
        precondition(DisplaySession.isValid([fixed, b, a, c, d]))
        precondition(!DisplaySession.isValid([fixed, b]))
        precondition(!DisplaySession.isValid([fixed, a.offsetBy(dx: -1, dy: 0)]))
        precondition(!DisplaySession.isValid([fixed, a.offsetBy(dx: 0, dy: 1600)]))
        precondition(DisplaySession.isValid([fixed, a.offsetBy(dx: 0, dy: 1599)]))
        let session = DisplaySession()
        let screen = DisplayRequest(width: 3840, height: 2160, hz: 120)
        let attached = session.physical.map(\.frame)
        let frames = try session.layout(Array(repeating: screen, count: 4))
        precondition(DisplaySession.isValid(attached + frames))
        let before = frames[3].origin
        let snapped = session.snapped(frames, index: 3, origin: CGPoint(x: before.x - 8, y: before.y + 4))
        precondition(snapped == before)
        precondition((try? session.layout(Array(repeating: screen, count: 5))) == nil)
        precondition((try? session.layout([DisplayRequest(width: 10, height: 2, hz: 60)])) == nil)
        precondition(session.virtualIDs.isEmpty && !session.healthy)
        print("Display layout passed, CGVirtualDisplay available: \(DisplaySession.supported), GT detected: \(session.gt != nil)")
    }
}
#endif
