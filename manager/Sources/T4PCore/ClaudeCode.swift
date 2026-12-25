import Foundation

/// The Claude Code of this Mac, asked one question at a time (log 1296). It is a program of Anthropic's with the
/// player's own account; Tomb4Ever neither ships it nor sees the account. Each question is a run of its own in an
/// empty folder, with no tools, no settings, no memory, and nothing kept: Claude sees what the app hands it.
public struct ClaudeCode: Equatable, Sendable {
    public enum Model: String, CaseIterable, Identifiable, Sendable {
        /// Claude Code's own short names: they stand for the newest model of the kind.
        case opus, sonnet

        public var id: String { rawValue }
        public var label: String { rawValue.capitalized }
    }

    public struct Answer: Equatable, Sendable {
        public var text: String
        /// The model that answered, as it is written: "Claude Opus 5.6".
        public var model: String
        public var seconds: Double

        public init(text: String, model: String, seconds: Double) {
            self.text = text
            self.model = model
            self.seconds = seconds
        }
    }

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case notSignedIn, tooOld, stopped, tooLong
        case refused(String)
        case noAnswer(String)

        public var description: String {
            switch self {
            case .notSignedIn: return "Claude Code is not signed in. Open the Terminal, enter “claude”, sign in there, and ask again."
            case .tooOld: return "This Claude Code is too old for Tomb4Ever. Enter “claude update” in the Terminal, and ask again."
            case .stopped: return "Stopped."
            case .tooLong: return "Claude took too long. Ask again, or ask something smaller."
            case .refused(let text): return "Claude Code says: \(text)"
            case .noAnswer(let text): return text.isEmpty ? "Claude Code gave no answer." : "Claude Code gave no answer: \(text)"
            }
        }
    }

    public var program: URL

    public init(program: URL) { self.program = program }

    // MARK: finding it

    /// Where its installers put it. An app started from the Finder has no shell's PATH to look in.
    /// `T4P_CLAUDE` names another program, for tests.
    public static func locate(environment: [String: String] = ProcessInfo.processInfo.environment,
                              home: URL = FileManager.default.homeDirectoryForCurrentUser) -> ClaudeCode? {
        if let path = environment["T4P_CLAUDE"] { return at(URL(fileURLWithPath: path)) }
        let own = [".local/bin", ".claude/local", ".npm-global/bin", ".bun/bin", ".volta/bin"].map { home.appendingPathComponent($0) }
        let shared = ["/opt/homebrew/bin", "/usr/local/bin"].map { URL(fileURLWithPath: $0) }
        let path = (environment["PATH"] ?? "").split(separator: ":").map { URL(fileURLWithPath: String($0)) }
        return (own + shared + path).lazy.compactMap { at($0.appendingPathComponent("claude")) }.first
    }

    private static func at(_ url: URL) -> ClaudeCode? {
        var folder: ObjCBool = false
        guard FileManager.default.fileExists(atPath: url.path, isDirectory: &folder), !folder.boolValue,
              FileManager.default.isExecutableFile(atPath: url.path) else { return nil }
        return ClaudeCode(program: url)
    }

    // MARK: asking

    /// A question on its way; `stop` ends its program, and no other.
    public final class Run: @unchecked Sendable {
        private let lock = NSLock()
        private var process: Process?
        private var ended: Problem?

        public init() {}

        public func stop() { end(.stopped) }

        fileprivate func end(_ why: Problem) {
            lock.lock()
            defer { lock.unlock() }
            if ended == nil { ended = why }
            if let process, process.isRunning { process.terminate() }
        }

        fileprivate var problem: Problem? {
            lock.lock()
            defer { lock.unlock() }
            return ended
        }

        /// Starts it - or not, when it was stopped before.
        fileprivate func start(_ process: Process) throws {
            lock.lock()
            defer { lock.unlock() }
            if let ended { throw ended }
            try process.run()
            self.process = process
        }
    }

    static func arguments(model: Model, brief: URL, asMessage: Bool = false) -> [String] {
        // A picture can only come in a message of JSON (and the facts of a moment apart from the question, below), and that
        // form of input wants its own form of output.
        ["-p", "--safe-mode", "--tools", "", "--strict-mcp-config", "--no-session-persistence"]
            + (asMessage ? ["--input-format", "stream-json", "--output-format", "stream-json", "--verbose"] : ["--output-format", "json"])
            + ["--effort", "medium", "--max-budget-usd", "1", "--model", model.rawValue, "--system-prompt-file", brief.path]
    }

    /// The question with a picture and the facts of the moment before it, as one line of JSON. `kept` marks the facts as
    /// the end of what stays the same: a second question about the same moment then reads both from the service's cache
    /// (measured: 0.9 cents instead of 6.5).
    static func message(_ prompt: String, about moment: String?, jpeg: Data?, kept: Bool) throws -> Data {
        var content: [[String: Any]] = []
        if let jpeg { content.append(["type": "image", "source": ["type": "base64", "media_type": "image/jpeg", "data": jpeg.base64EncodedString()]]) }
        if let moment { content.append(["type": "text", "text": moment]) }
        if kept, !content.isEmpty { content[content.count - 1]["cache_control"] = ["type": "ephemeral", "ttl": "1h"] }
        content.append(["type": "text", "text": prompt])
        return try JSONSerialization.data(withJSONObject: ["type": "user", "message": ["role": "user", "content": content]]) + Data("\n".utf8)
    }

    /// What the program sees of the app's surroundings: its own configuration folder and a PATH that finds a Node.js
    /// beside it, but nothing of a Claude Code session the app itself may have been started from.
    static func environment(_ from: [String: String], program: URL) -> [String: String] {
        var environment = from.filter { !$0.key.hasPrefix("CLAUDE") || $0.key == "CLAUDE_CONFIG_DIR" }
        let folders = [program.deletingLastPathComponent().path, "/opt/homebrew/bin", "/usr/local/bin", environment["PATH"] ?? "/usr/bin:/bin:/usr/sbin:/sbin"]
        environment["PATH"] = folders.joined(separator: ":")
        return environment
    }

    /// Asks and waits for the answer (some seconds). `brief` goes before the question, which goes in by the standard input:
    /// a question that begins with "-" is no option, and none of it shows in the list of processes.
    public func ask(_ prompt: String, about moment: String? = nil, brief: String, jpeg: Data? = nil, model: Model, run: Run = Run(), patience: TimeInterval = 150,
                    environment: [String: String] = ProcessInfo.processInfo.environment) throws -> Answer {
        do {
            return try askOnce(prompt, about: moment, brief: brief, jpeg: jpeg, kept: true, model: model, run: run, patience: patience, environment: environment)
        } catch Problem.refused(let why) where why.contains("cache_control") {
            // The mark must fit the time Claude Code lets its own part be kept, which changes with the account: then without it.
            return try askOnce(prompt, about: moment, brief: brief, jpeg: jpeg, kept: false, model: model, run: run, patience: patience, environment: environment)
        }
    }

    private func askOnce(_ prompt: String, about moment: String?, brief: String, jpeg: Data?, kept: Bool, model: Model, run: Run, patience: TimeInterval,
                         environment: [String: String]) throws -> Answer {
        let files = FileManager.default
        let folder = files.temporaryDirectory.appendingPathComponent("Tomb4Ever-ask-\(UUID().uuidString)"), empty = folder.appendingPathComponent("empty")
        try files.createDirectory(at: empty, withIntermediateDirectories: true)
        defer { try? files.removeItem(at: folder) }
        let file = folder.appendingPathComponent("brief.txt")
        try brief.write(to: file, atomically: true, encoding: .utf8)

        let process = Process(), input = Pipe(), output = Pipe(), errors = folder.appendingPathComponent("errors.txt")
        files.createFile(atPath: errors.path, contents: nil)
        process.executableURL = program
        let asMessage = moment != nil || jpeg != nil
        process.arguments = Self.arguments(model: model, brief: file, asMessage: asMessage)
        let asked = asMessage ? try Self.message(prompt, about: moment, jpeg: jpeg, kept: kept) : Data(prompt.utf8)
        process.currentDirectoryURL = empty
        process.environment = Self.environment(environment, program: program)
        process.standardInput = input
        process.standardOutput = output
        process.standardError = try FileHandle(forWritingTo: errors)
        let began = Date()
        do {
            try run.start(process)
        } catch let problem as Problem {
            throw problem
        } catch {
            throw Problem.noAnswer(error.localizedDescription)
        }
        let watchdog = DispatchWorkItem { run.end(.tooLong) }
        DispatchQueue.global().asyncAfter(deadline: .now() + patience, execute: watchdog)
        // A program that ends without reading must not take the app with it (SIGPIPE).
        _ = fcntl(input.fileHandleForWriting.fileDescriptor, F_SETNOSIGPIPE, 1)
        try? input.fileHandleForWriting.write(contentsOf: asked)
        try? input.fileHandleForWriting.close()
        let said = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        watchdog.cancel()
        if let problem = run.problem { throw problem }
        return try Self.answer(asMessage ? Self.result(in: said) : said, errors: (try? String(contentsOf: errors, encoding: .utf8)) ?? "", seconds: Date().timeIntervalSince(began))
    }

    // MARK: its answer

    private struct Reply: Decodable {
        struct Usage: Decodable { var outputTokens: Int? }
        var is_error: Bool?
        var result: String?
        var subtype: String?
        var modelUsage: [String: Usage]?
    }

    /// The line that ends a stream of events: the same object the other form of output is.
    static func result(in stream: Data) -> Data {
        struct Event: Decodable { var type: String? }
        return stream.split(separator: 0x0A).last { (try? JSONDecoder().decode(Event.self, from: $0))?.type == "result" }.map { Data($0) } ?? stream
    }

    static func answer(_ output: Data, errors: String, seconds: Double) throws -> Answer {
        guard let reply = try? JSONDecoder().decode(Reply.self, from: output) else {
            if errors.contains("unknown option") { throw Problem.tooOld }
            let line = errors.split(separator: "\n").first.map(String.init) ?? String(decoding: output.prefix(200), as: UTF8.self)
            throw Problem.noAnswer(String(line.trimmingCharacters(in: .whitespacesAndNewlines).prefix(300)))
        }
        let text = (reply.result ?? "").trimmingCharacters(in: .whitespacesAndNewlines)
        if reply.is_error == true {
            if text.localizedCaseInsensitiveContains("not logged in") || text.contains("/login") { throw Problem.notSignedIn }
            throw text.isEmpty ? Problem.noAnswer(reply.subtype ?? "") : Problem.refused(String(text.prefix(400)))
        }
        guard !text.isEmpty else { throw Problem.noAnswer(reply.subtype.flatMap { $0 == "success" ? nil : $0 } ?? "") }
        let model = reply.modelUsage?.max { ($0.value.outputTokens ?? 0, $1.key) < ($1.value.outputTokens ?? 0, $0.key) }?.key
        return Answer(text: text, model: model.map(name(ofModel:)) ?? "Claude", seconds: seconds)
    }

    /// "claude-opus-5-6" as people write it: "Claude Opus 5.6".
    static func name(ofModel id: String) -> String {
        let parts = id.prefix { $0 != "[" }.split(separator: "-").map(String.init)
        guard parts.first == "claude", parts.count > 1 else { return id }
        let version = parts.filter { Int($0) != nil && $0.count < 6 }, words = parts.filter { Int($0) == nil }
        return words.map(\.capitalized).joined(separator: " ") + (version.isEmpty ? "" : " " + version.joined(separator: "."))
    }
}
