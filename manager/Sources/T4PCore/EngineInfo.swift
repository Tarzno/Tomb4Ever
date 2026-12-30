import Foundation

/// What the engine itself reads from a game folder (`tomb4ever-cli PATH=<folder> INFO=json`): the
/// script's levels with whether each file is there, and the plugins. The manager asks the engine
/// instead of reading `SCRIPT.DAT` a second way - what this says is what a start will find.
public struct EngineInfo: Decodable, Equatable {
    public struct Level: Codable, Equatable, Sendable {
        public var index: Int
        public var name: String
        public var file: String?
        public var present: Bool

        public init(index: Int, name: String, file: String?, present: Bool) {
            self.index = index
            self.name = name
            self.file = file
            self.present = present
        }
    }

    public struct Plugin: Decodable, Equatable {
        public var name: String
        public var present: Bool
        public var disabled: Bool
    }

    public var userDirectory: String
    /// Where the engine keeps this game's saves (nil when the chosen savegame folder is missing -
    /// `savesProblem` then says so; nil also from an engine older than log 1278).
    public var saves: String?
    public var savesProblem: String?
    public var trng: Bool
    /// The code page of the game's texts when it is not 1252 (a game with `DefaultWindowsFont=`,
    /// log 1324): the names in its savegames are written in it.
    public var codePage: Int?
    public var levels: [Level]
    public var plugins: [Plugin]

    enum CodingKeys: String, CodingKey {
        case userDirectory = "user_dir", saves, savesProblem = "saves_problem", trng, codePage = "code_page", levels, plugins
    }

    /// The levels that have a file in the script (a script entry without one is no level to play).
    public var playable: [Level] { levels.filter { $0.file != nil } }
    public var missing: [Level] { playable.filter { !$0.present } }

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case engine(String)
        case noAnswer(String)

        public var description: String {
            switch self {
            case .engine(let text): return text
            case .noAnswer(let text): return "The engine gave no answer about this folder (\(text))."
            }
        }
    }

    static let marker = "T4P_INFO_JSON: "

    /// The answer in the engine's output: the one line that starts with the marker.
    public static func parse(output: String) throws -> EngineInfo {
        guard let line = output.split(separator: "\n").last(where: { $0.hasPrefix(marker) }) else {
            throw Problem.noAnswer("no answer line")
        }
        let data = Data(line.dropFirst(marker.count).utf8)
        struct Failure: Decodable { var error: String }
        if let failure = try? JSONDecoder().decode(Failure.self, from: data) {
            throw Problem.engine(failure.error.trimmingCharacters(in: .whitespacesAndNewlines))
        }
        do {
            return try JSONDecoder().decode(EngineInfo.self, from: data)
        } catch {
            throw Problem.noAnswer("unreadable answer")
        }
    }

    /// Asks the engine. Opens no window, makes no folder, and takes a fraction of a second.
    public static func read(_ game: GameFolder, install: EngineInstall) throws -> EngineInfo {
        let process = Process()
        process.executableURL = install.binary
        process.currentDirectoryURL = install.workingDirectory
        process.arguments = ["PATH=" + game.root.path + "/", "INFO=json"]
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            throw Problem.noAnswer(error.localizedDescription)
        }
        let said = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        return try parse(output: said)
    }
}

/// Which FFmpeg the engine would play videos with (`tomb4ever-cli INFO=ffmpeg[:<candidate>]`). The
/// engine answers, so the settings window says what a game will find.
public struct FFmpegInfo: Decodable, Equatable, Sendable {
    /// The one found without a setting ("" = none), and its version.
    public var automatic: String
    public var automaticVersion: String
    /// `[tomb4] ffmpeg_path`, the program it names ("" = none there), and its version.
    public var setting: String
    public var settingProgram: String
    public var settingVersion: String
    /// The same for a program the player is about to choose.
    public var candidate: String?
    public var candidateProgram: String?
    public var candidateVersion: String?

    enum CodingKeys: String, CodingKey {
        case automatic, automaticVersion = "automatic_version", setting, settingProgram = "setting_program",
             settingVersion = "setting_version", candidate, candidateProgram = "candidate_program",
             candidateVersion = "candidate_version"
    }

    /// The candidate answers as FFmpeg does.
    public var candidateWorks: Bool { !(candidateVersion ?? "").isEmpty }
    /// What a game will use: the chosen one if it is a program, else the one found.
    public var used: String { settingProgram.isEmpty ? automatic : settingProgram }

    public static func parse(output: String) -> FFmpegInfo? {
        guard let line = output.split(separator: "\n").last(where: { $0.hasPrefix(EngineInfo.marker) }) else { return nil }
        struct Answer: Decodable { var ffmpeg: FFmpegInfo }
        return (try? JSONDecoder().decode(Answer.self, from: Data(line.dropFirst(EngineInfo.marker.count).utf8)))?.ffmpeg
    }

    public static func read(install: EngineInstall, candidate: String? = nil) -> FFmpegInfo? {
        let process = Process()
        process.executableURL = install.binary
        process.currentDirectoryURL = install.workingDirectory
        process.arguments = [candidate.map { "INFO=ffmpeg:" + $0 } ?? "INFO=ffmpeg"]
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        guard (try? process.run()) != nil else { return nil }
        let said = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        return parse(output: said)
    }
}
