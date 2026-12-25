import XCTest
@testable import T4PCore

/// Phase 9, part 2 (log 1296): what Claude is told about a level, how Claude Code is called, and what becomes of its
/// answer. A script stands in for the program; the answers of the real one were measured by hand (tools/by_log/s1295, s1296).
final class AskTests: XCTestCase {
    // MARK: a level

    private func item(_ index: Int, slot: Int? = nil, _ kind: String, x: Int, z: Int, y: Int = 0, room: Int = 0, flags: Int = 0, state: Int = 0, _ more: String = "") -> String {
        #"{"i":\#(index),"slot":\#(slot ?? 300 + index),"kind":"\#(kind)","at":[\#(room),\#(10240 + x * 1024),\#(y),\#(10240 + z * 1024)],"flags":\#(flags),"state":\#(state),"status":0\#(more)}"#
    }

    private func thing(_ index: Int, _ kind: String, _ name: String, x: Int, taken: Bool) -> String {
        item(index, slot: kind == "quest" ? 200 + index : 360 + index, kind, x: x, z: 0, #","name":"\#(name)","taken":\#(taken ? 1 : 0)"#)
    }

    private func facts(items: [String], triggers: [String] = [], known: Bool = true, _ more: String = "") throws -> LevelFacts {
        // Lara at (10240, 0, 10240) in room 0; room 1 lies under it.
        let json = #"{"facts":1,"slot":\#(known ? 4 : -1),"level":2,"name":"The Test","known":\#(known),"here":\#(known),"trng":true,"lara":[0,10240,0,10240],"rooms":[[0,0,0,-4096,20,20,0,-1],[0,0,4096,0,20,20,0,-1]],"items":[\#(items.joined(separator: ","))],"triggers":[\#(triggers.joined(separator: ","))]\#(more)}"#
        return try LevelFacts.parse(output: Data((LevelFacts.marker + json + "\n").utf8))
    }

    private func trigger(_ type: Int, room: Int = 0, setup: Int = 0x3E00, _ acts: String, on: String) -> String {
        #"{"room":\#(room),"type":\#(type),"setup":\#(setup),"do":[\#(acts)],"on":[\#(on)]}"#
    }

    // MARK: targets

    func testATargetSetsOffWhatItsSquareNames() throws {
        // As The Quest of Gold has it: the trigger names the door first, where a lever's names the lever. The target hangs
        // three squares east; Lara's squares are 10, 10.
        let door = item(1, "door", x: 0, z: 4), target = item(2, slot: 313, "switch", x: 3, z: 0, y: -2048)
        let found = LevelHints(try facts(items: [door, target], triggers: [trigger(2, "[0,1]", on: "[13,10,0]")]))
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found), [
            .init(ask: "What opens it?", answer: "Something that has to be shot."), .init(ask: "Where?", answer: "3 squares east, 2 higher.")])
        // The usual way, over a room below; the target was shot.
        let shot = LevelHints(try facts(items: [door, item(2, slot: 312, "switch", x: 3, z: 0, y: -2048, flags: 0x3E60)],
                                        triggers: [trigger(2, room: 1, "[0,2],[0,1]", on: "[13,10,16]"), trigger(0, "[0,1]", on: "[2,2,0]")]))
        XCTAssertEqual(shot.doors[0].openers.map(\.kind), [.target, .walk])
        XCTAssertTrue(shot.doors[0].openers[0].done)
        XCTAssertTrue(HintText.turns(for: shot.doors[0], in: shot)[0].answer.contains("Something that has to be shot - done already."))
    }

    func testAnEnemyInTheLeversPlaceIsNoLever() throws {
        let found = LevelHints(try facts(items: [item(1, "door", x: 0, z: 4), item(2, "enemy", x: 3, z: 0)], triggers: [trigger(2, "[0,2],[0,1]", on: "[13,10,0]")]))
        XCTAssertFalse(found.doors[0].isExplained)
    }

    // MARK: what is told

    private func page(_ paragraphs: [String]) -> Walkthrough {
        Walkthrough(html: "<body>" + paragraphs.map { "<p>\($0)</p>" }.joined() + "</body>")
    }

    func testTheBrief() throws {
        let lever = item(5, "switch", x: 0, z: -3, flags: 0x3E20, state: 1), target = item(6, slot: 313, "switch", x: 2, z: 0)
        let now = try facts(items: [item(1, "door", x: 0, z: 4), lever, target, thing(3, "supply", "Uzi Ammo", x: 0, taken: true), thing(4, "supply", "Uzi Ammo", x: 0, taken: true),
                                    thing(7, "quest", "Jail Key", x: 5, taken: true), thing(8, "supply", "Flares", x: 9, taken: false)], #","bag":[[207,1,"Jail Key"]]"#)
        let start = try facts(items: [item(5, "switch", x: 0, z: -3, state: 1)], known: false)
        let walk = page(["Before.", "The Test", "Take the <b>Jail Key</b>.", "Go on."])
        let brief = LevelBrief(game: "A Game", hints: LevelHints(now), built: start, walk: walk, section: 1..<4)
        let text = brief.text
        XCTAssertTrue(text.hasPrefix(LevelBrief.rules))
        XCTAssertTrue(text.contains("<walkthrough>\n[0] The Test\n[1] Take the Jail Key.\n[2] Go on.\n</walkthrough>"))
        XCTAssertFalse(text.contains("Before."))
        XCTAssertTrue(text.contains("the walkthrough mentions last is “Jail Key”, in paragraph [1]."))
        XCTAssertTrue(text.contains("- Uzi Ammo x2, right here\n- Jail Key, 5 squares east\n"))
        XCTAssertTrue(text.contains("- 3 squares south: used\n"))          // pulled twice: the state is as at the start
        XCTAssertTrue(text.contains("Targets that Lara has to shoot:\n- 2 squares east: not shot\n"))
        XCTAssertTrue(text.contains("- door D1, 4 squares north: SHUT. Nothing in the level's data says what opens it.\n"))
        XCTAssertTrue(text.contains("Still lying in the level:\n- Flares, 9 squares east\n"))
        XCTAssertEqual(text, brief.text)
    }

    func testALevelWithoutSavegameOrWalkthrough() throws {
        let text = LevelBrief(game: "A Game", hints: LevelHints(try facts(items: [item(5, "switch", x: 0, z: 1)], known: false))).text
        XCTAssertTrue(text.contains("has no walkthrough for this level"))
        XCTAssertTrue(text.contains("everything is as at its start"))
        XCTAssertTrue(text.contains("- 1 square north: not used\n"))
        XCTAssertFalse(text.contains("Picked up so far"))
    }

    func testALongPageIsCutAroundThePlayersPlace() throws {
        let long = String(repeating: "word ", count: 400)
        var paragraphs = (0..<200).map { "\($0) \(long)" }
        paragraphs[150] = "Take the <b>Jail Key</b>."
        let hints = LevelHints(try facts(items: [thing(7, "quest", "Jail Key", x: 5, taken: true)]))
        let text = LevelBrief(game: "A Game", hints: hints, walk: page(paragraphs), section: 0..<200, isWholePage: true).text
        XCTAssertLessThan(text.count, LevelBrief.mostText + 8000)
        XCTAssertGreaterThan(text.count, LevelBrief.mostText - 5000)
        XCTAssertTrue(text.contains("\n[150] Take the Jail Key.\n"))
        XCTAssertTrue(text.contains("\n[180] "))
        XCTAssertFalse(text.contains("\n[100] "))
        XCTAssertTrue(text.contains("not divided by levels"))
    }

    func testWhatWasSaidBefore() {
        XCTAssertEqual(LevelBrief.prompt("Where?"), "Where?")
        let prompt = LevelBrief.prompt("And then?", after: [("Where?", "North [3].")])
        XCTAssertTrue(prompt.contains("Question: Where?\nYour answer: North [3].\n"))
        XCTAssertTrue(prompt.hasSuffix("\n\nAnd then?"))
    }

    // MARK: the answer

    func testTheAnswersMarks() {
        XCTAssertEqual(AnswerText.markdown("Use the Orb [38]. You have it [save].", paragraphs: 40), "Use the Orb [\\[38\\]](t4p-walkthrough:38). You have it.")
        XCTAssertEqual(AnswerText.markdown("Both [3][save], [4, 5]", paragraphs: 5), "Both [\\[3\\]](t4p-walkthrough:3), [\\[4\\]](t4p-walkthrough:4)")
        XCTAssertEqual(AnswerText.markdown("- one [99]\n  - two\n**bold** [sic] [", paragraphs: 5), "• one\n  • two\n**bold** \\[sic] \\[")
        XCTAssertEqual(AnswerText.markdown("See [2–4].", paragraphs: 5), "See [\\[2\\]](t4p-walkthrough:2)[\\[4\\]](t4p-walkthrough:4).")
    }

    func testModelNames() {
        XCTAssertEqual(ClaudeCode.name(ofModel: "claude-opus-5-6"), "Claude Opus 5.6")
        XCTAssertEqual(ClaudeCode.name(ofModel: "claude-sonnet-5"), "Claude Sonnet 5")
        XCTAssertEqual(ClaudeCode.name(ofModel: "claude-haiku-4-5-20251001"), "Claude Haiku 4.5")
        XCTAssertEqual(ClaudeCode.name(ofModel: "claude-opus-5-6[1m]"), "Claude Opus 5.6")
        XCTAssertEqual(ClaudeCode.name(ofModel: "other"), "other")
    }

    func testWhatClaudeCodeSays() throws {
        func read(_ text: String, errors: String = "") throws -> ClaudeCode.Answer { try ClaudeCode.answer(Data(text.utf8), errors: errors, seconds: 2) }
        XCTAssertEqual(try read(#"{"is_error":false,"result":" Go north. ","modelUsage":{"claude-haiku-5-5":{"outputTokens":3},"claude-opus-5-6":{"outputTokens":90}}}"#),
                       .init(text: "Go north.", model: "Claude Opus 5.6", seconds: 2))
        func problem(_ text: String, _ errors: String = "") -> ClaudeCode.Problem? {
            do { _ = try read(text, errors: errors) } catch { return error as? ClaudeCode.Problem }
            return nil
        }
        XCTAssertEqual(problem(#"{"is_error":true,"result":"Not logged in · Please run /login"}"#), .notSignedIn)
        XCTAssertEqual(problem(#"{"is_error":true,"result":"You've hit your limit"}"#), .refused("You've hit your limit"))
        XCTAssertEqual(problem(#"{"is_error":false,"subtype":"error_max_budget_usd"}"#), .noAnswer("error_max_budget_usd"))
        XCTAssertEqual(problem("", "error: unknown option '--safe-mode'\n"), .tooOld)
        XCTAssertEqual(problem("", "dyld: missing\nmore"), .noAnswer("dyld: missing"))
    }

    // MARK: the program

    private func folder() throws -> URL {
        let url = FileManager.default.temporaryDirectory.appendingPathComponent("t4p-ask-test-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        addTeardownBlock { try? FileManager.default.removeItem(at: url) }
        return url
    }

    private func program(_ script: String, in folder: URL, _ path: String = "claude") throws -> URL {
        let url = folder.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try ("#!/bin/sh\n" + script + "\n").write(to: url, atomically: true, encoding: .utf8)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: url.path)
        return url
    }

    func testTheCall() throws {
        let folder = try folder()
        let stand = try program("""
        d="\(folder.path)"
        for a in "$@"; do printf '%s\\n' "$a"; done > "$d/args"
        cat > "$d/question"; pwd > "$d/cwd"; ls -A > "$d/listing"; env > "$d/env"
        while [ $# -gt 1 ]; do [ "$1" = "--system-prompt-file" ] && cp "$2" "$d/brief"; shift; done
        printf '%s' '{"is_error":false,"result":"Yes [1].","modelUsage":{"claude-opus-5-6":{"outputTokens":5}}}'
        """, in: folder)
        let answer = try ClaudeCode(program: stand).ask("- is this a question?", brief: "the brief ü", model: .opus,
                                                        environment: ["PATH": "/usr/bin:/bin", "HOME": "/Users/x", "CLAUDECODE": "1", "CLAUDE_CONFIG_DIR": "/c"])
        XCTAssertEqual(answer.text, "Yes [1].")
        func read(_ name: String) throws -> String { try String(contentsOf: folder.appendingPathComponent(name), encoding: .utf8) }
        XCTAssertEqual(try read("question"), "- is this a question?")
        XCTAssertEqual(try read("brief"), "the brief ü")
        XCTAssertEqual(try read("listing"), "")   // an empty folder: no file of ours or the player's in it
        let arguments = try read("args")
        XCTAssertTrue(arguments.hasPrefix("-p\n--safe-mode\n--tools\n\n--strict-mcp-config\n--no-session-persistence\n"))
        XCTAssertFalse(arguments.contains("question"))
        let environment = try read("env")
        XCTAssertFalse(environment.contains("CLAUDECODE"))
        XCTAssertTrue(environment.contains("CLAUDE_CONFIG_DIR=/c"))
        let cwd = try read("cwd").trimmingCharacters(in: .newlines)
        XCTAssertFalse(FileManager.default.fileExists(atPath: cwd))   // tidied away
    }

    func testStoppedAndTooLong() throws {
        let slow = ClaudeCode(program: try program("exec sleep 20", in: try folder()))
        let run = ClaudeCode.Run()
        DispatchQueue.global().asyncAfter(deadline: .now() + 0.3) { run.stop() }
        let began = Date()
        XCTAssertThrowsError(try slow.ask("?", brief: "", model: .opus, run: run)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .stopped) }
        XCTAssertThrowsError(try slow.ask("?", brief: "", model: .opus, run: run)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .stopped) }
        XCTAssertThrowsError(try slow.ask("?", brief: "", model: .opus, patience: 0.3)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .tooLong) }
        XCTAssertLessThan(Date().timeIntervalSince(began), 10)
        // One that ends at once without reading a long question.
        let deaf = ClaudeCode(program: try program("echo no >&2; exit 3", in: try folder()))
        XCTAssertThrowsError(try deaf.ask(String(repeating: "x", count: 300_000), brief: "", model: .opus)) { XCTAssertEqual($0 as? ClaudeCode.Problem, .noAnswer("no")) }
    }

    func testFindingTheProgram() throws {
        let home = try folder(), none = ["PATH": "/nowhere"]
        let own = try program("", in: home, ".local/bin/claude")
        XCTAssertEqual(ClaudeCode.locate(environment: none, home: home)?.program.path, own.path)
        XCTAssertNil(ClaudeCode.locate(environment: ["T4P_CLAUDE": home.appendingPathComponent("nothing").path], home: home))
        XCTAssertEqual(ClaudeCode.locate(environment: ["T4P_CLAUDE": own.path], home: URL(fileURLWithPath: "/nowhere"))?.program.path, own.path)
    }
}
