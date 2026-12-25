import XCTest
@testable import T4PCore

final class GuideTests: XCTestCase {
    static let sample = """
    ================================================================================
      A GUIDE                                                          READ ME FIRST
    ================================================================================

    This is the first
    paragraph.

    CONTENTS

         1. Starting a game
         2. Keys and moves

    New here? Read section 1.

    --------------------------------------------------------------------------------
    1. STARTING A GAME
    --------------------------------------------------------------------------------

    There are two ways.

      THE APP
      -------

        manager/build/Tomb4Ever.app          open it like any application

    Buttons under the table:

      * Play from the selected savegame.
      * Export: copies the selected savegames into a folder you
        choose.

      * Backups: see below.

    --------------------------------------------------------------------------------
    2. KEYS AND MOVES
    --------------------------------------------------------------------------------

        Arrow keys   move and turn
        Shift        walk

        1 to 6       weapons

    Monkey bars: turning around (Coyote Creek 2)
        While hanging from a monkey ceiling, with a ledge ahead of you at about
        head height, press JUMP + ACTION together.

        ./run_trle.sh TR_levels/TheCursedConundrum/Engine
    """

    func testSectionsAndTheirTitles() {
        let guide = Guide(text: Self.sample)
        XCTAssertEqual(guide.sections.map(\.number), [0, 1, 2])
        // The titles are the contents list's, not the capitals over the section.
        XCTAssertEqual(guide.sections.map(\.title), ["Welcome", "Starting a game", "Keys and moves"])
    }

    func testTheIntroductionDropsTheBannerAndTheContentsList() {
        let guide = Guide(text: Self.sample)
        XCTAssertEqual(guide.sections[0].blocks, [.paragraph("This is the first paragraph."), .paragraph("New here? Read section 1.")])
    }

    func testHeadingsFixedLinesAndLists() {
        let blocks = Guide(text: Self.sample).sections[1].blocks
        XCTAssertEqual(blocks, [
            .paragraph("There are two ways."),
            .heading("THE APP"),
            .fixed("manager/build/Tomb4Ever.app          open it like any application"),
            .paragraph("Buttons under the table:"),
            // An item runs on over its lines; a blank line between items does not end the list.
            .bullets(["Play from the selected savegame.", "Export: copies the selected savegames into a folder you choose.", "Backups: see below."]),
        ])
    }

    func testATableKeepsItsGapAndATermItsText() {
        let blocks = Guide(text: Self.sample).sections[2].blocks
        XCTAssertEqual(blocks, [
            .fixed("Arrow keys   move and turn\nShift        walk\n\n1 to 6       weapons"),
            .term("Monkey bars: turning around (Coyote Creek 2)"),
            .indented("While hanging from a monkey ceiling, with a ledge ahead of you at about head height, press JUMP + ACTION together."),
            .fixed("./run_trle.sh TR_levels/TheCursedConundrum/Engine"),
        ])
    }

    func testSearchLooksAtTitlesAndText() {
        let guide = Guide(text: Self.sample)
        XCTAssertEqual(guide.sections.filter { $0.contains("monkey") }.map(\.number), [2])
        XCTAssertEqual(guide.sections.filter { $0.contains("KEYS") }.map(\.number), [2])
        XCTAssertEqual(guide.sections.filter { $0.contains("savegame") }.map(\.number), [1])
    }

    /// The real guide: sixteen sections and the introduction, none of them empty, no row of dashes left over.
    func testTheProjectsGuide() throws {
        let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let guide = Guide(text: try String(contentsOf: root.appendingPathComponent("README.txt"), encoding: .utf8))
        XCTAssertEqual(guide.sections.map(\.number), Array(0...16))
        XCTAssertEqual(guide.sections[1].title, "Quickstart")
        // The command line and the first start of an unsigned app stand in README.md (whoever reads the Help has opened the app), and one game's name belongs into the notes on the games.
        for section in guide.sections {
            for text in section.blocks.map(\.text) {
                XCTAssertFalse(text.contains("run_trle") || text.contains("/tmp/") || text.contains("quarantine"), "section \(section.number): \(text.prefix(80))")
                if section.number < 16, let game = ["Bloody", "Coyote", "Easter Gardens", "Henschel", "Himalayan", "Jerusalem", "Monkey King", "Louvre", "Avalon", "Monastery",
                    "Plain of Jars", "Quest of Gold", "Sanctuary", "Cleopatra", "Shadow of Darkness", "Conundrum", "Redux", "Requiem", "TRBio", "Beyond the Basics", "Peak Pyramid"].first(where: text.contains) {
                    XCTFail("\(game) is named in section \(section.number): \(text.prefix(80))")
                }
            }
        }
        XCTAssertEqual(guide.sections[2].title, "Keys and moves")
        // "section 14" leads to section 14: every number named is one there is.
        let pattern = try NSRegularExpression(pattern: "[Ss]ections? (\\d+)")
        for text in guide.sections.flatMap(\.blocks).map(\.text) {
            for match in pattern.matches(in: text, range: NSRange(text.startIndex..., in: text)) {
                let number = try XCTUnwrap(Range(match.range(at: 1), in: text).flatMap { Int(text[$0]) })
                XCTAssertTrue((1...16).contains(number), text)
            }
        }
        for section in guide.sections {
            XCTAssertFalse(section.blocks.isEmpty, "section \(section.number)")
            for block in section.blocks {
                XCTAssertFalse(block.text.contains("-----"), "a rule left in section \(section.number): \(block.text.prefix(60))")
                XCTAssertFalse(block.text.trimmingCharacters(in: .whitespaces).isEmpty)
            }
        }
    }

    /// The reading size moves a step at a time, stops at both ends, and takes a stored number that is no step for the nearest one.
    func testTheReadingSize() {
        var size = ReadingSize(percent: nil), seen = [size.percent]
        while !size.isLargest { size = size.larger; seen.append(size.percent) }
        XCTAssertEqual(seen, [100, 115, 130, 150, 175, 200])
        XCTAssertEqual(size.larger, size)
        while !size.isSmallest { size = size.smaller }
        XCTAssertEqual(size.percent, 85)
        XCTAssertEqual(size.smaller, size)
        XCTAssertEqual(ReadingSize(percent: 120).percent, 115)
        XCTAssertEqual(ReadingSize(percent: -5).percent, 85)
        XCTAssertEqual(ReadingSize(percent: 9000).percent, 200)
    }

    /// Whose Tomb Raider is and that this project is unofficial (Crystal Dynamics' fan content policy asks for it) stands
    /// wherever people meet the project; the pictures are left out of the GPL.
    func testTheNoticeStandsEverywhere() throws {
        let project = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().deletingLastPathComponent()
        for name in ["README.txt", "README.md", "Tomb4Plus/README.md", "Tomb4Plus/THIRD_PARTY_NOTICES.md",
                     "manager/Resources/licences/ACKNOWLEDGEMENTS.txt", "manager/Sources/Tomb4EverApp/GuideViews.swift"] {
            let text = try String(contentsOf: project.appendingPathComponent(name), encoding: .utf8)
                .replacingOccurrences(of: "\n> ", with: " ").split(whereSeparator: \.isWhitespace).joined(separator: " ")
            // One wording everywhere; the About window takes it from the constant.
            XCTAssertTrue(text.contains(name.hasSuffix(".swift") ? "Notice.ownership" : Notice.ownership), name)
            XCTAssertTrue(text.localizedCaseInsensitiveContains("unofficial fan project"), name)
            if name != "Tomb4Plus/README.md" { XCTAssertTrue(text.contains("fan art"), name) }
        }
    }

    /// The acknowledgements of the License window are written in the guide's form.
    func testTheAcknowledgements() throws {
        let manager = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let text = try String(contentsOf: manager.appendingPathComponent("Resources/licences/ACKNOWLEDGEMENTS.txt"), encoding: .utf8)
        let blocks = Guide(text: text).sections.first?.blocks ?? []
        XCTAssertEqual(blocks.compactMap { if case .heading(let t) = $0 { return t } else { return nil } },
                       ["WHERE IT COMES FROM", "THE PROGRAMS WHOSE BEHAVIOUR IS REBUILT", "CODE AND LIBRARIES IN THE ENGINE", "AN INSPIRATION", "IN THIS APP", "THE GAMES",
                        "TOMB RAIDER AND LARA CROFT"])
        XCTAssertTrue(blocks.contains { $0.text.contains("Z-Image Turbo") })
        XCTAssertTrue(blocks.contains { if case .fixed(let t) = $0 { return t.contains("SDL 3") } else { return false } })
    }
}
