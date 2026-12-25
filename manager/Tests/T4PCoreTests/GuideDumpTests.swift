import XCTest
@testable import T4PCore

/// Not a test of anything: `T4P_GUIDE_DUMP=<file>` writes how the guide was taken apart, to read it over.
final class GuideDumpTests: XCTestCase {
    func testDump() throws {
        guard let out = ProcessInfo.processInfo.environment["T4P_GUIDE_DUMP"] else { return }
        let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
        let guide = Guide(text: try String(contentsOf: root.appendingPathComponent("README.txt"), encoding: .utf8))
        var text = ""
        for section in guide.sections {
            text += "\n######## \(section.number). \(section.title)  (\(section.blocks.count) blocks)\n"
            for block in section.blocks {
                switch block {
                case .heading(let t): text += "[H] \(t)\n"
                case .paragraph(let t): text += "[P] \(t.prefix(110))\n"
                case .term(let t): text += "[T] \(t)\n"
                case .indented(let t): text += "[I] \(t.prefix(110))\n"
                case .bullets(let items): for item in items { text += "[*] \(item.prefix(100))\n" }
                case .fixed(let t): text += t.split(separator: "\n", omittingEmptySubsequences: false).map { "[F] \($0)" }.joined(separator: "\n") + "\n"
                }
            }
        }
        try text.write(toFile: out, atomically: true, encoding: .utf8)
    }
}
