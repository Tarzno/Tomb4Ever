import CryptoKit
import Foundation

/// Moving every game's savegames from one savegame folder to another, when the player chooses a
/// new one. Savegames are what a player cannot get back, so the move is a COPY that is CHECKED
/// file by file (SHA-1), and only then do the old folders go - to the Trash, not away.
public enum SaveRelocation {
    public struct Plan: Equatable, Sendable {
        public var from: URL
        public var to: URL
        /// The games' folders in `from` that hold at least one file.
        public var games: [String]
        /// Those that `to` has a folder for as well, with files in it: nothing is merged.
        public var conflicts: [String]
        public var files: Int
        /// Why the two folders cannot be used together at all, or nil.
        public var problem: String?

        public var nothingToMove: Bool { games.isEmpty }
        public var canMove: Bool { problem == nil && conflicts.isEmpty && !games.isEmpty }
    }

    public enum Failure: Error, CustomStringConvertible {
        case copy(String, String)
        case differs(String)
        case trash(String, String)

        public var description: String {
            switch self {
            case .copy(let file, let why): return "\(file) could not be copied (\(why)). Nothing was changed: the savegames are where they were."
            case .differs(let file): return "The copy of \(file) is not the same as the original. Nothing was changed: the savegames are where they were."
            case .trash(let folder, let why): return "The savegames were copied and checked, but the old folder \(folder) could not be moved to the Trash (\(why)). It is still there; the new folder is in use."
            }
        }
    }

    static func files(in folder: URL) -> [String] {
        guard let walker = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: [.isRegularFileKey], options: []) else { return [] }
        let base = folder.standardizedFileURL.path + "/"
        var found: [String] = []
        for case let url as URL in walker {
            guard (try? url.resourceValues(forKeys: [.isRegularFileKey]))?.isRegularFile == true else { continue }
            let path = url.standardizedFileURL.path
            // .DS_Store is the Finder's, not a savegame; it does not make a folder "hold files".
            if path.hasPrefix(base), url.lastPathComponent != ".DS_Store" { found.append(String(path.dropFirst(base.count))) }
        }
        return found.sorted()
    }

    static func folders(in folder: URL) -> [String] {
        ((try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: nil, options: [.skipsHiddenFiles])) ?? [])
            .filter { GameFolder.isFolder($0) }.map(\.lastPathComponent).sorted()
    }

    public static func plan(from: URL, to: URL) -> Plan {
        let from = from.standardizedFileURL.resolvingSymlinksInPath(), to = to.standardizedFileURL.resolvingSymlinksInPath()
        var plan = Plan(from: from, to: to, games: [], conflicts: [], files: 0, problem: nil)
        if from.path == to.path { return plan }
        if (to.path + "/").hasPrefix(from.path + "/") {
            plan.problem = "The new folder lies inside the present savegame folder. Choose a folder outside it."
        } else if (from.path + "/").hasPrefix(to.path + "/") {
            plan.problem = "The present savegame folder lies inside the new one. Choose another folder, or a folder of its own inside it."
        }
        for name in folders(in: from) {
            let count = files(in: from.appendingPathComponent(name)).count
            guard count > 0 else { continue }
            plan.games.append(name)
            plan.files += count
            if !files(in: to.appendingPathComponent(name)).isEmpty { plan.conflicts.append(name) }
        }
        return plan
    }

    /// Copies every game's folder, checks every file, then moves the old folders to the Trash.
    /// Returns the number of files moved. With an error before the Trash step nothing has changed
    /// but what was copied so far, and that goes to the Trash again.
    @discardableResult
    public static func move(_ plan: Plan, trash: (URL) throws -> Void = { try Trash.move($0) }) throws -> Int {
        precondition(plan.canMove)
        let manager = FileManager.default
        var made: [URL] = []
        func undo() { made.forEach { try? trash($0) } }

        for game in plan.games {
            let source = plan.from.appendingPathComponent(game), target = plan.to.appendingPathComponent(game)
            let existed = manager.fileExists(atPath: target.path)
            if !existed { made.append(target) }
            for file in files(in: source) {
                let a = source.appendingPathComponent(file), b = target.appendingPathComponent(file)
                do {
                    try manager.createDirectory(at: b.deletingLastPathComponent(), withIntermediateDirectories: true)
                    try manager.copyItem(at: a, to: b)   // keeps the file's dates
                } catch {
                    undo()
                    throw Failure.copy("\(game)/\(file)", error.localizedDescription)
                }
                if existed { made.append(b) }
                guard let one = ManifestLibrary.sha1(of: a), let two = ManifestLibrary.sha1(of: b), one == two else {
                    undo()
                    throw Failure.differs("\(game)/\(file)")
                }
            }
        }
        // Everything is in the new place and proven equal: the old folders go to the Trash.
        for game in plan.games {
            let source = plan.from.appendingPathComponent(game)
            do {
                try trash(source)
            } catch {
                throw Failure.trash(source.path, error.localizedDescription)
            }
        }
        return plan.files
    }
}
