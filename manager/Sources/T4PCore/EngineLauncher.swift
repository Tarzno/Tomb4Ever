import Foundation

/// One run of the engine on one game, with its output in a log file of its own.
public final class EngineRun {
    public let process: Process
    public let game: GameFolder
    public let log: URL

    init(process: Process, game: GameFolder, log: URL) {
        self.process = process
        self.game = game
        self.log = log
    }

    public var isRunning: Bool { process.isRunning }

    /// Ends the run: the process this object started, and no other.
    public func stop() {
        if process.isRunning { process.terminate() }
    }
}

public enum EngineLauncher {
    public enum Problem: Error, Equatable, CustomStringConvertible {
        case noManifest(String)
        case logNotWritable(String)

        public var description: String {
            switch self {
            case .noManifest(let path):
                return "\(path) has no game_mod_config.json - the engine cannot start this game yet."
            case .logNotWritable(let path):
                return "The log file \(path) cannot be written."
            }
        }
    }

    /// The player's log folder, `~/Library/Logs/Tomb4Ever/` (`T4P_LOG_DIR` overrides it for tests).
    public static func defaultLogDirectory(environment: [String: String] = ProcessInfo.processInfo.environment) -> URL {
        if let path = environment["T4P_LOG_DIR"], !path.isEmpty {
            return URL(fileURLWithPath: path)
        }
        return FileManager.default.homeDirectoryForCurrentUser.appendingPathComponent("Library/Logs/Tomb4Ever")
    }

    /// A file name made of the game's name: no path separators, nothing a shell trips over.
    static func logBaseName(for game: GameFolder) -> String {
        let allowed = CharacterSet.alphanumerics.union(CharacterSet(charactersIn: "-_."))
        let name = String(game.displayName.unicodeScalars.map { allowed.contains($0) ? Character($0) : "_" })
        return name.isEmpty ? "game" : name
    }

    /// Where the log of the game's last run is (or will be).
    public static func log(for game: GameFolder, in directory: URL = defaultLogDirectory()) -> URL {
        directory.appendingPathComponent(logBaseName(for: game) + ".log")
    }

    /// The log of the game's next run, after moving the last one to `<name>.prev.log`.
    /// Two runs are kept, as `run_trle.sh` keeps `/tmp/hm.log` and `/tmp/hm.prev.log`.
    static func rotateLog(for game: GameFolder, in directory: URL) throws -> URL {
        let files = FileManager.default
        try files.createDirectory(at: directory, withIntermediateDirectories: true)
        let base = logBaseName(for: game)
        let log = directory.appendingPathComponent(base + ".log")
        let previous = directory.appendingPathComponent(base + ".prev.log")
        if files.fileExists(atPath: log.path) {
            // rename(2) puts the file in the old one's place in one step.
            _ = rename(log.path, previous.path)
        }
        guard files.createFile(atPath: log.path, contents: nil) else {
            throw Problem.logNotWritable(log.path)
        }
        return log
    }

    /// Starts the engine on `game`. `arguments` follow the engine's own `NAME=value` form;
    /// `environment` is added to this process's (the `T4P_DEBUG_*` switches pass through).
    /// `input` becomes the engine's standard input (`AskLink`); nothing otherwise.
    /// `onExit` runs on the main queue with the engine's exit status (a signal as 128 + n).
    public static func start(install: EngineInstall,
                             game: GameFolder,
                             arguments: [String] = [],
                             environment: [String: String] = [:],
                             input: FileHandle? = nil,
                             logDirectory: URL = defaultLogDirectory(),
                             onExit: @escaping (EngineRun, Int32) -> Void) throws -> EngineRun {
        guard game.hasManifest else { throw Problem.noManifest(game.root.path) }
        let log = try rotateLog(for: game, in: logDirectory)
        guard let output = try? FileHandle(forWritingTo: log) else {
            throw Problem.logNotWritable(log.path)
        }

        let process = Process()
        process.executableURL = install.binary
        process.currentDirectoryURL = install.workingDirectory
        // The engine wants the folder with a slash at its end (cmdline.cpp adds one, but logs differ).
        process.arguments = ["PATH=" + game.root.path + "/"] + arguments
        if !environment.isEmpty {
            process.environment = ProcessInfo.processInfo.environment.merging(environment) { _, new in new }
        }
        process.standardInput = input ?? FileHandle.nullDevice
        process.standardOutput = output
        process.standardError = output

        let run = EngineRun(process: process, game: game, log: log)
        process.terminationHandler = { finished in
            try? output.close()
            let status = finished.terminationReason == .uncaughtSignal
                ? 128 + finished.terminationStatus : finished.terminationStatus
            DispatchQueue.main.async { onExit(run, status) }
        }
        try process.run()
        return run
    }
}
