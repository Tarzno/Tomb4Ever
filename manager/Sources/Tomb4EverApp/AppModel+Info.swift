import AppKit
import SwiftUI
import T4PCore

/// What the info pane shows of a game beyond its library entry. Read in the background when the
/// game is selected (the engine is asked for the levels), and kept until the next reading.
struct GameInfo: Equatable {
    /// The game's levels as the engine reads them from its script; nil until the engine has answered.
    var levels: [EngineInfo.Level]?
    /// `EngineInfo.codePage`.
    var codePage: Int?
    /// Why the engine could not say.
    var levelsProblem: String?
    var plugins: [EngineInfo.Plugin] = []
    var documents: [GameDocument] = []
    var notes: [GameNotes.Note] = []
    /// What the log of the last run through the app says.
    var log: RunLogSummary?
    /// The game is one of those this engine was tried and tuned on.
    var tuned = false
}

/// The sheet that finds a game on trle.net.
struct TRLESession: Identifiable {
    let id: UUID          // the game's
    var gameTitle: String
    var gameAuthors: String
    var query: String
    var results: [TRLELevel] = []
    var chosen: Int?
    var busy = false
    var problem: String?
    /// What the manifest lacks and the site can fill in ("the authors and the release date").
    var fills: String?
    var fill = true
}

/// A document of the game shown in the app.
struct DocumentSession: Identifiable {
    let id = UUID()
    var document: GameDocument
    var text: String?
    var rich: NSAttributedString?
}

extension AppModel {
    // MARK: reading

    /// Reads what the info pane shows about a game. The engine answers in a fraction of a second,
    /// but not at once: the pane shows what it had until then.
    func loadInfo(_ game: LibraryGame) {
        guard let folder = game.folder else {
            info[game.id] = GameInfo()
            return
        }
        let id = game.id, engine = self.engine, manifests = self.manifests, notes = self.notes
        let directory = game.manifest?.userDirectory
        let log = EngineLauncher.log(for: folder)
        DispatchQueue.global(qos: .userInitiated).async {
            var read = GameInfo()
            if folder.hasManifest, let engine {
                do {
                    let answer = try EngineInfo.read(folder, install: engine)
                    read.levels = answer.levels
                    read.codePage = answer.codePage
                    read.plugins = answer.plugins
                } catch {
                    read.levelsProblem = String(describing: error)
                }
            }
            read.documents = GameDocument.find(in: folder)
            if let directory { read.notes = notes?.notes(forUserDirectory: directory) ?? [] }
            read.log = RunLogSummary.read(log)
            read.tuned = manifests?.tuned(for: folder) != nil
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    if self.info[id] != read { self.info[id] = read }
                    // What the engine just said also serves the game list's sign.
                    if let levels = read.levels { self.keepLevels(levels, codePage: read.codePage, of: folder) }
                    self.infoLoaded += 1
                    TestClick.trace("info read")
                }
            }
        }
    }

    /// The levels of a game with what the journal and the savegames say about each.
    func levelRows(_ game: LibraryGame) -> [LevelRow]? {
        guard let levels = info[game.id]?.levels else { return nil }
        return LevelRow.rows(levels: levels, map: game.map, progress: game.progress, saves: game.saves, completed: game.entry.completed)
    }

    /// Sets the "completed" mark of every game whose journal shows an end the mark was not yet set
    /// from. Called with each reading of the library; true when a mark was set.
    func adoptJournalCompletions() -> Bool {
        var changed = false
        for game in games {
            // Which levels it can end in is known with its map: a game whose map is still to be read waits.
            guard !wantsMap(game), let ended = game.ended?.wholeSeconds,
                  ended > (game.entry.completionSeen ?? .distantPast) else { continue }
            library.update(game.id) {
                $0.completed = true
                $0.completionSeen = ended
            }
            changed = true
        }
        return changed
    }

    // MARK: the narration font of one game

    /// `[game:<folder>] narration_font` of config.ini: 0 = as in the settings, 1 automatic, 2 the
    /// game's own font, 3 TrueType.
    func narrationFont(_ game: LibraryGame) -> Int {
        guard let directory = game.manifest?.userDirectory, let ini = try? IniFile.load(root.configFile) else { return 0 }
        let value = ini.int("game:" + directory, "narration_font", default: 0)
        return (0...3).contains(value) ? value : 0
    }

    func setNarrationFont(_ game: LibraryGame, _ value: Int) {
        guard let directory = game.manifest?.userDirectory, (0...3).contains(value) else { return }
        do {
            var ini = try IniFile.load(root.configFile)
            let before = ini
            if value == 0 {
                ini.remove("game:" + directory, "narration_font")
            } else {
                ini.set("game:" + directory, "narration_font", value)
            }
            if ini != before { try ini.write(to: root.configFile) }
            narrationChanged += 1
        } catch {
            message = "The setting could not be saved: \(root.configFile.path) cannot be read as text, so it was left as it is."
        }
    }

    // MARK: documents

    func open(_ document: GameDocument) {
        switch document.kind {
        case .text:
            documentShown = DocumentSession(document: document, text: GameDocument.text(of: document.url) ?? "This file cannot be read as text.")
        case .richText:
            if let rich = try? NSAttributedString(url: document.url, options: [.documentType: NSAttributedString.DocumentType.rtf],
                                                  documentAttributes: nil) {
                documentShown = DocumentSession(document: document, rich: rich)
            } else {
                NSWorkspace.shared.open(document.url)
            }
        case .other:
            NSWorkspace.shared.open(document.url)
        }
    }

    // MARK: web pages

    /// Opens a web page in the player's browser and brings the browser forward; a page that cannot be
    /// opened is said in the status line. A test run (one with a data root of its own) opens nothing and
    /// prints the address instead - unless `T4P_MANAGER_OPEN_REAL=<address>` names a page to open in the
    /// link's place; then it also prints who opened it and which program is in front afterwards.
    func openInBrowser(_ url: URL) {
        let environment = ProcessInfo.processInfo.environment
        var target = url
        let test = environment["T4P_DATA_ROOT"]?.isEmpty == false
        if test {
            print("MANAGER_OPEN: \(url.absoluteString) | app active \(NSApp.isActive)")
            fflush(stdout)
            guard let real = environment["T4P_MANAGER_OPEN_REAL"].flatMap(URL.init(string:)) else { return }
            target = real
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.2) {
                print("MANAGER_OPEN: in front afterwards \(NSWorkspace.shared.frontmostApplication?.bundleIdentifier ?? "-")")
                fflush(stdout)
            }
        }
        ManagerLog.write("page asked: \(target.absoluteString) | app active \(NSApp.isActive)")
        let configuration = NSWorkspace.OpenConfiguration()
        configuration.activates = true
        NSWorkspace.shared.open(target, configuration: configuration) { application, error in
            let opener = application?.bundleIdentifier ?? "-", problem = error?.localizedDescription
            let behind = application.map { !$0.isActive } ?? false
            // The browser has the page and is not in front (a request made while this app was itself
            // only coming forward): ask once more.
            if problem == nil, behind { application?.activate() }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    ManagerLog.write("page opened by \(opener) | problem \(problem ?? "-") | brought forward again \(behind)")
                    if let problem {
                        self.notice = "The page could not be opened (\(problem)): \(target.absoluteString)"
                    }
                    if test {
                        print("MANAGER_OPEN: opened by \(opener) | problem \(problem ?? "-") | brought forward again \(behind)")
                        fflush(stdout)
                    }
                }
            }
        }
    }

    // MARK: trle.net

    var trleClient: TRLEClient {
        // T4P_TRLE_FIXTURES=<folder>: pages from files instead of the site (search.html, level<id>.html,
        // <id>.jpg), so a test asks nobody.
        if let folder = ProcessInfo.processInfo.environment["T4P_TRLE_FIXTURES"], !folder.isEmpty {
            return TRLEClient { url in
                let base = URL(fileURLWithPath: folder)
                let id = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems?.first { $0.name == "lid" }?.value
                let file: URL
                if url.path.hasSuffix("pFind.php") {
                    file = base.appendingPathComponent("search.html")
                } else if url.path.hasSuffix("levelfeatures.php"), let id {
                    file = base.appendingPathComponent("level\(id).html")
                } else {
                    file = base.appendingPathComponent(url.lastPathComponent)
                }
                guard let data = try? Data(contentsOf: file) else { throw TRLEClient.Problem.status(404) }
                return data
            }
        }
        return TRLEClient()
    }

    var coversFolder: URL { root.url.appendingPathComponent("covers") }

    func coverFile(_ id: Int) -> URL { coversFolder.appendingPathComponent("trle-\(id).jpg") }

    func cover(_ game: LibraryGame) -> NSImage? {
        guard let id = game.entry.trle?.id else { return nil }
        return NSImage(contentsOf: coverFile(id))
    }

    /// Opens the sheet and asks the site for the game's title.
    func beginTRLE(_ game: LibraryGame) {
        var fills: [String] = []
        if game.authors.isEmpty { fills.append("the authors") }
        if (game.manifest?.releaseDate ?? "").isEmpty { fills.append("the release date") }
        trleSession = TRLESession(id: game.id, gameTitle: game.title, gameAuthors: game.authors,
                                  query: TRLE.queries(for: game.title).first ?? game.title,
                                  fills: game.manifest == nil || fills.isEmpty ? nil : fills.joined(separator: " and "))
        searchTRLE(automatic: true)
    }

    /// Asks the site: for the number or address in the field, or for a title - the first time for
    /// the game's title and its parts, then for exactly what the field says.
    func searchTRLE(automatic: Bool = false) {
        guard var session = trleSession, !session.busy else { return }
        let query = session.query.trimmingCharacters(in: .whitespaces)
        guard !query.isEmpty else { return }
        session.busy = true
        session.problem = nil
        trleSession = session
        let client = trleClient, id = session.id, title = session.gameTitle, authors = session.gameAuthors
        Task {
            var results: [TRLELevel] = []
            var problem: String?
            do {
                if let number = TRLE.levelID(in: query) {
                    results = [try await client.level(number)]
                } else if automatic {
                    results = try await client.candidates(title: title, authors: authors)
                } else {
                    results = TRLE.ranked(try await client.search(query), title: title, authors: authors)
                }
                if results.isEmpty { problem = "trle.net finds no level of that name. Try fewer words, or paste the address of the level's page." }
            } catch {
                problem = String(describing: error)
            }
            guard var now = self.trleSession, now.id == id else { return }
            now.busy = false
            now.results = results
            now.chosen = results.first?.id
            now.problem = problem
            self.trleSession = now
            if self.options.trleConfirm && !(automatic && self.options.trleQuery != nil) { self.linkTRLE() }
        }
    }

    /// The sheet's Link button: the chosen level's own page is read (it has what a search row
    /// has, and is what "Update" reads later), its cover is kept, and the library remembers it.
    func linkTRLE() {
        guard var session = trleSession, !session.busy, let chosen = session.chosen, let game = game(session.id) else { return }
        session.busy = true
        session.problem = nil
        trleSession = session
        let client = trleClient, fill = session.fill && session.fills != nil
        Task {
            do {
                let level = try await client.level(chosen)
                let cover = await client.cover(chosen)
                self.store(level, cover: cover, for: game, fill: fill)
                self.trleSession = nil
            } catch {
                guard var now = self.trleSession, now.id == game.id else { return }
                now.busy = false
                now.problem = String(describing: error)
                self.trleSession = now
            }
        }
    }

    private func store(_ level: TRLELevel, cover: Data?, for game: LibraryGame, fill: Bool) {
        if let cover {
            try? FileManager.default.createDirectory(at: coversFolder, withIntermediateDirectories: true)
            try? cover.write(to: coverFile(level.id), options: .atomic)
        }
        library.update(game.id) { $0.trle = level }
        saveLibrary()
        var filled: [String] = []
        // What the manifest does not say and the site does - never over what is there.
        if fill, let manifest = game.manifest, let folder = game.folder,
           let file = GameFolder.entry(named: GameFolder.manifestName, in: folder.root) {
            var description = GameDescription(name: manifest.name, authors: manifest.authors, releaseDate: manifest.releaseDate)
            if description.authors.isEmpty, !level.authors.isEmpty {
                description.authors = level.authors.joined(separator: ", ")
                filled.append("authors")
            }
            if description.releaseDate.isEmpty, let date = level.releaseDateForManifest {
                description.releaseDate = date
                filled.append("release date")
            }
            if !filled.isEmpty {
                do {
                    try ManifestEditor.apply(description, to: file)
                } catch {
                    filled = []
                    message = "The game's info could not be filled in: \(error)"
                }
            }
        }
        refresh()
        notice = "\(game.title) is linked to “\(level.title)” on trle.net." + (filled.isEmpty ? "" : " Filled in: \(filled.joined(separator: ", ")).")
        print("MANAGER_TRLE: linked \(game.title) | \(level.id) | \(level.title) | \(level.authors.joined(separator: ", ")) | rating \(level.rating.map { String($0) } ?? "-") reviews \(level.reviews.map(String.init) ?? "-") | \(level.difficulty) | \(level.duration) | \(level.levelClass) | \(level.engine) | \(level.released) | cover \(cover?.count ?? 0) | filled \(filled.joined(separator: ","))")
    }

    /// Reads the linked level's page again (a rating moves).
    func updateTRLE(_ game: LibraryGame) {
        guard let id = game.entry.trle?.id, !trleBusy.contains(game.id) else { return }
        trleBusy.insert(game.id)
        let client = trleClient
        Task {
            defer { self.trleBusy.remove(game.id) }
            do {
                let level = try await client.level(id)
                let cover = FileManager.default.fileExists(atPath: self.coverFile(id).path) ? nil : await client.cover(id)
                self.store(level, cover: cover, for: game, fill: false)
                self.notice = "Read “\(level.title)” from trle.net again."
            } catch {
                self.message = String(describing: error)
            }
        }
    }

    /// Forgets the link. The cover picture stays in the covers folder until the game is linked anew.
    func unlinkTRLE(_ game: LibraryGame) {
        library.update(game.id) { $0.trle = nil }
        saveLibrary()
        refresh()
        notice = "\(game.title) is no longer linked to trle.net."
    }

    // MARK: the problem report

    /// The facts of this Mac and this app that belong into a report.
    private var reportFacts: String {
        var size = 0
        sysctlbyname("hw.model", nil, &size, nil, 0)
        var model = [CChar](repeating: 0, count: max(size, 1))
        sysctlbyname("hw.model", &model, &size, nil, 0)
        let version = Bundle.main.object(forInfoDictionaryKey: "CFBundleShortVersionString") as? String ?? "development build"
        return """
        Tomb4Ever problem report
        Written:  \(Date().formatted(.iso8601))
        App:      \(version)
        macOS:    \(ProcessInfo.processInfo.operatingSystemVersionString)
        Mac:      \(String(cString: model))
        Engine:   \(engine?.binary.path ?? "missing")

        """
    }

    /// Writes the report of a game into a zip file. Returns what went wrong, or nil.
    @discardableResult
    func writeReport(_ game: LibraryGame, to zip: URL) -> String? {
        guard let folder = game.folder else { return "The game's folder is not there." }
        let base = EngineLauncher.log(for: folder).deletingPathExtension()
        var facts = reportFacts
        facts += "Game:     \(game.title)\nAuthors:  \(game.authors)\nFolder:   \(folder.root.path)\nSaves in: \(game.manifest?.userDirectory ?? "-")\n"
        facts += "Savegames: \(game.saves.count)\n"
        if let summary = info[game.id]?.log {
            facts += "Last run: \(summary.unimplemented) line(s) about features the engine lacks\n"
        }
        var texts = [(name: "report.txt", text: facts)]
        if folder.hasManifest, let engine {
            let answer: String
            do {
                let read = try EngineInfo.read(folder, install: engine)
                answer = read.levels.map { "\($0.index)\t\($0.present ? "present" : "MISSING")\t\($0.file ?? "-")\t\(EngineText.decoded($0.name))" }.joined(separator: "\n")
                    + "\n\nPlugins:\n" + read.plugins.map { "\($0.name)\t\($0.present ? "present" : "MISSING")\($0.disabled ? "\tdisabled by the script" : "")" }.joined(separator: "\n") + "\n"
            } catch {
                answer = "The engine could not read the folder: \(error)\n"
            }
            texts.append((name: "levels and plugins.txt", text: answer))
        }
        let staging = FileManager.default.temporaryDirectory.appendingPathComponent("tomb4ever-report-\(UUID().uuidString)")
        defer { try? FileManager.default.removeItem(at: staging) }
        do {
            let name = zip.deletingPathExtension().lastPathComponent
            let staged = try ProblemReport.stage(name: name, game: folder,
                                                 logs: [(name: "last run.log", url: base.appendingPathExtension("log")),
                                                        (name: "run before.log", url: base.appendingPathExtension("prev.log"))],
                                                 texts: texts, in: staging)
            try ProblemReport.pack(staged, into: zip)
            return nil
        } catch {
            return String(describing: error)
        }
    }

    /// Asks where the report should go, writes it and shows it in the Finder.
    func saveReport(_ game: LibraryGame) {
        let panel = NSSavePanel()
        panel.nameFieldStringValue = "\(game.title) - problem report.zip".replacingOccurrences(of: "/", with: "-").replacingOccurrences(of: ":", with: " -")
        panel.directoryURL = FileManager.default.urls(for: .desktopDirectory, in: .userDomainMask).first
        panel.message = "The report holds the logs of the last two runs, the game's manifest and the names of its files. Nothing is sent anywhere."
        guard panel.runModal() == .OK, let url = panel.url else { return }
        if let problem = writeReport(game, to: url) {
            message = problem
        } else {
            notice = "The report is in \(url.lastPathComponent)."
            NSWorkspace.shared.activateFileViewerSelecting([url])
        }
    }

    // MARK: the command line

    /// --trle-show, --trle-unlink, --narration-game, --document-show, --report: the info
    /// pane's actions without a click.
    func runInfoOptions() {
        if let text = options.trleUnlink, let game = find(text) { unlinkTRLE(game) }
        if let text = options.trleShow, let game = find(text) {
            beginTRLE(game)
            if let query = options.trleQuery {
                // Asked for after the first answer is in: the sheet takes one question at a time.
                DispatchQueue.main.asyncAfter(deadline: .now() + 1.0) {
                    self.trleSession?.query = query
                    self.searchTRLE()
                }
            }
        }
        if let value = options.narrationGame, let game = selected { setNarrationFont(game, value) }
        if let number = options.documentShow, let game = selected, let folder = game.folder {
            let documents = GameDocument.find(in: folder)
            if documents.indices.contains(number - 1) { open(documents[number - 1]) }
        }
        if let path = options.report, let game = selected {
            // The report names what the last run's log says, which the info pane reads first.
            DispatchQueue.main.asyncAfter(deadline: .now() + 1.0) {
                let problem = self.writeReport(game, to: URL(fileURLWithPath: path))
                print("MANAGER_REPORT: \(problem ?? "written") | \(path)")
            }
        }
    }
}
