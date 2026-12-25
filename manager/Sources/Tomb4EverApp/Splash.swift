import AppKit
import CoreText
import SwiftUI
import T4PCore

/// The start-up picture: one of the app's pictures, by chance, with "Let's play for sport!" over
/// it. A click or a key closes it and the library appears. The setting "Show the start-up
/// picture" switches it off.
struct SplashView: View {
    let picture: NSImage

    var body: some View {
        GeometryReader { area in
            ZStack(alignment: .bottom) {
                Image(nsImage: picture)
                    .resizable()
                    .scaledToFill()
                    .frame(width: area.size.width, height: area.size.height)
                    .clipped()
                // Darker towards the bottom, so the words can be read on any picture.
                LinearGradient(stops: [.init(color: .clear, location: 0.45),
                                       .init(color: .black.opacity(0.55), location: 0.8),
                                       .init(color: .black.opacity(0.8), location: 1)],
                               startPoint: .top, endPoint: .bottom)
                VStack(spacing: area.size.height * 0.022) {
                    Text("Let\u{2019}s play for sport!")
                        .font(SplashFont.title(size: area.size.width * 0.058))
                        .tracking(area.size.width * 0.002)
                        .foregroundStyle(Color(red: 0.98, green: 0.93, blue: 0.80))
                        .shadow(color: .black.opacity(0.85), radius: 6, x: 0, y: 2)
                        .lineLimit(1)
                        .minimumScaleFactor(0.5)
                    Text("Click, or press a key")
                        .font(.system(size: max(11, area.size.width * 0.0135)))
                        .foregroundStyle(.white.opacity(0.7))
                        .shadow(color: .black.opacity(0.8), radius: 3, x: 0, y: 1)
                }
                .padding(.horizontal, 24)
                .padding(.bottom, area.size.height * 0.07)
            }
        }
        .clipShape(RoundedRectangle(cornerRadius: 14, style: .continuous))
        .accessibilityLabel("Let's play for sport! Click, or press a key, to open the library.")
    }
}

/// Cinzel (SIL Open Font License), which the app brings along; a system serif if it is missing.
enum SplashFont {
    static var registered = false

    static func register(resources: URL) {
        let file = resources.appendingPathComponent("fonts/Cinzel.ttf")
        guard FileManager.default.fileExists(atPath: file.path) else { return }
        registered = CTFontManagerRegisterFontsForURL(file as CFURL, .process, nil)
    }

    static func title(size: CGFloat) -> Font {
        if registered, NSFont(name: "CinzelRoman-Bold", size: size) != nil { return .custom("CinzelRoman-Bold", fixedSize: size) }
        return .system(size: size, weight: .semibold, design: .serif)
    }
}

/// A window without a frame can become key only if it says so - and it must, for "press a key".
final class SplashWindow: NSWindow {
    override var canBecomeKey: Bool { true }
    override var canBecomeMain: Bool { true }
}

@MainActor
final class SplashController {
    static let shared = SplashController()

    private(set) var window: SplashWindow?
    private(set) var pictureIndex: Int?
    /// Set before the library window exists: that window stays invisible until the picture is closed.
    private(set) var active = false
    private var held: [NSWindow] = []
    private var monitor: Any?
    private var pictures: [URL] = []

    /// Decides whether this start shows the picture. `forced`: a picture number from the command
    /// line (1 = the first, 0 = by chance), which shows it whatever the setting says.
    func prepare(wanted: Bool, forced: Int?, resources: URL, defaults: UserDefaults) {
        pictures = AppResources.splashPictures(in: resources)
        guard wanted || forced != nil, !pictures.isEmpty else { return }
        if let forced, forced >= 1, forced <= pictures.count {
            pictureIndex = forced - 1
        } else {
            let last = defaults.object(forKey: "lastSplash") as? Int
            pictureIndex = AppResources.pick(count: pictures.count, last: last)
            if let pictureIndex, forced == nil { defaults.set(pictureIndex, forKey: "lastSplash") }
        }
        active = pictureIndex != nil
    }

    /// The library window, as soon as it exists (`WindowHold`): kept invisible while the picture shows.
    func hold(_ window: NSWindow) {
        guard active, !(window is SplashWindow), !held.contains(window) else { return }
        window.alphaValue = 0
        window.ignoresMouseEvents = true
        held.append(window)
        // Its frame is restored after it was made: look again when that has happened.
        DispatchQueue.main.async { [weak self, weak window] in
            if let self, let window, ProcessInfo.processInfo.environment["T4P_SPLASH_LIBRARY_FRAME"] == nil { self.follow(window) }
        }
    }

    func show() {
        guard active, window == nil, let index = pictureIndex, let picture = NSImage(contentsOf: pictures[index]) else {
            release(animated: false)
            return
        }
        TestClick.trace("splash shown; library windows held \(held.count), first frame \(held.first.map { "\($0.frame)" } ?? "-")")
        let splash = SplashWindow(contentRect: Self.frame(on: libraryScreen()), styleMask: [.borderless], backing: .buffered, defer: false)
        splash.isOpaque = false
        splash.backgroundColor = .clear
        splash.hasShadow = true
        splash.isReleasedWhenClosed = false
        splash.isMovableByWindowBackground = false
        splash.title = "Tomb4Ever"
        splash.contentView = NSHostingView(rootView: SplashView(picture: picture))
        window = splash
        splash.makeKeyAndOrderFront(nil)

        // A click or a key closes it. A key with Command is a menu's (Quit, Settings) and passes.
        monitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .leftMouseDown, .rightMouseDown]) { [weak self] event in
            guard let self, self.window != nil else { return event }
            if event.type == .keyDown && event.modifierFlags.contains(.command) { return event }
            self.dismiss()
            return nil
        }
    }

    /// Three to two, as the pictures are, in the middle of a display; smaller on a small display.
    private static func frame(on screen: NSScreen?) -> NSRect {
        let visible = screen?.visibleFrame ?? NSRect(x: 0, y: 0, width: 1280, height: 800)
        let width = min(960, visible.width * 0.8, visible.height * 0.8 * 1.5).rounded()
        let size = NSSize(width: width, height: (width / 1.5).rounded())
        return NSRect(x: (visible.midX - size.width / 2).rounded(), y: (visible.midY - size.height / 2).rounded(),
                      width: size.width, height: size.height)
    }

    /// The display that holds most of a frame; nil when none holds any of it (a display taken away).
    private static func screen(holding frame: NSRect) -> NSScreen? {
        func shared(_ screen: NSScreen) -> CGFloat {
            let common = screen.frame.intersection(frame)
            return common.isNull ? 0 : common.width * common.height
        }
        guard let best = NSScreen.screens.max(by: { shared($0) < shared($1) }), shared(best) > 0 else { return nil }
        return best
    }

    /// The display the library window opens on - where it was closed last. The picture belongs there, not
    /// where the mouse happens to be. The library window exists by now, invisible, with its frame restored
    /// (macOS keeps that with the app's saved state; the `NSWindow Frame library` setting is not it).
    /// `T4P_SPLASH_LIBRARY_FRAME="x y w h"` stands in for the window's frame in a test.
    private func libraryScreen() -> NSScreen? {
        let numbers = (ProcessInfo.processInfo.environment["T4P_SPLASH_LIBRARY_FRAME"] ?? "").split(separator: " ").compactMap { Double($0) }
        if numbers.count == 4,
           let screen = Self.screen(holding: NSRect(x: numbers[0], y: numbers[1], width: numbers[2], height: numbers[3])) {
            return screen
        }
        if let window = held.first, window.frame.width > 0, let screen = Self.screen(holding: window.frame) { return screen }
        return NSScreen.main
    }

    /// The library window has its place now: if that is another display than the picture's, the picture
    /// moves there.
    private func follow(_ library: NSWindow) {
        TestClick.trace("library frame known \(library.frame)")
        guard let splash = window, let screen = Self.screen(holding: library.frame), screen != splash.screen else { return }
        splash.setFrame(Self.frame(on: screen), display: true)
    }

    /// Closes the picture and lets the library appear.
    func dismiss() {
        guard let splash = window else { return }
        window = nil
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        release(animated: true)
        NSAnimationContext.runAnimationGroup({ context in
            context.duration = 0.25
            splash.animator().alphaValue = 0
        }, completionHandler: {
            splash.orderOut(nil)
        })
    }

    private func release(animated: Bool) {
        active = false
        let windows = held
        held = []
        for window in windows {
            window.ignoresMouseEvents = false
            if animated {
                NSAnimationContext.runAnimationGroup { context in
                    context.duration = 0.25
                    window.animator().alphaValue = 1
                }
            } else {
                window.alphaValue = 1
            }
            window.makeKeyAndOrderFront(nil)
        }
    }
}

/// Tells the splash about the window a view lands in, before that window is shown.
struct WindowHold: NSViewRepresentable {
    final class Probe: NSView {
        override func viewDidMoveToWindow() {
            super.viewDidMoveToWindow()
            if let window { MainActor.assumeIsolated { SplashController.shared.hold(window) } }
        }
    }

    func makeNSView(context: Context) -> NSView { Probe() }
    func updateNSView(_ view: NSView, context: Context) {}
}
