import XCTest
@testable import T4PCore

/// `tomb4ever-manifest` (log 1339). What the generator reads out of an exe is tested elsewhere (`ExtractorTests`, `ExtractorReferenceTests`).
final class ManifestCommandTests: XCTestCase {
    var scratch: URL!
    static let manifests = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        .appendingPathComponent("Resources/manifests")

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory.appendingPathComponent("t4p-command-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
        addTeardownBlock { [scratch] in try? FileManager.default.removeItem(at: scratch!) }
    }

    /// A game folder with a script, a level and a program that looks like a tomb4.exe of the stock size.
    func makeGame(_ path: String, exe: String? = "tomb4.exe") throws -> URL {
        let folder = scratch.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: folder.appendingPathComponent("data"), withIntermediateDirectories: true)
        try Data("script".utf8).write(to: folder.appendingPathComponent("SCRIPT.DAT"))
        try Data("level".utf8).write(to: folder.appendingPathComponent("data/one.tr4"))
        if let exe {
            var bytes = [UInt8](repeating: 0, count: GameInspection.smallestEngine)
            bytes[0] = 0x4D; bytes[1] = 0x5A; bytes[0x3C] = 0x80                                      // MZ, where PE stands
            bytes[0x80] = 0x50; bytes[0x81] = 0x45; bytes[0x84] = 0x4C; bytes[0x85] = 0x01            // PE, i386
            bytes[0x98] = 0x0B; bytes[0x99] = 0x01; bytes[0x98 + 92] = 16                             // PE32, 16 directories
            bytes[0xB1785] = 0x37; bytes[0xB1786] = 0x30                                              // "70": the secrets, a text the generator reads
            try Data(bytes).write(to: folder.appendingPathComponent(exe))
        }
        return folder
    }

    func run(_ arguments: [String], library: ManifestLibrary? = nil) -> (status: Int32, said: String, complained: String) {
        var said: [String] = [], complained: [String] = []
        let status = ManifestCommand.run(arguments, library: library, data: DataRoot(url: scratch.appendingPathComponent("root")),
                                         say: { said.append($0) }, complain: { complained.append($0) })
        return (status, said.joined(separator: "\n"), complained.joined(separator: "\n"))
    }

    func testOptions() throws {
        let all = try ManifestCommand.parse(["--path", "a b", "--exe_file", "Gold.exe", "--name", "N", "--authors", "A", "--date", "1/2/2020",
                                             "--user_dir", "u", "--furr_syntax", "3", "--out", "o.json", "--generate"])
        XCTAssertEqual(all, ManifestCommand.Options(folder: "a b", name: "N", authors: "A", date: "1/2/2020", userDirectory: "u",
                                                    exe: "Gold.exe", furrSyntax: 3, generate: true, out: "o.json"))
        XCTAssertEqual(try ManifestCommand.parse(["game"]).folder, "game")
        for bad in [[], ["a", "b"], ["a", "--name"], ["a", "--furr_syntax", "4"], ["a", "--nonsense"], ["a", "--user_dir", "x/y"],
                    ["a", "--user_dir", ".."], ["a", "--user_dir", ""]] {
            XCTAssertEqual(run(bad).status, 2, "\(bad)")
        }
        XCTAssertEqual(run(["--help"]).status, 0)
        XCTAssertTrue(run(["--help"]).said.contains("--furr_syntax"))
    }

    func testMakesAManifestFromTheFoldersName() throws {
        let game = try makeGame("SomeOne-LostTemple/Engine")
        let made = run([scratch.appendingPathComponent("SomeOne-LostTemple").path])          // the folder above Engine
        XCTAssertEqual(made.status, 0, made.complained)
        let manifest = try XCTUnwrap(GameManifest.read(for: try GameFolder.resolve(game)))
        XCTAssertEqual(manifest.name, "Lost Temple")
        XCTAssertEqual(manifest.authors, "Some One")
        XCTAssertEqual(manifest.userDirectory, "SomeOne-LostTemple")
        XCTAssertFalse(made.said.contains("Note:"), made.said)
    }

    func testWhatIsSaidOutranksTheGuess() throws {
        let game = try makeGame("Thing", exe: "Gold.exe")
        try FileManager.default.createDirectory(at: scratch.appendingPathComponent("root/game_data/thing-2"), withIntermediateDirectories: true)
        let made = run([game.path, "--name", "The \"Thing\"", "--authors", "Me", "--date", "2020-03-04", "--user_dir", "thing-2"])
        XCTAssertEqual(made.status, 0, made.complained)
        let manifest = try XCTUnwrap(GameManifest.read(for: try GameFolder.resolve(game)))
        XCTAssertEqual([manifest.name, manifest.authors, manifest.releaseDate, manifest.userDirectory], ["The \"Thing\"", "Me", "04/03/2020", "thing-2"])
        XCTAssertTrue(made.said.contains("Made from Gold.exe"), made.said)
        XCTAssertTrue(made.said.contains("Note:"), "a savegame folder of that name exists: \(made.said)")
    }

    func testNothingIsReplaced() throws {
        let game = try makeGame("Thing")
        XCTAssertEqual(run([game.path]).status, 0)
        let file = game.appendingPathComponent(GameFolder.manifestName), first = try Data(contentsOf: file)
        let again = run([game.path, "--name", "Other"])
        XCTAssertEqual(again.status, 0)
        XCTAssertTrue(again.said.contains("already"), again.said)
        XCTAssertEqual(try Data(contentsOf: file), first)
        let out = scratch.appendingPathComponent("other.json")
        XCTAssertEqual(run([game.path, "--name", "Other", "--out", out.path]).status, 0)       // the game's own stays
        XCTAssertEqual(try GameManifest.read(out).name, "Other")
        XCTAssertEqual(try Data(contentsOf: file), first)
        XCTAssertEqual(run([game.path, "--out", out.path]).status, 1)
        XCTAssertEqual(try GameManifest.read(out).name, "Other")
        try Data("{}".utf8).write(to: file)                                                    // not a manifest: said, not mended
        XCTAssertEqual(run([game.path]).status, 1)
        XCTAssertEqual(try Data(contentsOf: file), Data("{}".utf8))
    }

    func testAKnownReleaseGetsItsOwnManifest() throws {
        let game = try makeGame("Known")
        let folder = scratch.appendingPathComponent("manifests")
        try FileManager.default.createDirectory(at: folder.appendingPathComponent("tuned"), withIntermediateDirectories: true)
        let tuned = try XCTUnwrap(ManifestLibrary(folder: Self.manifests)).tuned[0]
        try FileManager.default.copyItem(at: Self.manifests.appendingPathComponent("tuned/" + tuned.file), to: folder.appendingPathComponent("tuned/k.json"))
        let index: [String: Any] = ["version": 1, "known": [], "tuned": [[
            "file": "k.json", "scriptSHA1": ManifestLibrary.sha1(of: game.appendingPathComponent("SCRIPT.DAT"))!, "exe": "tomb4.exe",
            "exeSHA1": ManifestLibrary.sha1(of: game.appendingPathComponent("tomb4.exe"))!, "name": "Known", "authors": "", "date": "", "userDirectory": "k"]]]
        try JSONSerialization.data(withJSONObject: index).write(to: folder.appendingPathComponent("index.json"))
        let library = try XCTUnwrap(ManifestLibrary(folder: folder))
        let made = run([game.path, "--name", "Mine"], library: library)
        XCTAssertEqual(made.status, 0, made.complained)
        XCTAssertTrue(made.said.contains("not used"), made.said)
        XCTAssertEqual(try Data(contentsOf: game.appendingPathComponent(GameFolder.manifestName)), try Data(contentsOf: folder.appendingPathComponent("tuned/k.json")))
        let own = scratch.appendingPathComponent("own.json")
        XCTAssertEqual(run([game.path, "--name", "Mine", "--generate", "--out", own.path], library: library).status, 0)
        XCTAssertEqual(try GameManifest.read(own).name, "Mine")
    }

    func testRefusals() throws {
        XCTAssertTrue(run([scratch.appendingPathComponent("nowhere").path]).complained.contains("is not a folder"))
        let empty = try makeGame("NoExe", exe: nil)
        XCTAssertEqual(run([empty.path]).status, 1)
        XCTAssertTrue(run([empty.path]).complained.contains("No tomb4.exe"))
        let ten = scratch.appendingPathComponent("Ten")
        try FileManager.default.createDirectory(at: ten, withIntermediateDirectories: true)
        try Data().write(to: ten.appendingPathComponent("TombEngine.exe"))
        XCTAssertTrue(run([ten.path]).complained.contains("TombEngine"), run([ten.path]).complained)
        let game = try makeGame("Thing")
        XCTAssertTrue(run([game.path, "--date", "yesterday"]).complained.contains("not a date"))
        XCTAssertTrue(run([game.path, "--exe_file", "missing.exe"]).complained.contains("does not exist"))
        XCTAssertNil(GameFolder.entry(named: GameFolder.manifestName, in: game))
    }

    func testTheLibraryIsFoundFromABuild() {
        let build = Self.manifests.deletingLastPathComponent().deletingLastPathComponent().appendingPathComponent(".build/arm64-apple-macosx/release/tomb4ever-manifest")
        XCTAssertEqual(ManifestCommand.library(near: build, environment: [:])?.folder.standardizedFileURL.path, Self.manifests.standardizedFileURL.path)
        XCTAssertNil(ManifestCommand.library(near: URL(fileURLWithPath: "/usr/bin/true"), environment: [:]))
    }
}
