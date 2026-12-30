import XCTest
@testable import T4PCore

/// Phase 4: what the info pane is made of.
final class InfoTests: XCTestCase {
    var scratch: URL!

    static let manager = URL(fileURLWithPath: #filePath)
        .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory
            .appendingPathComponent("t4pcore-info-" + UUID().uuidString).resolvingSymlinksInPath()
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    func write(_ text: String, _ path: String, encoding: String.Encoding = .utf8) throws -> URL {
        let url = scratch.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try text.data(using: encoding)!.write(to: url)
        return url
    }

    func level(_ index: Int, _ name: String, file: Bool = true, present: Bool = true) -> EngineInfo.Level {
        EngineInfo.Level(index: index, name: name, file: file ? "data/l\(index).tr4" : nil, present: present)
    }

    func save(_ slot: Int, _ name: String) -> SaveGame {
        SaveGame(url: URL(fileURLWithPath: "/nowhere/savegame.\(slot)"), slot: slot, name: name, counter: slot, played: 60 * slot, modified: .distantPast)
    }

    // MARK: the journal

    static let journal = """
    {"t":1000,"e":"session","last_level":3}
    {"t":1010,"e":"level","level":1,"name":"The Gate","how":"new"}
    {"t":1310,"e":"left","level":1,"how":"finished","to":2}
    {"t":1310,"e":"level","level":2,"name":"Lara\\u0092s Pit","how":"next"}
    {"t":1400,"e":"left","level":2,"how":"finished","to":0}
    {"t":1500,"e":"quit"}
    {"t":2000,"e":"session","last_level":3}
    {"t":2005,"e":"level","level":2,"name":"Lara\\u0092s Pit","how":"load"}
    {"t":2105,"e":"left","level":2,"how":"title"}
    {"t":2110,"e":"level","level":2,"name":"Lara\\u0092s Pit","how":"load"}
    {"t":2200,"e":"left","level":2,"how":"finished","to":3}
    {"t":2200,"e":"level","level":3,"name":"The End","how":"next"}
    {"t":2260,"e":"lef
    """

    func testTheJournalIsCounted() {
        let progress = GameProgress.parse(Self.journal)
        XCTAssertEqual(progress.sessions, 2)
        XCTAssertEqual(progress.lastLevel, 3)
        // 500 seconds with a quit, 200 to the last whole line of a run that ended without one.
        XCTAssertEqual(progress.seconds, 700)
        XCTAssertEqual(progress.lastPlayed, Date(timeIntervalSince1970: 2200))
        XCTAssertEqual(progress.levels[1]?.visits, 1)
        XCTAssertEqual(progress.levels[1]?.finishes, 1)
        XCTAssertEqual(progress.levels[1]?.seconds, 300)
        XCTAssertEqual(progress.levels[2]?.visits, 3)
        XCTAssertEqual(progress.levels[2]?.finishes, 1)
        XCTAssertEqual(progress.levels[2]?.finishesToTitle, 1)
        XCTAssertEqual(progress.levels[2]?.seconds, 90 + 100 + 90)
        XCTAssertEqual(progress.levels[2]?.name, "Lara’s Pit")   // byte 0x92 of the game's text
        XCTAssertEqual(progress.levels[3]?.visits, 1)
        XCTAssertEqual(progress.levels[3]?.seconds, 0)           // nothing after its start
        XCTAssertFalse(progress.isEmpty)
        XCTAssertTrue(GameProgress.parse("").isEmpty)
        XCTAssertTrue(GameProgress.read(scratch.appendingPathComponent("none.jsonl")).isEmpty)
    }

    func testAFinishToTheTitleEndsTheGameOnlyInItsLastLevel() {
        // Level 2 led to the title: a fall, not the end (The Quest of Gold floors its pits that way).
        XCTAssertNil(GameProgress.parse(Self.journal).gameEnded(in: [3]))
        let ended = GameProgress.parse(Self.journal + "\n{\"t\":2300,\"e\":\"left\",\"level\":3,\"how\":\"finished\",\"to\":0}\n")
        XCTAssertEqual(ended.gameEnded(in: ended.ends(levels: nil, map: nil)), Date(timeIntervalSince1970: 2300))
        XCTAssertNil(ended.gameEnded(in: []))
        // The credits are the end wherever they roll.
        let credits = GameProgress.parse("{\"t\":5,\"e\":\"level\",\"level\":4,\"name\":\"x\",\"how\":\"new\"}\n{\"t\":9,\"e\":\"left\",\"level\":4,\"how\":\"finished\",\"to\":0,\"credits\":true}\n")
        XCTAssertEqual(credits.gameEnded(in: [7]), Date(timeIntervalSince1970: 9))
        XCTAssertEqual(credits.sessions, 1)   // a journal that begins in the middle
    }

    // MARK: the levels

    func testLevelsByJournalAndSavegames() {
        let levels = [level(1, "The Gate"), level(2, "Lara\u{92}s Pit"), level(3, "No File", file: false),
                      level(4, "The End"), level(5, "Bonus", present: false)]
        var progress = GameProgress.parse(Self.journal)
        progress.lastLevel = 4
        let rows = LevelRow.rows(levels: levels, progress: progress, saves: [save(0, "the gate "), save(1, "The End"), save(2, "Elsewhere")],
                                 completed: false)
        XCTAssertEqual(rows.map(\.index), [1, 2, 4, 5])            // a script entry without a file is no level
        XCTAssertEqual(rows.map(\.name), ["The Gate", "Lara’s Pit", "The End", "Bonus"])
        XCTAssertEqual(rows.map(\.state), [.completed, .completed, .reached, .notReached])
        XCTAssertEqual(rows.map(\.saves), [1, 0, 1, 0])
        XCTAssertEqual(rows.map(\.present), [true, true, true, false])
        XCTAssertEqual(rows.map(\.seconds), [300, 280, 0, 0])
        XCTAssertEqual(rows.summary, "2 of 3 levels completed")      // nobody can play the one without its file
    }

    func testLevelsBySavegamesAlone() {
        let levels = [level(1, "One"), level(2, "Two"), level(3, "Three"), level(4, "Four")]
        var rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [save(3, "Three")], completed: false)
        XCTAssertEqual(rows.map(\.state), [.guessed, .guessed, .reached, .notReached])
        XCTAssertEqual(rows.summary, "About 2 of 4 levels completed")
        // The player's mark on the whole game: every level counts.
        rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [save(3, "Three")], completed: true)
        XCTAssertEqual(rows.map(\.state), [.passed, .passed, .passed, .passed])
        rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [], completed: false)
        XCTAssertEqual(rows.summary, "4 levels")
        XCTAssertEqual(LevelRow.rows(levels: [level(1, "One")], progress: GameProgress(), saves: [save(1, "One")], completed: false).summary,
                       "1 level, none completed yet")
        XCTAssertEqual([LevelRow]().summary, "No levels")
    }

    /// The share behind the game list's sign: a level finished or passed counts whole, one begun half.
    func testTheShareOfLevelsBehindThePlayer() {
        let levels = [level(1, "One"), level(2, "Two"), level(3, "Three"), level(4, "Four")]
        var rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [save(3, "Three")], completed: false)
        XCTAssertEqual(rows.share, 2.5 / 4)
        XCTAssertEqual(rows.shortSummary, "2 of 4 levels behind you, 1 begun")
        // Playing the first level again - a newer save there - takes nothing away: every save counts.
        rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [save(3, "Three"), save(9, "One")], completed: false)
        XCTAssertEqual(rows.share, 2.5 / 4)
        rows = LevelRow.rows(levels: levels, progress: GameProgress(), saves: [], completed: false)
        XCTAssertEqual(rows.share, 0)
        XCTAssertEqual(LevelRow.rows(levels: [level(1, "One")], progress: GameProgress(), saves: [save(1, "One")], completed: false).share, 0.5)
        XCTAssertEqual([LevelRow]().share, 0)
    }

    func testTheLevelCacheFollowsTheScript() throws {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("t4p-levels-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }
        let game = folder.appendingPathComponent("Game")
        try FileManager.default.createDirectory(at: game, withIntermediateDirectories: true)
        try Data("x".utf8).write(to: game.appendingPathComponent("SCRIPT.DAT"))
        let found = try GameFolder.resolve(game)
        var cache = LevelCache()
        XCTAssertNil(cache.levels(of: found))
        XCTAssertTrue(cache.keep([level(1, "One")], of: found))
        XCTAssertFalse(cache.keep([level(1, "One")], of: found))        // the same again changes nothing
        let root = DataRoot(url: folder.appendingPathComponent("root"))
        cache.write(root: root)
        XCTAssertEqual(LevelCache.read(root: root).levels(of: found), [level(1, "One")])
        // A script that changed: what was read from the old one no longer counts.
        try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSince1970: 1_000_000)], ofItemAtPath: game.appendingPathComponent("SCRIPT.DAT").path)
        XCTAssertNil(LevelCache.read(root: root).levels(of: found))
        // No file yet: an empty cache.
        XCTAssertEqual(LevelCache.read(root: DataRoot(url: folder.appendingPathComponent("none"))), LevelCache())
    }

    func testTwoLevelsOfOneNameShareNoSave() {
        let rows = LevelRow.rows(levels: [level(1, "Village"), level(2, "Cave"), level(3, "Village")], progress: GameProgress(),
                                 saves: [save(1, "Village")], completed: false)
        XCTAssertEqual(rows.map(\.saves), [1, 0, 0])
        XCTAssertEqual(rows.map(\.state), [.reached, .notReached, .notReached])
    }

    func testTheJournalEndOfTheGameCompletesItsLastLevel() {
        let journal = "{\"t\":1,\"e\":\"session\",\"last_level\":2}\n{\"t\":2,\"e\":\"level\",\"level\":2,\"name\":\"Two\",\"how\":\"load\"}\n{\"t\":9,\"e\":\"left\",\"level\":2,\"how\":\"finished\",\"to\":0}\n"
        let rows = LevelRow.rows(levels: [level(1, "One"), level(2, "Two")], progress: GameProgress.parse(journal), saves: [], completed: false)
        XCTAssertEqual(rows.map(\.state), [.guessed, .completed])
    }

    // MARK: the map

    /// The exits of The Quest of Gold: level 28 is played after 11, 5 to 7 are visited from 4, and 27 comes
    /// before 26 and 20. A number that is no level of the game leads to the title.
    static let gold = LevelMap(exits: [
        1: [2], 2: [3], 3: [4], 4: [5, 6, 7, 8], 5: [4], 6: [4], 7: [4], 8: [9, 24, 37], 9: [10], 10: [11, 37], 11: [11, 28],
        12: [13], 13: [14], 14: [15], 15: [16], 16: [16, 17], 17: [18], 18: [18, 19], 19: [27], 20: [21], 21: [22],
        22: [23, 25, 29], 23: [17, 22], 25: [22, 31], 26: [20], 27: [26], 28: [12], 29: [22], 31: [31, 37]])

    var goldLevels: [EngineInfo.Level] { (1...31).map { level($0, "L\($0)", present: $0 != 24 && $0 != 30) } }

    func numbers(_ rows: [LevelRow], _ states: LevelRow.State...) -> [Int] { rows.filter { states.contains($0.state) }.map(\.index) }

    func testTheWayThroughTheGameIsNotTheScriptsOrder() {
        // The journal begins in level 5, which was begun long before.
        let journal = """
        {"t":1000,"e":"session","last_level":31}
        {"t":1000,"e":"level","level":5,"name":"L5","how":"load"}
        {"t":4000,"e":"left","level":5,"how":"finished","to":4}
        {"t":4000,"e":"level","level":4,"name":"L4","how":"next"}
        {"t":4300,"e":"left","level":4,"how":"finished","to":8}
        {"t":4300,"e":"level","level":8,"name":"L8","how":"next"}
        {"t":5000,"e":"left","level":8,"how":"finished","to":0}
        {"t":5000,"e":"level","level":8,"name":"L8","how":"load"}
        {"t":6000,"e":"left","level":8,"how":"finished","to":9}
        {"t":6000,"e":"level","level":9,"name":"L9","how":"next"}
        {"t":6100,"e":"left","level":9,"how":"finished","to":10}
        {"t":6100,"e":"level","level":10,"name":"L10","how":"next"}
        {"t":7000,"e":"left","level":10,"how":"finished","to":11}
        {"t":7000,"e":"level","level":11,"name":"L11","how":"next"}
        {"t":7500,"e":"left","level":11,"how":"finished","to":11}
        {"t":7500,"e":"level","level":11,"name":"L11","how":"next"}

        """
        // Beginning level 11 again is no finish of it.
        var rows = LevelRow.rows(levels: goldLevels, map: Self.gold, progress: GameProgress.parse(journal), saves: [], completed: false)
        XCTAssertEqual(numbers(rows, .completed), [4, 5, 8, 9, 10])
        XCTAssertEqual(numbers(rows, .passed), [1, 2, 3, 6, 7])         // the way here, and what no way leads back to
        XCTAssertEqual(numbers(rows, .reached), [11])
        XCTAssertEqual(rows.summary, "10 of 29 levels completed")

        let onward = journal + """
        {"t":8000,"e":"left","level":11,"how":"finished","to":28}
        {"t":8000,"e":"level","level":28,"name":"L28","how":"next"}
        {"t":9000,"e":"left","level":28,"how":"finished","to":12}
        {"t":9000,"e":"level","level":12,"name":"L12","how":"next"}
        {"t":9500,"e":"quit"}

        """
        let progress = GameProgress.parse(onward)
        rows = LevelRow.rows(levels: goldLevels, map: Self.gold, progress: progress, saves: [save(1, "L12")], completed: false)
        XCTAssertEqual(numbers(rows, .completed), [4, 5, 8, 9, 10, 11, 28])
        XCTAssertEqual(numbers(rows, .passed), [1, 2, 3, 6, 7])
        XCTAssertEqual(numbers(rows, .reached), [12])
        XCTAssertEqual(rows.share, 12.5 / 29)
        XCTAssertEqual(rows.shortSummary, "12 of 29 levels behind you, 1 begun")
        // The time in levels 5 and 4 began before the journal: 5 came from a savegame, and only 4 leads to 5.
        XCTAssertEqual(rows.filter(\.playedBefore).map(\.index), [4, 5])
        XCTAssertEqual(progress.began, Date(timeIntervalSince1970: 1000))
        // Without the map the script's order says 28, as an estimate.
        XCTAssertEqual(LevelRow.rows(levels: goldLevels, progress: progress, saves: [], completed: false).summary, "About 27 of 29 levels completed")
    }

    func testLevelsToChooseFromAreNotBehindBeforeTheWayIsLeft() {
        // A savegame in 6, one of three levels around 4: nothing says that 5 was played.
        var rows = LevelRow.rows(levels: goldLevels, map: Self.gold, progress: GameProgress(), saves: [save(1, "L6")], completed: false)
        XCTAssertEqual(numbers(rows, .passed), [1, 2, 3, 4])
        XCTAssertEqual(numbers(rows, .reached), [6])
        XCTAssertTrue(rows.allSatisfy { !$0.playedBefore })
        // The mark on the whole game: all but what cannot be played.
        rows = LevelRow.rows(levels: goldLevels, map: Self.gold, progress: GameProgress(), saves: [save(1, "L6")], completed: true)
        XCTAssertEqual(numbers(rows, .notReached), [24, 30])
        XCTAssertEqual(rows.share, 1)
        // Nothing played, nothing behind.
        rows = LevelRow.rows(levels: goldLevels, map: Self.gold, progress: GameProgress(), saves: [], completed: false)
        XCTAssertEqual(rows.share, 0)
    }

    func testExitsTheMapDoesNotSee() {
        // No level tells its exit (a plugin ends them): the script's order it is.
        let levels = (1...4).map { level($0, "L\($0)") }
        var rows = LevelRow.rows(levels: levels, map: LevelMap(exits: [1: [], 2: [], 3: [], 4: [99]]), progress: GameProgress(),
                                 saves: [save(1, "L3")], completed: false)
        XCTAssertEqual(rows.map(\.state), [.passed, .passed, .reached, .notReached])
        // The last level of the way tells none, and the next number has its place elsewhere: no way from 3 to 4.
        let side = LevelMap(exits: [1: [2, 4], 2: [3], 3: [], 4: [1]])
        rows = LevelRow.rows(levels: levels, map: side, progress: GameProgress(), saves: [save(1, "L3")], completed: false)
        XCTAssertEqual(rows.map(\.state), [.passed, .passed, .reached, .passed])
        // An exit only the journal saw.
        let journal = "{\"t\":1,\"e\":\"level\",\"level\":1,\"name\":\"L1\",\"how\":\"new\"}\n{\"t\":2,\"e\":\"left\",\"level\":1,\"how\":\"finished\",\"to\":4}\n{\"t\":2,\"e\":\"level\",\"level\":4,\"name\":\"L4\",\"how\":\"next\"}\n"
        rows = LevelRow.rows(levels: levels, map: LevelMap(exits: [1: [2], 2: [3], 3: [4], 4: [99]]), progress: GameProgress.parse(journal),
                             saves: [], completed: false)
        XCTAssertEqual(numbers(rows, .completed), [1])
        XCTAssertEqual(numbers(rows, .reached), [4])
        // A level begun from the title screen (a training house at the end of the script) says nothing of the others.
        let home = "{\"t\":1,\"e\":\"level\",\"level\":4,\"name\":\"L4\",\"how\":\"new\"}\n"
        rows = LevelRow.rows(levels: levels, map: LevelMap(exits: [1: [2], 2: [3], 3: [99], 4: [99]]), progress: GameProgress.parse(home),
                             saves: [], completed: false)
        XCTAssertEqual(rows.map(\.state), [.notReached, .notReached, .notReached, .reached])
    }

    /// A finish to the title ends the game only in a level that leads to no other one.
    func testWhereAGameEnds() {
        func finished(_ level: Int, _ last: Int, credits: Bool = false) -> GameProgress {
            GameProgress.parse("{\"t\":1,\"e\":\"session\",\"last_level\":\(last)}\n{\"t\":2,\"e\":\"level\",\"level\":\(level),\"name\":\"x\",\"how\":\"load\"}\n{\"t\":9,\"e\":\"left\",\"level\":\(level),\"how\":\"finished\",\"to\":0\(credits ? ",\"credits\":true" : "")}\n")
        }
        func end(_ level: Int, _ levels: [EngineInfo.Level], _ map: LevelMap?, credits: Bool = false) -> Double? {
            let progress = finished(level, levels.last { $0.present }!.index, credits: credits)
            return progress.gameEnded(in: progress.ends(levels: levels, map: map))?.timeIntervalSince1970
        }
        // The Quest of Gold: the pits of level 8 lead to the title, the game ends in 31.
        XCTAssertNil(end(8, goldLevels, Self.gold))
        XCTAssertEqual(end(31, goldLevels, Self.gold), 9)
        // An end before the script's last level (a training house, a bonus level behind it); the last level's own
        // finish to the title is a fall then.
        let levels = (1...4).map { level($0, "L\($0)") }
        let house = LevelMap(exits: [1: [2], 2: [3], 3: [99], 4: [2, 99]])
        XCTAssertEqual(end(3, levels, house), 9)
        XCTAssertNil(end(4, levels, house))
        XCTAssertNil(end(3, levels, nil))                    // without the map only the script's last level counts
        XCTAssertEqual(end(4, levels, nil), 9)
        XCTAssertEqual(end(1, levels, house, credits: true), 9)     // the credits are an end anywhere
        // The last level has a way back: no level is without a way on, and the script's last one it is.
        let back = LevelMap(exits: [1: [2], 2: [3], 3: [4], 4: [3, 24]])
        XCTAssertEqual(end(4, levels, back), 9)
        XCTAssertNil(end(2, levels, back))
        // A level that was not read is no end; one that only begins itself again is.
        XCTAssertNil(end(2, levels, LevelMap(exits: [1: [2], 3: [4], 4: [99]])))
        XCTAssertEqual(end(1, [level(1, "One")], LevelMap(exits: [1: [1]])), 9)
        // The row of the level it ended in, and those behind it.
        let rows = LevelRow.rows(levels: levels, map: house, progress: finished(3, 4), saves: [], completed: false)
        XCTAssertEqual(rows.map(\.state), [.passed, .passed, .completed, .notReached])
        XCTAssertEqual(finished(3, 4).lastTitleFinish, Date(timeIntervalSince1970: 9))
        XCTAssertNil(GameProgress().lastTitleFinish)
    }

    func testTheExitsOfALevel() throws {
        let answer = #"""
        T4P_FACTS: {"facts":1,"slot":-1,"level":3,"name":"x","known":false,"here":false,"trng":true,"rooms":[],"items":[],
        "triggers":[{"room":0,"type":0,"setup":0,"do":[[0,28],[7,5]],"on":[[1,1,0]]},{"room":1,"type":0,"setup":0,"do":[[9,82,775],[9,83,9]],"on":[[1,1,0]]},
        {"room":1,"type":0,"setup":0,"do":[[9,4]],"on":[[2,1,0]]}],
        "groups":{"1":[[0,8192,82,258,-1],[0,20480,82,11,-1],[3,8192,82,12,-1]]}}
        """#.replacingOccurrences(of: "\n", with: "")
        XCTAssertEqual(LevelMap.exits(of: try LevelFacts.parse(output: Data(answer.utf8))), [2, 4, 5, 7])
    }

    func testTheMapIsKeptWithTheLevels() throws {
        let game = try write("x", "Game/SCRIPT.DAT").deletingLastPathComponent(), found = try GameFolder.resolve(game)
        var cache = LevelCache()
        let map = LevelMap(exits: [1: [2, 99], 2: []])
        XCTAssertFalse(cache.keepMap(map, of: found))                    // no levels known, no map
        _ = cache.keep([level(1, "One"), level(2, "Two")], of: found)
        XCTAssertTrue(cache.keepMap(map, of: found))
        XCTAssertFalse(cache.keep([level(1, "One"), level(2, "Two")], of: found))    // the same levels read again leave it
        let root = DataRoot(url: scratch.appendingPathComponent("root"))
        cache.write(root: root)
        XCTAssertEqual(LevelCache.read(root: root).map(of: found), map)
        XCTAssertTrue(cache.keep([level(1, "One")], of: found))          // other levels do not
        XCTAssertNil(cache.map(of: found))
    }

    func testEngineText() {
        XCTAssertEqual(EngineText.decoded("Lara\u{92}s \u{96} caf\u{E9}"), "Lara’s – café")
        XCTAssertEqual(EngineText.decoded("Plain"), "Plain")
        XCTAssertEqual(EngineText.decoded("日本\u{92}"), "日本\u{92}")   // not bytes: left alone
        XCTAssertTrue(EngineText.sameName(" The Gate", "the gate "))
    }

    // MARK: trle.net

    /// The site's markup of December 2026, cut down to what is read. (No page of the site is kept here.)
    static let searchPage = """
    <table class="FindTable find-results"><thead><tr><th scope="col" class="level-title"><a href="/pFind.php?level=x">Level name / info</a></th></tr></thead>
    <tbody class="find-level-group">
     <tr>
      <td class="find-nickname"><a href="/sc/authorfeatures.php?aid=11">First</a></td>
      <td>First Builder</td>
        <td rowspan="2" class="find-icon"><a href="/sc/reviews.php?lid=77" aria-label="Reviews"><img src="/reviews.gif" alt="Reviews"></a></td>
      <td rowspan="2" class="find-icon"><a href="/scadm/trle_dl.php?lid=77"><img src="/download.gif" alt="Download"></a></td>
      <td rowspan="2" class="find-icon"><a href="/sc/Levelwalk.php?lid=77"><img src="/walk.gif" alt="Walkthrough"></a></td>
      <td rowspan="2" class="level-title"><a href="/sc/levelfeatures.php?lid=77">Rock &amp; Water - Part 2</a> <img class="find-hof-badge" src="/assets/hof-badge.svg" alt="Hall of Fame"></td>
      <td rowspan="2">challenging</td>
      <td rowspan="2">very long</td>
      <td rowspan="2">Cave/Cat</td>
      <td rowspan="2" class="find-numeric"><span class="download-size" title="1,000 bytes">123</span></td>
      <td rowspan="2">TR4</td>
      <td rowspan="2" class="find-numeric find-rating"><strong>8.75</strong></td>
      <td rowspan="2" class="find-center">42</td>
      <td rowspan="2">29-Oct-2012</td>
       </tr>
     <tr>
      <td class="find-nickname"><a href="/sc/authorfeatures.php?aid=12">Second</a></td>
      <td>Second Builder</td>
     </tr>
    </tbody>
    <tbody class="find-level-group">
     <tr>
      <td class="find-nickname"><a href="/sc/authorfeatures.php?aid=13">Third</a></td>
      <td>Third Builder</td>
        <td rowspan="1" class="find-icon"></td>
      <td rowspan="1" class="find-icon"></td>
      <td rowspan="1" class="find-icon"></td>
      <td rowspan="1" class="level-title"><a href="/sc/levelfeatures.php?lid=2500">Rock</a></td>
      <td rowspan="1">medium</td>
      <td rowspan="1">long</td>
      <td rowspan="1">nc</td>
      <td rowspan="1" class="find-numeric"><span class="download-size">391</span></td>
      <td rowspan="1">TEN</td>
      <td rowspan="1" class="find-numeric find-rating"><strong></strong></td>
      <td rowspan="1" class="find-center">0</td>
      <td rowspan="1">24-Dec-2011</td>
       </tr>
    </tbody>
    </table>
    """

    static let levelPage = """
    <main id="main-content">
     <aside class="level-builders">
        <article class="builder-card level-builder-card">
       <a class="builder-card-link" href="/sc/authorfeatures.php?aid=11">
        <div class="builder-card-copy"><span class="eyebrow">Builder</span><h3>First <span class="builder-name-arrow" aria-hidden="true">→</span></h3></div>
       </a></article>
        <article class="builder-card level-builder-card">
        <div class="builder-card-copy"><span class="eyebrow">Builder</span><h3>Second <span class="builder-name-arrow">→</span></h3></div>
       </article>
     </aside>
     <article class="level-detail-card"><header><h2 id="level-detail-title">Rock &amp; Water - Part 2</h2></header>
       <dl class="level-detail-facts">
        <div class="level-fact-rating"><dt>Average rating</dt><dd class="level-rating">8.75</dd></div>
        <div><dt>Release date</dt><dd class="level-release-date">29-Oct-2012</dd></div>
        <div><dt>File size</dt><dd><span class="download-size">123 MB</span></dd></div>
        <div><dt>Class</dt><dd>Cave/Cat</dd></div>
        <div><dt>Engine</dt><dd>TR4</dd></div>
        <div class="level-fact-duration"><dt>Duration</dt><dd>very long</dd></div>    <div class="level-fact-difficulty"><dt>Difficulty</dt><dd>challenging</dd></div>   </dl>
       <a href="/sc/reviews.php?lid=77#level-view-navigation">Reviews <span>(42)</span></a>
     </article>
    </main>
    """

    func testASearchPageIsRead() {
        let found = TRLE.parseSearch(Self.searchPage)
        XCTAssertEqual(found.count, 2)
        XCTAssertEqual(found[0], TRLELevel(id: 77, title: "Rock & Water - Part 2", authors: ["First", "Second"], rating: 8.75, reviews: 42,
                                           difficulty: "challenging", duration: "very long", levelClass: "Cave/Cat", engine: "TR4",
                                           released: "29-Oct-2012"))
        XCTAssertEqual(found[1].id, 2500)
        XCTAssertEqual(found[1].authors, ["Third"])
        XCTAssertNil(found[1].rating)                 // not rated yet
        XCTAssertEqual(found[1].reviews, 0)
        XCTAssertEqual(found[1].engine, "TEN")
        XCTAssertEqual(TRLE.parseSearch("<html><body>0 record(s) found</body></html>"), [])
    }

    func testALevelPageIsRead() {
        let level = TRLE.parseLevel(Self.levelPage, id: 77)
        XCTAssertEqual(level, TRLELevel(id: 77, title: "Rock & Water - Part 2", authors: ["First", "Second"], rating: 8.75, reviews: 42,
                                        difficulty: "challenging", duration: "very long", levelClass: "Cave/Cat", engine: "TR4",
                                        released: "29-Oct-2012"))
        XCTAssertNil(TRLE.parseLevel("<main><h2 id=\"level-detail-title\"></h2></main>", id: 5))
        XCTAssertNil(TRLE.parseLevel("<main>Level information</main>", id: 5))
        XCTAssertEqual(level?.releaseDateForManifest, "29/10/2012")
        XCTAssertNil(TRLELevel(id: 1, title: "x", released: "soon").releaseDateForManifest)
        XCTAssertEqual(level?.page.absoluteString, "https://www.trle.net/sc/levelfeatures.php?lid=77")
        XCTAssertEqual(level?.cover.absoluteString, "https://www.trle.net/screens/77.jpg")
    }

    func testWhatAPlayerPastes() {
        XCTAssertEqual(TRLE.levelID(in: " 2500 "), 2500)
        XCTAssertEqual(TRLE.levelID(in: "https://www.trle.net/sc/levelfeatures.php?lid=2500"), 2500)
        XCTAssertEqual(TRLE.levelID(in: "trle.net/sc/reviews.php?x=1&lid=3141#top"), 3141)
        XCTAssertNil(TRLE.levelID(in: "Mists of Avalon"))
        XCTAssertNil(TRLE.levelID(in: "https://example.org/page?lid=7"))
        XCTAssertNil(TRLE.levelID(in: "0"))
    }

    func testWhatIsAskedForAndWhichAnswerFits() {
        XCTAssertEqual(TRLE.queries(for: "BtB2024 - Peak Pyramid"), ["BtB2024 - Peak Pyramid", "Peak Pyramid", "BtB2024"])
        XCTAssertEqual(TRLE.queries(for: "Louvre Galleries (Demo)"), ["Louvre Galleries (Demo)", "Louvre Galleries"])
        XCTAssertEqual(TRLE.queries(for: "Kitten Adventure: Ultimate Meow!"), ["Kitten Adventure: Ultimate Meow", "Ultimate Meow", "Kitten Adventure"])
        XCTAssertEqual(TRLE.queries(for: "Coyote Creek 2"), ["Coyote Creek 2"])

        let levels = [TRLELevel(id: 1, title: "Coyote Creek", authors: ["GMac"]), TRLELevel(id: 2, title: "Coyote Creek 2", authors: ["GMac", "Titak"]),
                      TRLELevel(id: 3, title: "Creek"), TRLELevel(id: 2, title: "Coyote Creek 2")]
        XCTAssertEqual(TRLE.ranked(levels, title: "Coyote Creek 2", authors: "GMac, Titak, Cowboy, EssGee").map(\.id), [2, 1, 3])
        // The same words: the builder decides.
        let twins = [TRLELevel(id: 8, title: "The Temple", authors: ["Other"]), TRLELevel(id: 9, title: "The Temple", authors: ["Loch"])]
        XCTAssertEqual(TRLE.ranked(twins, title: "The Temple", authors: "Loch").first?.id, 9)
    }

    func testTheClientAsksForTheTitleAndThenItsParts() async throws {
        final class Asked: @unchecked Sendable { var urls: [URL] = [] }
        let asked = Asked()
        let client = TRLEClient { url in
            asked.urls.append(url)
            let query = URLComponents(url: url, resolvingAgainstBaseURL: false)?.queryItems?.first { $0.name == "level" }?.value
            if url.path.hasSuffix("pFind.php") { return Data((query == "Rock" ? Self.searchPage : "<html>0 record(s) found</html>").utf8) }
            if url.path.hasSuffix("levelfeatures.php") { return Data(Self.levelPage.utf8) }
            if url.path.hasSuffix("77.jpg") { return Data([0xFF, 0xD8] + [UInt8](repeating: 1, count: 300)) }
            throw TRLEClient.Problem.status(404)
        }
        let found = try await client.candidates(title: "Collection - Rock", authors: "Third")
        XCTAssertEqual(asked.urls.count, 2)                 // the whole title found nothing
        XCTAssertEqual(found.map(\.id), [2500, 77])         // "Rock" by Third fits best
        let level = try await client.level(77)
        XCTAssertEqual(level.title, "Rock & Water - Part 2")
        XCTAssertNotNil(level.fetched)
        let cover = await client.cover(77)
        XCTAssertEqual(cover?.count, 302)
        let none = await client.cover(78)
        XCTAssertNil(none)
        let empty = try await client.candidates(title: "Nothing At All", authors: "")
        XCTAssertEqual(empty, [])
    }

    // MARK: the game's papers

    func testTheDocumentsOfAGame() throws {
        _ = try write("", "Game/Engine/script.dat")
        _ = try write("x", "Game/Engine/english.txt")
        _ = try write("x", "Game/Engine/Plugin_X_warm_up_log.txt")
        _ = try write("x", "Game/Engine/help_ButtonsWindow.txt")
        _ = try write("x", "Game/Engine/data/notes.txt")
        _ = try write("x", "Game/ReadmeHost.txt")
        _ = try write("x", "Game/Credits.txt")
        _ = try write("x", "Game/readme.txt")
        _ = try write("x", "Game/IMPORTANT.txt")
        _ = try write("x", "Game/Manual.pdf")
        _ = try write("x", "Game/SECRETS GUIDE.rtf")
        _ = try write("x", "Game/picture.jpg")
        _ = try write("x", "Game/Read_Me/Read_Me.pdf")
        _ = try write("x", "Game/Read_Me/deeper/too deep.txt")
        _ = try write("", "Game/Nightmare Mode/script.dat")
        _ = try write("x", "Game/Nightmare Mode/Setup.txt")
        let game = try GameFolder.resolve(scratch.appendingPathComponent("Game/Engine"))
        let found = GameDocument.find(in: game)
        XCTAssertEqual(found.map(\.name), ["Read_Me/Read_Me.pdf", "readme.txt", "IMPORTANT.txt", "Manual.pdf", "Credits.txt", "SECRETS GUIDE.rtf"])
        XCTAssertEqual(found.map(\.kind), [.other, .text, .text, .other, .text, .richText])

        // A game without an Engine folder: its own folder, and one deeper.
        _ = try write("", "Flat/SCRIPT.DAT")
        _ = try write("x", "Flat/U-UB3 Readme.txt")
        _ = try write("x", "Flat/extras/readme.txt")
        _ = try write("x", "Flat/logs/last.txt")
        let flat = GameDocument.find(in: try GameFolder.resolve(scratch.appendingPathComponent("Flat")))
        XCTAssertEqual(flat.map(\.name), ["extras/readme.txt", "U-UB3 Readme.txt"])
        XCTAssertEqual(GameDocument.find(in: try GameFolder.resolve(scratch.appendingPathComponent("Flat")), limit: 1).count, 1)
    }

    func testAReadmeFromAnyDecade() throws {
        XCTAssertEqual(GameDocument.text(of: try write("Müller’s\r\nlevel\r", "a.txt", encoding: .windowsCP1252)), "Müller’s\nlevel\n")
        XCTAssertEqual(GameDocument.text(of: try write("Müller’s level", "b.txt")), "Müller’s level")
        XCTAssertEqual(GameDocument.text(of: try write("\u{FEFF}marked", "c.txt")), "marked")
        XCTAssertEqual(GameDocument.text(of: try write("wide", "d.txt", encoding: .utf16)), "wide")
        XCTAssertNil(GameDocument.text(of: scratch.appendingPathComponent("none.txt")))
    }

    // MARK: the guide's notes

    static let guide = """
    11. LARA
    --------------------------------------------------------------------------------

      NOT A GAME
      ----------

    12. NOTES ON TESTED GAMES
    --------------------------------------------------------------------------------

    What to know about one game.

      FIRST GAME
      ----------

      * A point that runs
        over two lines.

      * Another.

      SECOND  (TWO GAMES)
      -------------------

    A paragraph at the margin
    of two lines.

      * ONE BY ONE. Its point.

    13. IF SOMETHING LOOKS WRONG
    --------------------------------------------------------------------------------

      NOT A GAME EITHER
      -----------------
    """

    func testTheGuidesNotes() {
        let notes = GameNotes(guide: Self.guide, index: ["FIRST GAME": ["dir-one"], "SECOND  (TWO GAMES)": ["dir-one", "Dir-Two"]])
        XCTAssertEqual(notes.notes.map(\.heading), ["FIRST GAME", "SECOND  (TWO GAMES)"])
        XCTAssertEqual(notes.notes[0].text, "* A point that runs\n  over two lines.\n\n* Another.")
        XCTAssertEqual(notes.notes(forUserDirectory: "DIR-ONE").map(\.heading), ["FIRST GAME", "SECOND  (TWO GAMES)"])
        XCTAssertEqual(notes.notes(forUserDirectory: "dir-two").map(\.heading), ["SECOND  (TWO GAMES)"])
        XCTAssertEqual(notes.notes(forUserDirectory: "dir-three"), [])
        XCTAssertEqual(GameNotes.paragraphs(of: notes.notes[0].text),
                       [GameNotes.Paragraph(bullet: true, text: "A point that runs over two lines."), GameNotes.Paragraph(bullet: true, text: "Another.")])
        XCTAssertEqual(GameNotes.paragraphs(of: notes.notes[1].text),
                       [GameNotes.Paragraph(bullet: false, text: "A paragraph at the margin of two lines."),
                        GameNotes.Paragraph(bullet: true, text: "ONE BY ONE. Its point.")])
    }

    /// The project's own guide and the app's index of it must name the same headings, and the index
    /// only games the app knows - or a note silently stops showing when the guide is edited.
    func testTheRealGuideAndItsIndexAgree() throws {
        let guide = try String(contentsOf: Self.manager.deletingLastPathComponent().appendingPathComponent("README.txt"), encoding: .utf8)
        let data = try Data(contentsOf: Self.manager.appendingPathComponent("Resources/guide/notes_index.json"))
        let index = try JSONDecoder().decode([String: [String]].self, from: data)
        let notes = GameNotes(guide: guide, index: index)
        XCTAssertGreaterThanOrEqual(notes.notes.count, 19)
        XCTAssertEqual(Set(notes.notes.map(\.heading)), Set(index.keys))
        XCTAssertFalse(notes.notes.contains { $0.text.isEmpty })
        let library = try XCTUnwrap(ManifestLibrary(folder: Self.manager.appendingPathComponent("Resources/manifests")))
        // Two games the library has no manifest of: theirs is made at the import, with the archive's name (log 1300).
        let imported: Set = ["clarasponge-henschelmysteries", "cms-jerusalem-project"]
        let known = Set(library.tuned.map { $0.userDirectory.lowercased() }).union(imported)
        for (heading, games) in index {
            for game in games { XCTAssertTrue(known.contains(game.lowercased()), "\(heading): \(game) is no game of the manifest library") }
        }
        XCTAssertEqual(notes.notes(forUserDirectory: "Titak-HimalayanMysteries").count, 2)
        // One of the sixteen: its own, then what holds for all of them.
        let pyramid = notes.notes(forUserDirectory: "BtB2024_PeakPyramid")
        XCTAssertEqual(pyramid.map(\.heading), ["PEAK PYRAMID", "BEYOND THE BASICS 2024  (THE SIXTEEN GAMES)"])
        XCTAssertTrue(pyramid.first?.text.contains("ROLL twice") == true)
    }

    // MARK: the last run's log

    func testWhatALogSaysTheEngineLacks() {
        let log = """
        Starting Tomb4Ever game: X...
        NGReadNGGameflowInfo: Unimplemented NG level data block type: 0x0c
        Flipeffect 407 is not implemented
        Flipeffect 407 is not implemented
        NGLogError: bad record
        Unsupported plugin trigger
        All fine here
        """
        let summary = RunLogSummary.parse(log)
        XCTAssertEqual(summary.unimplemented, 5)
        XCTAssertEqual(summary.examples.count, 4)
        XCTAssertEqual(RunLogSummary.parse("nothing\n").unimplemented, 0)
        XCTAssertNil(RunLogSummary.read(scratch.appendingPathComponent("none.log")))
    }

    // MARK: the problem report

    func testAReportIsPackedWithoutTheHomeFolder() throws {
        _ = try write("", "Game/script.dat")
        _ = try write("{\"global_info\":{}}", "Game/game_mod_config.json")
        _ = try write("x", "Game/data/level.tr4")
        let home = FileManager.default.homeDirectoryForCurrentUser.path
        let log = try write("PATH=\(home)/Games/Game/\nUnimplemented thing\n", "logs/Game.log")
        let game = try GameFolder.resolve(scratch.appendingPathComponent("Game"))
        let staged = try ProblemReport.stage(name: "Game - problem report", game: game,
                                             logs: [("last run.log", log), ("run before.log", scratch.appendingPathComponent("logs/none.log"))],
                                             texts: [("report.txt", "Folder: \(home)/Games/Game\n")], in: scratch.appendingPathComponent("staging"))
        let names = try FileManager.default.contentsOfDirectory(atPath: staged.path).sorted()
        XCTAssertEqual(names, ["files in the game folder.txt", "game_mod_config.json", "last run.log", "report.txt"])
        XCTAssertEqual(try String(contentsOf: staged.appendingPathComponent("last run.log"), encoding: .utf8), "PATH=~/Games/Game/\nUnimplemented thing\n")
        XCTAssertEqual(try String(contentsOf: staged.appendingPathComponent("report.txt"), encoding: .utf8), "Folder: ~/Games/Game\n")
        XCTAssertEqual(try String(contentsOf: staged.appendingPathComponent("files in the game folder.txt"), encoding: .utf8),
                       "data/\n    level.tr4  1\ngame_mod_config.json  18\nscript.dat  0\n")
        let zip = scratch.appendingPathComponent("report.zip")
        try ProblemReport.pack(staged, into: zip)
        XCTAssertGreaterThan(try Data(contentsOf: zip).count, 200)
        try ProblemReport.pack(staged, into: zip)   // a second time, over the first
        XCTAssertEqual(ProblemReport.scrubbed("/Users/x/a and /Users/x/b", home: "/Users/x"), "~/a and ~/b")
    }

    // MARK: the library and the settings file

    func testTheLibraryKeepsTheLinkAndReadsAnOlderFile() throws {
        let root = DataRoot(url: scratch.appendingPathComponent("root"))
        try FileManager.default.createDirectory(at: root.url, withIntermediateDirectories: true)
        // As phase 3 wrote it: no link, no completion date.
        let old = """
        {"games":[{"added":"2026-12-21T09:14:56Z","completed":true,"id":"19968851-53E7-44D6-915F-4E7A963DDCA0","path":"/games/one","title":"One"}],"version":1}
        """
        try Data(old.utf8).write(to: root.libraryFile)
        let library = Library(root: root)
        XCTAssertNil(library.setAside)
        XCTAssertEqual(library.entries.count, 1)
        XCTAssertTrue(library.entries[0].completed)
        XCTAssertNil(library.entries[0].trle)
        let level = TRLELevel(id: 2500, title: "Mists", authors: ["Titak"], rating: 9.83, reviews: 91, difficulty: "medium",
                              duration: "long", levelClass: "nc", engine: "TR4", released: "24-Dec-2011",
                              fetched: Date(timeIntervalSince1970: 1_797_800_000))
        library.update(library.entries[0].id) {
            $0.trle = level
            $0.completionSeen = Date(timeIntervalSince1970: 1_797_800_100)
        }
        try library.save()
        let again = Library(root: root)
        XCTAssertEqual(again.entries, library.entries)
        XCTAssertEqual(again.entries[0].trle, level)
    }

    func testOneGamesNarrationFontComesAndGoesWithoutATrace() {
        let text = SettingsTests.engineFile
        var ini = IniFile(text: text)
        ini.set("game:Titak-MistsOfAvalon-final", "narration_font", 3)
        XCTAssertEqual(ini.int("game:Titak-MistsOfAvalon-final", "narration_font", default: 0), 3)
        XCTAssertEqual(ini.int("tomb4", "narration_font", default: 0), 1)
        XCTAssertTrue(ini.text.hasSuffix("\n\n\n[game:Titak-MistsOfAvalon-final]\nnarration_font = 3\n"))
        ini.remove("game:Titak-MistsOfAvalon-final", "narration_font")
        XCTAssertEqual(ini.text, text)
    }
}
