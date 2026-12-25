import XCTest
import CryptoKit
@testable import T4PCore

/// The manifest generator's own pieces, each against what Python gives (the expected values were printed by Python 3.14).
/// The whole generator against the Python one, on real games: `ExtractorReferenceTests`.
final class ExtractorTests: XCTestCase {
    func testFloatsAreWrittenAsPythonWritesThem() {
        let values: [Double] = [0.682353, 1e-05, 1e-06, 0.0001, 0.00012345, 1.0, 100000.0, 1e15, 1e16, 1.2345678901234568e+17,
                                123456.789, 5e-324, 1.7976931348623157e308, -0.0, -1.5, 0.1, 1.0 / 3.0, 2.5e-07,
                                3.4028234663852886e38, 512.0, 0.075, 9999999999999998.0, 1e22, 1.5e-05]
        let python = ["0.682353", "1e-05", "1e-06", "0.0001", "0.00012345", "1.0", "100000.0", "1000000000000000.0", "1e+16",
                      "1.2345678901234568e+17", "123456.789", "5e-324", "1.7976931348623157e+308", "-0.0", "-1.5", "0.1",
                      "0.3333333333333333", "2.5e-07", "3.4028234663852886e+38", "512.0", "0.075", "9999999999999998.0", "1e+22", "1.5e-05"]
        XCTAssertEqual(values.map(Py.repr), python)
        XCTAssertEqual(Py.repr(.nan), "NaN")
        XCTAssertEqual(Py.repr(-.infinity), "-Infinity")
    }

    func testRoundingToSixPlaces() {
        let singles: [Float] = [0.075, 0.75, 1e-7, 0.5000005, 123456.789, 1.0 / 3.0, 2.0 / 3.0, 0.1234565, 0.9999995, -0.0000004]
        XCTAssertEqual(singles.map { Py.repr(Py.round(Double($0), 6)) },
                       ["0.075", "0.75", "0.0", "0.5", "123456.789062", "0.333333", "0.666667", "0.123457", "1.0", "-0.0"])
    }

    func testJSONIsWrittenAsPythonWritesIt() {
        let value = PyValue.dict(PyDict([
            ("a", .dict(PyDict([("b", .list([.int(1), .float(2.5), .bool(true), .none, .string("x\"y\\z\n\t\u{e4}\u{1F3DB}\u{7f}\u{01}")])),
                                ("c", .dict(PyDict())), ("d", .list([]))]))),
            ("e", .list([.list([]), .list([.dict(PyDict([("k", .int(-3))]))])])),
        ]))
        XCTAssertEqual(Py.json(value), "{\n    \"a\":{\n        \"b\":[\n            1,\n            2.5,\n            true,\n            null,\n            \"x\\\"y\\\\z\\n\\t\\u00e4\\ud83c\\udfdb\\u007f\\u0001\"\n        ],\n        \"c\":{},\n        \"d\":[]\n    },\n    \"e\":[\n        [],\n        [\n            {\n                \"k\":-3\n            }\n        ]\n    ]\n}")
    }

    func testADictionaryKeepsItsOrder() {
        var d = PyDict()
        d["blood_size"] = .int(1); d["blood_intensity"] = .int(2); d["blood_speed"] = .int(3)
        d["blood_intensity"] = .int(9)                        // set again: the place stays
        XCTAssertEqual(d.keys, ["blood_size", "blood_intensity", "blood_speed"])
        XCTAssertEqual(d["blood_intensity"], .int(9))
    }

    func testWholeNumbersFromTextAndBytes() throws {
        XCTAssertEqual(try ["12", " 12 ", "+7", "-0", "1_0"].map(Py.int), [12, 12, 7, 0, 10])
        for bad in ["", "1__0", "_1", "1_", "x", "0x1F"] { XCTAssertThrowsError(try Py.int(bad), bad) }
        XCTAssertEqual(Py.intLE([0xFF], signed: true), -1)
        XCTAssertEqual(Py.intLE([0x00, 0x80], signed: true), -32768)
        XCTAssertEqual(Py.intLE([], signed: true), 0)
        XCTAssertEqual(Py.intLE([0xFF, 0xFF, 0xFF], signed: true), -1)
        XCTAssertEqual(Py.intLE([0xFF, 0xFF, 0xFF, 0xFF], signed: false), 4_294_967_295)
        XCTAssertEqual(try Py.int(20480.9), .int(20480))
        XCTAssertEqual(try Py.int(-1.9), .int(-1))
        XCTAssertEqual(try Py.int(Double(Float.greatestFiniteMagnitude)), .bigInt("340282346638528859811704183484516925440"))
        XCTAssertThrowsError(try Py.int(Double.nan))
    }

    func testSlicesFollowPython() {
        let b = [UInt8](0..<10)
        XCTAssertEqual(Py.slice(b, 2, 5), [2, 3, 4])
        XCTAssertEqual(Py.slice(b, -1, 3), [])
        XCTAssertEqual(Py.slice(b, -3, nil), [7, 8, 9])
        XCTAssertEqual(Py.slice(b, 8, 20), [8, 9])
        XCTAssertEqual(Py.slice(b, -20, 2), [0, 1])
        XCTAssertEqual(Py.slice(b, 5, 2), [])
        XCTAssertEqual(Py.slice(b, -5, -1), [5, 6, 7, 8])
    }

    func testAFileReadsShortAtItsEnd() throws {
        let f = PyFile(bytes: [1, 2, 3, 0x90, 0x90])
        XCTAssertEqual(try f.u16(4), 0x90)                    // one byte left of two
        XCTAssertEqual(try f.u8(99), 0)                       // beyond the end: nothing, which is 0
        XCTAssertTrue(try f.isNop(3, 40))
        XCTAssertTrue(try f.isNop(50, 60))                    // nothing read, nothing that is not a NOP
        XCTAssertFalse(try f.isNop(2, 4))
        XCTAssertThrowsError(try f.float(3))
        XCTAssertThrowsError(try f.bgr(4))
        XCTAssertThrowsError(try f.seek(-1))
        XCTAssertEqual(try f.rgb(0), PyColor(r: 1, g: 2, b: 3, bgrOrder: false))
        XCTAssertEqual(try f.bgr(0).value, .dict(PyDict([("b", .int(1)), ("g", .int(2)), ("r", .int(3))])))
    }

    func testDates() {
        XCTAssertEqual(FeatureExtractor.validDate("2020-03-04"), "04/03/2020")
        XCTAssertEqual(FeatureExtractor.validDate("4/3/2020"), "04/03/2020")
        XCTAssertEqual(FeatureExtractor.validDate("04-03-2020"), "04/03/2020")
        XCTAssertEqual(FeatureExtractor.validDate("12/25/2020"), "25/12/2020")        // no 25th month: month first
        XCTAssertEqual(FeatureExtractor.validDate("29/02/2020"), "29/02/2020")
        XCTAssertNil(FeatureExtractor.validDate("29/02/2021"))
        XCTAssertNil(FeatureExtractor.validDate("31/02/2020"))
        XCTAssertNil(FeatureExtractor.validDate("yesterday"))
        XCTAssertNil(FeatureExtractor.validDate("4.3.2020"))
        XCTAssertNil(FeatureExtractor.validDate("1/1/20201"))
    }

    // MARK: the whole generator on made-up programs

    /// A file that passes for a Windows program: MZ, PE, i386, PE32, sixteen data directories.
    private func program(size: Int, dotNet: Bool = false) -> Data {
        var data = Data(count: size)
        data[0] = 0x4D; data[1] = 0x5A
        data[0x3C] = 0x80
        data.replaceSubrange(0x80..<0x84, with: [0x50, 0x45, 0, 0])
        data[0x84] = 0x4C; data[0x85] = 0x01
        data[0x98] = 0x0B; data[0x99] = 0x01
        data[0x98 + 92] = 16
        if dotNet { data[0x98 + 96 + 14 * 8] = 0x10 }
        return data
    }

    func testRefusalsAndUnreadablePrograms() throws {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("t4p-extractor-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        defer { try? FileManager.default.removeItem(at: folder) }      // our own temporary folder
        func make(_ exe: String, date: String = "", user: String? = "dir") throws -> Data {
            try FeatureExtractor.manifest(folder: folder, exe: exe, name: "N", authors: "A", releaseDate: date, userDirectory: user)
        }
        func refusal(_ body: @autoclosure () throws -> Data) -> String {
            do { _ = try body(); return "(a manifest)" } catch let error as ExtractorError {
                if case .refused(let message) = error { return message } else { return "BROKE " + error.description }
            } catch { return "\(error)" }
        }
        XCTAssertTrue(refusal(try make("tomb4.exe")).hasSuffix("tomb4.exe does not exist. No tomb4.exe was found in its Engine/ subfolder either."))

        try program(size: 4096, dotNet: true).write(to: folder.appendingPathComponent("PLAY.exe"))
        XCTAssertTrue(refusal(try make("PLAY.exe")).hasPrefix("PLAY.exe is a .NET program - a launcher, not a tomb4 engine"))
        try program(size: 4096).write(to: folder.appendingPathComponent("small.exe"))
        XCTAssertTrue(refusal(try make("small")).hasPrefix("small.exe is smaller than any tomb4 engine (790528 bytes)"))

        // A program of the right size with nothing in it: the secrets count (two digits at 0xB1785) is no number.
        var empty = program(size: FeatureExtractor.exeDefaultSize)
        try empty.write(to: folder.appendingPathComponent("tomb4.exe"))
        XCTAssertTrue(refusal(try make("tomb4.exe")).hasPrefix("BROKE the manifest generator cannot read this game's files (ValueError"))

        // With that count and sane font measures it reads through; everything else differs from the stock engine.
        empty.replaceSubrange(0xB1785..<0xB1787, with: Array("70".utf8))
        try empty.write(to: folder.appendingPathComponent("tomb4.exe"))
        XCTAssertEqual(refusal(try make("tomb4.exe", date: "31/02/2020")), "The release date '31/02/2020' is not a date (dd/mm/yyyy).")
        XCTAssertEqual(refusal(try make("tomb4.exe", user: "")), "No user directory name was given (--user_dir).")
        let manifest = try make("tomb4.exe", date: "2020-03-04")
        let read = try XCTUnwrap(JSONSerialization.jsonObject(with: manifest) as? [String: Any])
        let global = try XCTUnwrap(read["global_info"] as? [String: Any])
        XCTAssertEqual(global["release_date"] as? String, "04/03/2020")
        XCTAssertEqual(global["trng_flipeffects_enabled"] as? Bool, false)
        XCTAssertEqual(SHA256.hash(data: manifest).map { String(format: "%02x", $0) }.joined(), Self.emptyProgramManifest,
                       "the manifest of the made-up program changed - compare with the Python (manager/tools/extractor_reference.py)")

        try Data("x".utf8).write(to: folder.appendingPathComponent("level.ten"))
        XCTAssertTrue(refusal(try make("tomb4.exe")).hasSuffix("is a TombEngine (TEN) game, not a tomb4 one. Tomb4Ever cannot run it, so no manifest was generated."))
    }

    /// SHA-256 of what the PYTHON generator writes for that made-up program (name N, authors A, date 2020-03-04, user dir).
    static let emptyProgramManifest = "1373ac4e27895c9d3fb767854d34c361d3f3c7e1424858228a65a6845b9ca83a"

    // MARK: FURR

    func testSyntaxFilesLoad() throws {
        // What the Python's load_syntax_file gives for the three files.
        XCTAssertEqual(try FurrSyntax.loadSyntax(ExtractorTables.syntaxTREP).count, 259)
        XCTAssertEqual(try FurrSyntax.loadSyntax(ExtractorTables.syntaxEarly).count, 105)
        XCTAssertEqual(try FurrSyntax.loadSyntax(ExtractorTables.syntaxT4L).count, 411)
    }

    func testAddressMarksAndSplitting() throws {
        XCTAssertEqual(FurrSyntax.addresses(in: "E8//AABBCCDD90E8//11223344"), [1, 7])
        // an argument in the middle, one at the end, two that touch
        XCTAssertEqual(try FurrSyntax.splitWithArgs([1, 2, 3, 4, 5, 6], "SIGNEDINTEGER", nil, 2, 0, false, false, false), [[1, 2], [3, 4], [5, 6]])
        XCTAssertEqual(try FurrSyntax.splitWithArgs([1, 2, 3, 4], "SIGNEDINTEGER", nil, 2, 0, false, false, false), [[1, 2], [3, 4]])
        XCTAssertEqual(try FurrSyntax.splitWithArgs([1, 2, 3, 4, 5], "SIGNEDBYTE", "SIGNEDINTEGER", 1, 2, false, false, false),
                       [[1], [2], [], [3, 4], [5]])
        XCTAssertThrowsError(try FurrSyntax.splitWithArgs([1, 2], "NO_SUCH_TYPE", nil, 0, 0, false, false, false))
        XCTAssertEqual(try FurrSyntax.readArg([0xFF, 0xFF], "SIGNEDINTEGER"), .int(-1))
        XCTAssertEqual(try FurrSyntax.readArg([0xFF, 0xFF], "UNSIGNEDINTEGER"), .int(65535))
        XCTAssertEqual(try FurrSyntax.readArg(nil, nil), PyValue.none)
        XCTAssertThrowsError(try FurrSyntax.readArg([1], "LONG"))
    }

    /// The generated tables against the Python sources they were generated from, when the clone lies beside `manager/`.
    func testTablesAreInStepWithThePythonSources() throws {
        let source = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent().deletingLastPathComponent()
            .deletingLastPathComponent().appendingPathComponent("resources/tomb4_feature_extractor")
        guard FileManager.default.fileExists(atPath: source.appendingPathComponent("syntaxTREP.fln").path) else {
            throw XCTSkip("resources/tomb4_feature_extractor is not there")
        }
        for (name, text) in [("syntaxTREP.fln", ExtractorTables.syntaxTREP), ("syntaxEarly.fln", ExtractorTables.syntaxEarly),
                             ("syntaxT4L.fln", ExtractorTables.syntaxT4L)] {
            XCTAssertEqual(Data(text.utf8), try Data(contentsOf: source.appendingPathComponent(name)),
                           "\(name) changed: run manager/tools/gen_extractor_tables.py")
        }
        let esse = try String(contentsOf: source.appendingPathComponent("esse.py"), encoding: .utf8)
        let calls = esse.components(separatedBy: "data = read_data(").count - 1
        XCTAssertEqual(calls, ExtractorTables.esseFields.count - 20 * 2 - 50 * 3 + 5, "esse.py changed: run manager/tools/gen_extractor_tables.py")
    }
}
