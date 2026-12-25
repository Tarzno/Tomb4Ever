import AppKit
import SwiftUI

/// For tests: a click the app gives itself. `--click "<label>"` (several, in order, 1.5 s apart) finds the
/// view marked `testTarget("<label>")` in the library window and sends it a mouse press and release, as
/// the window would get them from the screen. Two labels are steps instead: `@away` puts the app into the
/// background (as a browser coming forward does), `@front` brings it forward again.
/// Each click prints whether the app was active, which view the press lands on, and whether that view takes
/// a press that is also the one bringing its window forward ("first mouse").
enum TestClick {
    @MainActor static func run(_ steps: [String], first: Double = 2.5) {
        let spacing = ProcessInfo.processInfo.environment["T4P_CLICK_SPACING"].flatMap(Double.init) ?? 1.5
        for (index, step) in steps.enumerated() {
            DispatchQueue.main.asyncAfter(deadline: .now() + first + spacing * Double(index)) { perform(step) }
        }
    }

    @MainActor private static func perform(_ step: String) {
        switch step {
        case "@away":
            // Another program comes forward, as the browser does after a link. (NSApp.deactivate() alone
            // leaves the app active when it was started from a terminal.)
            NSWorkspace.shared.runningApplications.first { $0.bundleIdentifier == "com.apple.finder" }?.activate()
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) {
                print("MANAGER_CLICK: @away | app active \(NSApp.isActive)")
            }
        case "@front":
            NSApp.activate(ignoringOtherApps: true)
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) {
                print("MANAGER_CLICK: @front | app active \(NSApp.isActive)")
            }
        case "@check":
            check()
        case _ where step.hasPrefix("@select:"):
            let text = String(step.dropFirst(8)), model = AppModel.shared
            if let game = model.visibleGames.first(where: { $0.title.localizedStandardContains(text) }) {
                model.selection = [game.id]
                trace("selected \(game.title)")
            }
        case _ where step.hasPrefix("@tab:"):
            if let tab = InfoTab(rawValue: String(step.dropFirst(5))) { AppModel.shared.infoTab = tab }
        // "@key:+": Command and this key, pressed in the window in front; "@at:<part of a window's title>:<x>,<y>":
        // a press and release there, counted from the window's top left corner.
        case _ where step.hasPrefix("@key:"):
            // The key's place on a QWERTZ keyboard ("=": the American plus key), as a real press carries it.
            let key = String(step.dropFirst(5)), number = NSApp.keyWindow?.windowNumber ?? 0, code: UInt16 = ["+": 30, "-": 44, "0": 29, "=": 24, "p": 35][key] ?? 0
            for type in [NSEvent.EventType.keyDown, .keyUp] {
                if let event = NSEvent.keyEvent(with: type, location: .zero, modifierFlags: .command, timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: number,
                                                context: nil, characters: key, charactersIgnoringModifiers: key, isARepeat: false, keyCode: code) { NSApp.postEvent(event, atStart: false) }
            }
            print("MANAGER_CLICK: @key \(key) | window in front \"\(NSApp.keyWindow?.title ?? "-")\" (\(NSApp.keyWindow?.identifier?.rawValue ?? "-")) | app active \(NSApp.isActive)")
        // "@menu:<entry>": is it there, and how did it stand at the last key press or opening?
        case _ where step.hasPrefix("@menu:"):
            let title = String(step.dropFirst(6))
            for menu in (NSApp.mainMenu?.items ?? []).compactMap(\.submenu) {
                for item in menu.items where item.title == title { print("MANAGER_MENU: \(menu.title) > \(title) | key \"\(item.keyEquivalent)\" \(item.keyEquivalentModifierMask.rawValue >> 16) | enabled \(item.isEnabled) | reading window in front \(AppModel.shared.readingInFront) | selected \(AppModel.shared.selected?.title ?? "-") can play \(AppModel.shared.selected.map { AppModel.shared.canPlay($0) } ?? false)") }
            }
        // "@scroll:<part of a window's title>:<y>": its page scrolled to y; "@where:<title>": which line of the text is at the top.
        case _ where step.hasPrefix("@scroll:") || step.hasPrefix("@where:"):
            let parts = step.split(separator: ":")
            guard parts.count > 1, let window = NSApp.windows.first(where: { $0.isVisible && $0.title.contains(parts[1]) }), let content = window.contentView else { return }
            func pages(_ view: NSView) -> [NSScrollView] { ((view as? NSScrollView).map { [$0] } ?? []) + view.subviews.flatMap(pages) }
            guard let page = pages(content).filter({ !$0.isHiddenOrHasHiddenAncestor && $0.frame.height > 200 }).max(by: { $0.frame.width < $1.frame.width }) else { return }
            if parts.count > 2, let y = Double(parts[2]) {
                page.contentView.scroll(to: NSPoint(x: 0, y: y))
                page.reflectScrolledClipView(page.contentView)
            }
            var line = ""
            if let text = page.documentView as? NSTextView, let layout = text.layoutManager, let container = text.textContainer {
                let glyph = layout.glyphIndex(for: NSPoint(x: 0, y: max(0, page.contentView.bounds.minY - 10 + 1)), in: container)
                line = " | character \(layout.characterIndexForGlyph(at: glyph))"
            }
            print("MANAGER_PAGE: \(parts[1]) y \(Int(page.contentView.bounds.minY)) of \(Int(page.documentView?.frame.height ?? 0)), \(Int(page.contentView.bounds.width)) wide\(line)")
        case _ where step.hasPrefix("@at:"):
            let parts = step.dropFirst(4).split(separator: ":"), numbers = parts.last?.split(separator: ",").compactMap { Double($0) } ?? []
            guard parts.count == 2, numbers.count == 2, let window = NSApp.windows.first(where: { $0.isVisible && $0.title.contains(parts[0]) }) else { return }
            window.makeKeyAndOrderFront(nil)
            let point = NSPoint(x: numbers[0], y: window.frame.height - numbers[1])
            for (type, delay) in [(NSEvent.EventType.leftMouseDown, 0.1), (.leftMouseUp, 0.18)] {
                DispatchQueue.main.asyncAfter(deadline: .now() + delay) {
                    if let event = NSEvent.mouseEvent(with: type, location: point, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime, windowNumber: window.windowNumber,
                                                      context: nil, eventNumber: 0, clickCount: 1, pressure: 1) { NSApp.postEvent(event, atStart: false) }
                }
            }
            print("MANAGER_CLICK: @at \(parts[0]) \(Int(point.x)),\(Int(point.y))")
        default:
            click(step)
        }
    }

    /// Where the views marked with `testTarget(_:)` lie, in the window content's own coordinates (origin
    /// at the top left). Filled in test runs only. (SwiftUI builds its accessibility tree for an outside
    /// reader only, so the app cannot find its own controls by name that way.)
    @MainActor static var frames: [String: CGRect] = [:]
    static let enabled = ProcessInfo.processInfo.environment["T4P_DATA_ROOT"]?.isEmpty == false

    /// `@check`: where SwiftUI says the marked views are, and where the AppKit buttons behind links really
    /// are, both in the window's coordinates. A link whose button lies elsewhere cannot be clicked.
    @MainActor private static func check() {
        guard let window = WindowSnapshot.libraryWindow, let content = window.contentView else { return }
        for (name, frame) in frames.sorted(by: { $0.key < $1.key }) {
            let inWindow = content.convert(frame, to: nil)
            let point = NSPoint(x: inWindow.midX, y: inWindow.midY)
            let root = content.superview ?? content
            let hit = root.hitTest(root.superview?.convert(point, from: nil) ?? point)
            let top = NSWindow.windowNumber(at: window.convertPoint(toScreen: point), belowWindowWithWindowNumber: 0)
            trace("marked \"\(name)\" \(Int(inWindow.minX)),\(Int(inWindow.minY)) \(Int(inWindow.width))x\(Int(inWindow.height)) | lands on \(hit.map { String(describing: type(of: $0)) } ?? "-") | top window there is the library \(top == window.windowNumber)")
        }
        func walk(_ view: NSView) {
            let name = String(describing: type(of: view))
            if name.contains("AppKitButton") {
                let frame = view.convert(view.bounds, to: nil)
                trace("button \"\((view as? NSButton)?.title ?? "")\" \(Int(frame.minX)),\(Int(frame.minY)) \(Int(frame.width))x\(Int(frame.height)) hidden \(view.isHiddenOrHasHiddenAncestor)")
            }
            view.subviews.forEach(walk)
        }
        walk(content.superview ?? content)
        for other in NSApp.windows where other !== window {
            trace("other window \(type(of: other)) \"\(other.title)\" visible \(other.isVisible) alpha \(other.alphaValue) ignores mouse \(other.ignoresMouseEvents) frame \(other.frame)")
        }
        trace("library window alpha \(window.alphaValue) ignores mouse \(window.ignoresMouseEvents) key \(window.isKeyWindow) frame \(window.frame)")
    }

    @MainActor private static func click(_ label: String) {
        guard let window = WindowSnapshot.libraryWindow, let content = window.contentView else {
            print("MANAGER_CLICK: \"\(label)\" | no window")
            return
        }
        guard let frame = frames[label] else {
            print("MANAGER_CLICK: \"\(label)\" | not found (marked: \(frames.keys.sorted().joined(separator: ", ")))")
            return
        }
        let target = window
        let point = content.convert(NSPoint(x: frame.midX, y: content.isFlipped ? frame.midY : content.bounds.height - frame.midY), to: nil)
        let root = content.superview ?? content
        let hit = root.hitTest(root.superview?.convert(point, from: nil) ?? point)
        func event(_ type: NSEvent.EventType) -> NSEvent? {
            NSEvent.mouseEvent(with: type, location: point, modifierFlags: [], timestamp: ProcessInfo.processInfo.systemUptime,
                               windowNumber: target.windowNumber, context: nil, eventNumber: 0, clickCount: 1, pressure: 1)
        }
        guard let down = event(.leftMouseDown), let up = event(.leftMouseUp) else { return }
        let first = hit?.acceptsFirstMouse(for: down) ?? false
        print("MANAGER_CLICK: \"\(label)\" at \(Int(point.x)),\(Int(point.y)) | app active \(NSApp.isActive) | window key \(target.isKeyWindow) | lands on \(hit.map { String(describing: type(of: $0)) } ?? "-") | first mouse \(first)")
        // AppKit's own rule (NSWindow, mouse down in a window that is not key): the press makes the window
        // key, and reaches the view only when the view says it takes the first mouse.
        let environment = ProcessInfo.processInfo.environment
        let hold = environment["T4P_CLICK_HOLD"].flatMap(Double.init) ?? 0.08
        func press() {
            trace("press \"\(label)\"")
            NSApp.postEvent(down, atStart: false)
            // T4P_CLICK_REFRESH=1: the library is read again while the button is held down, as it is when
            // the press is also what brings the app forward.
            if environment["T4P_CLICK_REFRESH"] != nil {
                DispatchQueue.main.asyncAfter(deadline: .now() + hold / 4) { AppModel.shared.refresh() }
            }
            DispatchQueue.main.asyncAfter(deadline: .now() + hold) {
                trace("release \"\(label)\"")
                NSApp.postEvent(up, atStart: false)
                DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) {
                    trace("in front after \"\(label)\": \(NSWorkspace.shared.frontmostApplication?.bundleIdentifier ?? "-"), app active \(NSApp.isActive)")
                }
            }
        }
        if !target.isKeyWindow || !NSApp.isActive {
            if !first {
                target.makeKeyAndOrderFront(nil)
                print("MANAGER_CLICK: \"\(label)\" | the press only brought the window forward")
                return
            }
            // As the screen does it: the app comes forward, and the press follows when it is in front.
            NSApp.activate(ignoringOtherApps: true)
            target.makeKeyAndOrderFront(nil)
            let delay = environment["T4P_CLICK_DELAY"].flatMap(Double.init) ?? 0
            func whenActive(_ tries: Int) {
                if NSApp.isActive || tries == 0 {
                    DispatchQueue.main.asyncAfter(deadline: .now() + delay) { press() }
                } else {
                    DispatchQueue.main.asyncAfter(deadline: .now() + 0.01) { whenActive(tries - 1) }
                }
            }
            whenActive(100)
        } else {
            press()
        }
    }

    static let started = ProcessInfo.processInfo.systemUptime
    /// Not asked of the model: its first refresh runs while the model is still being made.
    static let tracing = enabled && (CommandLine.arguments.contains("--click") || CommandLine.arguments.contains("--trace"))
    /// A line with the time since the start, for the order of things around a test click.
    @MainActor static func trace(_ text: String) {
        guard tracing else { return }
        print(String(format: "MANAGER_TRACE: %.3f %@", ProcessInfo.processInfo.systemUptime - started, text))
        fflush(stdout)
    }
}

extension View {
    /// Marks a view for `--click "<name>"`. Does nothing outside a test run.
    @ViewBuilder func testTarget(_ name: String) -> some View {
        if TestClick.enabled {
            background(GeometryReader { geometry in
                Color.clear
                    .onAppear { TestClick.frames[name] = geometry.frame(in: .global) }
                    .onChange(of: geometry.frame(in: .global)) { _, frame in TestClick.frames[name] = frame }
            })
        } else {
            self
        }
    }
}
