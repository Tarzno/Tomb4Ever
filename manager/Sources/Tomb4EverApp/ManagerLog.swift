import AppKit
import T4PCore

/// The app's own log, `~/Library/Logs/Tomb4Ever/manager.log` (the engine's logs lie beside it): the start,
/// each web page asked for and what came of it, and - while a link that does not open its page is being
/// hunted (log 1284) - each mouse press in the library window with the view it landed on.
/// At half a megabyte the file becomes `manager.prev.log` and a new one begins.
enum ManagerLog {
    static let file = EngineLauncher.defaultLogDirectory().appendingPathComponent("manager.log")
    private static let queue = DispatchQueue(label: "manager-log")
    private static let stamp: DateFormatter = {
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyy-MM-dd HH:mm:ss.SSS"
        return format
    }()

    static func write(_ text: String) {
        let now = Date()
        queue.async {
            let manager = FileManager.default
            try? manager.createDirectory(at: file.deletingLastPathComponent(), withIntermediateDirectories: true)
            if let size = (try? manager.attributesOfItem(atPath: file.path))?[.size] as? Int, size > 512 * 1024 {
                let previous = file.deletingLastPathComponent().appendingPathComponent("manager.prev.log")
                try? manager.removeItem(at: previous)
                try? manager.moveItem(at: file, to: previous)
            }
            let line = Data("\(stamp.string(from: now)) \(text)\n".utf8)
            if let handle = try? FileHandle(forWritingTo: file) {
                defer { try? handle.close() }
                _ = try? handle.seekToEnd()
                try? handle.write(contentsOf: line)
            } else {
                try? line.write(to: file)
            }
        }
    }

    /// Notes each mouse press and release in the library window: where, on which view, whether the window
    /// was the key window of the active app, and whether the screen's topmost window at that point is the
    /// library at all. Changes nothing: the events pass on as they came.
    @MainActor static func watchClicks() {
        NSEvent.addLocalMonitorForEvents(matching: [.leftMouseDown, .leftMouseUp]) { event in
            guard let window = event.window, window.identifier?.rawValue.contains("library") ?? false,
                  let content = window.contentView else { return event }
            let point = event.locationInWindow
            let root = content.superview ?? content
            let hit = root.hitTest(root.superview?.convert(point, from: nil) ?? point)
            let top = NSWindow.windowNumber(at: window.convertPoint(toScreen: point), belowWindowWithWindowNumber: 0)
            let title = (hit as? NSButton)?.title ?? ""
            write("\(event.type == .leftMouseDown ? "press" : "release") \(Int(point.x)),\(Int(point.y)) on \(hit.map { String(describing: type(of: $0)) } ?? "-")\(title.isEmpty ? "" : " \"\(title)\"") | key \(window.isKeyWindow) active \(NSApp.isActive) top \(top == window.windowNumber) sheet \(window.attachedSheet != nil)")
            return event
        }
    }
}
