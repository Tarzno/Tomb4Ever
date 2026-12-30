import Foundation

/// One game the player has added: where it is, and what only the manager knows about it.
/// Everything else (authors, the save folder, the saves) is read from the game's own files each
/// time, so the library never disagrees with them.
public struct LibraryEntry: Codable, Identifiable, Equatable {
    public var id: UUID
    /// The folder with `script.dat`.
    public var path: String
    /// The title as last read from the manifest - shown while the folder is away (an external disk).
    public var title: String
    public var added: Date
    /// When the manager last started the game.
    public var lastPlayed: Date?
    /// The player's own mark.
    public var completed: Bool
    /// The folder the manager itself put into the games folder for this game (a copy, a moved
    /// folder, an unpacked archive) - what "move the game to the Trash" means. Nil for a game that
    /// was added where it lies: the manager never removes a folder it did not bring.
    public var managedFolder: String?
    /// The game's page on trle.net, once the player has confirmed which one it is.
    public var trle: TRLELevel?
    /// The moment of the game's end in the engine's journal that the "completed" mark was last set
    /// from. A later end sets the mark again; the same one does not, so the player can take a mark
    /// off that the journal gave (taking it off sets this to the last finish that led to the title).
    public var completionSeen: Date?

    public init(id: UUID = UUID(), path: String, title: String, added: Date = Date(),
                lastPlayed: Date? = nil, completed: Bool = false, managedFolder: String? = nil,
                trle: TRLELevel? = nil, completionSeen: Date? = nil) {
        self.id = id
        self.path = path
        self.title = title
        self.added = added.wholeSeconds
        self.lastPlayed = lastPlayed?.wholeSeconds
        self.completed = completed
        self.managedFolder = managedFolder
        self.trle = trle
        self.completionSeen = completionSeen?.wholeSeconds
    }
}

public extension Date {
    /// The date as `library.json` keeps it: to the second.
    var wholeSeconds: Date { Date(timeIntervalSince1970: timeIntervalSince1970.rounded(.down)) }
}

public enum GameStatus: String, Equatable {
    /// The folder is not there (moved, deleted, a disk not connected).
    case missing
    /// No `game_mod_config.json`: the engine cannot start it yet.
    case noManifest
    case notStarted
    case inProgress
    case completed

    public var label: String {
        switch self {
        case .missing: return "Folder missing"
        case .noManifest: return "No manifest"
        case .notStarted: return "Not started"
        case .inProgress: return "In progress"
        case .completed: return "Completed"
        }
    }
}

/// A library entry together with what its folder and its saves say right now.
public struct LibraryGame: Identifiable, Equatable {
    public var entry: LibraryEntry
    public var folder: GameFolder?
    public var manifest: GameManifest?
    public var saves: [SaveGame]
    /// The engine's journal of the game (empty for a game not played since the journal exists).
    public var progress = GameProgress()
    /// The game's levels as the engine last read them (`LevelCache`); nil until it has.
    public var levels: [EngineInfo.Level]?
    /// Which of them leads to which (`LevelCache`); nil until it was read (`AppModel.wantsMap`).
    public var map: LevelMap?

    /// Reads the names in the savegames' headers again in the game's own code page.
    public mutating func readSaveNames(codePage: Int) {
        guard codePage != 1252 else { return }
        saves = saves.map { SaveGame.read($0.url, codePage: codePage) ?? $0 }
    }

    public var id: UUID { entry.id }

    public var title: String {
        if let name = manifest?.name, !name.isEmpty { return name }
        if let folder { return folder.displayName }
        return entry.title
    }

    public var authors: String { manifest?.authors ?? "" }

    public var canPlay: Bool { folder?.hasManifest == true && manifest != nil }

    public var status: GameStatus {
        guard let folder else { return .missing }
        guard folder.hasManifest, manifest != nil else { return .noManifest }
        if entry.completed { return .completed }
        return saves.isEmpty && entry.lastPlayed == nil && progress.isEmpty ? .notStarted : .inProgress
    }

    /// The levels with what the journal and the savegames say about each; nil while the levels are not known.
    public var levelRows: [LevelRow]? {
        levels.map { LevelRow.rows(levels: $0, map: map, progress: progress, saves: saves, completed: entry.completed) }
    }

    /// When the game was played to its end, by its journal.
    public var ended: Date? { progress.gameEnded(in: progress.ends(levels: levels, map: map)) }

    /// How much of the game lies behind the player, 0 to 1: the share of its levels that were finished or
    /// passed. It counts what was ever reached - the journal forgets nothing, and every savegame counts,
    /// not only the newest - so playing an early level again takes nothing away. Nil while the levels are
    /// not known.
    public var share: Double? { levelRows.flatMap { $0.isEmpty ? nil : $0.share } }

    /// The last time anything happened to the game: its newest save, its last start, the journal's last line.
    public var lastActivity: Date? {
        [entry.lastPlayed, saves.map(\.modified).max(), progress.lastPlayed].compactMap { $0 }.max()
    }

    /// When its newest savegame was written.
    public var newestSave: Date? { saves.map(\.modified).max() }

    /// The longest play time any of its saves carries.
    public var played: Int? { saves.map(\.played).max() }
}

public final class Library {
    public let root: DataRoot
    public private(set) var entries: [LibraryEntry] = []
    /// Set when `library.json` could not be read and was put aside under this name.
    public private(set) var setAside: URL?

    private struct File: Codable {
        var version = 1
        var games: [LibraryEntry]
    }

    private static func encoder() -> JSONEncoder {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.prettyPrinted, .sortedKeys, .withoutEscapingSlashes]
        encoder.dateEncodingStrategy = .iso8601
        return encoder
    }

    private static func decoder() -> JSONDecoder {
        let decoder = JSONDecoder()
        decoder.dateDecodingStrategy = .iso8601
        return decoder
    }

    /// Reads `library.json`. No file is an empty library. A file that cannot be read is never
    /// written over: it is renamed to `library.unreadable-<time>.json` and the library starts empty.
    public init(root: DataRoot = DataRoot()) {
        self.root = root
        let file = root.libraryFile
        guard FileManager.default.fileExists(atPath: file.path) else { return }
        if let data = try? Data(contentsOf: file), let read = try? Self.decoder().decode(File.self, from: data) {
            entries = read.games
        } else {
            let stamp = Int(Date().timeIntervalSince1970)
            let aside = root.url.appendingPathComponent("library.unreadable-\(stamp).json")
            if (try? FileManager.default.moveItem(at: file, to: aside)) != nil {
                setAside = aside
            }
        }
    }

    public func save() throws {
        try FileManager.default.createDirectory(at: root.url, withIntermediateDirectories: true)
        let data = try Self.encoder().encode(File(games: entries))
        try data.write(to: root.libraryFile, options: .atomic)
    }

    private static func key(_ path: String) -> String {
        URL(fileURLWithPath: path).resolvingSymlinksInPath().path.lowercased()
    }

    public func contains(_ folder: GameFolder) -> Bool {
        let wanted = Self.key(folder.root.path)
        return entries.contains { Self.key($0.path) == wanted }
    }

    /// The entry for this folder, if the library has one.
    public func entry(for folder: GameFolder) -> LibraryEntry? {
        let wanted = Self.key(folder.root.path)
        return entries.first { Self.key($0.path) == wanted }
    }

    /// Adds a game where it lies. False when it is in the library already.
    @discardableResult
    public func add(_ folder: GameFolder, managedFolder: String? = nil, now: Date = Date()) -> Bool {
        guard !contains(folder) else { return false }
        let name = GameManifest.read(for: folder)?.name ?? ""
        entries.append(LibraryEntry(path: folder.root.path, title: name.isEmpty ? folder.displayName : name, added: now,
                                    managedFolder: managedFolder))
        return true
    }

    /// Takes games out of the library. Their folders and saves are not touched.
    public func remove(_ ids: Set<UUID>) {
        entries.removeAll { ids.contains($0.id) }
    }

    public func update(_ id: UUID, _ change: (inout LibraryEntry) -> Void) {
        guard let index = entries.firstIndex(where: { $0.id == id }) else { return }
        change(&entries[index])
    }

    /// The entry with what its folder, manifest and save folder say now.
    public func describe(_ entry: LibraryEntry) -> LibraryGame {
        let folder = try? GameFolder.resolve(URL(fileURLWithPath: entry.path))
        let manifest = folder.flatMap { GameManifest.read(for: $0) }
        let saves = manifest.map { SaveGame.list(in: root.savesFolder(userDirectory: $0.userDirectory)) } ?? []
        let progress = manifest.map { GameProgress.read(GameProgress.file(in: root.gameData, userDirectory: $0.userDirectory)) }
        return LibraryGame(entry: entry, folder: folder, manifest: manifest, saves: saves, progress: progress ?? GameProgress())
    }

    public func games() -> [LibraryGame] {
        entries.map(describe)
    }

    /// Every game under `folder`: each folder that holds a `script.dat`, however deep (to
    /// `maxDepth`), without looking further inside a game. Hidden folders, application bundles
    /// and symbolic links below the start are skipped.
    public static func scan(_ folder: URL, maxDepth: Int = 6) -> [GameFolder] {
        var found: [GameFolder] = []
        func visit(_ directory: URL, depth: Int) {
            if GameFolder.entry(named: "script.dat", in: directory) != nil {
                found.append(GameFolder(root: directory,
                                        hasManifest: GameFolder.entry(named: GameFolder.manifestName, in: directory) != nil))
                return
            }
            guard depth < maxDepth,
                  let children = try? FileManager.default.contentsOfDirectory(
                    at: directory, includingPropertiesForKeys: [.isDirectoryKey, .isSymbolicLinkKey, .isPackageKey],
                    options: [.skipsHiddenFiles]) else { return }
            for child in children.sorted(by: { $0.path < $1.path }) {
                guard let values = try? child.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey, .isPackageKey]),
                      values.isDirectory == true, values.isSymbolicLink != true, values.isPackage != true else { continue }
                visit(child, depth: depth + 1)
            }
        }
        visit(folder.standardizedFileURL, depth: 0)
        return found
    }
}
