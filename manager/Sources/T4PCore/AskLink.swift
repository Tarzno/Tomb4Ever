import Foundation

/// The line between a running game and the app (log 1297): the player asks Claude inside the game, the app answers.
/// The engine finds its end as its standard input (`ASK=stdin`); `Tomb4Plus/TOMB4/tomb4/ask.cpp` describes the messages,
/// one JSON object a line. Nothing of it touches a file.
public final class AskLink: @unchecked Sendable {
    /// The game is held for a question.
    public struct Pause: Equatable, Sendable {
        /// The level as it stands at this moment.
        public var facts: LevelFacts
        /// What the player sees, a JPEG; nil when the game had none to give.
        public var picture: Data?
    }

    public enum Message: Equatable, Sendable {
        case paused(Pause)
        case ask(number: Int, question: String)
        case stop(number: Int)
        /// The player wants the walkthrough fetched.
        case fetch
        /// The game goes on.
        case closed
        /// The game was held, but what it said of the level could not be read.
        case unreadable(String)
    }

    /// The engine's end; `close` it here once the engine runs.
    public let engineEnd: FileHandle
    private let own: Int32
    private let hearing = DispatchQueue(label: "Tomb4Ever.ask.hear", qos: .userInitiated)
    private let speaking = DispatchQueue(label: "Tomb4Ever.ask.say", qos: .userInitiated)
    private var source: DispatchSourceRead?
    private var waiting = Data()          // `hearing` alone
    private var isUp = true               // `speaking` alone

    /// `onMessage` is called on a queue of the link's own.
    public init?(onMessage: @escaping @Sendable (Message) -> Void) {
        var ends: [Int32] = [-1, -1]
        guard socketpair(AF_UNIX, SOCK_STREAM, 0, &ends) == 0 else { return nil }
        own = ends[0]
        engineEnd = FileHandle(fileDescriptor: ends[1], closeOnDealloc: true)
        // Neither end goes to another program the app starts, and an engine that has ended does not end the app.
        for end in ends { _ = fcntl(end, F_SETFD, FD_CLOEXEC) }
        _ = fcntl(own, F_SETNOSIGPIPE, 1)
        _ = fcntl(own, F_SETFL, fcntl(own, F_GETFL) | O_NONBLOCK)
        let source = DispatchSource.makeReadSource(fileDescriptor: own, queue: hearing), own = own
        source.setEventHandler { [weak self] in self?.hear(onMessage) }
        source.setCancelHandler { close(own) }
        self.source = source
        source.resume()
    }

    deinit { source?.cancel() }

    // MARK: hearing

    private func hear(_ onMessage: (Message) -> Void) {
        var part = [UInt8](repeating: 0, count: 65536)
        while true {
            let got = read(own, &part, part.count)
            if got > 0 {
                waiting.append(contentsOf: part[0..<got])
            } else {
                // The engine has ended: nothing more comes, and what is said now is said to nobody.
                if got == 0 {
                    speaking.sync { isUp = false }
                    source?.cancel()
                }
                break
            }
        }
        while let end = waiting.firstIndex(of: 0x0A) {
            let line = Data(waiting[waiting.startIndex..<end])
            waiting = Data(waiting[waiting.index(after: end)...])
            if let message = Self.message(line) { onMessage(message) }
        }
    }

    private struct Said: Decodable {
        var open: Int?, facts: LevelFacts?, picture: String?
        var ask: Int?, question: String?
        var stop: Int?, fetch: Int?, close: Int?
    }

    static func message(_ line: Data) -> Message? {
        let said: Said
        do {
            said = try JSONDecoder().decode(Said.self, from: line)
        } catch {
            return line.starts(with: Data(#"{"open""#.utf8)) ? .unreadable(String(describing: error)) : nil
        }
        if said.open != nil {
            guard let facts = said.facts else { return .unreadable("no facts") }
            let picture = said.picture.flatMap { Data(base64Encoded: $0) }
            return .paused(Pause(facts: facts, picture: picture.flatMap { $0.isEmpty ? nil : $0 }))
        }
        if let number = said.ask, let question = said.question { return .ask(number: number, question: question) }
        if let number = said.stop { return .stop(number: number) }
        if said.fetch != nil { return .fetch }
        return said.close != nil ? .closed : nil
    }

    // MARK: saying

    /// What the window says before a question: a remark about the walkthrough, with the offer to fetch it, or why
    /// nothing can be asked.
    public func say(note: String, canFetch: Bool = false, problem: String? = nil) {
        send(["state": 1, "note": note, "fetch": canFetch, "problem": problem ?? ""])
    }

    /// `text` is inline Markdown (`AnswerText.markdown`), `paragraphs` what its links lead to.
    public func say(answer number: Int, text: String, foot: String, paragraphs: [Int: String]) {
        send(["answer": number, "text": text, "foot": foot,
              "paragraphs": Dictionary(uniqueKeysWithValues: paragraphs.map { (String($0.key), $0.value) })])
    }

    public func say(problem number: Int, text: String) { send(["problem": number, "text": text]) }

    public func say(stopped number: Int) { send(["stopped": number]) }

    private func send(_ message: [String: Any]) {
        guard var line = try? JSONSerialization.data(withJSONObject: message) else { return }
        line.append(0x0A)
        speaking.async { [self] in
            var sent = 0
            while isUp, sent < line.count {
                let count = line.withUnsafeBytes { write(own, $0.baseAddress! + sent, line.count - sent) }
                if count > 0 {
                    sent += count
                } else if errno == EAGAIN {
                    // The game reads on every round of its loop; one that does not for seconds hangs.
                    var ready = pollfd(fd: own, events: Int16(POLLOUT), revents: 0)
                    if poll(&ready, 1, 5000) <= 0 { isUp = false }
                } else if errno != EINTR {
                    isUp = false
                }
            }
        }
    }
}
