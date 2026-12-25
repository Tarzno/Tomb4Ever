import Foundation

/// What a game's `game_mod_config.json` says about the game itself (its `global_info`).
/// The rest of the manifest is the engine's business.
public struct GameManifest: Equatable {
    public var name: String
    public var authors: String
    /// As written by the manifest's author, usually dd/mm/yyyy.
    public var releaseDate: String
    /// The folder under `game_data/` that holds this game's saves.
    public var userDirectory: String
    /// "1.3.0.7", or nil for a game without TRNG.
    public var trngVersion: String?

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case unreadable(String)
        case notAManifest(String)

        public var description: String {
            switch self {
            case .unreadable(let path): return "\(path) cannot be read."
            case .notAManifest(let path): return "\(path) is not a manifest the engine can use (no global_info with a game_user_dir_name)."
            }
        }
    }

    public static func read(_ url: URL) throws -> GameManifest {
        guard let data = try? Data(contentsOf: url) else { throw Problem.unreadable(url.path) }
        guard let top = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
              let info = top["global_info"] as? [String: Any],
              let userDirectory = info["game_user_dir_name"] as? String, !userDirectory.isEmpty else {
            throw Problem.notAManifest(url.path)
        }
        func number(_ key: String) -> Int { (info[key] as? NSNumber)?.intValue ?? 0 }
        let version = [number("trng_version_major"), number("trng_version_minor"),
                       number("trng_version_maintainence"), number("trng_version_build")]
        return GameManifest(
            name: (info["game_name"] as? String) ?? "",
            authors: (info["authors"] as? String) ?? "",
            releaseDate: (info["release_date"] as? String) ?? "",
            userDirectory: userDirectory,
            trngVersion: version.allSatisfy({ $0 == 0 }) ? nil : version.map(String.init).joined(separator: "."))
    }

    /// The manifest beside a game's script, if it is there and readable.
    public static func read(for game: GameFolder) -> GameManifest? {
        guard let url = GameFolder.entry(named: GameFolder.manifestName, in: game.root) else { return nil }
        return try? read(url)
    }
}
