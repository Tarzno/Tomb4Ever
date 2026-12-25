import AppKit
import SwiftUI
import T4PCore

/// The settings window's side of the model.
extension AppModel {
    // MARK: config.ini

    /// Reads `config.ini` again - the engine writes it too.
    func reloadSettings() {
        if let read = try? root.engineSettings(), read != engineSettings { engineSettings = read }
        let folder = root.gameData, problem = root.gameDataProblem
        if folder != savesFolder { savesFolder = folder }
        if problem != savesFolderProblem { savesFolderProblem = problem }
    }

    /// Changes the engine's settings and writes the keys that changed.
    func changeEngine(_ change: (inout EngineSettings) -> Void) {
        do {
            engineSettings = try root.updateEngineSettings(change)
        } catch {
            settingsMessage = "The setting could not be saved: \(root.configFile.path) cannot be read as text, so it was left as it is."
        }
        reloadSettings()
    }

    /// The sizes the window can have: the main display's modes in pixels, largest first, and the
    /// one that is set even if the display does not list it (as the engine's own window does).
    var resolutions: [Resolution] {
        var found: Set<Resolution> = [Resolution(width: engineSettings.width, height: engineSettings.height)]
        if let modes = CGDisplayCopyAllDisplayModes(CGMainDisplayID(), nil) as? [CGDisplayMode] {
            for mode in modes where mode.pixelWidth >= 640 && mode.pixelHeight >= 480 {
                found.insert(Resolution(width: mode.pixelWidth, height: mode.pixelHeight))
            }
        }
        return found.sorted { ($0.width, $0.height) > ($1.width, $1.height) }
    }

    // MARK: FFmpeg

    /// Asks the engine which FFmpeg a game would use.
    func loadFFmpeg() {
        guard let engine else { return }
        DispatchQueue.global(qos: .userInitiated).async {
            let info = FFmpegInfo.read(install: engine)
            DispatchQueue.main.async { MainActor.assumeIsolated { self.ffmpeg = info } }
        }
    }

    var ffmpegText: String {
        guard let ffmpeg else { return engine == nil ? "The engine is missing." : "Looking…" }
        if let chosen = engineSettings.ffmpegPath {
            if ffmpeg.setting == chosen, !ffmpeg.settingProgram.isEmpty {
                return ffmpeg.settingProgram + (ffmpeg.settingVersion.isEmpty ? "" : "  (version \(ffmpeg.settingVersion))")
            }
            return chosen
        }
        if ffmpeg.automatic.isEmpty { return "None found" }
        return "Found: " + ffmpeg.automatic + (ffmpeg.automaticVersion.isEmpty ? "" : "  (version \(ffmpeg.automaticVersion))")
    }

    /// The sentences of the engine's own start-up window (`setup_dialog.mm`).
    var ffmpegNote: String {
        if let result = ffmpegResult { return result }
        guard let ffmpeg else { return "Some custom levels show videos. FFmpeg plays them." }
        if let chosen = engineSettings.ffmpegPath, ffmpeg.setting == chosen, ffmpeg.settingProgram.isEmpty {
            return "There is no FFmpeg at this place. The game then looks for one itself, as with \"Find Automatically\"."
        }
        if engineSettings.ffmpegPath == nil, ffmpeg.automatic.isEmpty {
            return "Some custom levels show videos, which need the free program FFmpeg. To install it, enter \"brew install ffmpeg\" in the Terminal. Or choose the program here."
        }
        return "Some custom levels show videos. FFmpeg plays them. It is a program of its own that Tomb4Ever runs; it is not part of the app."
    }

    func chooseFFmpeg() {
        let panel = NSOpenPanel()
        panel.message = "Choose the program \"ffmpeg\""
        panel.prompt = "Choose"
        panel.showsHiddenFiles = true     // /opt and /usr are hidden in the Finder
        panel.resolvesAliases = false     // Homebrew's link stays the same when FFmpeg is upgraded
        panel.canChooseDirectories = false
        if let chosen = engineSettings.ffmpegPath {
            panel.directoryURL = URL(fileURLWithPath: chosen).deletingLastPathComponent()
        }
        if panel.runModal() == .OK, let url = panel.url { takeFFmpeg(url.path) }
    }

    /// A program is taken if it answers as FFmpeg does; if not, the choice stays as it was.
    func takeFFmpeg(_ path: String) {
        guard let engine else { return }
        DispatchQueue.global(qos: .userInitiated).async {
            let info = FFmpegInfo.read(install: engine, candidate: path)
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    guard let info, info.candidateWorks, let program = info.candidateProgram, !program.isEmpty else {
                        self.ffmpegResult = "\"\(URL(fileURLWithPath: path).lastPathComponent)\" was not taken: it does not answer as FFmpeg does. If macOS blocked it, allow it in System Settings > Privacy & Security."
                        return
                    }
                    // The same file as the one found by itself: that one's path, which stays the same over upgrades.
                    let same = !info.automatic.isEmpty && URL(fileURLWithPath: program).resolvingSymlinksInPath().path
                        == URL(fileURLWithPath: info.automatic).resolvingSymlinksInPath().path
                    self.changeEngine { $0.ffmpegPath = same ? info.automatic : program }
                    self.ffmpegResult = "This is FFmpeg \(info.candidateVersion ?? ""). It will play the videos that some custom levels show."
                    self.loadFFmpeg()
                }
            }
        }
    }

    func useAutomaticFFmpeg() {
        changeEngine { $0.ffmpegPath = nil }
        ffmpegResult = nil
        loadFFmpeg()
    }

    // MARK: folders

    static func showFolder(_ folder: URL) {
        if GameFolder.isFolder(folder) {
            NSWorkspace.shared.open(folder)
        } else {
            // Not made yet (nothing was ever put there): the nearest folder that exists.
            var parent = folder.deletingLastPathComponent()
            while !GameFolder.isFolder(parent), parent.pathComponents.count > 1 { parent = parent.deletingLastPathComponent() }
            NSWorkspace.shared.open(parent)
        }
    }

    var gamesFolderIsDefault: Bool { gamesFolder == root.gamesFolder(chosen: nil) }
    var savesFolderIsDefault: Bool { root.chosenGameData == nil }

    func setGamesFolder(_ url: URL?) {
        if let url {
            Self.defaults.set(url.path, forKey: Self.gamesFolderKey)
        } else {
            Self.defaults.removeObject(forKey: Self.gamesFolderKey)
        }
        gamesFolder = root.gamesFolder(chosen: url?.path)
    }

    func resetGamesFolder() { setGamesFolder(nil) }

    func chooseSavesFolder() {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = true
        panel.prompt = "Choose"
        panel.message = "The folder for the savegames of all games. Each game gets a folder of its own inside it."
        if panel.runModal() == .OK, let url = panel.url { requestSavesFolder(url) }
    }

    func resetSavesFolder() { requestSavesFolder(root.defaultGameData) }

    /// Another savegame folder was chosen. If the present one holds savegames the player is asked
    /// what becomes of them; nothing is moved or changed before that.
    func requestSavesFolder(_ url: URL) {
        guard !isRunning, !savesFolderBusy else {
            settingsMessage = "The savegame folder cannot be changed while a game is running."
            return
        }
        let plan = SaveRelocation.plan(from: root.gameData, to: url)
        if let problem = plan.problem {
            settingsMessage = problem
        } else if plan.nothingToMove {
            applySavesFolder(plan.to)
        } else {
            savesFolderRequest = plan
        }
    }

    func savesMoveText(_ plan: SaveRelocation.Plan) -> String {
        let games = plan.games.count == 1 ? "1 game" : "\(plan.games.count) games"
        let files = plan.files == 1 ? "1 file" : "\(plan.files) files"
        if plan.conflicts.isEmpty {
            return "The present folder holds the savegames of \(games) (\(files)). Moving copies them to the new folder, checks every copy against its original, and only then puts the old folders in the Trash.\n\nIf you use the new folder as it is, the savegames stay where they are and the games do not show them until you choose that folder again."
        }
        let names = plan.conflicts.prefix(6).joined(separator: ", ") + (plan.conflicts.count > 6 ? " and \(plan.conflicts.count - 6) more" : "")
        return "The present folder holds the savegames of \(games) (\(files)), and the new folder has savegames of its own for: \(names). Nothing is mixed, so nothing can be moved.\n\nIf you use the new folder as it is, the games show the savegames that are in it; those in the present folder stay there untouched."
    }

    func answerSavesFolder(move: Bool) {
        guard let plan = savesFolderRequest else { return }
        savesFolderRequest = nil
        guard move, plan.canMove else {
            applySavesFolder(plan.to)
            return
        }
        savesFolderBusy = true
        DispatchQueue.global(qos: .userInitiated).async {
            let result = Result { () -> Int in
                try FileManager.default.createDirectory(at: plan.to, withIntermediateDirectories: true)
                return try SaveRelocation.move(plan)
            }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    self.savesFolderBusy = false
                    switch result {
                    case .success(let files):
                        self.applySavesFolder(plan.to)
                        self.notice = "\(files) savegame \(files == 1 ? "file" : "files") moved to \(plan.to.path). The old folders are in the Trash."
                    case .failure(let error as SaveRelocation.Failure):
                        if case .trash = error { self.applySavesFolder(plan.to) }
                        self.settingsMessage = error.description
                    case .failure(let error):
                        self.settingsMessage = "The savegames were not moved: \(error.localizedDescription) They are where they were."
                    }
                }
            }
        }
    }

    /// Makes the folder (the engine never makes a folder that was chosen) and writes the setting;
    /// the usual folder is "no setting".
    private func applySavesFolder(_ url: URL) {
        let usual = url.standardizedFileURL.resolvingSymlinksInPath().path == root.defaultGameData.resolvingSymlinksInPath().path
        if !usual {
            do {
                try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
            } catch {
                settingsMessage = "The folder \(url.path) could not be made: \(error.localizedDescription)"
                return
            }
        }
        changeEngine { $0.gameData = usual ? nil : url.path }
        refresh()
    }

    // MARK: the command line

    func showSettings(_ tab: SettingsTab) {
        settingsTab = tab
        settingsRequest += 1
    }

    func runSettingsOptions() {
        func flag(_ text: String) -> Bool { ["true", "on", "yes", "1"].contains(text.lowercased()) }
        for setting in options.setSettings {
            guard let equals = setting.firstIndex(of: "=") else { continue }
            let key = String(setting[..<equals]), value = String(setting[setting.index(after: equals)...])
            switch key {
            case "resolution":
                let parts = value.lowercased().split(separator: "x").compactMap { Int($0) }
                if parts.count == 2 {
                    changeEngine {
                        $0.width = parts[0]
                        $0.height = parts[1]
                    }
                }
            case "windowed": changeEngine { $0.windowed = flag(value) }
            case "filter": changeEngine { $0.filter = flag(value) }
            case "bump": changeEngine { $0.bumpMapping = flag(value) }
            case "volumetric": changeEngine { $0.volumetric = flag(value) }
            case "narration": if let font = Int(value), (1...3).contains(font) { changeEngine { $0.narrationFont = font } }
            case "ffmpeg": if value == "auto" { useAutomaticFFmpeg() } else { takeFFmpeg(value) }
            case "splash": showSplash = flag(value)
            case "slideshow-seconds": if let seconds = Double(value) { slideshowSeconds = seconds }
            case "slideshow-mix": slideshowShuffle = flag(value)
            case "slideshow-music": slideshowMusic = flag(value)
            case "music-folder": musicFolder = value == "none" ? nil : URL(fileURLWithPath: value)
            case "slideshow-idle": if let minutes = Int(value) { slideshowIdleMinutes = minutes }
            case "ask": askOn = flag(value)
            case "ask-model": if let model = ClaudeCode.Model(rawValue: value) { askModel = model }
            case "import-mode": if let mode = ImportMode(rawValue: value) { importMode = mode }
            case "games-folder": setGamesFolder(value == "default" ? nil : URL(fileURLWithPath: value))
            case "saves-folder":
                requestSavesFolder(value == "default" ? root.defaultGameData : URL(fileURLWithPath: value))
                if let answer = options.savesAnswer, savesFolderRequest != nil { answerSavesFolder(move: answer) }
            default: FileHandle.standardError.write(Data("unknown setting \(key)\n".utf8))
            }
        }
        if let tab = options.settingsShow { showSettings(tab) }
    }
}
