import Foundation

/// Moving things to the Trash. The manager never deletes a game or a savegame: what goes can be
/// put back from the Trash. `T4P_TRASH_DIR` names a folder to move into instead, for tests - so
/// that a test does not fill the player's Trash.
public enum Trash {
    @discardableResult
    public static func move(_ url: URL, environment: [String: String] = ProcessInfo.processInfo.environment) throws -> URL? {
        if let path = environment["T4P_TRASH_DIR"], !path.isEmpty {
            let folder = URL(fileURLWithPath: path)
            try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
            var target = folder.appendingPathComponent(url.lastPathComponent)
            var number = 2
            while FileManager.default.fileExists(atPath: target.path) {
                target = folder.appendingPathComponent("\(url.lastPathComponent) \(number)")
                number += 1
            }
            try FileManager.default.moveItem(at: url, to: target)
            return target
        }
        var result: NSURL?
        try FileManager.default.trashItem(at: url, resultingItemURL: &result)
        return result as URL?
    }
}

/// What taking games out of the library can also take along.
public struct RemovalScope: Equatable {
    /// The folders the manager itself brought (`LibraryEntry.managedFolder`) that would go to the Trash.
    public var folders: [URL]
    /// The games' folders under `game_data/` (saves and screenshots) that would go to the Trash.
    public var dataFolders: [URL]
    public var saves: Int
    /// Games that were added where they lie: their folders stay, whatever is chosen.
    public var inPlace: Int
}

public extension Library {
    /// What removing these games could move to the Trash. A folder is left out when a game that
    /// stays in the library still uses it.
    func removalScope(_ ids: Set<UUID>) -> RemovalScope {
        let going = entries.filter { ids.contains($0.id) }
        let staying = entries.filter { !ids.contains($0.id) }
        var scope = RemovalScope(folders: [], dataFolders: [], saves: 0, inPlace: 0)

        for entry in going {
            guard let managed = entry.managedFolder, !managed.isEmpty else {
                scope.inPlace += 1
                continue
            }
            let folder = URL(fileURLWithPath: managed).standardizedFileURL
            let prefix = folder.path + "/"
            // The folder must still be what was brought (the game is in it), must not be a place
            // high up in the disk, and no game that stays may live in it.
            guard GameFolder.isFolder(folder), folder.pathComponents.count >= 4,
                  entry.path == folder.path || entry.path.hasPrefix(prefix),
                  !staying.contains(where: { $0.path == folder.path || $0.path.hasPrefix(prefix) }) else { continue }
            if !scope.folders.contains(folder) { scope.folders.append(folder) }
        }

        let stayingUsers = Set(staying.compactMap { describe($0).manifest?.userDirectory.lowercased() })
        for entry in going {
            let game = describe(entry)
            guard let directory = game.manifest?.userDirectory, !directory.isEmpty,
                  !directory.contains("/"), directory != ".", directory != "..",
                  !stayingUsers.contains(directory.lowercased()) else { continue }
            let folder = root.gameData.appendingPathComponent(directory)
            // Offered only when something is in it: the engine makes the (empty) folders at every start.
            guard GameFolder.isFolder(folder), !scope.dataFolders.contains(folder), Self.holdsAFile(folder) else { continue }
            scope.dataFolders.append(folder)
            scope.saves += game.saves.count
        }
        return scope
    }

    private static func holdsAFile(_ folder: URL) -> Bool {
        guard let walker = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: [.isRegularFileKey],
                                                          options: [.skipsHiddenFiles]) else { return false }
        for case let url as URL in walker {
            if (try? url.resourceValues(forKeys: [.isRegularFileKey]))?.isRegularFile == true { return true }
        }
        return false
    }

    /// Takes the games out of the library and moves what was chosen to the Trash. Returns what
    /// could not be moved; the games leave the library either way.
    func remove(_ ids: Set<UUID>, trashFolders: Bool, trashData: Bool,
                trash: (URL) throws -> Void = { try Trash.move($0) }) -> [String] {
        let scope = removalScope(ids)
        var problems: [String] = []
        // The saves first: their folder is found through the manifest in the game's folder.
        if trashData {
            for folder in scope.dataFolders {
                do { try trash(folder) } catch { problems.append("\(folder.path): \(error.localizedDescription)") }
            }
        }
        if trashFolders {
            for folder in scope.folders {
                do { try trash(folder) } catch { problems.append("\(folder.path): \(error.localizedDescription)") }
            }
        }
        remove(ids)
        return problems
    }
}
