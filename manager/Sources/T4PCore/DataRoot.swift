import Foundation

/// The folder that holds the player's data: `config.ini`, `game_data/<game>/saves/` (both the
/// engine's) and `library.json` (the manager's).
///
/// It is `~/Library/Application Support/Tomb4Ever/`, the folder the engine uses too (`Tomb4Plus/` until log 1327).
/// `T4P_DATA_ROOT` names another one for tests; a portable folder (see `EngineInstall`) given as
/// both `T4P_DATA_ROOT` and `T4P_ENGINE_CWD` is a complete data root of its own, away from the
/// player's saves.
public struct DataRoot: Equatable {
    public let url: URL

    public init(url: URL) {
        self.url = url.standardizedFileURL
    }

    public init(environment: [String: String] = ProcessInfo.processInfo.environment) {
        if let path = environment["T4P_DATA_ROOT"], !path.isEmpty {
            self.init(url: URL(fileURLWithPath: path))
        } else {
            self.init(url: FileManager.default.homeDirectoryForCurrentUser
                .appendingPathComponent("Library/Application Support/Tomb4Ever"))
        }
    }

    public var libraryFile: URL { url.appendingPathComponent("library.json") }

    /// Where games go that the manager copies, moves or unpacks: `games/` in the data folder, unless
    /// the player chose another folder (kept in the app's settings) or `T4P_GAMES_DIR` names one.
    public func gamesFolder(chosen: String? = nil,
                            environment: [String: String] = ProcessInfo.processInfo.environment) -> URL {
        if let path = environment["T4P_GAMES_DIR"], !path.isEmpty { return URL(fileURLWithPath: path).standardizedFileURL }
        if let chosen, !chosen.isEmpty { return URL(fileURLWithPath: chosen).standardizedFileURL }
        return url.appendingPathComponent("games")
    }
    /// The engine's settings file.
    public var configFile: URL { url.appendingPathComponent("config.ini") }

    /// Where the engine keeps every game's folder unless a setting says otherwise.
    public var defaultGameData: URL { url.appendingPathComponent("game_data") }

    /// `[paths] game_data` of `config.ini` as the engine reads it (`T4PGameDataRoot`): without
    /// spaces and slashes at its end, `~/` as the home folder. nil when it is not set.
    public var chosenGameData: String? {
        guard var chosen = (try? IniFile.load(configFile))?.value("paths", "game_data") else { return nil }
        while let last = chosen.last, last == " " || last == "\t" || last == "/" { chosen.removeLast() }
        if chosen.isEmpty { return nil }
        if chosen.hasPrefix("~/") { chosen = FileManager.default.homeDirectoryForCurrentUser.path + chosen.dropFirst(1) }
        return chosen
    }

    /// The folder of every game's own folder (`<game>/saves/`): `game_data/` here, or the one the
    /// player chose. Read from `config.ini` each time, because the engine does the same at every start.
    public var gameData: URL {
        guard let chosen = chosenGameData, chosen.hasPrefix("/") else { return defaultGameData }
        return URL(fileURLWithPath: chosen).standardizedFileURL
    }

    /// Why the engine will refuse to start a game with the savegame folder as it is set, or nil.
    /// (The engine never makes a folder that was chosen: a disk that is not connected must not
    /// turn into an empty save list.)
    public var gameDataProblem: String? {
        guard let chosen = chosenGameData else { return nil }
        if !chosen.hasPrefix("/") { return "The savegame folder in the settings (\(chosen)) is not a full path." }
        if !GameFolder.isFolder(URL(fileURLWithPath: chosen)) {
            return "The savegame folder \(chosen) does not exist. If it is on a disk that is not connected, connect the disk; otherwise choose the folder again in the settings."
        }
        return nil
    }

    /// `game_data/<game_user_dir_name>/saves/` - the folder may not exist before the first run.
    public func savesFolder(userDirectory: String) -> URL {
        gameData.appendingPathComponent(userDirectory).appendingPathComponent("saves")
    }
}
