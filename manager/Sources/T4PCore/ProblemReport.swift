import Foundation

/// A folder of what someone needs to look into a game that does not run as it should - the logs of
/// its last two runs, its manifest, what the engine reads from its folder, the names of its files -
/// packed into one zip file. Nothing is sent anywhere: the player decides who gets the file.
public enum ProblemReport {
    public enum Problem: Error, Equatable, CustomStringConvertible {
        case notWritten(String)

        public var description: String {
            switch self {
            case .notWritten(let text): return "The report could not be written (\(text))."
            }
        }
    }

    /// A text without the player's home folder in it: its paths begin with `~`.
    public static func scrubbed(_ text: String, home: String = FileManager.default.homeDirectoryForCurrentUser.path) -> String {
        guard home.count > 1 else { return text }
        return text.replacingOccurrences(of: home, with: "~")
    }

    /// The names and sizes of the files in a game's folder, two folders deep - what is there, and
    /// what is missing, is half of most answers.
    public static func listing(of folder: URL, depth: Int = 2) -> String {
        var lines: [String] = []
        func visit(_ directory: URL, indent: String, level: Int) {
            guard let children = try? FileManager.default.contentsOfDirectory(
                at: directory, includingPropertiesForKeys: [.isDirectoryKey, .fileSizeKey], options: []) else { return }
            for child in children.sorted(by: { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }) {
                let values = try? child.resourceValues(forKeys: [.isDirectoryKey, .fileSizeKey])
                if values?.isDirectory == true {
                    lines.append("\(indent)\(child.lastPathComponent)/")
                    if level < depth { visit(child, indent: indent + "    ", level: level + 1) }
                } else {
                    lines.append("\(indent)\(child.lastPathComponent)  \(values?.fileSize ?? 0)")
                }
            }
        }
        visit(folder, indent: "", level: 1)
        return lines.joined(separator: "\n") + "\n"
    }

    /// Writes the report's files into a new folder `<name>` inside `staging` and returns it.
    /// - `texts`: further files by name (the engine's answer about the folder, the facts of the Mac).
    public static func stage(name: String, game: GameFolder, logs: [(name: String, url: URL)], texts: [(name: String, text: String)],
                             in staging: URL) throws -> URL {
        let files = FileManager.default
        let folder = staging.appendingPathComponent(name)
        do {
            try files.createDirectory(at: folder, withIntermediateDirectories: true)
            for log in logs {
                guard let data = try? Data(contentsOf: log.url) else { continue }
                try Data(scrubbed(String(decoding: data, as: UTF8.self)).utf8).write(to: folder.appendingPathComponent(log.name))
            }
            if let manifest = GameFolder.entry(named: GameFolder.manifestName, in: game.root), let data = try? Data(contentsOf: manifest) {
                try data.write(to: folder.appendingPathComponent(GameFolder.manifestName))
            }
            for text in texts {
                try Data(scrubbed(text.text).utf8).write(to: folder.appendingPathComponent(text.name))
            }
            try Data(listing(of: game.root).utf8).write(to: folder.appendingPathComponent("files in the game folder.txt"))
        } catch {
            throw Problem.notWritten(error.localizedDescription)
        }
        return folder
    }

    /// Packs a staged folder into `zip` (macOS's own `ditto`), replacing a file of that name.
    public static func pack(_ folder: URL, into zip: URL) throws {
        try? FileManager.default.removeItem(at: zip)
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
        // Without resource forks and extended attributes: a zip opened on Windows would show a "._" twin of every file.
        process.arguments = ["-c", "-k", "--norsrc", "--noextattr", "--keepParent", folder.path, zip.path]
        process.standardOutput = FileHandle.nullDevice
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            throw Problem.notWritten(error.localizedDescription)
        }
        process.waitUntilExit()
        guard process.terminationStatus == 0, FileManager.default.fileExists(atPath: zip.path) else {
            throw Problem.notWritten("ditto ended with status \(process.terminationStatus)")
        }
    }
}
