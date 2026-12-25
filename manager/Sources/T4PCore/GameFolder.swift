import Foundation

/// A folder the engine can be started on: the one that holds `script.dat`.
///
/// Many releases keep the game in an `Engine/` subfolder beside a small launcher, so a folder
/// without a script is looked into once (the rule of `run_trle.sh`). Names are compared without
/// regard to case: the files come from Windows.
public struct GameFolder: Equatable, Sendable {
    /// The folder with `script.dat` - what the engine gets as `PATH=`.
    public let root: URL
    /// Whether `game_mod_config.json` lies beside the script. The engine refuses to start without it.
    public let hasManifest: Bool

    public static let manifestName = "game_mod_config.json"

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case notAFolder(String)
        case noScript(String)

        public var description: String {
            switch self {
            case .notAFolder(let path):
                return "\(path) is not a folder."
            case .noScript(let path):
                return "\(path) holds no SCRIPT.DAT, and neither does an Engine folder inside it - it is not a level folder."
            }
        }
    }

    /// The name in `folder` that equals `name` without regard to case, if any.
    public static func entry(named name: String, in folder: URL) -> URL? {
        let wanted = name.lowercased()
        guard let names = try? FileManager.default.contentsOfDirectory(atPath: folder.path) else { return nil }
        guard let found = names.first(where: { $0.lowercased() == wanted }) else { return nil }
        return folder.appendingPathComponent(found)
    }

    public static func isFolder(_ url: URL) -> Bool {
        var directory: ObjCBool = false
        return FileManager.default.fileExists(atPath: url.path, isDirectory: &directory) && directory.boolValue
    }

    /// The game in `url`: the folder itself, or its `Engine/` subfolder.
    public static func resolve(_ url: URL) throws -> GameFolder {
        let folder = url.standardizedFileURL
        guard isFolder(folder) else { throw Problem.notAFolder(folder.path) }
        var root = folder
        if entry(named: "script.dat", in: root) == nil {
            guard let engine = entry(named: "engine", in: folder), isFolder(engine),
                  entry(named: "script.dat", in: engine) != nil else {
                throw Problem.noScript(folder.path)
            }
            root = engine
        }
        return GameFolder(root: root, hasManifest: entry(named: manifestName, in: root) != nil)
    }

    /// A name for lists and log files: the folder's own, or its parent's when the folder is `Engine`.
    public var displayName: String {
        let own = root.lastPathComponent
        if own.lowercased() == "engine" {
            return root.deletingLastPathComponent().lastPathComponent
        }
        return own
    }
}
