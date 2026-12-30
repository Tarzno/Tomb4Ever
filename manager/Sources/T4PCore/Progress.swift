import Foundation

/// A text as the engine hands it over in JSON: every byte of the game's own text as one character
/// (`platform_json_string`). The games' texts are Windows-1252, so the bytes 0x80...0x9F - a curly
/// apostrophe, a dash - arrive as control characters; this reads them as what they are. A save's
/// header goes the same way (`SaveGame.parseHeader`), so a level's name is the same text from both.
public enum EngineText {
    public static func decoded(_ text: String) -> String {
        guard text.unicodeScalars.contains(where: { (0x80...0x9F).contains($0.value) }),
              text.unicodeScalars.allSatisfy({ $0.value < 0x100 }) else { return text }
        let bytes = text.unicodeScalars.map { UInt8($0.value) }
        return String(bytes: bytes, encoding: .windowsCP1252) ?? text
    }

    /// Two names of a level are the same when they differ only in case and in the space around them.
    public static func sameName(_ a: String, _ b: String) -> Bool {
        a.trimmingCharacters(in: .whitespaces).compare(b.trimmingCharacters(in: .whitespaces), options: .caseInsensitive) == .orderedSame
    }
}

/// What the engine's progress journal says (`game_data/<game>/progress.jsonl`, written since log
/// 1280 while a game is played - `tomb4/progress.cpp` describes the lines).
public struct GameProgress: Equatable {
    public struct Level: Equatable {
        /// How often the level was begun (a new game, a load, an arrival from another level).
        public var visits = 0
        /// How often a new game was begun in it.
        public var newGames = 0
        /// How often it was left by a level finish that led on to another level. (One that leads into the same
        /// level begins it again: some games punish a mistake that way.)
        public var finishes = 0
        /// The levels those led to.
        public var ledTo: Set<Int> = []
        /// How often a finish in it led to the title - the game's end in a last level, a fall in others.
        public var finishesToTitle = 0
        public var firstVisit: Date?
        /// The first visit began with a savegame: the player had been here before the journal began.
        public var firstByLoad = false
        public var lastVisit: Date?
        public var lastFinish: Date?
        /// Time with this level on screen, in seconds.
        public var seconds = 0
        /// The level's name as the journal has it (it may be of an older version of the game).
        public var name = ""
    }

    public var levels: [Int: Level] = [:]
    public var sessions = 0
    /// Time with the game open, in seconds - title screen and pauses included.
    public var seconds = 0
    /// The first and the last moment the journal knows of.
    public var began: Date?
    public var lastPlayed: Date?
    /// When the credits rolled last.
    public var credits: Date?
    /// The finishes that led to the title, with the level they happened in.
    public var titleFinishes: [(level: Int, date: Date)] = []
    /// The last level of the game's script that has a level file, as the engine saw it at the last start.
    public var lastLevel: Int?

    public static func == (a: GameProgress, b: GameProgress) -> Bool {
        a.levels == b.levels && a.sessions == b.sessions && a.seconds == b.seconds && a.lastPlayed == b.lastPlayed
            && a.lastLevel == b.lastLevel && a.began == b.began
            && a.credits == b.credits && a.titleFinishes.map(\.level) == b.titleFinishes.map(\.level)
            && a.titleFinishes.map(\.date) == b.titleFinishes.map(\.date)
    }

    public var isEmpty: Bool { sessions == 0 && levels.isEmpty }

    public static func file(in gameData: URL, userDirectory: String) -> URL {
        gameData.appendingPathComponent(userDirectory).appendingPathComponent("progress.jsonl")
    }

    /// A journal that is not there is an empty one.
    public static func read(_ url: URL) -> GameProgress {
        guard let data = try? Data(contentsOf: url) else { return GameProgress() }
        return parse(String(decoding: data, as: UTF8.self))
    }

    private struct Event: Decodable {
        var t: Double
        var e: String
        var level: Int?
        var name: String?
        var how: String?
        var to: Int?
        var credits: Bool?
        var last_level: Int?
    }

    /// Reads the journal's lines. A line that is no event (a torn last line after a crash) is skipped.
    public static func parse(_ text: String) -> GameProgress {
        var progress = GameProgress()
        let decoder = JSONDecoder()
        var sessionStart: Double?
        var last: Double?
        var levelStart: (level: Int, t: Double)?

        func closeLevel(at t: Double) {
            if let open = levelStart {
                progress.levels[open.level, default: Level()].seconds += max(0, Int(t - open.t))
                levelStart = nil
            }
        }
        func closeSession() {
            if let start = sessionStart, let end = last {
                closeLevel(at: end)
                progress.seconds += max(0, Int(end - start))
            }
            sessionStart = nil
        }

        for line in text.split(whereSeparator: \.isNewline) {
            guard let event = try? decoder.decode(Event.self, from: Data(line.utf8)) else { continue }
            let date = Date(timeIntervalSince1970: event.t)
            progress.began = progress.began ?? date
            switch event.e {
            case "session":
                closeSession()   // the run before ended without a word
                sessionStart = event.t
                progress.sessions += 1
                if let level = event.last_level, level > 0 { progress.lastLevel = level }
            case "level":
                guard let index = event.level else { continue }
                if sessionStart == nil {   // a journal that begins in the middle
                    sessionStart = event.t
                    progress.sessions += 1
                }
                closeLevel(at: event.t)
                levelStart = (index, event.t)
                var level = progress.levels[index, default: Level()]
                level.visits += 1
                if event.how == "new" { level.newGames += 1 }
                if level.firstVisit == nil {
                    level.firstVisit = date
                    level.firstByLoad = event.how == "load"
                }
                level.lastVisit = date
                if let name = event.name { level.name = EngineText.decoded(name) }
                progress.levels[index] = level
            case "left":
                guard let index = event.level else { continue }
                closeLevel(at: event.t)
                if event.how == "finished", event.to != index {
                    var level = progress.levels[index, default: Level()]
                    if (event.to ?? 0) == 0 {
                        level.finishesToTitle += 1
                        progress.titleFinishes.append((index, date))
                    } else {
                        level.finishes += 1
                        level.ledTo.insert(event.to ?? 0)
                    }
                    level.lastFinish = date
                    progress.levels[index] = level
                    if event.credits == true { progress.credits = date }
                }
            case "quit":
                last = event.t
                closeSession()
                progress.lastPlayed = date
                continue
            default:
                continue
            }
            last = event.t
            progress.lastPlayed = date
        }
        closeSession()
        return progress
    }

    /// The levels a finish to the title ends the game in: by its map, or - without one, or where every level
    /// leads on to another - the last of its script.
    public func ends(levels: [EngineInfo.Level]?, map: LevelMap?) -> Set<Int> {
        let playable = (levels ?? []).filter { $0.file != nil && $0.present }.map(\.index)
        if let found = map?.ends(levels: playable, progress: self), !found.isEmpty { return found }
        return Set([lastLevel ?? playable.last].compactMap { $0 })
    }

    /// When the game was played to its end, as far as the journal can tell: the credits rolled, or
    /// a level finish in one of the levels it can end in led to the title. (A finish to the title in
    /// another level is no end: some games send Lara there for a fall.)
    public func gameEnded(in ends: Set<Int>) -> Date? {
        let atEnd = titleFinishes.filter { ends.contains($0.level) }.map(\.date).max()
        return [credits, atEnd].compactMap { $0 }.max()
    }

    /// The last finish that led to the title, an end or not.
    public var lastTitleFinish: Date? { titleFinishes.map(\.date).max() }
}

/// One level of a game as the info pane shows it.
public struct LevelRow: Equatable, Identifiable {
    public enum State: Equatable {
        /// The journal saw it finished.
        case completed
        /// No journal entry, but it lies behind the player: by the ways through the game (`LevelMap`) from
        /// where they have been, or because they marked the whole game as completed.
        case passed
        /// The same by the script's numbers alone, for a game whose map could not be read: an estimate.
        case guessed
        /// Begun (a visit or a save in it), not finished as far as anything tells.
        case reached
        case notReached
    }

    public var index: Int
    public var name: String
    /// Its level file is in the game's folder.
    public var present: Bool
    public var state: State
    /// How many of the game's savegames were made in it.
    public var saves: Int
    /// Time spent in it by the journal, in seconds (0 = not known).
    public var seconds: Int
    /// The player had been in it before the journal began: `seconds` is not all of their time in it.
    public var playedBefore = false

    public var id: Int { index }

    /// The levels of a game with what the journal and the savegames say about each.
    /// - `map`: which level leads to which; without it the script's numbers must do for the order of play.
    /// - `completed`: the player's own mark on the whole game.
    public static func rows(levels: [EngineInfo.Level], map: LevelMap? = nil, progress: GameProgress, saves: [SaveGame],
                            completed: Bool) -> [LevelRow] {
        let playable = levels.filter { $0.file != nil }
        var rows = playable.map { level -> LevelRow in
            let name = EngineText.decoded(level.name)
            return LevelRow(index: level.index, name: name, present: level.present, state: .notReached,
                            saves: saves.filter { EngineText.sameName($0.name, name) }.count,
                            seconds: progress.levels[level.index]?.seconds ?? 0)
        }
        // A name that two levels share says nothing about which of them a save is from: the save
        // counts for the first of them only.
        var seen: [String] = []
        for i in rows.indices {
            let key = rows[i].name.lowercased().trimmingCharacters(in: .whitespaces)
            if seen.contains(key) { rows[i].saves = 0 } else { seen.append(key) }
        }

        let ends = progress.ends(levels: levels, map: map)
        let endedIn = Set(progress.titleFinishes.filter { ends.contains($0.level) || $0.date == progress.credits }.map(\.level))
        for i in rows.indices {
            let journal = progress.levels[rows[i].index]
            let finishedHere = (journal?.finishes ?? 0) > 0 || endedIn.contains(rows[i].index)
            if finishedHere {
                rows[i].state = .completed
            } else if (journal?.visits ?? 0) > 0 || rows[i].saves > 0 {
                rows[i].state = .reached
            }
        }
        for i in rows.indices { rows[i].playedBefore = progress.levels[rows[i].index]?.firstByLoad ?? false }

        if let map {
            let ways = LevelWays(map: map, levels: rows.filter(\.present).map(\.index), progress: progress)
            let behind = ways.behind(Set(rows.filter { $0.state != .notReached }.map(\.index)))
            for i in rows.indices where rows[i].state != .completed && behind.contains(rows[i].index) { rows[i].state = .passed }
            // A level first seen by the journal after one that only it leads to: the player had been through it.
            for i in rows.indices {
                guard let first = progress.levels[rows[i].index]?.firstVisit else { continue }
                let before = Set(progress.levels.filter { ($0.value.firstVisit ?? first) < first }.keys)
                if !before.isEmpty, !ways.beyond(rows[i].index, of: before).isEmpty { rows[i].playedBefore = true }
            }
        } else if let furthest = rows.lastIndex(where: { $0.state != .notReached }) {
            for i in rows.indices where i < furthest && rows[i].present && rows[i].state != .completed { rows[i].state = .guessed }
        }
        if completed {
            for i in rows.indices where rows[i].present && rows[i].state != .completed { rows[i].state = .passed }
        }
        return rows
    }
}

public extension Array where Element == LevelRow {
    /// The levels that count: one without a level file cannot be played.
    private var counted: [LevelRow] { filter { $0.present || $0.state != .notReached } }
    private var done: Int { counted.filter { [.completed, .passed, .guessed].contains($0.state) }.count }
    private var begun: Int { counted.filter { $0.state == .reached }.count }

    /// The share of the levels that lie behind the player, 0 to 1: a level finished or passed counts
    /// whole, a level begun counts half (nothing tells how far into it the player is).
    var share: Double {
        counted.isEmpty ? 0 : (Double(done) + 0.5 * Double(begun)) / Double(counted.count)
    }

    /// "3 of 7 levels", for the sign in the game list.
    var shortSummary: String {
        "\(done) of \(counted.count == 1 ? "1 level" : "\(counted.count) levels") behind you" + (begun > 0 ? ", \(begun) begun" : "")
    }

    /// "5 of 7 levels completed", "About 5 of 7 levels completed", "7 levels".
    var summary: String {
        let levels = counted.count == 1 ? "1 level" : "\(counted.count) levels"
        if counted.isEmpty { return "No levels" }
        if done == 0 { return levels + (begun > 0 ? ", none completed yet" : "") }
        return (contains { $0.state == .guessed } ? "About " : "") + "\(done) of \(levels) completed"
    }
}
