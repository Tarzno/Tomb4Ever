import XCTest
@testable import T4PCore

/// Phase 9, part 1: the facts of a level as the engine prints them, and the answers made from them. The level here
/// is made up: Lara stands in the middle of room 0, the doors around her. What the engine says of real levels is
/// proven against the savegames themselves (LevelHintsDumpTests, tools/by_log/s1294).
final class LevelHintsTests: XCTestCase {
    /// One square is 1024; Lara at (10240, 0, 10240).
    private func item(_ index: Int, _ kind: String, x: Int, z: Int, y: Int = 0, flags: Int = 0, state: Int = 0, status: Int = 0, _ more: String = "") -> String {
        #"{"i":\#(index),"slot":\#(300 + index),"kind":"\#(kind)","at":[0,\#(10240 + x * 1024),\#(y),\#(10240 + z * 1024)],"flags":\#(flags),"state":\#(state),"status":\#(status)\#(more)}"#
    }

    private func trigger(_ type: Int, setup: Int = 0x3E00, _ acts: String, on: String = "[3,5,0]", _ more: String = "") -> String {
        #"{"room":0,"type":\#(type),"setup":\#(setup)\#(more),"do":[\#(acts)],"on":[\#(on)]}"#
    }

    private func hints(items: [String], triggers: [String] = [], known: Bool = true, _ more: String = "") throws -> LevelHints {
        let json = #"{"facts":1,"slot":\#(known ? 4 : -1),"level":2,"name":"The Test","known":\#(known),"here":\#(known),"trng":true,"lara":[0,10240,0,10240],"rooms":[[0,0,0,-4096,20,20,0,-1]],"items":[\#(items.joined(separator: ","))],"triggers":[\#(triggers.joined(separator: ","))]\#(more)}"#
        return LevelHints(try LevelFacts.parse(output: Data(("the log\n" + LevelFacts.marker + json + "\nmore log\n").utf8)))
    }

    func testAnAnswerAmongTheLogAndARefusal() throws {
        let hints = try hints(items: [])
        XCTAssertEqual(hints.facts.level, 2)
        XCTAssertEqual(hints.facts.name, "The Test")
        XCTAssertThrowsError(try LevelFacts.parse(output: Data("T4P_FACTS: {\"facts\":1,\"error\":\"Savegame 3 could not be loaded.\"}\n".utf8))) {
            XCTAssertEqual($0 as? EngineInfo.Problem, .engine("Savegame 3 could not be loaded."))
        }
        XCTAssertThrowsError(try LevelFacts.parse(output: Data([0x41, 0xFF, 0x0A])))
    }

    func testALeverAndItsPlace() throws {
        let hints = try hints(items: [item(1, "door", x: 0, z: 4), item(2, "switch", x: 3, z: 0, y: -2048)], triggers: [trigger(2, "[0,2],[0,1]")])
        XCTAssertEqual(hints.doors.count, 1)
        XCTAssertFalse(hints.doors[0].isOpen)
        XCTAssertEqual(HintText.turns(for: hints.doors[0], in: hints), [
            .init(ask: "What opens it?", answer: "A lever or switch."), .init(ask: "Where?", answer: "3 squares east, 2 higher.")])
    }

    func testTwoLeversTogether() throws {
        // The first lever is pulled: its share of the five switches is set at the door.
        let hints = try hints(items: [item(1, "door", x: 0, z: 4, flags: 0x0200), item(2, "switch", x: 3, z: 0), item(3, "switch", x: 0, z: -6)],
                              triggers: [trigger(2, setup: 0x0200, "[0,2],[0,1]"), trigger(2, setup: 0x3C00, "[0,3],[0,1]")])
        let door = hints.doors[0]
        XCTAssertTrue(door.needsSeveral)
        XCTAssertEqual(door.openers.filter(\.done).count, 1)
        let turns = HintText.turns(for: door, in: hints)
        XCTAssertEqual(turns.map(\.answer), ["2 levers or switches together (1 left).", "• Lever: 6 squares south."])
    }

    func testALockAndItsKey() throws {
        let door = item(1, "door", x: 0, z: 4), lock = item(2, "keyhole", x: 0, z: 3, #","fits":203,"needs":"Jail Key""#)
        let key = #"{"i":3,"slot":203,"kind":"quest","at":[0,8192,0,10240],"flags":0,"state":0,"status":0,"name":"Jail\nKey","taken":0}"#
        var found = try hints(items: [door, lock, key], triggers: [trigger(3, "[0,2],[0,1]")])
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.answer),
                       ["A lock for “Jail Key” - you do not have it yet.", "3 squares north.", "2 squares west."])
        // In the bag.
        found = try hints(items: [door, lock, key.replacingOccurrences(of: #""taken":0"#, with: #""taken":1"#)], triggers: [trigger(3, "[0,2],[0,1]")], #","bag":[[203,1,"Jail Key"]]"#)
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.answer), ["A lock for “Jail Key” - you have it.", "3 squares north."])
        XCTAssertEqual(found.questTaken, ["Jail Key"])
        // Used: the lock is idle again, the door's switches tell it.
        found = try hints(items: [item(1, "door", x: 0, z: 4, flags: 0x3E20, state: 1), lock], triggers: [trigger(3, "[0,2],[0,1]")])
        XCTAssertTrue(found.doors[0].isOpen)
        XCTAssertEqual(found.key(for: found.doors[0].openers[0]), .used)
    }

    func testAKeypadAndItsNumber() throws {
        let door = item(1, "door", x: 0, z: 4), pad = item(2, "keypad", x: 0, z: 3, #","ocb":1943"#)
        var found = try hints(items: [door, pad], triggers: [trigger(3, "[0,2],[0,1]")])
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.answer), ["A keypad that wants a number.", "3 squares north.", "1943."])
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.ask), ["What opens it?", "Where?", "What is the number?"])
        // The right number was typed.
        found = try hints(items: [door, pad.replacingOccurrences(of: #""status":0"#, with: #""status":2"#)], triggers: [trigger(3, "[0,2],[0,1]")])
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.ask), ["What opens it?", "Where?"])
    }

    func testADummyTriggerOpensNothingAndAnAntiTriggerOpensADoorPlacedOpen() throws {
        let dummy = try hints(items: [item(1, "trapdoor", x: 0, z: 4)], triggers: [trigger(8, "[0,1]")])
        XCTAssertFalse(dummy.doors[0].isExplained)
        XCTAssertTrue(HintText.turns(for: dummy.doors[0], in: dummy).isEmpty)

        let triggers = [trigger(0, "[0,1]", on: "[4,10,0],[9,10,0]"), trigger(9, "[0,1]", on: "[14,10,0]")]
        let plain = try hints(items: [item(1, "door", x: 0, z: 4)], triggers: triggers)
        XCTAssertEqual(HintText.turns(for: plain.doors[0], in: plain).map(\.answer), ["A spot that Lara walks over.", "Right here."])
        let reversed = try hints(items: [item(1, "door", x: 0, z: 4, flags: 0x7E00)], triggers: triggers, known: false)
        XCTAssertFalse(reversed.doors[0].isOpen)   // all switches set shuts a door placed open
        XCTAssertEqual(HintText.turns(for: reversed.doors[0], in: reversed).map(\.answer).last, "5 squares east.")
    }

    func testTheWayThroughTheScript() throws {
        // A floor trigger performs TriggerGroup 7, which starts Organizer 3, whose group 9 opens the door (action 43),
        // and calls itself on the way.
        let more = #","groups":{"7":[[0,8192,127,3,-1],[0,8192,118,7,-1]],"9":[[0,20480,55,43,1],[5,20480,55,43,2]]},"organizers":{"3":[9,7]},"globals":[{"id":1,"type":3,"flags":0,"param":12,"cond":65535,"do":9,"else":65535,"off":0,"item":4}]"#
        let found = try hints(items: [item(1, "door", x: 0, z: 4), item(2, "door", x: 0, z: 9), item(4, "enemy", x: 0, z: -2)],
                              triggers: [trigger(5, "[9,118,7]", on: "[10,12,0]")], more)
        XCTAssertEqual(found.doors[0].openers.count, 2)
        XCTAssertTrue(found.doors[0].openers.allSatisfy(\.scripted))
        XCTAssertFalse(found.doors[1].isExplained)   // a plugin's own step is not TRNG's action 43
        let answer = HintText.turns(for: found.doors[0], in: found).map(\.answer)
        XCTAssertEqual(answer[0], "Any one of these:\n• The death of an enemy.\n• A spot that something other than Lara has to reach (a pushed block, a rolling ball, a creature).")
        XCTAssertEqual(answer[1], "• The enemy: 2 squares south.\n• Spot: 3 squares north.")
    }

    func testTheCrowbarAndTheTimedDoor() throws {
        let bar = #"{"i":2,"slot":246,"kind":"quest","at":[0,10240,0,12288],"flags":0,"state":0,"status":0,"name":"Crowbar","taken":0}"#
        let found = try hints(items: [item(1, "door", x: 0, z: 4, #","ocb":2"#), bar])
        XCTAssertEqual(HintText.turns(for: found.doors[0], in: found).map(\.answer),
                       ["Lara forces it open with the crowbar. You do not have it.", "2 squares north."])
        let timed = try hints(items: [item(1, "door", x: 0, z: 4), item(2, "switch", x: 1, z: 0)], triggers: [trigger(2, setup: 0x3E08, "[0,2],[0,1]")])
        XCTAssertEqual(HintText.turns(for: timed.doors[0], in: timed)[0].answer, "A lever or switch - it opens for 8 seconds only.")
    }

    func testSecretsAndPickups() throws {
        func thing(_ index: Int, _ name: String, x: Int, status: Int = 0, taken: Int = 0) -> String {
            item(index, "supply", x: x, z: 0, status: status, #","name":"\#(name)","taken":\#(taken)"#)
        }
        let found = try hints(items: [thing(1, "Flares", x: 6), thing(2, "Medipack", x: 2), thing(3, "Uzi Ammo", x: 1, status: 3), thing(4, "Key", x: 0, status: 3),
                                      thing(5, "Shotgun", x: 8, taken: 1), item(6, "enemy", x: 4, z: 0, #","carries":4"#)],
                              triggers: [trigger(0, "[10,1]", on: "[2,10,0]"), trigger(0, "[10,2]", on: "[18,10,0]"), trigger(0, "[9,404,3]", on: "[1,1,0]")], #","secrets":2"#)
        XCTAssertEqual(found.secrets.map(\.id), [1, 2, 3])
        XCTAssertEqual(found.secrets.map(\.found), [true, true, false])   // 2: its shotgun is gone, whatever the mask says
        XCTAssertEqual(found.pickups.map(\.name), ["Medipack", "Key", "Flares"])
        XCTAssertEqual(found.pickups.map(\.carried), [false, true, false])
        XCTAssertEqual(found.pickupsToCome, 1)
        XCTAssertEqual(found.pickupsTaken, 1)
    }

    func testDirections() {
        func way(_ x: Int, _ y: Int, _ z: Int) -> String { HintText.way(from: .init(room: 0, x: 0, y: 0, z: 0), to: .init(room: 1, x: x, y: y, z: z), by: .usual) }
        XCTAssertEqual(way(0, 0, 1024), "1 square north")
        XCTAssertEqual(way(5120, 0, 0), "5 squares east")
        XCTAssertEqual(way(-3072, 0, -3072), "4 squares southwest")
        XCTAssertEqual(way(-2048, -3072, 2048), "3 squares northwest, 3 higher")
        XCTAssertEqual(way(0, 2048, 0), "right here, 2 squares lower")
        XCTAssertEqual(way(200, 256, 100), "right here")
        XCTAssertEqual(way(0, 512, 2048), "2 squares north")   // a step is no storey
    }

    /// The compasses the games have (log 1351), each as its needle was seen in the game: +z, +x, -z, -x.
    func testTheGamesOwnCompass() throws {
        func compass(_ json: String) throws -> LevelFacts.Compass { try JSONDecoder().decode(LevelFacts.Compass.self, from: Data(json.utf8)) }
        let ways = [(0, 1024), (1024, 0), (0, -1024), (-1024, 0)]
        for (json, letters, mirrored) in [(#"["+z","+x"]"#, ["north", "east", "south", "west"], false),    // tomb4's own
                                          (#"["-z","+x"]"#, ["south", "east", "north", "west"], true),     // The Quest of Gold
                                          (#"["+z","-x"]"#, ["north", "west", "south", "east"], true),     // Redux, TRBiohazard, the Monastery
                                          (#"["+x","+z"]"#, ["east", "north", "west", "south"], true)] {   // Shadow of Darkness
            let by = try compass(json)
            XCTAssertEqual(by.isMirrored, mirrored, json)
            for (way, letter) in zip(ways, letters) {
                XCTAssertEqual(HintText.way(from: .init(room: 0, x: 0, y: 0, z: 0), to: .init(room: 0, x: way.0, y: 0, z: way.1), by: by), "1 square \(letter)", json)
            }
        }
        // The seventh sphere of The Quest of Gold's level 8 from the roof of the Portal: northwest, as the walkthrough has it.
        XCTAssertEqual(HintText.way(from: .init(room: 0, x: 40000, y: -4096, z: 54000), to: .init(room: 0, x: 32256, y: -3530, z: 46592), by: try compass(#"["-z","+x"]"#)),
                       "10 squares northwest")
        XCTAssertThrowsError(try compass(#"["+z","-z"]"#))
        XCTAssertThrowsError(try compass(#"["up","+x"]"#))
    }
}

final class WalkthroughTests: XCTestCase {
    private let page = """
    <html><head><meta http-equiv=Content-Type content="text/html; charset=windows-1252"><style>p {color:red}</style></head>
    <body><p class=MsoNormal><b><span style='font-size:18.0pt'>THE GREAT
    TOMB</span></b></p><p>Walkthrough by Ada and revised by the author.</p>
    <table><tr><td><p><a href="#2">2 - The Upper Floors.</a></p></td></tr></table>
    <p><b>Level 1: BEHIND THE FALLS</b></p><p>Go N and get the <b>Rusty </b><b>Key</b>&nbsp;. You will need the Gold Coin later.<!-- not this --></p>
    <p>Push the block &amp; climb. \(String(repeating: "Walk on. ", count: 60))</p><p>&nbsp;</p>
    <p><u>2 - The Upper Floors.</u></p><p>Here is the <b>Gold Coin</b>.<br>Then the exit.\(String(repeating: " Walk on.", count: 60))</p>
    <h3>Level 3 - Before the Falls</h3><p>The end&#8230;\(String(repeating: " Walk on.", count: 60))</p></body></html>
    """

    func testThePageAsText() throws {
        let walk = Walkthrough(html: page)
        XCTAssertEqual(walk.author, "Ada")
        XCTAssertEqual(walk.paragraphs[0].text, "THE GREAT TOMB")
        XCTAssertTrue(walk.paragraphs[0].isHeading)
        let key = try XCTUnwrap(walk.paragraphs.first { $0.text.contains("Rusty") })
        XCTAssertEqual(key.text, "Go N and get the Rusty Key . You will need the Gold Coin later.")
        XCTAssertEqual(key.runs.filter(\.bold).map(\.text), ["Rusty Key"])
        XCTAssertFalse(key.isHeading)
        XCTAssertTrue(walk.paragraphs.contains { $0.text.hasPrefix("Push the block & climb.") })
        XCTAssertTrue(walk.paragraphs.contains { $0.text.hasPrefix("The end…") })
        XCTAssertFalse(walk.paragraphs.contains { $0.text.contains("not this") || $0.text.contains("color") })
    }

    func testTheLevelsOfThePage() throws {
        let walk = Walkthrough(html: page)
        let sections = walk.sections(levels: [(1, "Behind the Falls"), (2, "The Upperfloors"), (3, "Cutscene 1"), (4, "Before the Falls")])
        XCTAssertEqual(sections.map(\.level), [0, 1, 2, 4])
        XCTAssertEqual(sections.map { walk.paragraphs[$0.paragraphs.lowerBound].text }, ["THE GREAT TOMB", "Level 1: BEHIND THE FALLS", "2 - The Upper Floors.", "Level 3 - Before the Falls"])
        XCTAssertEqual(sections.last?.paragraphs.upperBound, walk.paragraphs.count)
        // One level: the whole page. No level named: the whole page as well.
        XCTAssertEqual(walk.sections(levels: [(7, "Anything")]).map(\.paragraphs), [0..<walk.paragraphs.count])
        XCTAssertEqual(walk.sections(levels: [(1, "Atlantis"), (2, "Colosseum")]).map(\.level), [0])
    }

    func testWhereThePlayerIs() throws {
        let walk = Walkthrough(html: page)
        let sections = walk.sections(levels: [(1, "Behind the Falls"), (2, "The Upper Floors"), (4, "Before the Falls")])
        let first = try XCTUnwrap(sections.first { $0.level == 1 }), second = try XCTUnwrap(sections.first { $0.level == 2 })
        XCTAssertEqual(walk.latest(of: ["Rusty Key", "Secret", "Crowbar"], in: first.paragraphs)?.name, "Rusty Key")
        XCTAssertEqual(walk.latest(of: ["Gold Coin"], in: second.paragraphs).map { walk.paragraphs[$0.paragraph].text }, "Here is the Gold Coin.")
        XCTAssertNil(walk.latest(of: ["Secret", "Crowbar"], in: first.paragraphs))
        // Opened with the heading and enough text to say something; a step forward takes a heading along.
        XCTAssertTrue(walk.paragraphs[walk.opening(of: first.paragraphs)].text.hasPrefix("Push the block"))
        XCTAssertTrue(walk.paragraphs[walk.next(after: 0, in: 0..<walk.paragraphs.count)].text.hasPrefix("Walkthrough by"))
        let before = second.paragraphs.lowerBound - 1
        XCTAssertEqual(walk.paragraphs[walk.next(after: before, in: 0..<walk.paragraphs.count)].text, "Here is the Gold Coin.")
        XCTAssertEqual(walk.next(after: walk.paragraphs.count - 1, in: 0..<walk.paragraphs.count), walk.paragraphs.count - 1)
    }
}
