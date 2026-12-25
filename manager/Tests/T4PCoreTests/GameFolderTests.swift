import XCTest
@testable import T4PCore

final class GameFolderTests: XCTestCase {
    var scratch: URL!

    override func setUpWithError() throws {
        scratch = FileManager.default.temporaryDirectory
            .appendingPathComponent("t4pcore-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: scratch, withIntermediateDirectories: true)
    }

    func makeFolder(_ path: String, files: [String]) throws -> URL {
        let folder = scratch.appendingPathComponent(path)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        for file in files {
            XCTAssertTrue(FileManager.default.createFile(atPath: folder.appendingPathComponent(file).path, contents: Data()))
        }
        return folder
    }

    func testScriptInTheFolderItself() throws {
        let folder = try makeFolder("Author-Level", files: ["SCRIPT.DAT", "game_mod_config.json"])
        let game = try GameFolder.resolve(folder)
        XCTAssertEqual(game.root.path, folder.standardizedFileURL.path)
        XCTAssertTrue(game.hasManifest)
        XCTAssertEqual(game.displayName, "Author-Level")
    }

    func testScriptInEngineSubfolder() throws {
        let folder = try makeFolder("Some Game", files: ["PLAY.exe"])
        _ = try makeFolder("Some Game/Engine", files: ["Script.dat"])
        let game = try GameFolder.resolve(folder)
        XCTAssertEqual(game.root.lastPathComponent.lowercased(), "engine")
        XCTAssertFalse(game.hasManifest)
        XCTAssertEqual(game.displayName, "Some Game")
    }

    func testAManifestAloneIsNotAGame() throws {
        // Movement At The Monastery's root once held a manifest and no script (log 1050).
        let folder = try makeFolder("OnlyManifest", files: ["game_mod_config.json"])
        XCTAssertThrowsError(try GameFolder.resolve(folder)) { error in
            XCTAssertEqual(error as? GameFolder.Problem, .noScript(folder.standardizedFileURL.path))
        }
    }

    func testAFileIsNotAFolder() throws {
        let folder = try makeFolder("Files", files: ["level.zip"])
        let file = folder.appendingPathComponent("level.zip")
        XCTAssertThrowsError(try GameFolder.resolve(file)) { error in
            XCTAssertEqual(error as? GameFolder.Problem, .notAFolder(file.standardizedFileURL.path))
        }
    }

    func testLogNamesAndRotation() throws {
        let folder = try makeFolder("Beyond the Basics 2024/Engine", files: ["script.dat"])
        let game = try GameFolder.resolve(folder)
        XCTAssertEqual(EngineLauncher.logBaseName(for: game), "Beyond_the_Basics_2024")

        let logs = scratch.appendingPathComponent("logs")
        let first = try EngineLauncher.rotateLog(for: game, in: logs)
        try Data("first run".utf8).write(to: first)
        let second = try EngineLauncher.rotateLog(for: game, in: logs)
        XCTAssertEqual(first, second)
        XCTAssertEqual(try Data(contentsOf: second).count, 0)
        let previous = logs.appendingPathComponent("Beyond_the_Basics_2024.prev.log")
        XCTAssertEqual(try String(contentsOf: previous, encoding: .utf8), "first run")
    }

    func testEngineIsFoundInABundleOrByOverride() throws {
        let bundle = scratch.appendingPathComponent("Tomb4Ever.app")
        let helpers = try makeFolder("Tomb4Ever.app/Contents/Helpers", files: ["tomb4ever-cli"])
        let engineFolder = try makeFolder("Tomb4Ever.app/Contents/Resources/engine", files: [])
        let binary = helpers.appendingPathComponent("tomb4ever-cli")
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: binary.path)

        let inBundle = EngineInstall.locate(bundleURL: bundle, environment: [:])
        XCTAssertEqual(inBundle?.binary.path, binary.path)
        XCTAssertEqual(inBundle?.workingDirectory.path, engineFolder.path)

        let portable = try makeFolder("portable", files: ["portable.txt"])
        let overridden = EngineInstall.locate(bundleURL: scratch, environment: [
            "T4P_ENGINE": binary.path, "T4P_ENGINE_CWD": portable.path,
        ])
        XCTAssertEqual(overridden?.binary.path, binary.standardizedFileURL.path)
        XCTAssertEqual(overridden?.workingDirectory.path, portable.standardizedFileURL.path)

        XCTAssertNil(EngineInstall.locate(bundleURL: scratch, environment: [:]))

        // The engine as a small app of its own inside the bundle is preferred to the bare program.
        let own = try makeFolder("Tomb4Ever.app/Contents/Helpers/Tomb4Ever Game.app/Contents/MacOS", files: ["tomb4ever-cli"])
        try FileManager.default.setAttributes([.posixPermissions: 0o755], ofItemAtPath: own.appendingPathComponent("tomb4ever-cli").path)
        let nested = EngineInstall.locate(bundleURL: bundle, environment: [:])
        XCTAssertEqual(nested?.binary.path, own.appendingPathComponent("tomb4ever-cli").path)
        XCTAssertEqual(nested?.workingDirectory.path, engineFolder.path)
    }
}
