import XCTest
@testable import T4PCore

/// Phase 5: the savegames as files - other slots, the Trash, another folder, the backups.
final class SaveTests: XCTestCase {
    var scratch: URL!
    let files = FileManager.default

    override func setUpWithError() throws {
        scratch = files.temporaryDirectory.appendingPathComponent("t4pcore-saves-" + UUID().uuidString)
        try files.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    override func tearDownWithError() throws {
        try? files.removeItem(at: scratch)
    }

    func folder(_ path: String) throws -> URL {
        let url = scratch.appendingPathComponent(path)
        try files.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    /// A savegame: the classic header and `body` after it.
    @discardableResult
    func save(_ slot: Int, in folder: URL, level: String = "The Valley", body: String = "", counter: Int32 = 1,
              date: Date? = nil) throws -> URL {
        var data = Data(count: 75)
        data.replaceSubrange(0..<level.utf8.count, with: Data(level.utf8))
        withUnsafeBytes(of: counter.littleEndian) { data.append(contentsOf: $0) }
        for value in [Int16(0), 1, 2, 3] { withUnsafeBytes(of: value.littleEndian) { data.append(contentsOf: $0) } }
        data.append(Data(("save \(slot) " + body).utf8))
        let url = folder.appendingPathComponent("savegame.\(slot)")
        try data.write(to: url)
        if let date { try files.setAttributes([.modificationDate: date], ofItemAtPath: url.path) }
        return url
    }

    func names(_ folder: URL) -> [String] {
        ((try? files.contentsOfDirectory(atPath: folder.path)) ?? []).filter { !$0.hasPrefix(".") }.sorted()
    }

    func bytes(_ url: URL) -> Data { (try? Data(contentsOf: url)) ?? Data() }

    // MARK: slots

    func testUsedAndFreeSlots() throws {
        let saves = try folder("saves")
        try save(0, in: saves)
        try save(2, in: saves)
        try Data("x".utf8).write(to: saves.appendingPathComponent("trepsave.1"))      // an orphan still takes its slot
        try Data("x".utf8).write(to: saves.appendingPathComponent("savegame.3.tmp"))  // an interrupted save takes none
        try Data("x".utf8).write(to: saves.appendingPathComponent("keep.txt"))
        XCTAssertEqual(SaveStore.usedSlots(in: saves), [0, 1, 2])
        XCTAssertEqual(Array(SaveStore.freeSlots(in: saves).prefix(3)), [3, 4, 5])
        XCTAssertEqual(SaveStore.freeSlots(in: saves).count, 29)
    }

    func testDuplicateTakesTheLowestFreeSlotAndTheTrepFile() throws {
        let saves = try folder("saves")
        let then = Date(timeIntervalSince1970: 1_700_000_000)
        let first = try save(0, in: saves, date: then)
        try save(1, in: saves)
        try Data("trep 0".utf8).write(to: saves.appendingPathComponent("trepsave.0"))
        XCTAssertEqual(try SaveStore.duplicate(slot: 0, in: saves), 2)
        XCTAssertEqual(bytes(saves.appendingPathComponent("savegame.2")), bytes(first))
        XCTAssertEqual(bytes(saves.appendingPathComponent("trepsave.2")), Data("trep 0".utf8))
        // The copy is as old as the save it was made of.
        XCTAssertEqual(SaveGame.read(saves.appendingPathComponent("savegame.2"))?.modified, then)
        XCTAssertEqual(bytes(first), bytes(saves.appendingPathComponent("savegame.0")))
        XCTAssertThrowsError(try SaveStore.duplicate(slot: 9, in: saves)) { XCTAssertEqual($0 as? SaveStore.Problem, .noSuchSave(9)) }
    }

    func testDuplicateWithNoFreeSlot() throws {
        let saves = try folder("saves")
        for slot in 0..<SaveStore.slotCount { try save(slot, in: saves) }
        let before = names(saves)
        XCTAssertThrowsError(try SaveStore.duplicate(slot: 0, in: saves)) { XCTAssertEqual($0 as? SaveStore.Problem, .noFreeSlot) }
        XCTAssertEqual(names(saves), before)
    }

    func testTrashMovesBothFilesOfASlotAndNoOther() throws {
        let saves = try folder("saves")
        let bin = try folder("bin")
        try save(0, in: saves)
        try save(1, in: saves)
        try save(10, in: saves)
        try Data("t".utf8).write(to: saves.appendingPathComponent("trepsave.1"))
        try Data("t".utf8).write(to: saves.appendingPathComponent("trepsave.10"))
        let problems = SaveStore.trash(slots: [1], in: saves) { try self.files.moveItem(at: $0, to: bin.appendingPathComponent($0.lastPathComponent)) }
        XCTAssertEqual(problems, [])
        XCTAssertEqual(names(saves), ["savegame.0", "savegame.10", "trepsave.10"])
        XCTAssertEqual(names(bin), ["savegame.1", "trepsave.1"])
    }

    // MARK: another folder

    /// Exports as the app does it.
    private func export(_ saves: URL, to windows: URL) -> [SaveStore.Transfer] {
        let list = SaveGame.list(in: saves)
        return SaveStore.carry(list, from: .ours(saves), to: SaveStore.windowsPlace(for: list, from: .ours(saves), in: windows), limit: 100)
    }

    /// A TREP game: its program reads `save\savegame.N` and `save\trepsave.N`, whether the folder is there yet or not.
    func testExportKeepsNumbersAndPutsATrepGamesFilesInSave() throws {
        let saves = try folder("saves")
        let windows = try folder("windows/Game")
        try save(3, in: saves)
        try save(5, in: saves)
        try Data("trep 3".utf8).write(to: saves.appendingPathComponent("trepsave.3"))
        XCTAssertEqual(export(saves, to: windows).map(\.outcome), [.copied(3), .copied(5)])
        XCTAssertEqual(names(windows), ["save"])
        XCTAssertEqual(names(windows.appendingPathComponent("save")), ["savegame.3", "savegame.5", "trepsave.3"])
        // A second time nothing is written - nor when the "save" folder itself is chosen.
        XCTAssertEqual(export(saves, to: windows).map(\.outcome), [.alreadyThere(3), .alreadyThere(5)])
        XCTAssertEqual(export(saves, to: windows.appendingPathComponent("save")).map(\.outcome), [.alreadyThere(3), .alreadyThere(5)])
        XCTAssertEqual(names(windows.appendingPathComponent("save")), ["savegame.3", "savegame.5", "trepsave.3"])
    }

    /// FLEP's "Save Folder": the game ships a `save` folder with a note in it, and reads its savegames from there.
    func testExportGoesIntoAGamesSaveFolder() throws {
        let saves = try folder("saves")
        let windows = try folder("windows")
        try save(2, in: saves)
        XCTAssertEqual(export(saves, to: windows).map(\.outcome), [.copied(2)])
        XCTAssertEqual(names(windows), ["savegame.2"])          // a game without one: beside tomb4.exe
        let other = try folder("other")
        let inner = try folder("other/Save")
        try Data("keep".utf8).write(to: inner.appendingPathComponent("KEEPME.txt"))
        XCTAssertEqual(export(saves, to: other).map(\.outcome), [.copied(2)])
        XCTAssertEqual(names(other), ["Save"])
        XCTAssertEqual(names(inner), ["KEEPME.txt", "savegame.2"])
        // And back: the game's folder is chosen, its "Save" folder is read.
        let found = try XCTUnwrap(SaveStore.found(in: [other]))
        XCTAssertEqual(found.saves.map(\.slot), [2])
        XCTAssertEqual(found.place.saves.lastPathComponent, "Save")
    }

    func testExportNeverReplacesWhatIsThere() throws {
        let saves = try folder("saves")
        let windows = try folder("windows")
        try save(0, in: saves, body: "mine")
        let theirs = try save(0, in: windows, body: "theirs")
        let before = bytes(theirs)
        let results = SaveStore.carry(SaveGame.list(in: saves), from: .ours(saves), to: .windows(windows), limit: 100)
        XCTAssertEqual(results.map(\.outcome), [.copied(1)])
        XCTAssertEqual(bytes(theirs), before)
        XCTAssertEqual(bytes(windows.appendingPathComponent("savegame.1")), bytes(saves.appendingPathComponent("savegame.0")))
        XCTAssertEqual(SaveStore.summary(of: results, verb: "Exported"), "Exported 1 savegame (slot 0 as slot 1).")
    }

    func testImportFromAWindowsFolder() throws {
        let saves = try folder("saves")
        let windows = try folder("windows")
        try save(0, in: saves, body: "mine")
        try save(0, in: windows, body: "theirs")
        try save(7, in: windows, body: "theirs")
        try save(8, in: windows, level: "Another Game", body: "theirs")
        try files.createDirectory(at: windows.appendingPathComponent("SAVE"), withIntermediateDirectories: true)
        try Data("trep 7".utf8).write(to: windows.appendingPathComponent("SAVE/TREPSAVE.7"))
        let found = try XCTUnwrap(SaveStore.found(in: [windows]))
        XCTAssertEqual(found.saves.map(\.slot), [0, 7, 8])
        let results = SaveStore.carry(found.saves, from: found.place, to: .ours(saves), levelNames: ["Title", "the valley"])
        XCTAssertEqual(results.map(\.outcome), [.copied(1), .copied(7), .otherGame])
        XCTAssertEqual(names(saves), ["savegame.0", "savegame.1", "savegame.7", "trepsave.7"])
        XCTAssertEqual(bytes(saves.appendingPathComponent("trepsave.7")), Data("trep 7".utf8))
        XCTAssertTrue(String(decoding: bytes(saves.appendingPathComponent("savegame.0")), as: UTF8.self).hasSuffix("mine"))
    }

    func testImportStopsWhenTheSlotsAreFull() throws {
        let saves = try folder("saves")
        let other = try folder("other")
        for slot in 0..<(SaveStore.slotCount - 1) { try save(slot, in: saves, body: "mine") }
        try save(0, in: other, body: "a")
        try save(1, in: other, body: "b")
        let found = try XCTUnwrap(SaveStore.found(in: [other]))
        let results = SaveStore.carry(found.saves, from: found.place, to: .ours(saves))
        XCTAssertEqual(results.map(\.outcome), [.copied(31), .noRoom])
        XCTAssertEqual(SaveStore.summary(of: results, verb: "Imported"), "Imported 1 savegame (slot 0 as slot 31). 1 found no free slot.")
    }

    func testFoundTakesChosenFilesToo() throws {
        let other = try folder("other")
        let a = try save(4, in: other)
        try Data("no save".utf8).write(to: other.appendingPathComponent("readme.txt"))
        let found = try XCTUnwrap(SaveStore.found(in: [other.appendingPathComponent("readme.txt"), a]))
        XCTAssertEqual(found.saves.map(\.slot), [4])
        XCTAssertNil(SaveStore.found(in: [other.appendingPathComponent("readme.txt")]))
    }

    // MARK: backups

    func testBackupNames() throws {
        let date = try XCTUnwrap(SaveBackup.stamp.date(from: "20261221-114533"))
        let name = SaveBackup.name(date: date, fingerprint: "0123456789ab", kept: false)
        XCTAssertEqual(name, "saves-20261221-114533-0123456789ab.zip")
        let read = try XCTUnwrap(SaveBackup(url: scratch.appendingPathComponent(name)))
        XCTAssertEqual(read.date, date)
        XCTAssertFalse(read.kept)
        XCTAssertTrue(try XCTUnwrap(SaveBackup(url: scratch.appendingPathComponent("saves-20261221-114533-0123456789ab-kept.zip"))).kept)
        for other in ["saves.zip", "saves-20261221-114533-xyz.zip", "notes-20261221-114533-0123456789ab.zip", "saves-20261221-114533-0123456789ab.txt"] {
            XCTAssertNil(SaveBackup(url: scratch.appendingPathComponent(other)), other)
        }
    }

    func testBackupIsMadeOnceAndUnpacksToTheSameFiles() throws {
        let saves = try folder("data/Game/saves")
        let backups = scratch.appendingPathComponent("backups/Game")
        let then = Date(timeIntervalSince1970: 1_700_000_000)
        try save(0, in: saves, date: then)
        try save(1, in: saves)
        try Data("trep".utf8).write(to: saves.appendingPathComponent("trepsave.1"))
        try Data("half".utf8).write(to: saves.appendingPathComponent("savegame.2.tmp"))
        try save(5, in: try folder("data/Game/saves/bak"))   // a folder of the player's: not taken

        XCTAssertEqual(try SaveBackups.make(of: try folder("empty"), in: backups), .nothing)
        guard case .made(let first) = try SaveBackups.make(of: saves, in: backups) else { return XCTFail("no backup made") }
        XCTAssertEqual(first.fingerprint, SaveBackups.fingerprint(of: saves))
        XCTAssertEqual(try SaveBackups.make(of: saves, in: backups), .unchanged(first))
        XCTAssertEqual(SaveBackups.list(in: backups), [first])

        let unpacked = try SaveBackups.unpack(first)
        XCTAssertEqual(names(unpacked), ["savegame.0", "savegame.1", "trepsave.1"])
        XCTAssertEqual(bytes(unpacked.appendingPathComponent("savegame.0")), bytes(saves.appendingPathComponent("savegame.0")))
        XCTAssertEqual(SaveGame.read(unpacked.appendingPathComponent("savegame.0"))?.modified, then)
        SaveBackups.discard(unpacked: unpacked)
        XCTAssertFalse(files.fileExists(atPath: unpacked.deletingLastPathComponent().path))

        // A changed save makes the next backup; a date alone does not.
        try files.setAttributes([.modificationDate: Date()], ofItemAtPath: saves.appendingPathComponent("savegame.0").path)
        XCTAssertEqual(try SaveBackups.make(of: saves, in: backups), .unchanged(first))
        try save(1, in: saves, body: "played on")
        guard case .made(let second) = try SaveBackups.make(of: saves, in: backups) else { return XCTFail("no second backup") }
        XCTAssertNotEqual(second.fingerprint, first.fingerprint)
        XCTAssertEqual(SaveBackups.list(in: backups).map(\.id), [second.id, first.id])
    }

    func testOnlyTheNewestAutomaticBackupsStay() throws {
        let saves = try folder("saves")
        let backups = scratch.appendingPathComponent("backups")
        let start = Date(timeIntervalSince1970: 1_700_000_000)
        try save(0, in: saves, body: "kept")
        guard case .made(let own) = try SaveBackups.make(of: saves, in: backups, kept: true, now: start) else { return XCTFail() }
        XCTAssertTrue(own.kept)
        for round in 1...13 {
            try save(0, in: saves, body: "round \(round)")
            _ = try SaveBackups.make(of: saves, in: backups, now: start + Double(round * 60))
        }
        let list = SaveBackups.list(in: backups)
        XCTAssertEqual(list.filter { !$0.kept }.count, SaveBackups.kept)
        XCTAssertEqual(list.filter(\.kept).map(\.id), [own.id])
        XCTAssertEqual(list.first?.date, start + 13 * 60)
        // The newest automatic one becomes the player's own when asked for, without a second file.
        guard case .made(let promoted) = try SaveBackups.make(of: saves, in: backups, kept: true, now: start + 3600) else { return XCTFail() }
        XCTAssertTrue(promoted.kept)
        XCTAssertEqual(promoted.date, start + 13 * 60)
        XCTAssertEqual(SaveBackups.list(in: backups).count, list.count)
    }

    func testRestorePutsBackTheChosenSlotsOnly() throws {
        let saves = try folder("saves")
        let backups = scratch.appendingPathComponent("backups")
        let bin = try folder("bin")
        try save(0, in: saves, body: "old 0")
        try save(1, in: saves, body: "old 1")
        try save(2, in: saves, body: "old 2")
        try Data("old trep 1".utf8).write(to: saves.appendingPathComponent("trepsave.1"))
        guard case .made(let backup) = try SaveBackups.make(of: saves, in: backups) else { return XCTFail() }
        let old1 = bytes(saves.appendingPathComponent("savegame.1"))

        // The session after: slot 1 saved over, slot 2 gone, slot 3 new.
        try save(1, in: saves, body: "new 1")
        try Data("new trep 1".utf8).write(to: saves.appendingPathComponent("trepsave.1"))
        try files.removeItem(at: saves.appendingPathComponent("savegame.2"))
        try save(3, in: saves, body: "new 3")
        let new3 = bytes(saves.appendingPathComponent("savegame.3"))

        let unpacked = try SaveBackups.unpack(backup)
        defer { SaveBackups.discard(unpacked: unpacked) }
        XCTAssertEqual(SaveBackups.standing(slot: 0, unpacked: unpacked, saves: saves), .same)
        XCTAssertEqual(SaveBackups.standing(slot: 1, unpacked: unpacked, saves: saves), .differs)
        XCTAssertEqual(SaveBackups.standing(slot: 2, unpacked: unpacked, saves: saves), .absent)

        let results = SaveBackups.restore(slots: [0, 1, 2], from: unpacked, to: saves) {
            try self.files.moveItem(at: $0, to: bin.appendingPathComponent($0.lastPathComponent))
        }
        XCTAssertEqual(results.map(\.outcome), [.alreadyThere(0), .copied(1), .copied(2)])
        XCTAssertEqual(bytes(saves.appendingPathComponent("savegame.1")), old1)
        XCTAssertEqual(bytes(saves.appendingPathComponent("trepsave.1")), Data("old trep 1".utf8))
        XCTAssertEqual(bytes(saves.appendingPathComponent("savegame.3")), new3)       // not in the backup: stays
        XCTAssertEqual(names(saves), ["savegame.0", "savegame.1", "savegame.2", "savegame.3", "trepsave.1"])
        // What gave way is in the Trash, whole.
        XCTAssertEqual(names(bin), ["savegame.1", "trepsave.1"])
        XCTAssertTrue(String(decoding: bytes(bin.appendingPathComponent("savegame.1")), as: UTF8.self).hasSuffix("new 1"))
    }
}
