import XCTest
@testable import T4PCore

final class SettingsTests: XCTestCase {
    var scratch: URL!

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory
            .appendingPathComponent("t4pcore-settings-" + UUID().uuidString).resolvingSymlinksInPath()
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    func write(_ text: String, _ url: URL) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try Data(text.utf8).write(to: url)
    }

    /// The engine's own format: a byte-order mark, two empty lines between sections.
    static let engineFile = "\u{FEFF}[tomb4]\nfootprints = true\nshadow = 3\nnarration_font = 1\n\n\n[Game]\nKey0 = 200\nMusicVolume = 50\n\n\n[System]\nVideoWidth = 1920\nVideoHeight = 1080\nWindow = true\nFilter = true\nBumpMapping = true\nVolumetric = true\n"

    // MARK: the file

    func testAFileComesOutAsItWentIn() {
        for text in [Self.engineFile, "", "[a]\r\nb = 1\r\n", "; a comment\n[a]\n  b=1  \n\n# another\nstray line\n[c]\nd = e = f\n", "[a]\nb = 1"] {
            XCTAssertEqual(IniFile(text: text).text, text)
            XCTAssertEqual(IniFile(data: Data(text.utf8))?.data, Data(text.utf8))
        }
        XCTAssertEqual(Array(IniFile(data: Data(Self.engineFile.utf8))!.data.prefix(4)), [0xEF, 0xBB, 0xBF, 0x5B])
    }

    func testValuesAreReadAsTheEngineReadsThem() {
        let ini = IniFile(text: "[System]\nvideowidth = 0x780\nWindow = yes\nFilter = 0\nBump = on\nOdd = maybe\nKey = one\nkey = two\n[SYSTEM]\nLate = 7\n")
        XCTAssertEqual(ini.int("system", "VideoWidth", default: 1), 1920)
        XCTAssertTrue(ini.bool("System", "Window", default: false))
        XCTAssertFalse(ini.bool("System", "Filter", default: true))
        XCTAssertTrue(ini.bool("System", "Bump", default: false))
        XCTAssertTrue(ini.bool("System", "Odd", default: true))
        XCTAssertEqual(ini.value("System", "Key"), "two")          // the later one, as SimpleIni keeps it
        XCTAssertEqual(ini.int("System", "Late", default: 0), 7)   // a section named twice is one section
        XCTAssertNil(ini.value("System", "Missing"))
        XCTAssertNil(ini.value("Other", "Key"))
        XCTAssertEqual(ini.sections, ["System"])
    }

    func testAChangeTouchesOneLine() {
        var ini = IniFile(text: Self.engineFile)
        ini.set("System", "VideoWidth", 1920)       // the value it has: nothing changes
        ini.set("System", "Window", true)
        XCTAssertEqual(ini.text, Self.engineFile)
        ini.set("system", "videowidth", 2560)       // found whatever its case; its spelling stays
        XCTAssertEqual(ini.text, Self.engineFile.replacingOccurrences(of: "VideoWidth = 1920", with: "VideoWidth = 2560"))
    }

    func testANewKeyGoesToTheEndOfItsSectionAndANewSectionToTheEnd() {
        var ini = IniFile(text: Self.engineFile)
        ini.set("tomb4", "ffmpeg_path", "/opt/homebrew/bin/ffmpeg")
        XCTAssertTrue(ini.text.contains("narration_font = 1\nffmpeg_path = /opt/homebrew/bin/ffmpeg\n\n\n[Game]\n"))
        ini.set("paths", "game_data", "/Volumes/Disk/My Saves")
        XCTAssertTrue(ini.text.hasSuffix("Volumetric = true\n\n\n[paths]\ngame_data = /Volumes/Disk/My Saves\n"))
        XCTAssertEqual(ini.value("paths", "game_data"), "/Volumes/Disk/My Saves")

        // Both taken out again: the file is as it was, to the byte.
        ini.remove("paths", "game_data")
        ini.remove("tomb4", "ffmpeg_path")
        XCTAssertEqual(ini.text, Self.engineFile)
    }

    func testRemovingTheLastKeyOfAMiddleSectionKeepsTheRest() {
        var ini = IniFile(text: "[a]\nx = 1\n\n\n[b]\ny = 2\n\n\n[c]\nz = 3\n")
        ini.remove("b", "y")
        XCTAssertEqual(ini.text, "[a]\nx = 1\n\n\n[c]\nz = 3\n")
        ini.remove("b", "y")                        // not there: nothing happens
        ini.remove("a", "nothing")
        XCTAssertEqual(ini.text, "[a]\nx = 1\n\n\n[c]\nz = 3\n")
    }

    func testAnEmptyFileIsStartedAsTheEngineWould() {
        var ini = IniFile()
        ini.set("System", "Window", false)
        XCTAssertEqual(ini.text, "\u{FEFF}[System]\nWindow = false\n")
    }

    func testAValueCannotBreakTheFile() {
        var ini = IniFile(text: "[a]\n")
        ini.set("a", "path", "  /one\n[evil]\nx = 1  ")
        XCTAssertEqual(ini.sections, ["a"])
        XCTAssertEqual(ini.value("a", "path"), "/one [evil] x = 1")
    }

    // MARK: the settings

    func testSettingsHaveTheEnginesDefaults() {
        let settings = EngineSettings(ini: IniFile())
        XCTAssertEqual([settings.width, settings.height, settings.narrationFont], [640, 480, 1])
        XCTAssertTrue(settings.windowed && settings.filter && settings.bumpMapping && settings.volumetric)
        XCTAssertNil(settings.ffmpegPath)
        XCTAssertNil(settings.gameData)
        XCTAssertEqual(EngineSettings(ini: IniFile(text: "[tomb4]\nnarration_font = 9\nffmpeg_path =\n")).narrationFont, 1)
    }

    func testOnlyWhatChangedIsWritten() throws {
        let root = DataRoot(url: scratch)
        try write(Self.engineFile, root.configFile)
        // Nothing changed: the file is not even written.
        let before = try FileManager.default.attributesOfItem(atPath: root.configFile.path)[.modificationDate] as? Date
        try root.updateEngineSettings { $0.windowed = true }
        XCTAssertEqual(try FileManager.default.attributesOfItem(atPath: root.configFile.path)[.modificationDate] as? Date, before)

        try root.updateEngineSettings {
            $0.windowed = false
            $0.narrationFont = 3
        }
        let expected = Self.engineFile.replacingOccurrences(of: "Window = true", with: "Window = false")
            .replacingOccurrences(of: "narration_font = 1", with: "narration_font = 3")
        XCTAssertEqual(try Data(contentsOf: root.configFile), Data(expected.utf8))
        XCTAssertEqual(try root.engineSettings().narrationFont, 3)
    }

    func testAFileThatIsNotTextIsNotWrittenOver() throws {
        let root = DataRoot(url: scratch)
        try Data([0xff, 0xfe, 0x00, 0xd8, 0x41]).write(to: root.configFile)
        XCTAssertThrowsError(try root.updateEngineSettings { $0.windowed = false })
        XCTAssertEqual(try Data(contentsOf: root.configFile), Data([0xff, 0xfe, 0x00, 0xd8, 0x41]))
    }

    // MARK: the savegame folder

    func testTheSavegameFolderFollowsTheSetting() throws {
        let root = DataRoot(url: scratch.appendingPathComponent("data"))
        XCTAssertEqual(root.gameData.path, scratch.path + "/data/game_data")
        XCTAssertNil(root.gameDataProblem)

        let chosen = scratch.appendingPathComponent("My Saves")
        try root.updateEngineSettings { $0.gameData = chosen.path + "/" }
        XCTAssertEqual(root.gameData.path, chosen.path)
        XCTAssertEqual(root.savesFolder(userDirectory: "a-game").path, chosen.path + "/a-game/saves")
        XCTAssertNotNil(root.gameDataProblem)                       // chosen, and not there
        try FileManager.default.createDirectory(at: chosen, withIntermediateDirectories: true)
        XCTAssertNil(root.gameDataProblem)

        try root.updateEngineSettings { $0.gameData = "saves" }     // by hand, and wrong
        XCTAssertEqual(root.gameData, root.defaultGameData)
        XCTAssertNotNil(root.gameDataProblem)

        try root.updateEngineSettings { $0.gameData = nil }
        XCTAssertEqual(root.gameData, root.defaultGameData)
        XCTAssertNil(root.gameDataProblem)
        XCTAssertNil(try IniFile.load(root.configFile).value("paths", "game_data"))
    }

    func testTheLibraryReadsSavesFromTheChosenFolder() throws {
        let root = DataRoot(url: scratch.appendingPathComponent("data"))
        let game = scratch.appendingPathComponent("Game")
        try write("x", game.appendingPathComponent("SCRIPT.DAT"))
        try write(#"{"global_info":{"manifest_compatibility_version":1,"game_name":"G","game_user_dir_name":"g"}}"#,
                  game.appendingPathComponent("game_mod_config.json"))
        let library = Library(root: root)
        XCTAssertTrue(library.add(try GameFolder.resolve(game)))

        var header = Data(count: 87)
        header.replaceSubrange(0..<5, with: Data("Level".utf8))
        header[75] = 4                                              // the save counter
        let chosen = scratch.appendingPathComponent("elsewhere")
        try FileManager.default.createDirectory(at: chosen.appendingPathComponent("g/saves"), withIntermediateDirectories: true)
        try header.write(to: chosen.appendingPathComponent("g/saves/savegame.3"))
        XCTAssertEqual(library.games()[0].saves.count, 0)
        try root.updateEngineSettings { $0.gameData = chosen.path }
        XCTAssertEqual(library.games()[0].saves.map(\.slot), [3])
    }

    // MARK: moving the savegames

    func makeSaves(_ folder: URL) throws {
        try write("one", folder.appendingPathComponent("a/saves/savegame.0"))
        try write("two", folder.appendingPathComponent("a/saves/savegame.1"))
        try write("log", folder.appendingPathComponent("a/log.txt"))
        try write("three", folder.appendingPathComponent("b/saves/savegame.7"))
        try FileManager.default.createDirectory(at: folder.appendingPathComponent("empty/saves"), withIntermediateDirectories: true)
        try write("finder", folder.appendingPathComponent(".DS_Store"))
    }

    func testSavegamesAreCopiedCheckedAndTheOldOnesGoToTheTrash() throws {
        let from = scratch.appendingPathComponent("old"), to = scratch.appendingPathComponent("new"), trash = scratch.appendingPathComponent("trash")
        try makeSaves(from)
        try FileManager.default.createDirectory(at: to.appendingPathComponent("b/saves"), withIntermediateDirectories: true)   // made by a start, empty
        let old = Date(timeIntervalSince1970: 1_700_000_000)
        try FileManager.default.setAttributes([.modificationDate: old], ofItemAtPath: from.appendingPathComponent("a/saves/savegame.0").path)

        let plan = SaveRelocation.plan(from: from, to: to)
        XCTAssertEqual(plan.games, ["a", "b"])                      // "empty" holds no file
        XCTAssertEqual(plan.files, 4)
        XCTAssertTrue(plan.canMove)
        XCTAssertEqual(try SaveRelocation.move(plan) { try Trash.move($0, environment: ["T4P_TRASH_DIR": trash.path]) }, 4)

        XCTAssertEqual(SaveRelocation.files(in: to), ["a/log.txt", "a/saves/savegame.0", "a/saves/savegame.1", "b/saves/savegame.7"])
        XCTAssertEqual(try String(contentsOf: to.appendingPathComponent("b/saves/savegame.7"), encoding: .utf8), "three")
        // A save keeps the day it was made.
        XCTAssertEqual(try FileManager.default.attributesOfItem(atPath: to.appendingPathComponent("a/saves/savegame.0").path)[.modificationDate] as? Date, old)
        XCTAssertEqual(SaveRelocation.folders(in: from), ["empty"])
        XCTAssertEqual(SaveRelocation.files(in: trash), ["a/log.txt", "a/saves/savegame.0", "a/saves/savegame.1", "b/saves/savegame.7"])
    }

    func testNothingIsMergedIntoSavesThatAreThere() throws {
        let from = scratch.appendingPathComponent("old"), to = scratch.appendingPathComponent("new")
        try makeSaves(from)
        try write("other", to.appendingPathComponent("b/saves/savegame.0"))
        let plan = SaveRelocation.plan(from: from, to: to)
        XCTAssertEqual(plan.conflicts, ["b"])
        XCTAssertFalse(plan.canMove)
    }

    func testFoldersInsideEachOtherAreRefused() throws {
        let from = scratch.appendingPathComponent("old")
        try makeSaves(from)
        XCTAssertNotNil(SaveRelocation.plan(from: from, to: from.appendingPathComponent("a/deeper")).problem)
        XCTAssertNotNil(SaveRelocation.plan(from: from, to: scratch).problem)
        XCTAssertNil(SaveRelocation.plan(from: from, to: scratch.appendingPathComponent("older")).problem)   // a name that only begins alike
        XCTAssertTrue(SaveRelocation.plan(from: from, to: from).nothingToMove)
    }

    func testAFailedCopyLeavesTheSavesWhereTheyWere() throws {
        let from = scratch.appendingPathComponent("old"), to = scratch.appendingPathComponent("new"), trash = scratch.appendingPathComponent("trash")
        try makeSaves(from)
        let plan = SaveRelocation.plan(from: from, to: to)
        // The second game's target cannot be made: a FILE stands where its folder must go.
        try write("in the way", to.appendingPathComponent("b"))
        XCTAssertThrowsError(try SaveRelocation.move(plan) { try Trash.move($0, environment: ["T4P_TRASH_DIR": trash.path]) })
        XCTAssertEqual(SaveRelocation.files(in: from), ["a/log.txt", "a/saves/savegame.0", "a/saves/savegame.1", "b/saves/savegame.7"])
        XCTAssertFalse(FileManager.default.fileExists(atPath: to.appendingPathComponent("a").path))   // the half-made copy is in the Trash
    }

    // MARK: the start-up pictures

    func testAPictureIsNotShownTwiceRunning() throws {
        XCTAssertNil(AppResources.pick(count: 0, last: nil))
        XCTAssertEqual(AppResources.pick(count: 1, last: 0), 0)
        for last in 0..<5 {
            for roll in 0..<4 {
                let chosen = AppResources.pick(count: 5, last: last) { _ in roll }
                XCTAssertNotEqual(chosen, last)
                XCTAssertTrue((0..<5).contains(chosen ?? -1))
            }
        }
        XCTAssertEqual(Set((0..<4).map { roll in AppResources.pick(count: 5, last: 2) { _ in roll }! }), [0, 1, 3, 4])
        XCTAssertEqual(AppResources.pick(count: 3, last: 9) { _ in 2 }, 2)      // a number of an older set of pictures

        try write("x", scratch.appendingPathComponent("splash/10.jpg"))
        try write("x", scratch.appendingPathComponent("splash/2.jpg"))
        try write("x", scratch.appendingPathComponent("splash/notes.txt"))
        XCTAssertEqual(AppResources.splashPictures(in: scratch).map(\.lastPathComponent), ["2.jpg", "10.jpg"])
        XCTAssertEqual(AppResources.folder(bundleURL: scratch, environment: [:]).path, scratch.path + "/Contents/Resources")
    }

    // MARK: the engine's answer about FFmpeg

    func testTheFFmpegAnswerIsRead() {
        let said = "noise\nT4P_INFO_JSON: {\"info\":1,\"ffmpeg\":{\"automatic\":\"/opt/homebrew/bin/ffmpeg\",\"automatic_version\":\"9.1\",\"setting\":\"/x\",\"setting_program\":\"\",\"setting_version\":\"\",\"candidate\":\"/usr/bin/true\",\"candidate_program\":\"/usr/bin/true\",\"candidate_version\":\"\"}}\n"
        let info = FFmpegInfo.parse(output: said)
        XCTAssertEqual(info?.automaticVersion, "9.1")
        XCTAssertEqual(info?.used, "/opt/homebrew/bin/ffmpeg")       // the setting names no program
        XCTAssertEqual(info?.candidateWorks, false)
        XCTAssertNil(FFmpegInfo.parse(output: "nothing"))
    }
}
