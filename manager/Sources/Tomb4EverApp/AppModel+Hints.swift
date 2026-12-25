import AppKit
import SwiftUI
import T4PCore

/// What the Hints part shows of one game: a level as a savegame has it, and the answers made from it.
struct HintSession: Equatable {
    /// What was asked of the engine: the same question is not asked twice.
    struct Question: Equatable {
        /// The savegame the level is read from; nil for the level as it is built.
        var slot: Int?
        var saved: Date?
        /// The level chosen in the pane; nil for the savegame's own.
        var level: Int?
    }

    var question: Question
    var busy = true
    var hints: LevelHints?
    var problem: String?
    /// The answers the player has asked for, by a name of the thing ("door 12", "secret 3") and how far.
    var told: [String: Int] = [:]
}

/// The walkthrough window: one game's page, open at one level.
struct WalkSession: Equatable {
    var game: UUID
    var title: String
    var trle: TRLELevel
    var walk: Walkthrough
    var sections: [Walkthrough.Section]
    /// The section shown, by its place in `sections`.
    var section: Int
    /// The paragraphs up to this one are shown.
    var upTo: Int
    /// The thing picked up last that the text tells of, where the window opened.
    var landmark: String?
    var landmarkAt: Int?
    /// The window was opened at a paragraph, not at the section's start: it scrolls there.
    var jumped = false
    /// Something to say about the page itself.
    var note: String?
}

extension AppModel {
    // MARK: a level's facts

    /// The savegame the hints are for: the one selected in the table, else the newest.
    func hintSave(_ game: LibraryGame) -> SaveGame? {
        let chosen = saveSelection.intersection(game.saves.map(\.slot))
        if chosen.count == 1, let save = game.saves.first(where: { $0.slot == chosen.first }) { return save }
        return newestSave(game)
    }

    /// Reads the level for the Hints part when the question is a new one. The engine loads it with no window
    /// and writes nothing, so a running game is not disturbed.
    func loadHints(_ game: LibraryGame) {
        guard infoTab == .hints, let engine, let folder = game.folder, folder.hasManifest else { return }
        let save = hintSave(game)
        let level = hintLevel[game.id]
        let question = HintSession.Question(slot: save?.slot, saved: save?.modified, level: level ?? (save == nil ? firstLevel(game) : nil))
        guard hintSessions[game.id]?.question != question else { return }
        // Without a savegame and before the engine has named the levels there is nothing to ask for yet.
        guard question.slot != nil || question.level != nil else { return }
        hintSessions[game.id] = HintSession(question: question)
        let id = game.id
        DispatchQueue.global(qos: .userInitiated).async {
            var hints: LevelHints?
            var problem: String?
            do {
                hints = LevelHints(try LevelFacts.read(folder, slot: question.slot, level: question.level, install: engine))
            } catch {
                problem = String(describing: error)
            }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    guard var session = self.hintSessions[id], session.question == question else { return }
                    session.busy = false
                    session.hints = hints
                    session.problem = problem
                    self.hintSessions[id] = session
                    self.traceHints(game, session)
                }
            }
        }
    }

    private func firstLevel(_ game: LibraryGame) -> Int? {
        (info[game.id]?.levels ?? game.levels)?.first { $0.present && !Walkthrough.isScene(EngineText.decoded($0.name)) }?.index
    }

    /// The levels the pane offers: those the player has got to - or all, for the asking (a name can tell something).
    func hintLevels(_ game: LibraryGame) -> [LevelRow] {
        // A game that was not looked at since the app was started: its levels as they were read before.
        let rows = levelRows(game) ?? game.levels.map { LevelRow.rows(levels: $0, progress: game.progress, saves: game.saves, completed: game.entry.completed) }
        return (rows ?? []).filter { $0.present && !Walkthrough.isScene($0.name) }
    }

    func chooseHintLevel(_ game: LibraryGame, _ level: Int?) {
        hintLevel[game.id] = level
        loadHints(game)
    }

    func told(_ game: LibraryGame, _ thing: String) -> Int { hintSessions[game.id]?.told[thing] ?? 0 }

    func tell(_ game: LibraryGame, _ thing: String) { hintSessions[game.id]?.told[thing, default: 0] += 1 }

    // MARK: the walkthrough

    private var walksFolder: URL { root.url.appendingPathComponent("walkthroughs") }

    func walkFile(_ id: Int) -> URL { walksFolder.appendingPathComponent("trle-\(id).htm") }

    func hasWalkthrough(_ game: LibraryGame) -> Bool {
        game.entry.trle.map { FileManager.default.fileExists(atPath: walkFile($0.id).path) } ?? false
    }

    /// Opens the walkthrough at a level - at the player's place in it, or at a paragraph counted from the level's
    /// first. The page is fetched from trle.net the first time (and with `again`) and then kept on this Mac.
    func openWalkthrough(_ game: LibraryGame, level: Int?, paragraph: Int? = nil, again: Bool = false) {
        guard let trle = game.entry.trle, !walkBusy.contains(game.id) else { return }
        let file = walkFile(trle.id)
        if !again, let data = try? Data(contentsOf: file) {
            show(data, of: game, trle: trle, level: level, paragraph: paragraph)
            return
        }
        fetchWalkthrough(game) { data in
            guard let data else { return }
            self.show(data, of: game, trle: trle, level: level, paragraph: paragraph)
        }
    }

    /// Gets the page from trle.net and keeps it; `then` has it, or nil and the reason in `walkProblem`.
    func fetchWalkthrough(_ game: LibraryGame, then: @escaping @MainActor (Data?) -> Void) {
        guard let trle = game.entry.trle, !walkBusy.contains(game.id) else { return then(nil) }
        walkBusy.insert(game.id)
        walkProblem[game.id] = nil
        let client = trleClient, file = walkFile(trle.id)
        Task {
            var page: Data?
            do {
                let data = try await client.walkthrough(trle.id)
                guard !Walkthrough(html: data).isEmpty else { throw TRLEClient.Problem.noWalkthrough }
                try FileManager.default.createDirectory(at: self.walksFolder, withIntermediateDirectories: true)
                try data.write(to: file, options: .atomic)
                page = data
            } catch {
                self.walkProblem[game.id] = String(describing: error)
            }
            self.walkBusy.remove(game.id)
            then(page)
        }
    }

    /// The part of the walkthrough about a level, of a page that is kept already; `whole` when the page is not
    /// divided by levels.
    func walkPart(_ game: LibraryGame, level: Int) -> (walk: Walkthrough, section: Range<Int>, whole: Bool)? {
        guard let trle = game.entry.trle, let data = try? Data(contentsOf: walkFile(trle.id)) else { return nil }
        let page = Walkthrough(html: data), parts = sections(of: page, game)
        if let own = parts.first(where: { $0.level == level }) { return (page, own.paragraphs, false) }
        return parts.count == 1 ? (page, parts[0].paragraphs, true) : nil
    }

    /// The parts of a page, by the game's levels.
    func sections(of walk: Walkthrough, _ game: LibraryGame) -> [Walkthrough.Section] {
        walk.sections(levels: hintLevels(game).map { (index: $0.index, name: $0.name) })
    }

    private func show(_ data: Data, of game: LibraryGame, trle: TRLELevel, level: Int?, paragraph: Int?) {
        let walk = Walkthrough(html: data)
        let sections = sections(of: walk, game)
        guard !sections.isEmpty else {
            walkProblem[game.id] = "The walkthrough page could not be read as text."
            return
        }
        let own = sections.firstIndex { $0.level == level }
        let at = own ?? 0
        walkSession = WalkSession(game: game.id, title: game.title, trle: trle, walk: walk, sections: sections, section: at, upTo: 0)
        goToSection(at)
        if let paragraph, own != nil || sections.count == 1 { goToParagraph(paragraph) }
        if own == nil, sections.count > 1 { walkSession?.note = "This walkthrough has no part of its own for this level. Its parts are in the list on the left." }
        windowRequest = AppCommands.walkthrough
        print("MANAGER_WALK: \(game.title) | sections \(sections.count) | level \(level.map(String.init) ?? "-") at section \(at) | paragraph \(walkSession?.upTo ?? -1) of \(sections[at].paragraphs) | landmark \(walkSession?.landmark ?? "-")")
    }

    /// Shows a section from its start - or, in the level the savegame is in, up to where the text tells of the
    /// thing Lara picked up last.
    func goToSection(_ at: Int) {
        guard var session = walkSession, session.sections.indices.contains(at) else { return }
        let section = session.sections[at]
        session.section = at
        session.upTo = session.walk.opening(of: section.paragraphs)
        session.landmark = nil
        session.landmarkAt = nil
        session.jumped = false
        session.note = nil
        // A page that is not divided stands for every level.
        let whole = session.sections.count == 1
        if let hints = hintSessions[session.game]?.hints, whole || hints.facts.level == section.level {
            if let latest = session.walk.latest(of: hints.questTaken, in: section.paragraphs) {
                session.upTo = latest.paragraph
                session.landmark = latest.name
                session.landmarkAt = latest.paragraph
                session.jumped = true
            }
        }
        walkSession = session
    }

    /// Shows the open section up to a paragraph, counted from its first.
    private func goToParagraph(_ number: Int) {
        guard var session = walkSession else { return }
        let section = session.sections[session.section].paragraphs
        guard section.contains(section.lowerBound + number) else { return }
        session.upTo = section.lowerBound + number
        session.landmark = nil
        session.landmarkAt = session.upTo
        session.jumped = true
        walkSession = session
    }

    func showMoreOfWalkthrough(all: Bool = false) {
        guard var session = walkSession else { return }
        let section = session.sections[session.section].paragraphs
        session.upTo = all ? section.upperBound - 1 : session.walk.next(after: session.upTo, in: section)
        walkSession = session
    }

    // MARK: tests

    private func traceHints(_ game: LibraryGame, _ session: HintSession) {
        guard TestClick.enabled else { return }
        if let hints = session.hints {
            print("MANAGER_HINTS: \(game.title) | slot \(session.question.slot.map(String.init) ?? "-") | level \(hints.facts.level) \(hints.facts.name) | doors \(hints.doors.count) shut \(hints.doors.filter { !$0.isOpen }.count) explained \(hints.doors.filter(\.isExplained).count) | secrets \(hints.secrets.count) found \(hints.secrets.filter { $0.found == true }.count) | to pick up \(hints.pickups.count) later \(hints.pickupsToCome)")
        } else {
            print("MANAGER_HINTS: \(game.title) | problem \(session.problem ?? "-")")
        }
        // --hints-tell <n>: the first n shut doors, and every list, told to the end - for a picture.
        if let count = options.hintsTell, let hints = session.hints, var now = hintSessions[game.id] {
            for door in hints.doors.filter({ !$0.isOpen && $0.isExplained }).prefix(count) { now.told["door \(door.id)"] = 9 }
            for name in ["quest", "supplies", "secrets"] { now.told[name] = 1 }
            hintSessions[game.id] = now
        }
        if options.walkShow { openWalkthrough(game, level: session.hints?.facts.level) }
        askForTest(game)
        fflush(stdout)
    }
}
