import XCTest
@testable import T4PCore

/// The hints of real levels as text, for reading beside a walkthrough: `T4P_FACTS_FOLDER=<folder>` holds
/// what tools/by_log/s1294/facts_all.py wrote; `T4P_HINTS_OUT=<folder>` gets one text per answer and a tally.
final class LevelHintsDumpTests: XCTestCase {
    func testDump() throws {
        let environment = ProcessInfo.processInfo.environment
        guard let from = environment["T4P_FACTS_FOLDER"], let to = environment["T4P_HINTS_OUT"] else { throw XCTSkip("no facts folder named") }
        let files = FileManager.default
        var tally = ""
        var total = (doors: 0, explained: 0, secrets: 0, found: 0)
        for game in try files.contentsOfDirectory(atPath: from).sorted() {
            let folder = URL(fileURLWithPath: from).appendingPathComponent(game)
            let answers = try files.contentsOfDirectory(atPath: folder.path).filter { $0.hasPrefix("level") || $0.hasPrefix("save") }
            var sum = (doors: 0, explained: 0, secrets: 0)
            for file in answers.sorted() {
                let facts = try JSONDecoder().decode(LevelFacts.self, from: Data(contentsOf: folder.appendingPathComponent(file)))
                let hints = LevelHints(facts)
                try files.createDirectory(atPath: to + "/" + game, withIntermediateDirectories: true)
                try text(hints).write(toFile: to + "/" + game + "/" + file.replacingOccurrences(of: ".json", with: ".txt"), atomically: true, encoding: .utf8)
                if file.hasPrefix("level") {
                    sum.doors += hints.doors.count
                    sum.explained += hints.doors.filter(\.isExplained).count
                    sum.secrets += hints.secrets.count
                } else {
                    total.found += hints.secrets.filter { $0.found == true }.count
                }
            }
            total.doors += sum.doors
            total.explained += sum.explained
            total.secrets += sum.secrets
            tally += "\(game)\tdoors \(sum.doors)\texplained \(sum.explained)\tsecrets \(sum.secrets)\n"
        }
        tally += "all\tdoors \(total.doors)\texplained \(total.explained)\tsecrets \(total.secrets)\tfound in savegames \(total.found)\n"
        try tally.write(toFile: to + "/tally.txt", atomically: true, encoding: .utf8)
    }

    /// The proof against play: a door of the player's savegame that differs from the level as built was opened by
    /// something - and if the hints name the one thing that does it, that thing must show it.
    func testAgainstSavegames() throws {
        guard let from = ProcessInfo.processInfo.environment["T4P_FACTS_FOLDER"] else { throw XCTSkip("no facts folder named") }
        var agree: [String: Int] = [:], against: [String: Int] = [:], lines: [String] = []
        for game in try FileManager.default.contentsOfDirectory(atPath: from).sorted() {
            let folder = from + "/" + game
            func facts(_ name: String) -> LevelFacts? {
                (try? Data(contentsOf: URL(fileURLWithPath: folder + "/" + name))).flatMap { try? JSONDecoder().decode(LevelFacts.self, from: $0) }
            }
            for file in try FileManager.default.contentsOfDirectory(atPath: folder).sorted() where file.hasPrefix("save") {
                guard let now = facts(file), let built = facts("level\(now.level).json") else { continue }
                let hints = LevelHints(now), before = LevelHints(built)
                let items = Dictionary(uniqueKeysWithValues: now.items.map { ($0.index, $0) }), first = Dictionary(uniqueKeysWithValues: built.items.map { ($0.index, $0) })
                for door in hints.doors {
                    guard door.openers.count == 1, let cause = door.openers.first, let item = cause.item, cause.seconds == 0,
                          let was = before.doors.first(where: { $0.id == door.id }), !was.isOpen, let a = items[item], let b = first[item] else { continue }
                    let kind: String, done: Bool
                    switch cause.kind {
                    case .lever: (kind, done) = ("lever", a.state != b.state)
                    case .lock:
                        // Told by the key, not by the door: a level's only key of this kind must have been picked up.
                        let keys = now.items.filter { $0.kind == .quest && $0.slot == cause.fits }
                        guard keys.count == 1, door.isOpen || !keys[0].taken else { continue }
                        (kind, done) = ("lock", keys[0].taken)
                    case .pickup: (kind, done) = ("pickup", a.taken)
                    case .enemyKilled: (kind, done) = ("enemy", cause.done)
                    case .target: (kind, done) = ("target", cause.done)
                    default: continue
                    }
                    if done == door.isOpen {
                        agree[kind + (done ? " done, open" : " not done, shut"), default: 0] += 1
                    } else {
                        against[kind + (done ? " done, SHUT" : " not done, OPEN"), default: 0] += 1
                        lines.append("\(game) \(file) level \(now.level) door \(door.id) open \(door.isOpen) \(kind) \(item) state \(b.state)->\(a.state) status \(b.status)->\(a.status) kind \(a.kind) door flags \(String(door.id == item ? 0 : (items[door.id]?.flags ?? 0), radix: 16))")
                    }
                }
            }
        }
        print("AGREE \(agree.sorted { $0.key < $1.key })\nAGAINST \(against.sorted { $0.key < $1.key })")
        for line in lines { print("AGAINST: " + line) }
    }

    private func text(_ hints: LevelHints) -> String {
        let facts = hints.facts
        guard let here = facts.lara else { return "no Lara\n" }
        var out = "\(facts.name) | slot \(facts.slot) | known \(facts.known) here \(facts.here) | Lara room \(here.room) \(here.x) \(here.y) \(here.z)\n"
        out += "bag: " + facts.bag.map { "\($0.name) x\($0.count)" }.joined(separator: ", ") + "\n"
        for door in hints.doors {
            out += "\(door.isTrapdoor ? "TRAPDOOR" : "DOOR") \(door.id) room \(door.place.room) \(door.isOpen ? "OPEN" : "shut")\(door.needsCrowbar ? " crowbar" : "")\(door.needsSeveral ? " needs all" : "") - \(HintText.way(from: here, to: door.place, by: facts.compass))\n"
            for turn in HintText.turns(for: door, in: hints) {
                out += "    \(turn.ask) \(turn.answer.replacingOccurrences(of: "\n", with: "\n        "))\n"
            }
        }
        for secret in hints.secrets { out += "SECRET \(secret.id) found \(secret.found.map(String.init) ?? "?") - \(secret.place.map { HintText.way(from: here, to: $0, by: facts.compass) } ?? "?")\n" }
        for thing in hints.pickups { out += "\(thing.isQuest ? "QUEST" : "supply") \(thing.name)\(thing.carried ? " (carried)" : "") - \(HintText.way(from: here, to: thing.place, by: facts.compass))\n" }
        out += "taken \(hints.pickupsTaken), to come \(hints.pickupsToCome)\n"
        return out
    }
}

/// Real walkthrough pages against the games' level names: `T4P_WALK_FOLDER` holds <id>.htm.
final class WalkthroughDumpTests: XCTestCase {
    func testSections() throws {
        let environment = ProcessInfo.processInfo.environment
        guard let facts = environment["T4P_FACTS_FOLDER"], let walks = environment["T4P_WALK_FOLDER"] else { throw XCTSkip("no folder named") }
        struct Info: Decodable { var title: String; var trle: Int?; var levels: [EngineInfo.Level] }
        var out = ""
        for game in try FileManager.default.contentsOfDirectory(atPath: facts).sorted() {
            let info = try JSONDecoder().decode(Info.self, from: Data(contentsOf: URL(fileURLWithPath: facts + "/" + game + "/info.json")))
            guard let id = info.trle, let data = try? Data(contentsOf: URL(fileURLWithPath: "\(walks)/\(id).htm")) else { continue }
            let walk = Walkthrough(html: data)
            let levels = info.levels.filter(\.present).map { (index: $0.index, name: EngineText.decoded($0.name)) }
            let sections = walk.sections(levels: levels)
            let found = Set(sections.map(\.level))
            out += "\(info.title) | by \(walk.author ?? "?") | \(walk.paragraphs.count) paragraphs, \(walk.paragraphs.filter(\.isHeading).count) headings | levels \(levels.count) found \(levels.filter { found.contains($0.index) }.count)\n"
            for section in sections {
                let size = walk.paragraphs[section.paragraphs].reduce(0) { $0 + $1.text.count }
                out += "   \(section.level) \(section.title) : \(size) chars <\(walk.paragraphs[section.paragraphs.lowerBound].text.prefix(70))>\n"
            }
            // Where the window would open for each savegame, in the order they were made.
            let folder = facts + "/" + game
            var saves: [(slot: Int, line: String)] = []
            for file in try FileManager.default.contentsOfDirectory(atPath: folder) where file.hasPrefix("save") {
                let hints = LevelHints(try JSONDecoder().decode(LevelFacts.self, from: Data(contentsOf: URL(fileURLWithPath: folder + "/" + file))))
                let taken = hints.questTaken
                guard let section = sections.first(where: { $0.level == hints.facts.level }) else {
                    saves.append((hints.facts.slot, "no section for level \(hints.facts.level) \(hints.facts.name)"))
                    continue
                }
                let latest = walk.latest(of: taken, in: section.paragraphs)
                saves.append((hints.facts.slot, "\(hints.facts.name): " + (latest.map { "paragraph \($0.paragraph - section.paragraphs.lowerBound) of \(section.paragraphs.count), “\($0.name)”" } ?? "no landmark among \(Set(taken).count)")))
            }
            for save in saves.sorted(by: { $0.slot < $1.slot }) { out += "   save \(save.slot) \(save.line)\n" }
            for level in levels where !found.contains(level.index) { out += "   -- missing \(level.index) \(level.name)\n" }
        }
        print(out)
    }
}
