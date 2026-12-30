import Foundation

/// Which level leads to which (log 1358). The script's numbers are not the order of play: a game may put a
/// level it added late at the end of its script, or let the player choose the order of several. The levels'
/// own exits tell the way; `LevelRow.rows` works out from them what lies behind the player.
public struct LevelMap: Codable, Equatable, Sendable {
    /// The levels each level's exits name, as the game has them: a number that is no level of the game (99,
    /// 24 ...) leads to the title. A level that is not in here could not be read.
    public var exits: [Int: [Int]]

    public init(exits: [Int: [Int]]) { self.exits = exits }

    /// The exits of one level: its finish triggers, and the two flipeffects that end a level - TR4's own
    /// (4: on to the next number) and TRNG's (82: to a level after some seconds) - on the floor and in
    /// TriggerGroups. An exit made by a plugin's own code is not seen.
    public static func exits(of facts: LevelFacts) -> [Int] {
        var found: Set<Int> = []
        func flipeffect(_ number: Int, _ extra: Int?) {
            if number == 4 { found.insert(facts.level + 1) }
            if number == 82, let extra { found.insert(extra & 0xFF) }
        }
        for act in facts.triggers.flatMap(\.acts) {
            if act.what == 7 { found.insert(act.value) }
            if act.what == 9 { flipeffect(act.value, act.extra) }
        }
        for step in facts.groups.values.joined() where step.plugin == 0 && step.isFlipeffect {
            flipeffect(step.object, step.timer)
        }
        return found.sorted()
    }

    /// The levels a game can end in: those that lead to no other level (a finish there goes to the title). A
    /// finish to the title anywhere else is a fall that some games punish that way. Empty when every level
    /// leads on to another, as where the last one has a way back.
    public func ends(levels: [Int], progress: GameProgress) -> Set<Int> {
        let known = Set(levels)
        return Set(levels.filter { level in
            guard let ways = exits[level] else { return false }
            return Set(ways).union(progress.levels[level]?.ledTo ?? []).intersection(known).subtracting([level]).isEmpty
        })
    }

    /// Asks the engine for every level of a game, a few at a time: about half a second a level. Nil when it
    /// could read none.
    public static func read(_ game: GameFolder, levels: [EngineInfo.Level], install: EngineInstall, atOnce: Int = 3) -> LevelMap? {
        let wanted = levels.filter { $0.file != nil && $0.present }.map(\.index)
        let found = Found()
        let queue = OperationQueue()
        queue.maxConcurrentOperationCount = atOnce
        queue.qualityOfService = .utility
        for level in wanted {
            queue.addOperation {
                if let facts = try? LevelFacts.read(game, slot: nil, level: level, install: install) { found.keep(level, exits(of: facts)) }
            }
        }
        queue.waitUntilAllOperationsAreFinished()
        return found.exits.isEmpty ? nil : LevelMap(exits: found.exits)
    }

    private final class Found: @unchecked Sendable {
        private let lock = NSLock()
        private(set) var exits: [Int: [Int]] = [:]
        func keep(_ level: Int, _ list: [Int]) { lock.withLock { exits[level] = list } }
    }
}

/// The ways through a game: its map, the changes of level the journal saw, and where a new game begins.
struct LevelWays {
    private var next: [Int: Set<Int>] = [:]
    private let starts: Set<Int>
    private let fromStart: Set<Int>

    init(map: LevelMap, levels: [Int], progress: GameProgress) {
        let known = Set(levels)
        for level in levels {
            let seen = progress.levels[level]?.ledTo ?? []
            next[level] = Set(map.exits[level] ?? []).union(seen).intersection(known).subtracting([level])
        }
        starts = Set(levels.prefix(1)).union(levels.filter { (progress.levels[$0]?.newGames ?? 0) > 0 })
        var reached = Self.reach(starts, next)
        // A level without any exit ends by means the map does not see (a plugin's code). Those go on to the
        // next number - taken for true only where nothing else leads to that level.
        for (level, following) in zip(levels, levels.dropFirst())
        where (map.exits[level] ?? []).isEmpty && next[level, default: []].isEmpty && !reached.contains(following) {
            next[level] = [following]
            reached = Self.reach(starts, next)
        }
        fromStart = reached
    }

    private static func reach(_ from: Set<Int>, _ next: [Int: Set<Int>], without: Int? = nil) -> Set<Int> {
        var seen = from.filter { $0 != without }, open = Array(seen)
        while let level = open.popLast() {
            for other in next[level] ?? [] where other != without && seen.insert(other).inserted { open.append(other) }
        }
        return seen
    }

    /// The levels, of those given, that cannot be reached from the game's start without going through `level`.
    func beyond(_ level: Int, of others: Set<Int>) -> Set<Int> {
        let around = Self.reach(starts, next, without: level)
        return others.filter { $0 != level && fromStart.contains($0) && !around.contains($0) }
    }

    /// The levels that lie behind a player who was in `visited`: every way there leads through them, or they
    /// lie before one of those levels and no way leads back to them.
    func behind(_ visited: Set<Int>) -> Set<Int> {
        var found: Set<Int> = []
        for level in fromStart where !beyond(level, of: visited).isEmpty { found.insert(level) }
        let here = visited.filter(fromStart.contains)
        let ahead = Dictionary(uniqueKeysWithValues: here.map { ($0, Self.reach([$0], next)) })
        for level in fromStart where !found.contains(level) {
            let leadsTo = Self.reach([level], next)
            if here.contains(where: { leadsTo.contains($0) && !(ahead[$0]?.contains(level) ?? true) }) { found.insert(level) }
        }
        return found
    }
}
