import Foundation

/// A downloaded game as it comes: a `.zip`, `.7z` or `.rar` file. macOS's own `bsdtar` (libarchive)
/// reads all three, so nothing is bundled for it.
public enum Archive {
    public static let extensions: Set<String> = ["zip", "7z", "rar"]

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case notEmpty(String)
        case failed(archive: String, reason: String)

        public var description: String {
            switch self {
            case .notEmpty(let path):
                return "\(path) is not an empty folder."
            case .failed(let archive, let reason):
                return "\(archive) could not be unpacked: \(reason)"
            }
        }
    }

    public static func isArchive(_ url: URL) -> Bool {
        extensions.contains(url.pathExtension.lowercased()) && !GameFolder.isFolder(url)
    }

    /// Unpacks `archive` into `folder`, which must be new or empty. bsdtar refuses on its own what
    /// an archive must not do: absolute paths, `..`, and writing through a symbolic link.
    public static func extract(_ archive: URL, into folder: URL) throws {
        let files = FileManager.default
        if let present = try? files.contentsOfDirectory(atPath: folder.path), !present.isEmpty {
            throw Problem.notEmpty(folder.path)
        }
        try files.createDirectory(at: folder, withIntermediateDirectories: true)

        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/bsdtar")
        process.arguments = ["-x", "--no-same-owner", "--no-same-permissions", "-f", archive.path, "-C", folder.path]
        // File names from Windows are not always UTF-8; without a UTF-8 locale bsdtar gives up on them.
        process.environment = ["LC_ALL": "en_US.UTF-8", "PATH": "/usr/bin:/bin"]
        let errors = Pipe()
        process.standardError = errors
        process.standardOutput = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            throw Problem.failed(archive: archive.lastPathComponent, reason: error.localizedDescription)
        }
        let said = String(decoding: errors.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        // A status other than 0 with files written is a warning (a name that could not be converted,
        // say): what counts is whether anything arrived. The scan that follows judges the rest.
        let arrived = ((try? files.contentsOfDirectory(atPath: folder.path)) ?? []).isEmpty == false
        if process.terminationStatus != 0 && !arrived {
            let lines = said.split(separator: "\n").map(String.init)
            let reason = lines.last(where: { !$0.isEmpty }) ?? "bsdtar ended with status \(process.terminationStatus)"
            throw Problem.failed(archive: archive.lastPathComponent, reason: reason)
        }
    }

    /// The folder that holds what the archive is about: archives often wrap everything in one
    /// folder (and a Mac adds `__MACOSX`). Goes down while a folder holds exactly one folder and no
    /// file - but not into a game's `Engine` folder: a release that is nothing but that folder keeps it.
    public static func content(of folder: URL) -> URL {
        var current = folder
        for _ in 0..<4 {
            guard let names = try? FileManager.default.contentsOfDirectory(atPath: current.path) else { break }
            let real = names.filter { !$0.hasPrefix(".") && $0 != "__MACOSX" }
            guard real.count == 1 else { break }
            let only = current.appendingPathComponent(real[0])
            guard GameFolder.isFolder(only), real[0].lowercased() != "engine" else { break }
            current = only
        }
        return current
    }
}
