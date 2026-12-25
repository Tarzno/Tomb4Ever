import AppKit
import AVFoundation
import QuartzCore
import T4PCore

/// The slideshow: the player's pictures on the whole screen, one fading into the next, round and round, with
/// music if a music folder is set. A click or Esc ends it; the arrow keys step; the space bar holds a picture.
/// Started by itself after idling, it ends at any key and any move of the mouse, as a screen saver does.
@MainActor
final class SlideshowController: NSObject {
    static let shared = SlideshowController()

    private final class ShowWindow: NSWindow {
        override var canBecomeKey: Bool { true }
        override var canBecomeMain: Bool { true }
    }

    private(set) var window: NSWindow?
    private var pictures: [Screenshot] = []
    private(set) var index = 0
    private var seconds = 6.0
    private var timer: Timer?
    private var paused = false
    private var endsOnAnyInput = false
    private var monitor: Any?
    private var front = CALayer(), back = CALayer()
    private let caption = CATextLayer(), shade = CAGradientLayer()
    private var cache: [String: CGImage] = [:]
    private var mouseAtStart = NSPoint.zero
    private var oldOptions: NSApplication.PresentationOptions = []
    // Music.
    private var tracks: [URL] = []
    private var track = 0
    private var player: AVAudioPlayer?
    private var fade: Timer?
    private(set) var shown = 0

    var isShowing: Bool { window != nil }
    static let fadeSeconds = 1.2

    func start(pictures: [Screenshot], seconds: Double, tracks: [URL], endsOnAnyInput: Bool) {
        guard !pictures.isEmpty, window == nil else { return }
        self.pictures = pictures
        self.seconds = max(1.5, seconds)
        self.endsOnAnyInput = endsOnAnyInput
        index = 0
        shown = 0
        paused = false
        cache = [:]

        // On the display the library window is on.
        let screen = WindowSnapshot.libraryWindow?.screen ?? NSScreen.main ?? NSScreen.screens[0]
        let show = ShowWindow(contentRect: screen.frame, styleMask: [.borderless], backing: .buffered, defer: false)
        show.isReleasedWhenClosed = false
        show.backgroundColor = .black
        show.level = .screenSaver
        show.collectionBehavior = [.fullScreenAuxiliary, .canJoinAllSpaces]
        show.identifier = NSUserInterfaceItemIdentifier("slideshow")
        show.title = "Tomb4Ever Slideshow"
        let view = NSView(frame: NSRect(origin: .zero, size: screen.frame.size))
        view.wantsLayer = true
        view.layer?.backgroundColor = NSColor.black.cgColor
        for layer in [back, front] {
            layer.frame = view.bounds
            layer.contentsGravity = .resizeAspect
            layer.opacity = 0
            layer.contents = nil
            layer.actions = ["contents": NSNull()]
            view.layer?.addSublayer(layer)
        }
        shade.frame = CGRect(x: 0, y: 0, width: view.bounds.width, height: view.bounds.height * 0.16)
        shade.colors = [NSColor.black.withAlphaComponent(0.6).cgColor, NSColor.clear.cgColor]
        shade.startPoint = CGPoint(x: 0.5, y: 0)
        shade.endPoint = CGPoint(x: 0.5, y: 1)
        view.layer?.addSublayer(shade)
        let size = max(15, view.bounds.height * 0.021)
        caption.font = NSFont.systemFont(ofSize: size, weight: .medium)
        caption.fontSize = size
        caption.foregroundColor = NSColor.white.withAlphaComponent(0.86).cgColor
        caption.contentsScale = screen.backingScaleFactor
        caption.frame = CGRect(x: view.bounds.width * 0.03, y: view.bounds.height * 0.028, width: view.bounds.width * 0.94, height: size * 1.4)
        caption.truncationMode = .end
        caption.shadowOpacity = 0.9
        caption.shadowRadius = 3
        caption.shadowOffset = CGSize(width: 0, height: -1)
        view.layer?.addSublayer(caption)
        show.contentView = view
        window = show

        oldOptions = NSApp.presentationOptions
        NSApp.presentationOptions = [.hideDock, .hideMenuBar]
        show.makeKeyAndOrderFront(nil)
        NSCursor.setHiddenUntilMouseMoves(true)
        mouseAtStart = NSEvent.mouseLocation

        monitor = NSEvent.addLocalMonitorForEvents(matching: [.keyDown, .leftMouseDown, .rightMouseDown, .mouseMoved, .scrollWheel]) { [weak self] event in
            guard let self, self.window != nil else { return event }
            return self.handle(event)
        }
        show.acceptsMouseMovedEvents = true
        present(animated: false)
        schedule()
        startMusic(tracks)
    }

    private func handle(_ event: NSEvent) -> NSEvent? {
        switch event.type {
        case .mouseMoved, .scrollWheel:
            // A screen saver ends when the mouse really moves; a slideshow the player started does not.
            if endsOnAnyInput {
                let now = NSEvent.mouseLocation
                if event.type == .scrollWheel || hypot(now.x - mouseAtStart.x, now.y - mouseAtStart.y) > 12 { end() }
            }
            return nil
        case .leftMouseDown, .rightMouseDown:
            end()
            return nil
        case .keyDown:
            if endsOnAnyInput { end(); return nil }
            switch event.keyCode {
            case 124, 125: step(1)           // right, down
            case 123, 126: step(-1)          // left, up
            case 49:                         // space
                paused.toggle()
                if paused { timer?.invalidate() } else { schedule() }
            default: end()                   // Esc, Q, Return, anything else
            }
            return nil
        default:
            return event
        }
    }

    private func schedule() {
        timer?.invalidate()
        timer = Timer.scheduledTimer(withTimeInterval: seconds, repeats: true) { [weak self] _ in
            MainActor.assumeIsolated { self?.advance(1) }
        }
    }

    private func step(_ by: Int) {
        advance(by)
        if !paused { schedule() }
    }

    private func advance(_ by: Int) {
        guard !pictures.isEmpty else { return }
        index = ((index + by) % pictures.count + pictures.count) % pictures.count
        present(animated: true)
    }

    /// The picture as large as the screen needs it, decoded once.
    private func image(_ picture: Screenshot) -> CGImage? {
        if let made = cache[picture.id] { return made }
        let scale = window?.screen?.backingScaleFactor ?? 2
        let pixels = Int(max(window?.frame.width ?? 1920, window?.frame.height ?? 1080) * scale)
        let made = Thumbnails.downsampled(picture.url, pixels: pixels)
        if cache.count > 6 { cache.removeAll() }
        cache[picture.id] = made
        return made
    }

    private func present(animated: Bool) {
        guard let view = window?.contentView, !pictures.isEmpty else { return }
        let picture = pictures[index]
        // The new picture goes on the layer underneath, which then comes to the top.
        swap(&front, &back)
        CATransaction.begin()
        CATransaction.setDisableActions(true)
        front.contents = image(picture)
        front.removeFromSuperlayer()
        view.layer?.insertSublayer(front, above: back)
        front.opacity = animated ? 0 : 1
        back.opacity = animated ? 1 : 0
        CATransaction.commit()
        if animated {
            CATransaction.begin()
            CATransaction.setAnimationDuration(Self.fadeSeconds)
            CATransaction.setAnimationTimingFunction(CAMediaTimingFunction(name: .easeInEaseOut))
            front.opacity = 1
            back.opacity = 0
            CATransaction.commit()
        }
        let day = DateFormatter()
        day.dateStyle = .medium
        day.timeStyle = .none
        caption.string = [picture.caption, picture.level.isEmpty && picture.game.isEmpty ? picture.url.lastPathComponent : "", day.string(from: picture.taken)]
            .filter { !$0.isEmpty }.joined(separator: "   ·   ")
        shown += 1
        // The next one is decoded while this one shows.
        if pictures.count > 1 {
            let next = pictures[(index + 1) % pictures.count]
            if cache[next.id] == nil { _ = image(next) }
        }
    }

    func end() {
        guard let show = window else { return }
        window = nil
        timer?.invalidate()
        timer = nil
        if let monitor { NSEvent.removeMonitor(monitor) }
        monitor = nil
        stopMusic()
        NSApp.presentationOptions = oldOptions
        NSAnimationContext.runAnimationGroup({ context in
            context.duration = 0.3
            show.animator().alphaValue = 0
        }, completionHandler: {
            show.orderOut(nil)
            MainActor.assumeIsolated {
                self.front.contents = nil
                self.back.contents = nil
                self.cache = [:]
                WindowSnapshot.libraryWindow?.makeKeyAndOrderFront(nil)
            }
        })
        print("MANAGER_SLIDESHOW: ended | shown \(shown) | at \(index + 1) of \(pictures.count)")
        fflush(stdout)
    }

    // MARK: music

    private var muted: Bool { ProcessInfo.processInfo.environment["T4P_DEBUG_MUTE"] != nil }

    private func startMusic(_ files: [URL]) {
        tracks = files.shuffled()
        track = 0
        playTrack(fadeIn: true)
    }

    private func playTrack(fadeIn: Bool) {
        guard window != nil, !tracks.isEmpty else { return }
        // A file that cannot be played is passed over; if none can, there is no music.
        for _ in 0..<tracks.count {
            let url = tracks[track % tracks.count]
            track += 1
            if let made = try? AVAudioPlayer(contentsOf: url) {
                player = made
                made.delegate = self
                made.volume = fadeIn ? 0 : (muted ? 0 : 0.8)
                made.play()
                print("MANAGER_SLIDESHOW: music \(url.lastPathComponent)\(muted ? " (muted)" : "")")
                if fadeIn { ramp(to: muted ? 0 : 0.8, over: 2) }
                return
            }
        }
        player = nil
    }

    private func ramp(to target: Float, over seconds: Double, then: (@MainActor () -> Void)? = nil) {
        fade?.invalidate()
        guard let player else { then?(); return }
        let from = player.volume, steps = max(1, Int(seconds / 0.05))
        var step = 0
        fade = Timer.scheduledTimer(withTimeInterval: 0.05, repeats: true) { [weak self] timer in
            MainActor.assumeIsolated {
                step += 1
                player.volume = from + (target - from) * Float(step) / Float(steps)
                if step >= steps {
                    timer.invalidate()
                    self?.fade = nil
                    then?()
                }
            }
        }
    }

    private func stopMusic() {
        guard let playing = player else { return }
        player = nil
        playing.delegate = nil
        // Fade out over half a second, then stop: no click at the end.
        let from = playing.volume
        var step = 0
        fade?.invalidate()
        fade = Timer.scheduledTimer(withTimeInterval: 0.05, repeats: true) { [weak self] timer in
            MainActor.assumeIsolated {
                step += 1
                playing.volume = from * (1 - Float(step) / 10)
                if step >= 10 {
                    timer.invalidate()
                    playing.stop()
                    self?.fade = nil
                }
            }
        }
    }
}

extension SlideshowController: AVAudioPlayerDelegate {
    nonisolated func audioPlayerDidFinishPlaying(_ player: AVAudioPlayer, successfully flag: Bool) {
        DispatchQueue.main.async { MainActor.assumeIsolated { self.playTrack(fadeIn: false) } }
    }
}
