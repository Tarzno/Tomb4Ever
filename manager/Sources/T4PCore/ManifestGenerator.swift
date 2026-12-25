import Foundation

/// Writes a game's manifest (`game_mod_config.json`) from its engine program: `FeatureExtractor`, the app's own rewrite of
/// tomb4_feature_extractor (log 1290 - before it the app carried the Python original, frozen). The game folder is only READ.
/// A `program` stands in for it in tests, and can be the Python original for a comparison.
public struct ManifestGenerator: Equatable {
    /// nil: the generator built into the app.
    public let program: URL?
    /// Arguments before the program's own (a Python interpreter's script path).
    public let leading: [String]

    public init(program: URL? = nil, leading: [String] = []) {
        self.program = program
        self.leading = leading
    }

    /// The built-in generator, unless `T4P_EXTRACTOR` names a program ("<python>|<script.py>" runs the Python source);
    /// nil when that program cannot be started.
    public static func locate(environment: [String: String] = ProcessInfo.processInfo.environment) -> ManifestGenerator? {
        if let text = environment["T4P_EXTRACTOR"], !text.isEmpty {
            let words = text.split(separator: "|").map(String.init)
            guard let first = words.first, FileManager.default.isExecutableFile(atPath: first) else { return nil }
            return ManifestGenerator(program: URL(fileURLWithPath: first), leading: Array(words.dropFirst()))
        }
        return ManifestGenerator()
    }

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case failed(String)
        case exists(String)

        public var description: String {
            switch self {
            case .failed(let reason): return "No manifest could be made: \(reason)"
            case .exists(let path): return "\(path) exists already and was not replaced."
            }
        }
    }

    /// Makes the manifest of `game` from its engine program `exe` and puts it beside the script, or into the file `out`.
    /// Never replaces a file that is there. `furrSyntax`: see `FeatureExtractor.manifest`.
    public func generate(for game: GameFolder, exe: String, description: GameDescription,
                         userDirectory: String, furrSyntax: Int = 0, out: URL? = nil) throws {
        let files = FileManager.default
        let target = out ?? game.root.appendingPathComponent(GameFolder.manifestName)
        if out.map({ files.fileExists(atPath: $0.path) }) ?? (GameFolder.entry(named: GameFolder.manifestName, in: game.root) != nil) {
            throw Problem.exists(target.path)
        }
        let scratch = files.temporaryDirectory.appendingPathComponent("t4p-manifest-" + UUID().uuidString)
        try files.createDirectory(at: scratch, withIntermediateDirectories: true)
        defer { try? files.removeItem(at: scratch) }   // our own temporary folder, made three lines up
        let made = scratch.appendingPathComponent(GameFolder.manifestName)

        if let program {
            try run(program, game: game, exe: exe, description: description, userDirectory: userDirectory, furrSyntax: furrSyntax, into: made, in: scratch)
        } else {
            do {
                try FeatureExtractor.manifest(folder: game.root, exe: exe, name: description.name, authors: description.authors,
                                              releaseDate: description.releaseDate, userDirectory: userDirectory,
                                              furrSyntax: furrSyntax).write(to: made)
            } catch let error as ExtractorError {
                throw Problem.failed(error.description)
            } catch {
                throw Problem.failed(error.localizedDescription)
            }
            guard (try? GameManifest.read(made)) != nil else { throw Problem.failed("the manifest that was made cannot be read back.") }
        }
        try files.moveItem(at: made, to: target)
    }

    private func run(_ program: URL, game: GameFolder, exe: String, description: GameDescription, userDirectory: String,
                     furrSyntax: Int, into made: URL, in scratch: URL) throws {
        let process = Process()
        process.executableURL = program
        process.currentDirectoryURL = scratch
        process.arguments = leading + ["--path", game.root.path, "--exe_file", exe,
                                       "--name", description.name, "--authors", description.authors,
                                       "--date", description.releaseDate, "--user_dir", userDirectory, "--furr_syntax", String(furrSyntax),
                                       "--out", made.path]
        process.standardInput = FileHandle.nullDevice
        // What the program reports as it goes (standard output) is not kept; why it gave up is
        // the last line of its standard error.
        process.standardOutput = FileHandle.nullDevice
        let errors = Pipe()
        process.standardError = errors
        do {
            try process.run()
        } catch {
            throw Problem.failed(error.localizedDescription)
        }
        let said = String(decoding: errors.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        guard process.terminationStatus == 0, (try? GameManifest.read(made)) != nil else {
            let lines = said.split(separator: "\n").map { $0.trimmingCharacters(in: .whitespaces) }.filter { !$0.isEmpty }
            let reason = lines.last ?? "the generator ended with status \(process.terminationStatus)"
            // A Python error name at the front means the generator itself broke on this game's files.
            let broke = reason.range(of: #"^[A-Za-z]+Error: "#, options: .regularExpression) != nil
            throw Problem.failed(broke ? "the manifest generator cannot read this game's files (\(reason))." : reason)
        }
    }
}
