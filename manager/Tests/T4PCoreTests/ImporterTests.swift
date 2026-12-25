import XCTest
@testable import T4PCore

final class ImporterTests: XCTestCase {
    var scratch: URL!
    var games: URL!
    var root: DataRoot!

    /// `manager/Resources/manifests` - the library the app brings along.
    static let resources = URL(fileURLWithPath: #filePath)
        .deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        .appendingPathComponent("Resources/manifests")

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory
            .appendingPathComponent("t4pcore-import-" + UUID().uuidString).resolvingSymlinksInPath()
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
        games = scratch.appendingPathComponent("games")
        root = DataRoot(url: scratch.appendingPathComponent("data"))
    }

    func folder(_ path: String) throws -> URL {
        let url = scratch.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: url, withIntermediateDirectories: true)
        return url
    }

    func write(_ text: String, _ url: URL) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try Data(text.utf8).write(to: url)
    }

    func manifest(name: String, directory: String) -> String {
        """
        {
            "global_info":{
                "manifest_compatibility_version":1,
                "game_name":"\(name)",
                "authors":"Somebody",
                "release_date":"24/12/2011",
                "game_user_dir_name":"\(directory)"
            }
        }
        """
    }

    /// A game folder: script, one level file, and a manifest unless `bare`.
    @discardableResult
    func makeGame(_ path: String, name: String = "A Game", directory: String = "a-game", bare: Bool = false) throws -> URL {
        let url = try folder(path)
        try write("script", url.appendingPathComponent("SCRIPT.DAT"))
        try write("level", url.appendingPathComponent("data/level1.tr4"))
        if !bare { try write(manifest(name: name, directory: directory), url.appendingPathComponent("game_mod_config.json")) }
        return url
    }

    /// A stand-in for the extractor: a shell script that writes a manifest to `--out`.
    func fakeGenerator(fails: Bool = false) throws -> ManifestGenerator {
        let script = scratch.appendingPathComponent(fails ? "fail.sh" : "extract.sh")
        let body = fails ? "#!/bin/sh\necho 'tomb4.exe is a .NET program - a launcher' >&2\nexit 1\n" : """
        #!/bin/sh
        while [ $# -gt 0 ]; do
          case "$1" in
            --name) name="$2"; shift;; --authors) authors="$2"; shift;; --date) date="$2"; shift;;
            --user_dir) dir="$2"; shift;; --out) out="$2"; shift;; --exe_file) exe="$2"; shift;;
          esac
          shift
        done
        printf '{"global_info":{"manifest_compatibility_version":1,"game_name":"%s","authors":"%s","release_date":"%s","game_user_dir_name":"%s","made_from":"%s"}}' "$name" "$authors" "$date" "$dir" "$exe" > "$out"
        echo side > font_table.txt

        """
        try write(body, script)
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: script.path)
        return ManifestGenerator(program: script)
    }

    /// A file that looks like a tomb4.exe to `isTomb4Like`: MZ, PE, i386, PE32, no .NET header.
    func writeEngineExe(_ url: URL, dotNet: Bool = false, size: Int = GameInspection.smallestEngine) throws {
        var data = Data(count: size)
        data[0] = 0x4D; data[1] = 0x5A
        data[0x3C] = 0x80
        data.replaceSubrange(0x80..<0x84, with: [0x50, 0x45, 0, 0])
        data[0x84] = 0x4C; data[0x85] = 0x01                    // machine
        data[0x98] = 0x0B; data[0x99] = 0x01                    // optional header magic
        data[0x98 + 92] = 16                                    // number of data directories
        if dotNet { data[0x98 + 96 + 14 * 8] = 0x10 }
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try data.write(to: url)
    }

    func importer(_ library: Library, generator: ManifestGenerator? = nil, manifests: ManifestLibrary? = nil) -> Importer {
        Importer(library: library, gamesFolder: games, manifests: manifests, generator: generator, engine: nil)
    }

    // MARK: the manifest editor

    func testEditorChangesOnlyTheDescription() throws {
        let text = Data(manifest(name: "Old Name", directory: "dir").utf8)
        let new = try ManifestEditor.edited(text, to: GameDescription(name: "New \"Name\"", authors: "A, B", releaseDate: "01/02/2003"))
        let read = try JSONSerialization.jsonObject(with: new) as! [String: [String: Any]]
        XCTAssertEqual(read["global_info"]?["game_name"] as? String, "New \"Name\"")
        XCTAssertEqual(read["global_info"]?["authors"] as? String, "A, B")
        XCTAssertEqual(read["global_info"]?["release_date"] as? String, "01/02/2003")
        XCTAssertEqual(read["global_info"]?["game_user_dir_name"] as? String, "dir")
        // Back to the old values: the very same bytes.
        let back = try ManifestEditor.edited(new, to: GameDescription(name: "Old Name", authors: "Somebody", releaseDate: "24/12/2011"))
        XCTAssertEqual(back, text)
    }

    func testEditorAddsMissingValues() throws {
        let text = Data("{\n  \"levels\": [{\"a\": \"}\"}],\n  \"global_info\": {\n    \"game_user_dir_name\": \"d\"\n  }\n}".utf8)
        let new = try ManifestEditor.edited(text, to: GameDescription(name: "N", authors: "", releaseDate: ""))
        let read = try JSONSerialization.jsonObject(with: new) as! [String: Any]
        let info = read["global_info"] as! [String: Any]
        XCTAssertEqual(info["game_name"] as? String, "N")
        XCTAssertEqual(info["authors"] as? String, "")
        XCTAssertEqual(info["game_user_dir_name"] as? String, "d")
        XCTAssertNotNil(read["levels"])
    }

    func testEditorRefusesWhatIsNoManifest() {
        XCTAssertThrowsError(try ManifestEditor.edited(Data("[1,2]".utf8), to: GameDescription(name: "", authors: "", releaseDate: "")))
        XCTAssertThrowsError(try ManifestEditor.edited(Data("{\"global_info\":3}".utf8), to: GameDescription(name: "", authors: "", releaseDate: "")))
    }

    /// Every manifest the app brings along: edited and edited back gives the same bytes, and the
    /// edit changes nothing but the three values (the editor checks that itself, or throws).
    func testEditorOnEveryTunedManifest() throws {
        let folder = Self.resources.appendingPathComponent("tuned")
        let names = try FileManager.default.contentsOfDirectory(atPath: folder.path).filter { $0.hasSuffix(".json") }
        XCTAssertGreaterThanOrEqual(names.count, 30)
        for name in names {
            let url = folder.appendingPathComponent(name)
            let old = try Data(contentsOf: url)
            let had = try GameManifest.read(url)
            let new = try ManifestEditor.edited(old, to: GameDescription(name: "Ünïcode / \"quoted\"", authors: "x\\y", releaseDate: ""))
            XCTAssertNotEqual(new, old, name)
            let back = try ManifestEditor.edited(new, to: GameDescription(name: had.name, authors: had.authors, releaseDate: had.releaseDate))
            XCTAssertEqual(back, old, name)
        }
    }

    func testEditorKeepsTheFirstState() throws {
        let game = try makeGame("g", name: "One", directory: "one")
        let file = game.appendingPathComponent("game_mod_config.json")
        let first = try Data(contentsOf: file)
        try ManifestEditor.apply(GameDescription(name: "Two", authors: "", releaseDate: ""), to: file)
        try ManifestEditor.apply(GameDescription(name: "Three", authors: "", releaseDate: ""), to: file)
        XCTAssertEqual(try GameManifest.read(file).name, "Three")
        XCTAssertEqual(try Data(contentsOf: game.appendingPathComponent("game_mod_config.before-edit.json")), first)
    }

    func testDates() {
        XCTAssertEqual(GameDescription.normalDate("3.2.2008"), "03/02/2008")
        XCTAssertEqual(GameDescription.normalDate("2008-02-03"), "03/02/2008")
        XCTAssertEqual(GameDescription.normalDate(" 24/12/2011 "), "24/12/2011")
        XCTAssertEqual(GameDescription.normalDate(""), "")
        XCTAssertNil(GameDescription.normalDate("31/02/2008"))
        XCTAssertNil(GameDescription.normalDate("next year"))
    }

    // MARK: what a folder is

    func testForeignGames() {
        XCTAssertEqual(GameInspection.classify(["tombengine.exe", "level.ten"]), .tombEngine)
        XCTAssertEqual(GameInspection.classify(["tr1x.exe", "level1.phd"]), .tr1x)
        XCTAssertEqual(GameInspection.classify(["wall.tr2", "tombpc.dat"]), .otherClassic("Tomb Raider 2 or 3"))
        XCTAssertEqual(GameInspection.classify(["joby.trc", "script.dat"]), .otherClassic("Tomb Raider 5 (Chronicles)"))
        XCTAssertEqual(GameInspection.classify(["level.tr4"]), .levelsWithoutScript)
        XCTAssertEqual(GameInspection.classify(["readme.txt"]), .nothing)
    }

    func testEngineExecutables() throws {
        let game = try makeGame("g", bare: true)
        try writeEngineExe(game.appendingPathComponent("Gold.exe"))
        try writeEngineExe(game.appendingPathComponent("tomb4.exe"))
        try writeEngineExe(game.appendingPathComponent("Launcher.exe"), dotNet: true)
        try writeEngineExe(game.appendingPathComponent("flep.exe"), size: 374_784)
        try write("not a program", game.appendingPathComponent("fake.exe"))
        XCTAssertEqual(GameInspection.engineExecutables(in: try GameFolder.resolve(game)), ["tomb4.exe", "Gold.exe"])
    }

    func testNames() {
        XCTAssertEqual(Importer.readable("LairOfTheMonkeyKing"), "Lair Of The Monkey King")
        XCTAssertEqual(Importer.readable("The_Quest_of_Gold"), "The Quest of Gold")
        XCTAssertEqual(Importer.readable("BtB2024 Peak"), "Bt B2024 Peak")
        XCTAssertEqual(Importer.userDirectoryName(from: "Clara Sponge: Henschel (v1.2)"), "Clara_Sponge_Henschel_v1.2")
        XCTAssertEqual(Importer.userDirectoryName(from: "///"), "game")
        XCTAssertEqual(Importer.unique("a-game", taken: ["a-game", "a-game-2"]), "a-game-3")
    }

    func testGuess() throws {
        let game = try GameFolder.resolve(try makeGame("Cowboy-LairOfTheMonkeyKing", bare: true))
        let guess = Importer.guess(names: ["Cowboy-LairOfTheMonkeyKing"], game: game, known: nil)
        XCTAssertEqual(guess.description, GameDescription(name: "Lair Of The Monkey King", authors: "Cowboy", releaseDate: ""))
        XCTAssertEqual(guess.userDirectory, "Cowboy-LairOfTheMonkeyKing")

        // The extractor's own metadata.ini wins.
        try write("[Game Information]\ngame_name = Lair of the Monkey King\nauthors = Cowboy\nrelease_date = 21/04/2024\ngame_user_dir_name = Cowboy-Lair\n",
                  game.root.appendingPathComponent("metadata.ini"))
        let second = Importer.guess(names: ["x"], game: game, known: nil)
        XCTAssertEqual(second.description, GameDescription(name: "Lair of the Monkey King", authors: "Cowboy", releaseDate: "21/04/2024"))
        XCTAssertEqual(second.userDirectory, "Cowboy-Lair")
    }

    func testManifestLibrary() throws {
        let library = try XCTUnwrap(ManifestLibrary(folder: Self.resources))
        XCTAssertGreaterThanOrEqual(library.tuned.count, 30)
        XCTAssertGreaterThanOrEqual(library.known.count, 150)
        XCTAssertEqual(library.known(matching: ["Agnes-Sudeki"])?.name, "Sudeki")
        XCTAssertEqual(library.known(matching: ["sudeki"])?.authors, "Agnes")
        XCTAssertNil(library.known(matching: ["a game nobody made"]))
        // Every tuned manifest is one the engine's format check and the manager can read.
        for entry in library.tuned {
            let file = Self.resources.appendingPathComponent("tuned").appendingPathComponent(entry.file)
            XCTAssertEqual(try GameManifest.read(file).userDirectory, entry.userDirectory)
        }
        // A folder that is no known release gets none.
        XCTAssertNil(library.tuned(for: try GameFolder.resolve(try makeGame("g", bare: true))))
    }

    func testEngineInfo() throws {
        let line = "noise\nT4P_INFO_JSON: {\"info\":1,\"user_dir\":\"d\",\"trng\":true,\"title\":true,\"levels\":[{\"index\":1,\"name\":\"Caf\\u00e9\",\"file\":\"data/a.tr4\",\"present\":true},{\"index\":2,\"name\":\"B\",\"file\":\"data/b.tr4\",\"present\":false},{\"index\":3,\"name\":\"none\",\"file\":null,\"present\":false}],\"plugins\":[{\"name\":\"Plugin_X\",\"present\":false,\"disabled\":false}]}\nmore\n"
        let info = try EngineInfo.parse(output: line)
        XCTAssertEqual(info.userDirectory, "d")
        XCTAssertEqual(info.levels[0].name, "Café")
        XCTAssertNil(info.codePage)
        let russian = try EngineInfo.parse(output: "T4P_INFO_JSON: {\"info\":1,\"user_dir\":\"d\",\"trng\":true,\"code_page\":1251,\"levels\":[{\"index\":1,\"name\":\"\\u0413\\u0440\",\"file\":null,\"present\":false}],\"plugins\":[]}")
        XCTAssertEqual(russian.codePage, 1251)
        XCTAssertEqual(EngineText.decoded(russian.levels[0].name), "Гр")
        XCTAssertEqual(info.playable.count, 2)
        XCTAssertEqual(info.missing.map(\.file), ["data/b.tr4"])
        XCTAssertEqual(info.plugins.first?.name, "Plugin_X")
        XCTAssertThrowsError(try EngineInfo.parse(output: "T4P_INFO_JSON: {\"info\":1,\"error\":\"Missing manifest\\n\"}\n")) {
            XCTAssertEqual($0 as? EngineInfo.Problem, .engine("Missing manifest"))
        }
        XCTAssertThrowsError(try EngineInfo.parse(output: "nothing\n"))
    }

    // MARK: archives

    func testArchive() throws {
        let game = try makeGame("pack/My Game/Engine", bare: true)
        try write("read me", game.deletingLastPathComponent().appendingPathComponent("readme.txt"))
        let zip = scratch.appendingPathComponent("My Game.zip")
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/zip")
        process.currentDirectoryURL = scratch.appendingPathComponent("pack")
        process.arguments = ["-q", "-r", zip.path, "My Game"]
        try process.run()
        process.waitUntilExit()
        XCTAssertTrue(Archive.isArchive(zip))
        XCTAssertFalse(Archive.isArchive(game))

        let out = scratch.appendingPathComponent("out")
        try Archive.extract(zip, into: out)
        let content = Archive.content(of: out)
        XCTAssertEqual(content.lastPathComponent, "My Game")
        XCTAssertEqual(Library.scan(content).map(\.root.lastPathComponent), ["Engine"])
        XCTAssertThrowsError(try Archive.extract(zip, into: out))   // not empty

        let broken = scratch.appendingPathComponent("broken.zip")
        try write("this is no archive", broken)
        XCTAssertThrowsError(try Archive.extract(broken, into: scratch.appendingPathComponent("out2")))
    }

    // MARK: the import

    func testLinkLeavesTheGameWhereItIs() throws {
        let source = try makeGame("somewhere/Titak-Mists", name: "Mists", directory: "mists")
        let library = Library(root: root)
        let importer = importer(library)
        let inspection = importer.inspect(source)
        XCTAssertEqual(inspection.candidates.count, 1)
        XCTAssertEqual(inspection.candidates[0].manifest, .own)
        XCTAssertEqual(inspection.candidates[0].description.name, "Mists")
        let outcomes = importer.perform(inspection, mode: .link)
        XCTAssertEqual(outcomes.count, 1)
        XCTAssertEqual(outcomes[0].notes, [])
        XCTAssertEqual(library.entries.count, 1)
        XCTAssertNil(library.entries[0].managedFolder)
        XCTAssertEqual(library.entries[0].path, source.path)
        XCTAssertFalse(FileManager.default.fileExists(atPath: games.path))

        // A second time: in the library already.
        let again = importer.inspect(source)
        XCTAssertTrue(again.candidates[0].inLibrary)
        XCTAssertFalse(again.candidates[0].include)
        XCTAssertEqual(importer.perform(again, mode: .link), [])
        XCTAssertEqual(library.entries.count, 1)
    }

    func testCopyAndMove() throws {
        let source = try makeGame("somewhere/My Game/Engine", name: "My Game", directory: "my-game")
        try write("launcher", source.deletingLastPathComponent().appendingPathComponent("Play.exe"))
        let library = Library(root: root)
        let importer = importer(library)

        let copied = importer.perform(importer.inspect(source.deletingLastPathComponent()), mode: .copy)
        XCTAssertEqual(copied[0].notes, [])
        let entry = try XCTUnwrap(library.entries.first)
        XCTAssertEqual(entry.managedFolder, games.appendingPathComponent("My Game").path)
        XCTAssertEqual(entry.path, games.appendingPathComponent("My Game/Engine").path)
        XCTAssertTrue(FileManager.default.fileExists(atPath: games.appendingPathComponent("My Game/Play.exe").path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: source.path), "a copy leaves the original")

        // The same folder moved: a second folder beside the first, the original gone.
        let moved = importer.perform(importer.inspect(source.deletingLastPathComponent()), mode: .move)
        XCTAssertEqual(moved[0].notes, [])
        XCTAssertEqual(library.entries.count, 2)
        XCTAssertEqual(library.entries[1].managedFolder, games.appendingPathComponent("My Game 2").path)
        XCTAssertFalse(FileManager.default.fileExists(atPath: source.path))
        // Both keep their saves in one folder: the second inspection said so.
        let third = try makeGame("elsewhere/Third", name: "Third", directory: "my-game")
        XCTAssertEqual(importer.inspect(third).candidates[0].sharesSavesWith, "My Game")
    }

    func testMoveOfALibraryGameKeepsItsEntry() throws {
        let source = try makeGame("somewhere/Old", name: "Old", directory: "old")
        let library = Library(root: root)
        let importer = importer(library)
        _ = importer.perform(importer.inspect(source), mode: .link)
        library.update(library.entries[0].id) { $0.completed = true }
        let id = library.entries[0].id
        var inspection = importer.inspect(source)
        inspection.candidates[0].include = true   // in the library already: unticked until the player wants it moved
        let outcomes = importer.perform(inspection, mode: .move)
        XCTAssertEqual(outcomes[0].entry, id)
        XCTAssertEqual(library.entries.count, 1)
        XCTAssertTrue(library.entries[0].completed)
        XCTAssertEqual(library.entries[0].path, games.appendingPathComponent("Old").path)
        XCTAssertEqual(library.entries[0].managedFolder, games.appendingPathComponent("Old").path)
    }

    func testSeveralGamesEachWithItsOwnFolder() throws {
        try makeGame("many/played/A-One/Engine", name: "One", directory: "one")
        try write("x", scratch.appendingPathComponent("many/played/A-One/readme.txt"))
        try makeGame("many/played/B-Two", name: "Two", directory: "two")
        try makeGame("many/C-Three", name: "Three", directory: "three")
        let library = Library(root: root)
        let importer = importer(library)
        let inspection = importer.inspect(scratch.appendingPathComponent("many"))
        XCTAssertEqual(inspection.candidates.map(\.unit.lastPathComponent).sorted(), ["A-One", "B-Two", "C-Three"])
        let outcomes = importer.perform(inspection, mode: .copy)
        XCTAssertEqual(outcomes.count, 3)
        XCTAssertEqual(Set(library.entries.compactMap(\.managedFolder)),
                       Set(["A-One", "B-Two", "C-Three"].map { games.appendingPathComponent($0).path }))
        XCTAssertTrue(FileManager.default.fileExists(atPath: games.appendingPathComponent("A-One/readme.txt").path))
    }

    func testGeneratedManifest() throws {
        let source = try makeGame("somewhere/Cowboy-LairOfTheMonkeyKing", bare: true)
        try writeEngineExe(source.appendingPathComponent("tomb4.exe"))
        let library = Library(root: root)
        let importer = importer(library, generator: try fakeGenerator())
        var inspection = importer.inspect(source)
        XCTAssertEqual(inspection.candidates[0].manifest, .generate(exes: ["tomb4.exe"]))
        XCTAssertEqual(inspection.candidates[0].description.authors, "Cowboy")
        XCTAssertEqual(inspection.candidates[0].userDirectory, "Cowboy-LairOfTheMonkeyKing")
        inspection.candidates[0].description = GameDescription(name: "Lair of the Monkey King", authors: "Cowboy", releaseDate: "21/04/2024")

        let outcomes = importer.perform(inspection, mode: .copy)
        XCTAssertEqual(outcomes[0].notes, [])
        XCTAssertEqual(outcomes[0].title, "Lair of the Monkey King")
        let copy = games.appendingPathComponent("Cowboy-LairOfTheMonkeyKing")
        let made = try GameManifest.read(copy.appendingPathComponent("game_mod_config.json"))
        XCTAssertEqual(made.authors, "Cowboy")
        XCTAssertEqual(made.releaseDate, "21/04/2024")
        XCTAssertEqual(made.userDirectory, "Cowboy-LairOfTheMonkeyKing")
        // The original folder got nothing: no manifest, no scratch file of the extractor.
        XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: source.path).sorted(), ["SCRIPT.DAT", "data", "tomb4.exe"])
        XCTAssertFalse(FileManager.default.fileExists(atPath: copy.appendingPathComponent("font_table.txt").path))

        // The same game once more: its saves folder gets a name of its own.
        let second = importer.inspect(source)
        XCTAssertEqual(second.candidates[0].userDirectory, "Cowboy-LairOfTheMonkeyKing-2")
    }

    func testGeneratorNeverReplacesAManifest() throws {
        let source = try makeGame("g", name: "Kept", directory: "kept")
        let generator = try fakeGenerator()
        XCTAssertThrowsError(try generator.generate(for: try GameFolder.resolve(source), exe: "tomb4.exe",
                                                    description: GameDescription(name: "x", authors: "", releaseDate: ""), userDirectory: "x"))
        XCTAssertEqual(try GameManifest.read(source.appendingPathComponent("game_mod_config.json")).name, "Kept")
    }

    func testAGameWithoutAManifestIsStillAdded() throws {
        let noExe = try makeGame("somewhere/NoExe", bare: true)
        let failing = try makeGame("somewhere/Failing", bare: true)
        try writeEngineExe(failing.appendingPathComponent("tomb4.exe"))
        let library = Library(root: root)
        let importer = importer(library, generator: try fakeGenerator(fails: true))
        let first = importer.perform(importer.inspect(noExe), mode: .link)
        XCTAssertTrue(first[0].notes[0].contains("no tomb4.exe"), first[0].notes[0])
        let second = importer.perform(importer.inspect(failing), mode: .link)
        XCTAssertTrue(second[0].notes[0].contains("launcher"), second[0].notes[0])
        XCTAssertEqual(library.games().map(\.status), [.noManifest, .noManifest])
    }

    func testArchiveImport() throws {
        try makeGame("pack/Wrapper/Engine", name: "Zipped", directory: "zipped")
        let zip = scratch.appendingPathComponent("Author-Zipped.zip")
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/zip")
        process.currentDirectoryURL = scratch.appendingPathComponent("pack")
        process.arguments = ["-q", "-r", zip.path, "Wrapper"]
        try process.run()
        process.waitUntilExit()

        let library = Library(root: root)
        let importer = importer(library)
        let inspection = importer.inspect(zip)
        XCTAssertEqual(inspection.candidates.count, 1)
        XCTAssertEqual(importer.leftovers().count, 1)
        let outcomes = importer.perform(inspection, mode: .link)   // the mode does not matter for an archive
        XCTAssertEqual(outcomes[0].notes, [])
        XCTAssertEqual(library.entries[0].path, games.appendingPathComponent("Author-Zipped/Engine").path)
        XCTAssertEqual(library.entries[0].managedFolder, games.appendingPathComponent("Author-Zipped").path)
        XCTAssertEqual(importer.leftovers(), [])
        XCTAssertTrue(FileManager.default.fileExists(atPath: zip.path))

        // Looked at and not wanted: nothing stays behind.
        let unwanted = importer.inspect(zip)
        importer.discard(unwanted)
        XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: games.path), ["Author-Zipped"])
    }

    /// Somebody drops their Downloads folder, which holds one game: the game goes, not the folder.
    func testOnlyTheGameIsBrought() throws {
        try makeGame("Downloads/Some Game/Engine", name: "Some", directory: "some")
        try write("launcher", scratch.appendingPathComponent("Downloads/Some Game/Play.exe"))
        try write("private", scratch.appendingPathComponent("Downloads/tax-return.pdf"))
        let library = Library(root: root)
        let importer = importer(library)
        let inspection = importer.inspect(scratch.appendingPathComponent("Downloads"))
        XCTAssertEqual(inspection.candidates[0].unit.lastPathComponent, "Some Game")
        _ = importer.perform(inspection, mode: .move)
        XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: games.path), ["Some Game"])
        XCTAssertTrue(FileManager.default.fileExists(atPath: games.appendingPathComponent("Some Game/Play.exe").path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: scratch.appendingPathComponent("Downloads/tax-return.pdf").path))
    }

    /// A folder of several TombEngine games: each is named, the folder is not called a game.
    func testACollectionOfForeignGamesIsRefusedOneByOne() throws {
        try write("x", scratch.appendingPathComponent("TEN/One/Engine/TombEngine.exe"))
        try write("x", scratch.appendingPathComponent("TEN/Two/Data/level.ten"))
        try write("x", scratch.appendingPathComponent("TEN/notes/readme.txt"))
        let inspection = importer(Library(root: root)).inspect(scratch.appendingPathComponent("TEN"))
        XCTAssertTrue(inspection.candidates.isEmpty)
        XCTAssertEqual(inspection.refusals.count, 2)
        XCTAssertTrue(inspection.refusals[0].hasPrefix("One is a TombEngine"))
        XCTAssertTrue(inspection.refusals[1].hasPrefix("Two is a TombEngine"))
    }

    func testRefusals() throws {
        let ten = try folder("TheLadder/Engine")
        try write("", ten.appendingPathComponent("TombEngine.exe"))
        try write("", ten.appendingPathComponent("Data/ladder.ten"))
        let library = Library(root: root)
        let importer = importer(library)
        let first = importer.inspect(ten.deletingLastPathComponent())
        XCTAssertEqual(first.candidates.count, 0)
        XCTAssertTrue(first.refusals[0].contains("TombEngine"), first.refusals[0])

        let five = try folder("Five")
        try write("", five.appendingPathComponent("SCRIPT.DAT"))
        try write("", five.appendingPathComponent("data/joby.trc"))
        XCTAssertTrue(importer.inspect(five).refusals[0].contains("Tomb Raider 5"))

        let text = scratch.appendingPathComponent("notes.txt")
        try write("x", text)
        XCTAssertTrue(importer.inspect(text).refusals[0].contains("neither a folder"))
    }

    // MARK: removal

    func testRemovalScopeAndTrash() throws {
        let linked = try makeGame("somewhere/Linked", name: "Linked", directory: "linked")
        let source = try makeGame("somewhere/Brought", name: "Brought", directory: "brought")
        let library = Library(root: root)
        let importer = importer(library)
        _ = importer.perform(importer.inspect(linked), mode: .link)
        _ = importer.perform(importer.inspect(source), mode: .copy)
        for directory in ["linked", "brought"] {
            try write("save", root.savesFolder(userDirectory: directory).appendingPathComponent("savegame.0"))
        }
        let ids = Set(library.entries.map(\.id))
        let scope = library.removalScope(ids)
        XCTAssertEqual(scope.folders.map(\.path), [games.appendingPathComponent("Brought").path])
        XCTAssertEqual(scope.inPlace, 1)
        XCTAssertEqual(scope.dataFolders.map(\.lastPathComponent).sorted(), ["brought", "linked"])

        // Only the brought game goes, with its files but not its saves.
        let brought = try XCTUnwrap(library.entries.first { $0.managedFolder != nil })
        var trashed: [URL] = []
        let problems = library.remove([brought.id], trashFolders: true, trashData: false) { url in
            trashed.append(url)
            try FileManager.default.moveItem(at: url, to: self.scratch.appendingPathComponent("trash-" + url.lastPathComponent))
        }
        XCTAssertEqual(problems, [])
        XCTAssertEqual(trashed.map(\.path), [games.appendingPathComponent("Brought").path])
        XCTAssertEqual(library.entries.map(\.title), ["Linked"])
        XCTAssertTrue(FileManager.default.fileExists(atPath: root.savesFolder(userDirectory: "brought").path))
        XCTAssertTrue(FileManager.default.fileExists(atPath: source.path))

        // A game added where it lies: whatever is chosen, its folder stays.
        trashed = []
        _ = library.remove(Set(library.entries.map(\.id)), trashFolders: true, trashData: true) { trashed.append($0) }
        XCTAssertEqual(trashed.map(\.lastPathComponent), ["linked"])
        XCTAssertTrue(FileManager.default.fileExists(atPath: linked.path))
    }

    func testASharedFolderStays() throws {
        try makeGame("pack/One", name: "One", directory: "shared")
        try makeGame("pack/Two", name: "Two", directory: "shared")
        let library = Library(root: root)
        // Two games brought in one folder (an archive with two games).
        try FileManager.default.createDirectory(at: games, withIntermediateDirectories: true)
        try FileManager.default.copyItem(at: scratch.appendingPathComponent("pack"), to: games.appendingPathComponent("Both"))
        for name in ["One", "Two"] {
            library.add(try GameFolder.resolve(games.appendingPathComponent("Both/\(name)")), managedFolder: games.appendingPathComponent("Both").path)
        }
        try write("save", root.savesFolder(userDirectory: "shared").appendingPathComponent("savegame.0"))
        let one = library.removalScope([library.entries[0].id])
        XCTAssertEqual(one.folders, [])
        XCTAssertEqual(one.dataFolders, [])
        let both = library.removalScope(Set(library.entries.map(\.id)))
        XCTAssertEqual(both.folders.map(\.path), [games.appendingPathComponent("Both").path])
        XCTAssertEqual(both.dataFolders.count, 1)
    }

    func testOldLibraryFileStillReads() throws {
        try FileManager.default.createDirectory(at: root.url, withIntermediateDirectories: true)
        try write("{\"version\":1,\"games\":[{\"id\":\"\(UUID().uuidString)\",\"path\":\"/x\",\"title\":\"T\",\"added\":\"2026-12-21T10:00:00Z\",\"completed\":true}]}",
                  root.libraryFile)
        let library = Library(root: root)
        XCTAssertEqual(library.entries.count, 1)
        XCTAssertNil(library.entries[0].managedFolder)
        XCTAssertNil(library.setAside)
    }
}
