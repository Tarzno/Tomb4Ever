import AppKit
import SwiftUI
import T4PCore

@main
struct Tomb4EverApp: App {
    @NSApplicationDelegateAdaptor(AppDelegate.self) private var delegate
    @StateObject private var model = AppModel.shared

    var body: some Scene {
        Window("Tomb4Ever", id: "library") {
            MainView()
                .modifier(WindowOpener())
                .environmentObject(model)
                // Every link of the window opens its page through the model: a page that cannot be opened is
                // said in the status line, and a test sees the request.
                .environment(\.openURL, OpenURLAction { url in
                    model.openInBrowser(url)
                    return .handled
                })
                // Saves made, folders moved while the app was in the background.
                .onReceive(NotificationCenter.default.publisher(for: NSApplication.didBecomeActiveNotification)) { _ in
                    model.refresh()
                }
        }
        .defaultSize(width: 1220, height: 700)
        .commands {
            AppCommands()
            CommandGroup(before: .toolbar) {
                Button("Larger Text") { model.readingSize = model.readingSize.larger }
                    .keyboardShortcut("+")
                    .disabled(!model.readingInFront || model.readingSize.isLargest)
                Button("Smaller Text") { model.readingSize = model.readingSize.smaller }
                    .keyboardShortcut("-")
                    .disabled(!model.readingInFront || model.readingSize.isSmallest)
                Button("Normal Text Size") { model.readingSize = .normal }
                    .keyboardShortcut("0")
                    .disabled(!model.readingInFront || model.readingSize == .normal)
                Divider()
            }
            // "Settings…" (Command-comma) is the Settings scene's own menu entry.
            CommandGroup(replacing: .newItem) {
                Button("Add Games…") { model.chooseGamesToAdd() }
                    .keyboardShortcut("o")
            }
            CommandMenu("Game") {
                Button("Play") { if let game = model.selected { model.play(game) } }
                    .keyboardShortcut("p")
                    .disabled(model.selected.map { !model.canPlay($0) } ?? true)
                Divider()
                Button("Show Game in Finder") { if let game = model.selected { model.showInFinder(game) } }
                    .keyboardShortcut("r")
                    .disabled(model.selected?.folder == nil)
                Button("Show Savegames in Finder") { if let game = model.selected { model.showSaves(game) } }
                    .disabled(model.selected.flatMap { model.savesFolder($0) } == nil)
                Divider()
                Button("Edit Info…") { if let game = model.selected { model.beginEdit(game) } }
                    .keyboardShortcut("i")
                    .disabled(model.selected?.manifest == nil)
                Button("Make Manifest…") { if let game = model.selected { model.beginManifest(for: game) } }
                    .disabled(model.selected?.status != .noManifest)
                Divider()
                Button("Slideshow of This Game's Pictures") { if let game = model.selected { model.startSlideshow(game: game) } }
                    .keyboardShortcut("l")
                    .disabled(model.selected == nil)
                Button("Slideshow of All Pictures") { model.startSlideshow(game: nil) }
                    .keyboardShortcut("l", modifiers: [.command, .shift])
                Button("Show Pictures in Finder") { if let game = model.selected { model.showPictures(game) } }
                    .disabled(model.selected?.manifest == nil)
                Divider()
                Button("Refresh") { model.refresh() }
                    .keyboardShortcut("r", modifiers: [.command, .shift])
            }
        }

        Settings {
            SettingsView()
                .environmentObject(model)
        }

        Window("About Tomb4Ever", id: AppCommands.about) {
            AboutView()
                .environmentObject(model)
        }
        .windowResizability(.contentSize)
        .defaultPosition(.center)
        .commandsRemoved()

        Window("Tomb4Ever License", id: AppCommands.license) {
            LicenseView()
                .environmentObject(model)
        }
        .defaultSize(width: 760, height: 620)
        .defaultPosition(.center)
        // Opened from the app menu; no entry of its own in the Window menu.
        .commandsRemoved()

        Window("Tomb4Ever Help", id: AppCommands.help) {
            HelpView()
                .environmentObject(model)
        }
        .defaultSize(width: 1040, height: 760)
        .defaultPosition(.center)
        .commandsRemoved()

        Window("Walkthrough", id: AppCommands.walkthrough) {
            WalkthroughView()
                .environmentObject(model)
        }
        .defaultSize(width: 900, height: 640)
        .defaultPosition(.center)
        .commandsRemoved()
    }
}

/// The app menu's "About" and "License", and the Help menu's guide.
struct AppCommands: Commands {
    static let license = "license", help = "help", about = "about", walkthrough = "walkthrough"
    @Environment(\.openWindow) private var openWindow

    var body: some Commands {
        CommandGroup(replacing: .appInfo) {
            Button("About Tomb4Ever") { openWindow(id: Self.about) }
            Button("License") { openWindow(id: Self.license) }
        }
        CommandGroup(replacing: .help) {
            Button("Tomb4Ever Help") { openWindow(id: Self.help) }
                .keyboardShortcut("?", modifiers: .command)
        }
    }
}

/// Opens the Help or the License window when the model asks (a test's `--help-show`, `--license-show`).
struct WindowOpener: ViewModifier {
    @EnvironmentObject private var model: AppModel
    @Environment(\.openWindow) private var openWindow

    func body(content: Content) -> some View {
        content.onChange(of: model.windowRequest) { _, wanted in
            if let wanted { openWindow(id: wanted) }
            model.windowRequest = nil
        }
    }
}

final class AppDelegate: NSObject, NSApplicationDelegate {
    func applicationWillFinishLaunching(_ notification: Notification) {
        MainActor.assumeIsolated {
            let model = AppModel.shared
            let resources = AppResources.folder()
            SplashFont.register(resources: resources)
            // The start-up picture is for the player's own start: a run with options, or one that
            // takes its own picture (a test), shows it only when asked with --splash.
            let test = !model.options.plain || ProcessInfo.processInfo.environment["T4P_MANAGER_SNAPSHOT"] != nil
            SplashController.shared.prepare(wanted: model.showSplash && !test, forced: model.options.splash,
                                            resources: resources, defaults: AppModel.defaults)
        }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        // Started as a bare program (tests, the terminal) the app would have no Dock icon or menu.
        NSApp.setActivationPolicy(.regular)
        MainActor.assumeIsolated { SplashController.shared.show() }
        MainActor.assumeIsolated {
            let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "-"
            ManagerLog.write("start | version \(version) | macOS \(ProcessInfo.processInfo.operatingSystemVersionString) | screens \(NSScreen.screens.count) | splash \(SplashController.shared.window != nil)")
            ManagerLog.watchClicks()
            MenuKeys.watchKeys()
            MenuKeys.watchWindows()
            AppModel.shared.watchIdling()
            // The engine runs as a small app of its own: macOS must not offer to "reopen its windows" after a
            // game was ended hard.
            UserDefaults(suiteName: EngineInstall.gameBundleIdentifier)?.set(true, forKey: "ApplePersistenceIgnoreState")
        }
        Task { @MainActor in
            AppModel.shared.applyLaunchOptions()
            if let seconds = AppModel.shared.options.splashDismiss {
                DispatchQueue.main.asyncAfter(deadline: .now() + seconds) { SplashController.shared.dismiss() }
            }
            WindowSnapshot.takeIfRequested()
        }
    }

    func applicationShouldTerminateAfterLastWindowClosed(_ sender: NSApplication) -> Bool {
        true
    }
}

/// A picture of the app's own window, for tests: `T4P_MANAGER_SNAPSHOT=<file.png>` writes it two
/// seconds after the start, with the window's texts on standard output. (The screen itself cannot
/// be photographed from a test here, and must not be: it shows other programs' windows.)
enum WindowSnapshot {
    /// The library window: the scene's id is part of its identifier. (Not "the first visible
    /// window" - the settings window and the start-up picture are windows too.)
    @MainActor static var libraryWindow: NSWindow? {
        NSApp.windows.first { $0.isVisible && !($0 is SplashWindow) && ($0.identifier?.rawValue.contains("library") ?? false) }
            ?? NSApp.windows.first { $0.isVisible && !($0 is SplashWindow) && $0 !== settingsWindow }
    }

    /// The settings window: SwiftUI gives it an identifier of its own.
    @MainActor static var settingsWindow: NSWindow? {
        NSApp.windows.first { $0.isVisible && ($0.identifier?.rawValue.lowercased().contains("settings") ?? false) }
    }

    static func beside(_ path: String, _ suffix: String) -> String {
        URL(fileURLWithPath: path).deletingPathExtension().path + suffix + ".png"
    }

    /// Draws a window's layer tree into a PNG. (Not cacheDisplay: SwiftUI draws its text into
    /// layers, and cacheDisplay shows the buttons' frames with nothing in them.)
    @MainActor static func write(_ window: NSWindow, to path: String, what: String) {
        guard let view = window.contentView else { return }
        let frame = view.superview ?? view
        let scale = window.backingScaleFactor
        let width = Int(frame.bounds.width * scale), height = Int(frame.bounds.height * scale)
        guard let layer = frame.layer,
              let context = CGContext(data: nil, width: width, height: height, bitsPerComponent: 8, bytesPerRow: 0,
                                      space: CGColorSpaceCreateDeviceRGB(),
                                      bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue) else {
            print("MANAGER_WINDOW: no layer to draw for the \(what)")
            return
        }
        if window.isOpaque {
            context.setFillColor(NSColor.windowBackgroundColor.cgColor)
            context.fill(CGRect(x: 0, y: 0, width: width, height: height))
        }
        context.scaleBy(x: scale, y: scale)
        layer.render(in: context)
        if let image = context.makeImage(),
           let png = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:]) {
            try? png.write(to: URL(fileURLWithPath: path))
            print("MANAGER_WINDOW: \(what) \(path)")
        }
    }

    /// What the settings window shows, as lines; and its picture when it is open.
    @MainActor static func reportSettings(beside path: String) {
        let model = AppModel.shared
        let s = model.engineSettings
        print("MANAGER_SETTINGS: engine \(s.width)x\(s.height) windowed \(s.windowed) filter \(s.filter) bump \(s.bumpMapping) volumetric \(s.volumetric) narration \(s.narrationFont) ffmpeg \(s.ffmpegPath ?? "-")")
        print("MANAGER_SETTINGS: app splash \(model.showSplash) import \(model.importMode.rawValue) games \(model.gamesFolder.path) default \(model.gamesFolderIsDefault)")
        print("MANAGER_SETTINGS: saves \(model.savesFolder.path) default \(model.savesFolderIsDefault) problem \(model.savesFolderProblem ?? "-") busy \(model.savesFolderBusy)")
        print("MANAGER_SETTINGS: ffmpeg \(model.ffmpegText) | \(model.ffmpegNote)")
        if let message = model.settingsMessage { print("MANAGER_SETTINGS: message \(message.replacingOccurrences(of: "\n", with: " / "))") }
        if let plan = model.savesFolderRequest {
            print("MANAGER_SHEET: saves-folder games \(plan.games.count) files \(plan.files) conflicts \(plan.conflicts) can move \(plan.canMove) | \(model.savesMoveText(plan).replacingOccurrences(of: "\n", with: " / "))")
        }
        guard let window = settingsWindow else { return }
        print("MANAGER_SETTINGS: window \"\(window.title)\" tab \(model.settingsTab.rawValue) size \(Int(window.frame.width)) x \(Int(window.frame.height))")
        write(window, to: beside(path, "_settings"), what: "settings picture")
        if let sheet = window.attachedSheet { write(sheet, to: beside(path, "_settings_sheet"), what: "settings sheet picture") }
    }

    /// What the info pane shows of the selected game, as lines.
    @MainActor static func reportInfo(_ game: LibraryGame) {
        let model = AppModel.shared
        let info = model.info[game.id]
        let ended = game.progress.gameEnded(lastLevel: game.progress.lastLevel)
        print("MANAGER_INFO: tab \(model.infoTab.rawValue) | completed \(game.entry.completed) | journal sessions \(game.progress.sessions) seconds \(game.progress.seconds) last level \(game.progress.lastLevel.map(String.init) ?? "-") ended \(ended.map { String(Int($0.timeIntervalSince1970)) } ?? "-") | narration \(model.narrationFont(game))")
        if let rows = model.levelRows(game) {
            print("MANAGER_INFO: levels \(rows.summary)")
            for row in rows {
                print("MANAGER_LEVEL: \(row.index) | \(row.name) | \(row.state) | saves \(row.saves) | seconds \(row.seconds)\(row.playedBefore ? " and before" : "")\(row.present ? "" : " | FILE MISSING")")
            }
        } else {
            print("MANAGER_INFO: levels not read | \(info?.levelsProblem ?? "-")")
        }
        if let info {
            print("MANAGER_INFO: tuned \(info.tuned) | log \(info.log.map { "\($0.unimplemented) lines, \($0.examples.count) different" } ?? "none") | documents \(info.documents.count) | notes \(info.notes.map(\.heading).joined(separator: "; "))")
            for document in info.documents { print("MANAGER_DOCUMENT: \(document.name) | \(document.kind)") }
        }
        if let level = game.entry.trle {
            print("MANAGER_TRLE: link \(level.id) | \(level.title) | \(level.authors.joined(separator: ", ")) | \(level.rating.map { String($0) } ?? "-") | \(level.difficulty) | \(level.duration) | \(level.levelClass) | \(level.released) | cover \(model.cover(game) != nil)")
        }
        if let session = model.trleSession {
            print("MANAGER_SHEET: trle query \"\(session.query)\" busy \(session.busy) results \(session.results.count) chosen \(session.chosen.map(String.init) ?? "-") fills \(session.fills ?? "-") problem \(session.problem ?? "-")")
            for level in session.results.prefix(8) {
                print("MANAGER_SHEET_ROW: \(level.id) | \(level.title) | \(level.authors.joined(separator: ", ")) | \(level.released) | \(level.engine) | \(level.rating.map { String($0) } ?? "-")")
            }
        }
        if let shown = model.documentShown {
            print("MANAGER_SHEET: document \(shown.document.name) | \(shown.rich != nil ? "rich, \(shown.rich!.length) characters" : "text, \(shown.text?.count ?? 0) characters")")
        }
    }

    @MainActor static func takeIfRequested() {
        guard let path = ProcessInfo.processInfo.environment["T4P_MANAGER_SNAPSHOT"], !path.isEmpty else { return }
        // T4P_MANAGER_SNAPSHOT_DELAY=<seconds>: later than the usual two (an archive being unpacked).
        let delay = ProcessInfo.processInfo.environment["T4P_MANAGER_SNAPSHOT_DELAY"].flatMap(Double.init) ?? 2
        // The window's number, at once: with it `screencapture -l <number>` photographs this window as the
        // screen shows it (the picture written below is drawn from the layers, which is not always the same).
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.5) {
            if let window = libraryWindow { print("MANAGER_WINDOW: number \(window.windowNumber)") }
            fflush(stdout)
        }
        DispatchQueue.main.asyncAfter(deadline: .now() + delay) {
            guard let window = libraryWindow, let view = window.contentView else {
                print("MANAGER_WINDOW: none visible")
                return
            }
            print("MANAGER_WINDOW: title \"\(window.title)\" size \(Int(view.bounds.width)) x \(Int(view.bounds.height))")
            let model = AppModel.shared
            print("MANAGER_WINDOW: notice \"\(model.notice ?? "")\" games \(model.games.count) shown \(model.visibleGames.count) sort \(model.sort.rawValue)")
            if let failure = model.failure {
                print("MANAGER_ALERT: \(failure.title) | \(failure.text) | \(failure.log.path)")
            }
            if let message = model.message {
                print("MANAGER_MESSAGE: \(message.replacingOccurrences(of: "\n", with: " / "))")
            }
            if let scope = model.removalScope, !model.removalPending.isEmpty {
                print("MANAGER_SHEET: removal folders \(scope.folders.map(\.path)) data \(scope.dataFolders.map(\.lastPathComponent)) saves \(scope.saves) in place \(scope.inPlace)")
            }
            if let edit = model.editing {
                print("MANAGER_SHEET: edit \(edit.name) | \(edit.authors) | \(edit.date)")
            }
            if let session = model.importSession {
                print("MANAGER_SHEET: import \(session.phase) mode \(session.mode.rawValue) candidates \(session.candidates.count) refusals \(session.refusals.count)")
                for candidate in session.candidates {
                    print("MANAGER_SHEET_ROW: \(candidate.description.name) | \(candidate.description.authors) | \(candidate.description.releaseDate) | \(candidate.userDirectory) | \(candidate.manifestText)")
                }
                for refusal in session.refusals { print("MANAGER_SHEET_REFUSED: \(refusal)") }
            }
            for game in model.visibleGames {
                let mark = model.selection.contains(game.id) ? "*" : " "
                print("MANAGER_ROW:\(mark) \(game.title) | \(game.authors) | \(game.status.rawValue) | saves \(game.saves.count) | \(game.levelRows.map { "\($0.shortSummary), share \(String(format: "%.2f", $0.share))" } ?? "levels not known")")
            }
            if let game = model.selected {
                print("MANAGER_GAME: \(game.title) | \(game.entry.path) | \(game.manifest?.userDirectory ?? "-") | played \(game.played.map(SaveGame.playedText) ?? "-")")
                for save in game.saves {
                    print("MANAGER_SAVE: \(save.slot) | \(save.name) | \(SaveGame.playedText(save.played)) | \(save.counter) | \(save.modified.formatted(date: .numeric, time: .shortened))")
                }
            }
            if let game = model.selected {
                reportInfo(game)
            }
            // T4P_MANAGER_SNAPSHOT_VIEWS=1: where the window's scroll and split views lie, in the window's own
            // coordinates - to tell a layout that moved from a picture that was drawn wrongly.
            if ProcessInfo.processInfo.environment["T4P_MANAGER_SNAPSHOT_VIEWS"] != nil {
                print("MANAGER_VIEW: window frame \(window.frame) layout rect \(window.contentLayoutRect) content \(view.frame) safe \(view.safeAreaInsets)")
                func walk(_ v: NSView, _ depth: Int) {
                    if v is NSScrollView || v is NSSplitView || v is NSTableView || depth <= 2 {
                        print("MANAGER_VIEW: \(String(repeating: " ", count: depth))\(type(of: v)) \(v.convert(v.bounds, to: nil)) hidden \(v.isHidden)")
                    }
                    if depth < 14 { v.subviews.forEach { walk($0, depth + 1) } }
                }
                walk(view.superview ?? view, 0)
            }
            write(window, to: path, what: "picture")
            // A sheet over the window is a window of its own: its picture goes beside the first.
            if let sheet = window.attachedSheet {
                write(sheet, to: beside(path, "_sheet"), what: "sheet picture")
            }
            reportSettings(beside: path)
            if let show = SlideshowController.shared.window {
                print("MANAGER_SLIDESHOW: window \(Int(show.frame.width)) x \(Int(show.frame.height)) at \(Int(show.frame.minX)),\(Int(show.frame.minY)) | picture \(SlideshowController.shared.index + 1) | shown \(SlideshowController.shared.shown)")
                write(show, to: beside(path, "_slideshow"), what: "slideshow picture")
            }
            if let game = model.selected {
                for picture in model.pictures(game) { print("MANAGER_PICTURE: \(picture.url.lastPathComponent) | \(picture.level) | \(Int(picture.taken.timeIntervalSince1970))") }
            }
            for (id, suffix) in [("help", "_help"), ("license", "_license"), ("about", "_about"), ("walkthrough", "_walkthrough")] {
                if let other = NSApp.windows.first(where: { $0.isVisible && $0.identifier?.rawValue.contains(id) == true }) {
                    print("MANAGER_WINDOW: \(id) \"\(other.title)\" size \(Int(other.frame.width)) x \(Int(other.frame.height))")
                    write(other, to: beside(path, suffix), what: "\(id) picture")
                }
            }
            if let splash = SplashController.shared.window {
                print("MANAGER_SPLASH: picture \((SplashController.shared.pictureIndex ?? -1) + 1) size \(Int(splash.frame.width)) x \(Int(splash.frame.height)) at \(Int(splash.frame.minX)),\(Int(splash.frame.minY)) display \(NSScreen.screens.firstIndex { $0 == splash.screen }.map { String($0 + 1) } ?? "-") of \(NSScreen.screens.count), library on \(NSScreen.screens.firstIndex { $0 == window.screen }.map { String($0 + 1) } ?? "-") key \(splash.isKeyWindow) font \(SplashFont.registered ? "Cinzel" : "system") library alpha \(window.alphaValue)")
                write(splash, to: beside(path, "_splash"), what: "splash picture")
            } else {
                print("MANAGER_SPLASH: none; library alpha \(window.alphaValue)")
            }
        }
    }
}
