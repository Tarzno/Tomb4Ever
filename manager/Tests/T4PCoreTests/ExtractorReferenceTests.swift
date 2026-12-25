import XCTest
@testable import T4PCore

/// The Swift manifest generator against the Python one it was written from, byte for byte.
/// `T4P_EXTRACTOR_REFERENCE=<folder>` names a folder made by `manager/tools/extractor_reference.py` (the Python's manifest, exit
/// status and last error line for every .exe of every game folder it was given). Without it the test is skipped: the
/// reference needs Python with `pefile` and the games themselves.
final class ExtractorReferenceTests: XCTestCase {
    struct Case: Decodable {
        let id: String, folder: String, exe: String?, syntax: Int, name: String, authors: String, date: String, user: String?
        let status: Int, error: String, made: Bool
    }

    func testEveryCaseMatchesThePython() throws {
        guard let path = ProcessInfo.processInfo.environment["T4P_EXTRACTOR_REFERENCE"], !path.isEmpty else {
            throw XCTSkip("T4P_EXTRACTOR_REFERENCE is not set")
        }
        let reference = URL(fileURLWithPath: path)
        let cases = try JSONDecoder().decode([Case].self, from: Data(contentsOf: reference.appendingPathComponent("cases.json")))
        XCTAssertGreaterThan(cases.count, 0)
        var same = 0, refusedAlike = 0, brokeAlike = 0, different: [String] = []
        for c in cases {
            let label = "\(c.id) \(URL(fileURLWithPath: c.folder).lastPathComponent)/\(c.exe ?? "-") syntax \(c.syntax)"
            do {
                let made = try FeatureExtractor.manifest(folder: URL(fileURLWithPath: c.folder), exe: c.exe, name: c.name,
                                                         authors: c.authors, releaseDate: c.date, userDirectory: c.user,
                                                         furrSyntax: c.syntax)
                guard c.made else { different.append("\(label): a manifest where the Python gave none (\(c.error))"); continue }
                let expected = try Data(contentsOf: reference.appendingPathComponent(c.id + ".json"))
                if made == expected {
                    same += 1
                } else {
                    let a = Array(made), b = Array(expected)
                    let at = zip(a, b).enumerated().first { $0.element.0 != $0.element.1 }?.offset ?? min(a.count, b.count)
                    let from = max(0, at - 60)
                    different.append("\(label): differs at byte \(at) of \(b.count) (ours \(a.count))\n   ours:   \(String(decoding: a[from..<min(a.count, at + 60)], as: UTF8.self).debugDescription)\n   python: \(String(decoding: b[from..<min(b.count, at + 60)], as: UTF8.self).debugDescription)")
                }
            } catch let error as ExtractorError {
                if c.made { different.append("\(label): \(error) where the Python made a manifest"); continue }
                // A Python exception ("IndexError: ...", or a run that never ended) against our "cannot read this game's files".
                let pythonBroke = c.status == -9 || c.error.range(of: #"^[A-Za-z_.]*([Ee]rror|Exception)\b"#, options: .regularExpression) != nil
                switch error {
                case .refused(let message) where message == c.error: refusedAlike += 1
                case .broke where pythonBroke: brokeAlike += 1
                default: different.append("\(label): refusal differs\n   ours:   \(String(reflecting: error))\n   python: \(c.error)")
                }
            }
        }
        print("EXTRACTOR REFERENCE: \(cases.count) cases, \(same) manifests identical, \(refusedAlike) refusals identical, \(brokeAlike) unreadable for both, \(different.count) different")
        XCTAssertTrue(different.isEmpty, "\n" + different.prefix(12).joined(separator: "\n"))
    }
}
