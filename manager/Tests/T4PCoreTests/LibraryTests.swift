import XCTest
@testable import T4PCore

final class LibraryTests: XCTestCase {
    var scratch: URL!

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory
            .appendingPathComponent("t4pcore-library-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    func folder(_ path: String) throws -> URL {
        let url = scratch.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    func write(_ text: String, _ url: URL) throws {
        try Data(text.utf8).write(to: url)
    }

    func manifest(name: String, directory: String, trng: [Int] = [1, 3, 0, 7]) -> String {
        """
        {"global_info":{"manifest_compatibility_version":1,"game_name":"\(name)","authors":"Somebody",
        "release_date":"24/12/2011","game_user_dir_name":"\(directory)","trng_version_major":\(trng[0]),
        "trng_version_minor":\(trng[1]),"trng_version_maintainence":\(trng[2]),"trng_version_build":\(trng[3]),
        "trng_version_is_plus":false}}
        """
    }

    /// A game folder with a script and a manifest.
    @discardableResult
    func makeGame(_ path: String, name: String, directory: String) throws -> URL {
        let url = try folder(path)
        try write("", url.appendingPathComponent("SCRIPT.DAT"))
        try write(manifest(name: name, directory: directory), url.appendingPathComponent("game_mod_config.json"))
        return url
    }

    func header(name: String, counter: Int32, days: Int16, hours: Int16, minutes: Int16, seconds: Int16) -> Data {
        var data = Data(count: 75)
        data.replaceSubrange(0..<name.utf8.count, with: Data(name.utf8))
        withUnsafeBytes(of: counter.littleEndian) { data.append(contentsOf: $0) }
        for value in [days, hours, minutes, seconds] {
            withUnsafeBytes(of: value.littleEndian) { data.append(contentsOf: $0) }
        }
        data.append(Data(count: 100))   // the save itself follows
        return data
    }

    // MARK: manifest

    func testManifest() throws {
        let url = scratch.appendingPathComponent("m.json")
        try write(manifest(name: "Mists", directory: "Titak-Mists"), url)
        let read = try GameManifest.read(url)
        XCTAssertEqual(read.name, "Mists")
        XCTAssertEqual(read.authors, "Somebody")
        XCTAssertEqual(read.userDirectory, "Titak-Mists")
        XCTAssertEqual(read.trngVersion, "1.3.0.7")

        try write(manifest(name: "Plain", directory: "Plain", trng: [0, 0, 0, 0]), url)
        XCTAssertNil(try GameManifest.read(url).trngVersion)

        try write("{\"global_info\":{\"game_name\":\"No folder\"}}", url)
        XCTAssertThrowsError(try GameManifest.read(url))
        try write("not json", url)
        XCTAssertThrowsError(try GameManifest.read(url))
    }

    // MARK: saves

    func testSaveHeader() throws {
        // The header of a real save of The Quest of Gold: counter 626, 14:08:14 played.
        let data = header(name: "The Mineral City", counter: 626, days: 0, hours: 14, minutes: 8, seconds: 14)
        let parsed = try XCTUnwrap(SaveGame.parseHeader(data))
        XCTAssertEqual(parsed.name, "The Mineral City")
        XCTAssertEqual(parsed.counter, 626)
        XCTAssertEqual(parsed.played, 14 * 3600 + 8 * 60 + 14)
        XCTAssertEqual(SaveGame.playedText(parsed.played), "14:08:14")
        XCTAssertEqual(SaveGame.playedText(86400 + 2 * 3600 + 3 * 60 + 4), "1d 02:03:04")

        XCTAssertNil(SaveGame.parseHeader(data.prefix(60)))
        // A game in another script (log 1324): the same bytes are other letters.
        var russian = Data(data)
        russian.replaceSubrange(0..<75, with: [0xC3, 0xF0, 0xEE, 0xE1] + [UInt8](repeating: 0, count: 71))
        XCTAssertEqual(SaveGame.parseHeader(russian, codePage: 1251)?.name, "Гроб")
        XCTAssertEqual(SaveGame.parseHeader(russian)?.name, "Ãðîá")
        XCTAssertEqual(SaveGame.parseHeader(russian, codePage: 99999)?.name, "Ãðîá")   // none such: as 1252
        XCTAssertNil(SaveGame.parseHeader(header(name: "x", counter: 1, days: 0, hours: 99, minutes: 0, seconds: 0)))
        XCTAssertNil(SaveGame.parseHeader(header(name: "x", counter: -1, days: 0, hours: 0, minutes: 0, seconds: 0)))
    }

    func testOnlySavegameNumberIsASlot() {
        XCTAssertEqual(SaveGame.slot(ofFileNamed: "savegame.5"), 5)
        XCTAssertEqual(SaveGame.slot(ofFileNamed: "SAVEGAME.12"), 12)
        XCTAssertNil(SaveGame.slot(ofFileNamed: "savegame.5.tmp"))
        XCTAssertNil(SaveGame.slot(ofFileNamed: "savegame.3.pre-lift-fix"))
        XCTAssertNil(SaveGame.slot(ofFileNamed: "trepsave.3"))
        XCTAssertNil(SaveGame.slot(ofFileNamed: "savegame."))
        XCTAssertNil(SaveGame.slot(ofFileNamed: "README.txt"))
    }

    func testSavesOfAFolder() throws {
        let saves = try folder("root/game_data/G/saves")
        try header(name: "Second", counter: 2, days: 0, hours: 1, minutes: 0, seconds: 0)
            .write(to: saves.appendingPathComponent("savegame.10"))
        try header(name: "First", counter: 1, days: 0, hours: 0, minutes: 30, seconds: 0)
            .write(to: saves.appendingPathComponent("savegame.2"))
        try Data(count: 10).write(to: saves.appendingPathComponent("savegame.3"))       // cut short: an empty slot
        try header(name: "Temp", counter: 9, days: 0, hours: 0, minutes: 0, seconds: 0)
            .write(to: saves.appendingPathComponent("savegame.4.tmp"))
        let list = SaveGame.list(in: saves)
        XCTAssertEqual(list.map(\.slot), [2, 10])
        XCTAssertEqual(list.map(\.name), ["First", "Second"])
        XCTAssertEqual(SaveGame.list(in: scratch.appendingPathComponent("nowhere")), [])
    }

    // MARK: library

    func testAddSaveReloadRemove() throws {
        let root = DataRoot(url: try folder("root"))
        let game = try makeGame("games/Author-Level", name: "The Level", directory: "Author-Level")
        let library = Library(root: root)
        XCTAssertTrue(library.entries.isEmpty)

        let found = try GameFolder.resolve(game)
        XCTAssertTrue(library.add(found))
        XCTAssertFalse(library.add(found), "the same folder is not added twice")
        XCTAssertEqual(library.entries.first?.title, "The Level")
        try library.save()

        let again = Library(root: root)
        XCTAssertEqual(again.entries, library.entries)
        XCTAssertNil(again.setAside)

        var described = again.describe(again.entries[0])
        XCTAssertEqual(described.title, "The Level")
        XCTAssertEqual(described.status, .notStarted)
        XCTAssertTrue(described.canPlay)

        let saves = try folder("root/game_data/Author-Level/saves")
        try header(name: "Start", counter: 1, days: 0, hours: 0, minutes: 5, seconds: 0)
            .write(to: saves.appendingPathComponent("savegame.0"))
        described = again.describe(again.entries[0])
        XCTAssertEqual(described.status, .inProgress)
        XCTAssertEqual(described.played, 300)

        again.update(again.entries[0].id) { $0.completed = true }
        XCTAssertEqual(again.describe(again.entries[0]).status, .completed)

        again.remove([again.entries[0].id])
        XCTAssertTrue(again.entries.isEmpty)
        XCTAssertTrue(FileManager.default.fileExists(atPath: game.path), "removing from the library leaves the folder")
        XCTAssertTrue(FileManager.default.fileExists(atPath: saves.appendingPathComponent("savegame.0").path))
    }

    func testStatusOfAMissingFolderAndOfAGameWithoutManifest() throws {
        let root = DataRoot(url: try folder("root"))
        let library = Library(root: root)
        let gone = LibraryEntry(path: scratch.appendingPathComponent("gone").path, title: "Gone Game")
        XCTAssertEqual(library.describe(gone).status, .missing)
        XCTAssertEqual(library.describe(gone).title, "Gone Game")

        let bare = try folder("games/Bare")
        try write("", bare.appendingPathComponent("script.dat"))
        XCTAssertTrue(library.add(try GameFolder.resolve(bare)))
        let described = library.describe(library.entries[0])
        XCTAssertEqual(described.status, .noManifest)
        XCTAssertEqual(described.title, "Bare")
        XCTAssertFalse(described.canPlay)
    }

    func testAnUnreadableLibraryIsPutAsideNotOverwritten() throws {
        let root = DataRoot(url: try folder("root"))
        try write("{ this is not the library", root.libraryFile)
        let library = Library(root: root)
        XCTAssertTrue(library.entries.isEmpty)
        let aside = try XCTUnwrap(library.setAside)
        XCTAssertEqual(try String(contentsOf: aside, encoding: .utf8), "{ this is not the library")
        XCTAssertFalse(FileManager.default.fileExists(atPath: root.libraryFile.path))
    }

    func testScanFindsGamesAtAnyDepthAndStopsInsideOne() throws {
        try makeGame("levels/A-One", name: "One", directory: "A-One")
        try makeGame("levels/played/B-Two/Engine", name: "Two", directory: "B-Two")
        try makeGame("levels/Pack/sub/deeper/C-Three", name: "Three", directory: "C-Three")
        try makeGame("levels/A-One/backup/copy", name: "Copy inside a game", directory: "X")
        try makeGame("levels/.hidden/D", name: "Hidden", directory: "D")
        _ = try folder("levels/TEN_levels/The Ladder/Scripts")
        let bare = try folder("levels/E-NoManifest")
        try write("", bare.appendingPathComponent("Script.dat"))

        let found = Library.scan(scratch.appendingPathComponent("levels"))
        XCTAssertEqual(found.map { $0.displayName }.sorted(), ["A-One", "B-Two", "C-Three", "E-NoManifest"])
        XCTAssertEqual(found.first { $0.displayName == "E-NoManifest" }?.hasManifest, false)
        XCTAssertEqual(found.first { $0.displayName == "B-Two" }?.root.lastPathComponent, "Engine")

        XCTAssertEqual(Library.scan(scratch.appendingPathComponent("levels"), maxDepth: 1).count, 2)
    }
}
