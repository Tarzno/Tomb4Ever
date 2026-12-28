import XCTest
@testable import T4PCore

/// Phase 10 (log 1297): the player asks inside the running game - the line to it, the text about the moment it is held at,
/// and a question with a picture. The engine's side and the window were tried with tools/by_log/s1297.
final class AskInGameTests: XCTestCase {
    private func item(_ index: Int, _ kind: String, x: Int, z: Int, status: Int = 0, _ more: String = "") -> String {
        #"{"i":\#(index),"slot":\#(300 + index),"kind":"\#(kind)","at":[0,\#(10240 + x * 1024),0,\#(10240 + z * 1024)],"flags":0,"state":0,"status":\#(status)\#(more)}"#
    }

    /// As `T4PFactsNow` writes it: Lara faces west, the player looks southwest.
    private func moment(items: [String] = [], now: String = #"{"hp":434,"air":600,"water":0,"poisoned":0,"vehicle":0,"small":2,"large":-1,"flares":7,"look":40960}"#) -> String {
        #"{"facts":1,"slot":-1,"level":2,"name":"The Test","known":true,"here":true,"trng":true,"lara":[0,10240,0,10240],"yaw":49152,"now":\#(now),"bag":[[207,1,"Jail Key"]],"rooms":[[0,0,0,-4096,20,20,0,-1]],"items":[\#(items.joined(separator: ","))],"triggers":[]}"#
    }

    private func facts(_ json: String) throws -> LevelFacts { try JSONDecoder().decode(LevelFacts.self, from: Data(json.utf8)) }

    // MARK: what is told

    func testTheMomentIsTold() throws {
        let enemies = [item(1, "enemy", x: 0, z: 5, status: 1, #","hp":20"#), item(2, "enemy", x: 2, z: 0, status: 0, #","hp":20"#),
                       item(3, "enemy", x: 3, z: 0, status: 1, #","hp":-5"#), item(4, "enemy", x: 60, z: 0, status: 1, #","hp":20"#)]
        let brief = LevelBrief(game: "Game", hints: LevelHints(try facts(moment(items: enemies))),
                               walk: Walkthrough(html: "<body><p>The Test</p><p>Go on.</p></body>"), section: 0..<2)
        let now = brief.now
        XCTAssertTrue(now.hasPrefix("<now>\nThe game is paused. Lara stands in this level and faces west; the player looks southwest.\n"), now)
        XCTAssertTrue(now.contains("Lara's health: 43 %.\nSupplies: small medipacks 2, large medipacks as many as she likes, flares 7.\n"), now)
        XCTAssertTrue(now.contains("Keys and special things Lara carries: Jail Key\n"))
        // The one that waits, the dead one and the far one are not told.
        XCTAssertTrue(now.contains("Living enemies within 20 squares:\n- 5 squares north\n"), now)
        XCTAssertFalse(now.contains("air for"))
        // What stays the same is apart from what does not: the service keeps the first.
        XCTAssertTrue(brief.textInGame.hasPrefix(LevelBrief.rulesInGame))
        XCTAssertTrue(brief.textInGame.hasSuffix("<walkthrough>\n[0] The Test\n[1] Go on.\n</walkthrough>\n\n"), brief.textInGame)
        XCTAssertFalse(brief.textInGame.contains("Jail Key"))
        // A question from the Hints is told as before.
        XCTAssertTrue(brief.text.hasPrefix(LevelBrief.rules))
    }

    func testUnderWaterAndPoisoned() throws {
        let now = LevelBrief(game: "Game", hints: LevelHints(try facts(moment(now: #"{"hp":3,"air":600,"water":1,"poisoned":1,"vehicle":1,"small":0,"large":0,"flares":0}"#)))).now
        XCTAssertTrue(now.contains("Lara's health: 1 %, and she is poisoned.\nShe is under water, with air for 20 seconds.\nShe is on a vehicle.\n"), now)
        XCTAssertTrue(now.contains("faces west.\n"), now)
        XCTAssertTrue(now.contains("Living enemies within 20 squares: none\n"), now)
    }

    func testAMirroredCompassIsTold() throws {
        let json = moment(items: [item(1, "enemy", x: 0, z: 5, status: 1, #","hp":20"#)])
        XCTAssertFalse(LevelBrief(game: "Game", hints: LevelHints(try facts(json))).now.contains("mirrored"))
        let now = LevelBrief(game: "Game", hints: LevelHints(try facts(json.replacingOccurrences(of: #""yaw":49152"#, with: #""yaw":49152,"compass":["-z","+x"]"#)))).now
        XCTAssertTrue(now.contains("faces west; the player looks northwest.\n"), now)
        XCTAssertTrue(now.contains("when Lara faces north, east is on her LEFT"), now)
        XCTAssertTrue(now.contains("- 5 squares south\n"), now)
    }

    func testTheCompass() {
        XCTAssertEqual([0, 0.06, 0.07, 0.25, 0.5, 0.75, 0.94, 0.999].map(HintText.compass),
                       ["north", "north", "northeast", "east", "south", "west", "north", "north"])
        XCTAssertEqual([-0.25, -0.13, -0.5].map(HintText.compass), ["west", "northwest", "south"])
    }

    func testTheParagraphsAnAnswerNames() {
        XCTAssertEqual(AnswerText.cited("Pull it [12][now]. Then [3, 14] and [save], [2-4] or [so], [99]", paragraphs: 20), [2, 3, 4, 12, 14])
        XCTAssertEqual(AnswerText.cited("nothing [", paragraphs: 20), [])
        XCTAssertEqual(AnswerText.markdown("It is shut [now]. See [picture] it [4].", paragraphs: 20), "It is shut. See it [\\[4\\]](t4p-walkthrough:4).")
    }

    // MARK: the line

    /// The engine's end, as `ask_panel.mm` uses it.
    private final class Engine {
        let end: Int32
        init(_ link: AskLink) {
            end = dup(link.engineEnd.fileDescriptor)
            try? link.engineEnd.close()
        }
        func say(_ text: String) { _ = Data(text.utf8).withUnsafeBytes { write(end, $0.baseAddress!, $0.count) } }
        func hear() throws -> [String: Any] {
            var line = Data(), byte: UInt8 = 0
            while read(end, &byte, 1) == 1, byte != 0x0A { line.append(byte) }
            return try XCTUnwrap(try JSONSerialization.jsonObject(with: line) as? [String: Any])
        }
        func quit() { close(end) }
    }

    private final class Heard: @unchecked Sendable {
        private let lock = NSLock()
        private var list: [AskLink.Message] = []
        private let came = DispatchSemaphore(value: 0)
        func add(_ message: AskLink.Message) {
            lock.lock()
            list.append(message)
            lock.unlock()
            came.signal()
        }
        func next() throws -> AskLink.Message {
            guard came.wait(timeout: .now() + 5) == .success else { throw CocoaError(.featureUnsupported, userInfo: [NSLocalizedDescriptionKey: "nothing came"]) }
            lock.lock()
            defer { lock.unlock() }
            return list.removeFirst()
        }
    }

    func testTheLine() throws {
        let heard = Heard()
        let link = try XCTUnwrap(AskLink { heard.add($0) }), engine = Engine(link)
        // In pieces, and two in one.
        let picture = Data((0..<200_000).map { UInt8(truncatingIfNeeded: $0 &* 31) })
        let open = #"{"open":1,"level":2,"facts":\#(moment()),"picture":"\#(picture.base64EncodedString())"}"#
        let sent = expectation(description: "sent")
        DispatchQueue.global().async {   // more than the socket holds
            engine.say(String(open.prefix(1000)))
            engine.say(String(open.dropFirst(1000)) + "\n" + #"{"ask":7,"question":"Wo \"ist\" die Tür?"}"# + "\n")
            sent.fulfill()
        }
        XCTAssertEqual(try heard.next(), .paused(.init(facts: try facts(moment()), picture: picture)))
        XCTAssertEqual(try heard.next(), .ask(number: 7, question: "Wo \"ist\" die Tür?"))
        wait(for: [sent], timeout: 5)

        link.say(note: "No walkthrough.", canFetch: true)
        link.say(answer: 7, text: "There, [\\[2\\]](t4p-walkthrough:2)\nand “there”", foot: "Claude, 3 s", paragraphs: [2: "Pull it."])
        link.say(problem: 8, text: "no")
        link.say(stopped: 9)
        let state = try engine.hear(), answer = try engine.hear()
        XCTAssertEqual(state["note"] as? String, "No walkthrough.")
        XCTAssertEqual(state["fetch"] as? Bool, true)
        XCTAssertEqual(answer["answer"] as? Int, 7)
        XCTAssertEqual(answer["text"] as? String, "There, [\\[2\\]](t4p-walkthrough:2)\nand “there”")
        XCTAssertEqual(answer["paragraphs"] as? [String: String], ["2": "Pull it."])
        XCTAssertEqual(try engine.hear()["problem"] as? Int, 8)
        XCTAssertEqual(try engine.hear()["stopped"] as? Int, 9)

        engine.say(#"{"open":1,"facts":{"facts":1}}"# + "\nnonsense\n" + #"{"stop":7}"# + "\n" + #"{"fetch":1}"# + "\n" + #"{"close":1}"# + "\n")
        guard case .unreadable = try heard.next() else { return XCTFail("facts that are none") }
        XCTAssertEqual(try heard.next(), .stop(number: 7))
        XCTAssertEqual(try heard.next(), .fetch)
        XCTAssertEqual(try heard.next(), .closed)
        // The game ends: what is said then goes nowhere, and hurts nobody.
        engine.quit()
        for number in 0..<50 { link.say(problem: number, text: String(repeating: "x", count: 10_000)) }
    }

    func testAGameWithoutAPicture() throws {
        guard case .paused(let pause)? = AskLink.message(Data(#"{"open":1,"level":2,"facts":\#(moment()),"picture":""}"#.utf8)) else { return XCTFail("not read") }
        XCTAssertNil(pause.picture)
        XCTAssertEqual(pause.facts.now?.look, 40960)
    }

    // MARK: Claude Code with a picture

    private func standIn(_ script: String) throws -> ClaudeCode {
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("claude-\(UUID().uuidString)")
        try ("#!/bin/sh\n" + script).write(to: file, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: file.path)
        addTeardownBlock { try? FileManager.default.removeItem(at: file) }
        return ClaudeCode(program: file)
    }

    func testAPictureGoesAlong() throws {
        // It gives back what it was asked, as the last of several events.
        let claude = try standIn(#"""
        case " $* " in *" --input-format stream-json --output-format stream-json --verbose "*) ;; *) echo "wrong arguments: $*" >&2; exit 1;; esac
        kind=$(/usr/bin/plutil -extract message.content.0.source.media_type raw -o - -)
        echo '{"type":"system","subtype":"init"}'
        echo '{"type":"assistant","message":{"content":[]}}'
        echo '{"type":"result","is_error":false,"result":"'"$kind"'","modelUsage":{"claude-opus-5-6":{"outputTokens":9}}}'
        """#)
        XCTAssertEqual(try claude.ask("What is that?", brief: "b", jpeg: Data([1, 2, 3]), model: .opus).text, "image/jpeg")
    }

    func testTheMessage() throws {
        func content(_ line: Data) throws -> [[String: Any]] {
            XCTAssertEqual(line.filter { $0 == 0x0A }.count, 1)
            XCTAssertEqual(line.last, 0x0A)
            let message = try XCTUnwrap(try JSONSerialization.jsonObject(with: line) as? [String: Any])["message"] as? [String: Any]
            return try XCTUnwrap(message?["content"] as? [[String: Any]])
        }
        let all = try content(ClaudeCode.message("What?", about: "<now>\n</now>\n", jpeg: Data([1, 2, 3]), kept: true))
        XCTAssertEqual(all.map { $0["type"] as? String }, ["image", "text", "text"])
        XCTAssertEqual(all.map { $0["cache_control"] != nil }, [false, true, false])   // what stays the same, and not the question
        XCTAssertEqual(all[2]["text"] as? String, "What?")
        XCTAssertEqual(try content(ClaudeCode.message("What?", about: "<now>", jpeg: nil, kept: false)).map { $0["cache_control"] != nil }, [false, false])
    }

    func testAMarkThatIsRefusedIsLeftOut() throws {
        // Claude Code lets its own part be kept for a shorter time: the service refuses the longer mark after it.
        let claude = try standIn(#"""
        case "$(cat)" in
        *cache_control*) echo '{"type":"result","is_error":true,"result":"API Error: 400 messages.0.content.1.cache_control.ttl: must not come after"}';;
        *) echo '{"type":"result","is_error":false,"result":"without it"}';;
        esac
        """#)
        XCTAssertEqual(try claude.ask("?", about: "now", brief: "b", model: .opus).text, "without it")
        let other = try standIn(#"cat > /dev/null; echo '{"type":"result","is_error":true,"result":"API Error: 529 overloaded"}'"#)
        XCTAssertThrowsError(try other.ask("?", about: "now", brief: "b", model: .opus)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .refused("API Error: 529 overloaded")) }
    }

    func testAStreamThatFails() throws {
        let out = try standIn(#"echo '{"type":"system"}'; echo '{"type":"result","is_error":true,"result":"Not logged in · Please run /login"}'"#)
        XCTAssertThrowsError(try out.ask("?", brief: "b", jpeg: Data([1]), model: .opus)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .notSignedIn) }
        let old = try standIn("echo \"error: unknown option '--input-format'\" >&2; exit 1")
        XCTAssertThrowsError(try old.ask("?", brief: "b", jpeg: Data([1]), model: .opus)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .tooOld) }
    }
}
