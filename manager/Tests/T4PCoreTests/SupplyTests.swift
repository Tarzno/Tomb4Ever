import XCTest
@testable import T4PCore

/// Phase 8: the savegame editor - what the engine says of a savegame's supplies, what is asked of it,
/// and where the changed copy goes. The engine here is a stand-in script: what the real one reads
/// and writes is proven against the savegames themselves (tools/by_log/gm10).
final class SupplyTests: XCTestCase {
    var scratch: URL!
    let files = FileManager.default

    override func setUpWithError() throws {
        scratch = files.temporaryDirectory.appendingPathComponent("t4pcore-supplies-" + UUID().uuidString)
        try files.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? files.removeItem(at: scratch)
    }

    static let answer = """
    T4P_INFO_JSON: {"info":1,"save":{"level":5,"level_name":"The Mineral City","trng":false,"protected":false,"copy":null,"supplies":[\
    {"key":"small_medipack","name":"Small Medipack","value":12,"raw":12,"per":1,"most":32767},\
    {"key":"flares","name":"Flares","value":-1,"raw":-1,"per":1,"most":32767},\
    {"key":"uzi_ammo","name":"Uzi Clips","value":300,"raw":300,"per":1,"most":32767,"carried":true},\
    {"key":"shotgun_normal","name":"Shotgun Normal Shells","value":13,"raw":79,"per":6,"most":5461,"carried":false}]}}
    """

    func testTheEnginesAnswer() throws {
        let supplies = try SaveSupplies.parse(output: "a line of the log\n" + Self.answer + "\n")
        XCTAssertEqual(supplies.level, 5)
        XCTAssertEqual(supplies.levelName, "The Mineral City")
        XCTAssertFalse(supplies.isProtected)
        XCTAssertEqual(supplies.supplies.map(\.key), ["small_medipack", "flares", "uzi_ammo", "shotgun_normal"])
        XCTAssertEqual(supplies.supplies[0], .init(key: "small_medipack", name: "Small Medipack", value: 12, most: 32767))
        XCTAssertTrue(supplies.supplies[1].isUnlimited)
        XCTAssertFalse(supplies.supplies[1].isAmmunition)
        XCTAssertEqual(supplies.supplies[2].carried, true)
        XCTAssertEqual(supplies.supplies[3].most, 5461)
        XCTAssertEqual(supplies.supplies[3].carried, false)
    }

    func testAProtectedGameAndARefusal() throws {
        let protected = try SaveSupplies.parse(output: #"T4P_INFO_JSON: {"info":1,"save":{"level":1,"level_name":null,"trng":true,"protected":true,"copy":0,"supplies":[]}}"#)
        XCTAssertTrue(protected.isProtected)
        XCTAssertNil(protected.levelName)
        XCTAssertThrowsError(try SaveSupplies.parse(output: #"T4P_INFO_JSON: {"info":1,"error":"This file is not a savegame the game can read.\n"}"#)) {
            XCTAssertEqual($0 as? EngineInfo.Problem, .engine("This file is not a savegame the game can read."))
        }
        XCTAssertThrowsError(try SaveSupplies.parse(output: "nothing of the kind")) {
            XCTAssertEqual($0 as? EngineInfo.Problem, .noAnswer("no answer line"))
        }
        // The answer of INFO=json is not one about a savegame.
        XCTAssertThrowsError(try SaveSupplies.parse(output: #"T4P_INFO_JSON: {"info":1,"user_dir":"x","trng":true,"levels":[],"plugins":[]}"#))
    }

    func testOnlyWhatDiffersIsAskedFor() throws {
        let supplies = try SaveSupplies.parse(output: Self.answer)
        let values = ["small_medipack": 12, "flares": 40, "uzi_ammo": -1, "shotgun_normal": 13, "no_such": 7]
        let changes = supplies.changes(to: values)
        XCTAssertEqual(changes, ["flares": 40, "uzi_ammo": -1])
        // In the order of the list, whatever order the dictionary has.
        XCTAssertEqual(supplies.setText(changes), "flares=40,uzi_ammo=-1")
        XCTAssertEqual(supplies.summary(of: changes), "Flares unlimited → 40, Uzis 300 → unlimited")
        XCTAssertTrue(supplies.changes(to: [:]).isEmpty)
    }

    func testEveryCountHasAPlainName() {
        let keys = ["small_medipack", "large_medipack", "flares", "pistols_ammo", "uzi_ammo", "revolver_ammo", "shotgun_normal",
                    "shotgun_wideshot", "grenade_normal", "grenade_super", "grenade_flash", "crossbow_normal", "crossbow_poison",
                    "crossbow_explosive"]
        for key in keys { XCTAssertNotEqual(SaveSupplies.label(for: key), key) }
        XCTAssertEqual(Set(keys.map(SaveSupplies.label)).count, keys.count)
    }

    // MARK: the changed copy's place

    func saves() throws -> URL {
        let url = scratch.appendingPathComponent("saves")
        try files.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    func names(_ folder: URL) -> [String] {
        ((try? files.contentsOfDirectory(atPath: folder.path)) ?? []).filter { !$0.hasPrefix(".") }.sorted()
    }

    func testInstallTakesTheLowestFreeSlotAndTheTrepFile() throws {
        let folder = try saves()
        try Data("zero".utf8).write(to: folder.appendingPathComponent("savegame.0"))
        try Data("trep zero".utf8).write(to: folder.appendingPathComponent("trepsave.0"))
        try Data("one".utf8).write(to: folder.appendingPathComponent("savegame.1"))
        let made = scratch.appendingPathComponent("savegame.edited")
        try Data("zero, edited".utf8).write(to: made)
        XCTAssertEqual(try SaveStore.install(made, asCopyOf: 0, in: folder), 2)
        XCTAssertEqual(names(folder), ["savegame.0", "savegame.1", "savegame.2", "trepsave.0", "trepsave.2"])
        XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("savegame.2"), encoding: .utf8), "zero, edited")
        XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("trepsave.2"), encoding: .utf8), "trep zero")
        XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("savegame.0"), encoding: .utf8), "zero")
        XCTAssertFalse(files.fileExists(atPath: made.path))
    }

    func testInstallWithNoFreeSlotLeavesEverything() throws {
        let folder = try saves()
        for slot in 0..<SaveStore.slotCount { try Data("s\(slot)".utf8).write(to: folder.appendingPathComponent("savegame.\(slot)")) }
        let made = scratch.appendingPathComponent("savegame.edited")
        try Data("edited".utf8).write(to: made)
        XCTAssertThrowsError(try SaveStore.install(made, asCopyOf: 0, in: folder)) {
            XCTAssertEqual($0 as? SaveStore.Problem, .noFreeSlot)
        }
        XCTAssertEqual(names(folder).count, SaveStore.slotCount)
        XCTAssertTrue(files.fileExists(atPath: made.path))
    }

    // MARK: the whole act, with a stand-in for the engine

    /// A script that answers as the engine does: SAVE=edit copies the file named in the environment,
    /// with the counts asked for after it, to the place named there - or refuses, when told to.
    func engine(refusing: Bool = false) throws -> EngineInstall {
        let script = scratch.appendingPathComponent(refusing ? "refusing-engine" : "engine")
        let edit = refusing
            ? #"echo 'T4P_INFO_JSON: {"info":1,"error":"The author of this game protects its savegames."}'; exit 1"#
            : #"cat "$T4P_SAVE_FILE" > "$T4P_SAVE_OUT"; printf ' [%s] [%s]' "$T4P_SAVE_SET" "$1" >> "$T4P_SAVE_OUT"; echo '\#(Self.answer)'"#
        try """
        #!/bin/sh
        case "$2" in
        SAVE=info) echo '\(Self.answer)' ;;
        SAVE=edit) \(edit) ;;
        *) exit 2 ;;
        esac
        """.write(to: script, atomically: true, encoding: .utf8)
        try files.setAttributes([.posixPermissions: 0o755], ofItemAtPath: script.path)
        return EngineInstall(binary: script, workingDirectory: scratch)
    }

    func game() throws -> GameFolder {
        let root = scratch.appendingPathComponent("A Game")
        try files.createDirectory(at: root, withIntermediateDirectories: true)
        return GameFolder(root: root, hasManifest: true)
    }

    func testTheEditGoesIntoAFreeSlotAndTheOriginalStays() throws {
        let folder = try saves(), install = try engine(), game = try game()
        try Data("the save".utf8).write(to: folder.appendingPathComponent("savegame.0"))
        try Data("its trep".utf8).write(to: folder.appendingPathComponent("trepsave.0"))
        let supplies = try SaveSupplies.read(folder.appendingPathComponent("savegame.0"), game: game, install: install)
        XCTAssertEqual(supplies.supplies.count, 4)
        let result = try SaveEditor.apply(["uzi_ammo": 500, "small_medipack": 20], to: supplies, slot: 0, in: folder, game: game, install: install)
        XCTAssertEqual(result.slot, 1)
        XCTAssertEqual(names(folder), ["savegame.0", "savegame.1", "trepsave.0", "trepsave.1"])
        XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("savegame.0"), encoding: .utf8), "the save")
        // The engine was given the game's folder, the file and the counts, in the list's order.
        XCTAssertEqual(try String(contentsOf: folder.appendingPathComponent("savegame.1"), encoding: .utf8),
                       "the save [small_medipack=20,uzi_ammo=500] [PATH=\(game.root.path)/]")
    }

    func testARefusedEditLeavesTheFolderAsItWas() throws {
        let folder = try saves(), game = try game()
        try Data("the save".utf8).write(to: folder.appendingPathComponent("savegame.0"))
        let supplies = try SaveSupplies.parse(output: Self.answer)
        XCTAssertThrowsError(try SaveEditor.apply(["flares": 3], to: supplies, slot: 0, in: folder, game: game, install: try engine(refusing: true))) {
            XCTAssertEqual($0 as? EngineInfo.Problem, .engine("The author of this game protects its savegames."))
        }
        XCTAssertEqual(names(folder), ["savegame.0"])
        XCTAssertThrowsError(try SaveEditor.apply(["flares": 3], to: supplies, slot: 7, in: folder, game: game, install: try engine())) {
            XCTAssertEqual($0 as? SaveStore.Problem, .noSuchSave(7))
        }
        XCTAssertEqual(names(folder), ["savegame.0"])
    }
}
