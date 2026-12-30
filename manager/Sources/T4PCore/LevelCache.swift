import Foundation

/// The levels of each game as the engine last read them, kept in `levels.json` beside the library so that
/// the game list can show how far each game is without starting the engine thirty times at every start.
/// An entry holds the date of the game's `script.dat`: a script that changed is read again.
/// Nothing here is the player's: the file can be deleted, and it is made again.
public struct LevelCache: Codable, Equatable {
    public struct Item: Codable, Equatable {
        public var stamp: Date
        public var levels: [EngineInfo.Level]
        /// `EngineInfo.codePage`.
        public var codePage: Int?
        /// Which level leads to which; nil until it was asked for (`keepMap`).
        public var map: LevelMap?

        public init(stamp: Date, levels: [EngineInfo.Level], codePage: Int? = nil, map: LevelMap? = nil) {
            self.stamp = stamp
            self.levels = levels
            self.codePage = codePage
            self.map = map
        }
    }

    /// By the game folder's path.
    public var games: [String: Item] = [:]

    public init() {}

    public static func file(in root: DataRoot) -> URL { root.url.appendingPathComponent("levels.json") }

    public static func read(root: DataRoot) -> LevelCache {
        guard let data = try? Data(contentsOf: file(in: root)) else { return LevelCache() }
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        return (try? decoder.decode(LevelCache.self, from: data)) ?? LevelCache()
    }

    public func write(root: DataRoot) {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.sortedKeys, .withoutEscapingSlashes]
        encoder.dateEncodingStrategy = .iso8601
        guard let data = try? encoder.encode(self) else { return }
        try? FileManager.default.createDirectory(at: root.url, withIntermediateDirectories: true)
        try? data.write(to: Self.file(in: root), options: .atomic)
    }

    /// The date of the game's script, to the second; nil when there is none.
    public static func stamp(of folder: GameFolder) -> Date? {
        guard let script = GameFolder.entry(named: "script.dat", in: folder.root),
              let date = (try? FileManager.default.attributesOfItem(atPath: script.path))?[.modificationDate] as? Date else { return nil }
        return date.wholeSeconds
    }

    /// The levels kept for this folder, when its script is still the one they were read from.
    public func levels(of folder: GameFolder) -> [EngineInfo.Level]? {
        guard let item = games[folder.root.path], item.stamp == Self.stamp(of: folder) else { return nil }
        return item.levels
    }

    /// The code page of the game's texts, 1252 unless the engine named another.
    public func codePage(of folder: GameFolder) -> Int { games[folder.root.path]?.codePage ?? 1252 }

    /// True when the cache changed.
    public mutating func keep(_ levels: [EngineInfo.Level], codePage: Int? = nil, of folder: GameFolder) -> Bool {
        guard let stamp = Self.stamp(of: folder) else { return false }
        var item = Item(stamp: stamp, levels: levels, codePage: codePage)
        if let old = games[folder.root.path], old.stamp == stamp, old.levels == levels { item.map = old.map }
        if games[folder.root.path] == item { return false }
        games[folder.root.path] = item
        return true
    }

    /// The map kept with those levels.
    public func map(of folder: GameFolder) -> LevelMap? {
        guard let item = games[folder.root.path], item.stamp == Self.stamp(of: folder) else { return nil }
        return item.map
    }

    /// Keeps the map of a game whose levels are known. True when the cache changed.
    public mutating func keepMap(_ map: LevelMap, of folder: GameFolder) -> Bool {
        guard levels(of: folder) != nil, games[folder.root.path]?.map != map else { return false }
        games[folder.root.path]?.map = map
        return true
    }
}
