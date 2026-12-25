import XCTest
@testable import T4PCore

/// The FURR table of a TREP exe read from a made-up file (log 1299): what The Jerusalem Project's exe showed to be read wrongly.
final class FurrSyntaxTests: XCTestCase {
    private let table = 0xC1000, data = 0xC3100, base = 12_669_184

    private func hex(_ text: String) -> [UInt8] {
        stride(from: 0, to: text.count, by: 2).map { i in
            let from = text.index(text.startIndex, offsetBy: i)
            return UInt8(text[from..<text.index(from, offsetBy: 2)], radix: 16)!
        }
    }

    private func little(_ value: Int, _ count: Int) -> [UInt8] { (0..<count).map { UInt8(truncatingIfNeeded: value >> (8 * $0)) } }

    /// flipeffect -> (offset in the data, code)
    private func read(_ routines: [Int: (Int, [UInt8])], syntax: Int = 3) throws -> [[PyValue]] {
        var bytes = [UInt8](repeating: 0, count: 1_314_816)
        for (number, (offset, code)) in routines {
            bytes.replaceSubrange(table + 4 * (number - 47)..<table + 4 * (number - 47) + 4, with: little(base + offset, 4))
            bytes.replaceSubrange(data + offset..<data + offset + code.count, with: code)
        }
        let file = FileManager.default.temporaryDirectory.appendingPathComponent("furr-\(UUID().uuidString).exe")
        try Data(bytes).write(to: file)
        defer { try? FileManager.default.removeItem(at: file) }
        let result = try FurrSyntax.read(file, remapped: true, choice: syntax)
        guard case .list(let all)? = result["furr_flipeffects"] else { XCTFail("no list"); return [] }
        return all.map { if case .list(let commands) = $0 { return commands } else { return [] } }
    }

    private func command(_ name: String, _ first: Int? = nil, _ second: Int? = nil, _ third: Int? = nil) -> PyValue {
        var parts: [PyValue] = [.string(name), first.map { .int($0) } ?? .none, second.map { .int($0) } ?? .none]
        if let third { parts.append(.int(third)) }
        return .list(parts)
    }

    private let retn: [UInt8] = [0xC3]

    func testASlotMayPointBehindTheNextOne() throws {
        let kill = hex("505351B80200000033DB33C981C3F6150000413BC87CF58B0D6CE17F0003D966C743300100595B58")
        let all = try read([47: (0x400, kill + retn), 48: (0x000, retn), 49: (0x100, kill + kill + retn)])
        XCTAssertEqual(all.count, 465)
        XCTAssertEqual(all[0], [command("KILL_ITEM", 2), command("RETN")])
        XCTAssertEqual(all[1], [command("RETN")])
        XCTAssertEqual(all[2].count, 3)
    }

    func testFlipeffectsFrom512On() throws {
        let all = try read([48: (0, retn), 546: (0x40, hex("C605D8DF800001") + retn)])
        XCTAssertEqual(all.count, 546 - 47 + 1)
        XCTAssertEqual(all[546 - 47], [command("SET_LASERSIGHT", 1), command("RETN")])
    }

    func testAnItemsAxesAreTheEngines() throws {
        // `mov dword [item + 40h], 35328`: x_pos. CHANGE_POSITION_X writes +48h, and is the engine's z.
        let move = hex("505351B8CE00000033DB33C981C3F6150000413BC87CF58B0D6CE17F0003D9C74340008A0000595B58")
        let change = hex("8B351CE08000C74648") + little(1234, 4)
        XCTAssertEqual(try read([48: (0, move + change + retn)])[1],
                       [command("MOVE_ITEM_X", 206, 35328), command("CHANGE_POSITION_Z", 1234), command("RETN")])
    }

    func testTriggeredAsWrittenIn2010() throws {
        // Flipeffect 88 of Wessely's Last Will: the older code of _AND_TRIGGERED, 34 bytes where the later one has 53 (syntaxTREP.fln).
        let code = hex("66C705FCCB4A00FFFFF705D855530040001000750431C0EB0383C8FF85C0742231D266BA490069D2F615000003156CE17F008A4229243E3C3E740431C0EB0383C8FF")
            + hex("85C0742431C066B8390083F82F7E16B944FF3F00030DA4024000FF7424043EFF148183C40483C8FF") + retn
        XCTAssertEqual(try read([88: (0, code)], syntax: 1)[88 - 47],
                       [command("STOP"), command("IF_AKEY_PRESSED", 1048640), command("_AND_TRIGGERED", 73), command("_THEN_CALL_FE", 57), command("RETN")])
    }

    func testThreeArguments() throws {
        let syntax = try FurrSyntax.loadSyntax(ExtractorTables.syntaxT4L)
        var code = try XCTUnwrap(syntax.first { $0.functionName == "TRY_MOVETO_LARA" }).assembly
        code.replaceSubrange(41..<43, with: little(32, 2))
        code.replaceSubrange(8..<12, with: little(-5, 4))
        code.replaceSubrange(13..<17, with: little(1000, 4))
        XCTAssertEqual(try read([48: (0, code + retn)])[1], [command("TRY_MOVETO_LARA", 32, -5, 1000), command("RETN")])
    }

    func testACallToARoutineBehindTheCommand() throws {
        // PLAY_FMV 1: `push 1 / call 0xC43840 / add esp,4`, the command at 0xC15100.
        let code: [UInt8] = [0x6A, 0x01, 0xE8] + little(0xC43840 - (0xC15100 + 7), 4) + [0x83, 0xC4, 0x04]
        XCTAssertEqual(try read([48: (0, code + retn)])[1], [command("PLAY_FMV", 1), command("RETN")])
    }

    func testTheLongestCommandWins() throws {
        let code = hex("C60590D17F000CC60550D17F0000")
        XCTAssertEqual(try read([48: (0, code + retn)])[1], [command("LOAD_LEVEL_POS", 12, 0), command("RETN")])
    }
}
