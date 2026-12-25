import XCTest
@testable import T4PCore

final class ScreenshotTests: XCTestCase {
    func folder() throws -> URL {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("t4p-shots-\(UUID().uuidString)")
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        addTeardownBlock { try? FileManager.default.removeItem(at: folder) }
        return folder
    }

    func testTheEnginesFileNames() {
        let plain = Screenshot.parse(name: "The Snowy Mountains - 2026-12-21 15.50.52.png")
        XCTAssertEqual(plain?.level, "The Snowy Mountains")
        XCTAssertEqual(plain.map { Calendar.current.dateComponents([.year, .month, .day, .hour, .minute, .second], from: $0.taken) },
                       DateComponents(year: 2026, month: 12, day: 21, hour: 15, minute: 50, second: 52))
        // A level's own " - " stays in its name; a second picture of one second has a number.
        XCTAssertEqual(Screenshot.parse(name: "Croft Manor - Courtyard - 2026-12-21 15.51.01 (2).png")?.level, "Croft Manor - Courtyard")
        XCTAssertNil(Screenshot.parse(name: "holiday.png"))
        XCTAssertNil(Screenshot.parse(name: "Level - 2026-13-45 99.99.99.png"))
    }

    func testAFoldersPicturesNewestFirst() throws {
        let folder = try folder()
        for name in ["One - 2026-12-20 10.00.00.png", "Two - 2026-12-21 09.00.00.png", "notes.txt", ".hidden.png", "own.jpg",
                     "Two - 2026-12-21 09.00.00 (2).png"] {
            try Data("x".utf8).write(to: folder.appendingPathComponent(name))
        }
        try FileManager.default.setAttributes([.modificationDate: Date(timeIntervalSince1970: 1_000)], ofItemAtPath: folder.appendingPathComponent("own.jpg").path)
        try FileManager.default.createDirectory(at: folder.appendingPathComponent("sub.png"), withIntermediateDirectories: true)
        let list = Screenshots.list(in: folder, game: "A Game")
        XCTAssertEqual(list.map(\.url.lastPathComponent),
                       ["Two - 2026-12-21 09.00.00 (2).png", "Two - 2026-12-21 09.00.00.png", "One - 2026-12-20 10.00.00.png", "own.jpg"])
        XCTAssertEqual(list.map(\.level), ["Two", "Two", "One", ""])
        XCTAssertEqual(list[0].caption, "A Game - Two")
        XCTAssertEqual(list[3].caption, "A Game")
        XCTAssertEqual(Screenshots.list(in: folder.appendingPathComponent("none")), [])
    }

    func testTheOrderOfASlideshow() {
        let pictures = (1...6).map { Screenshot(url: URL(fileURLWithPath: "/p/\($0).png"), level: "L\($0)", taken: Date(timeIntervalSince1970: Double($0))) }
        var generator = SystemRandomNumberGenerator()
        XCTAssertEqual(Screenshots.order(pictures, shuffled: false, using: &generator), pictures)
        // From a chosen picture on, and round to the ones before it.
        XCTAssertEqual(Screenshots.order(pictures, shuffled: false, first: pictures[4], using: &generator).map(\.level), ["L5", "L6", "L1", "L2", "L3", "L4"])
        let mixed = Screenshots.order(pictures, shuffled: true, first: pictures[2], using: &generator)
        XCTAssertEqual(mixed.first, pictures[2])
        XCTAssertEqual(Set(mixed), Set(pictures))
        XCTAssertEqual(mixed.count, 6)
        XCTAssertEqual(Screenshots.order([], shuffled: true, using: &generator), [])
    }

    func testTheMusicOfAFolder() throws {
        let folder = try folder()
        for name in ["10 last.mp3", "2 second.m4a", "1 first.WAV", "cover.jpg", "readme.txt", ".DS_Store"] {
            try Data("x".utf8).write(to: folder.appendingPathComponent(name))
        }
        XCTAssertEqual(SlideshowMusic.tracks(in: folder).map(\.lastPathComponent), ["1 first.WAV", "2 second.m4a", "10 last.mp3"])
        XCTAssertEqual(SlideshowMusic.tracks(in: folder.appendingPathComponent("none")), [])
    }
}
