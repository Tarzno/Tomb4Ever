import Foundation

/// What a player may change about a game in its manifest: how it is called, by whom, and from when.
public struct GameDescription: Equatable, Sendable {
    public var name: String
    public var authors: String
    /// dd/mm/yyyy, or empty.
    public var releaseDate: String

    public init(name: String, authors: String, releaseDate: String) {
        self.name = name
        self.authors = authors
        self.releaseDate = releaseDate
    }

    /// The date as the manifests write it (dd/mm/yyyy) from what a person types: 3.2.2008,
    /// 03/02/2008, 2008-02-03. Empty stays empty; nil when it is no date.
    public static func normalDate(_ text: String) -> String? {
        let trimmed = text.trimmingCharacters(in: .whitespaces)
        if trimmed.isEmpty { return "" }
        let parts = trimmed.split(whereSeparator: { "./-".contains($0) }).map(String.init)
        guard parts.count == 3, let a = Int(parts[0]), let b = Int(parts[1]), let c = Int(parts[2]) else { return nil }
        let (day, month, year) = parts[0].count == 4 ? (c, b, a) : (a, b, c)
        var components = DateComponents()
        components.day = day; components.month = month; components.year = year
        let calendar = Calendar(identifier: .gregorian)
        guard (1900...2100).contains(year), (1...12).contains(month), (1...31).contains(day),
              let date = calendar.date(from: components),
              calendar.component(.day, from: date) == day else { return nil }
        return String(format: "%02d/%02d/%04d", day, month, year)
    }
}

/// Changes the three describing values of a manifest and nothing else.
///
/// A manifest is tuned by hand and has no other copy, so the file is not parsed and written out
/// again (that would reorder its keys and reformat its numbers): the three values are replaced
/// in the text where they stand, and the result is accepted only if - read as JSON - it equals the
/// old manifest in everything but them.
public enum ManifestEditor {
    public enum Problem: Error, Equatable, CustomStringConvertible {
        case unreadable(String)
        case notAManifest(String)
        case wouldChangeMore(String)

        public var description: String {
            switch self {
            case .unreadable(let path): return "\(path) cannot be read."
            case .notAManifest(let path): return "\(path) is not a manifest (no global_info)."
            case .wouldChangeMore(let path): return "\(path) was left as it is: the change could not be made without touching other values."
            }
        }
    }

    static let keys = ["game_name", "authors", "release_date"]

    /// The manifest's text with the description replaced. `text` is the file's bytes.
    public static func edited(_ text: Data, to description: GameDescription, path: String = "the manifest") throws -> Data {
        var bytes = [UInt8](text)
        let values = ["game_name": description.name, "authors": description.authors, "release_date": description.releaseDate]
        guard let before = try? JSONSerialization.jsonObject(with: text) as? NSDictionary,
              before["global_info"] is NSDictionary else { throw Problem.notAManifest(path) }

        for key in keys {
            guard let value = values[key] else { continue }
            let scanner = Scanner(bytes: bytes)
            guard let info = try? scanner.member("global_info", ofObjectAt: scanner.start()),
                  bytes[info.lowerBound] == UInt8(ascii: "{") else { throw Problem.notAManifest(path) }
            let encoded = try encode(value)
            if let range = try? scanner.member(key, ofObjectAt: info.lowerBound) {
                bytes.replaceSubrange(range, with: encoded)
            } else {
                // A new member, first in the object, laid out like the one that follows it.
                var lead: [UInt8] = []
                var at = info.lowerBound + 1
                while at < bytes.count, [0x20, 0x09, 0x0A, 0x0D].contains(bytes[at]) {
                    lead.append(bytes[at])
                    at += 1
                }
                let member = lead + Array("\"\(key)\":".utf8) + encoded + [UInt8(ascii: ",")]
                bytes.insert(contentsOf: member, at: info.lowerBound + 1)
            }
        }

        let result = Data(bytes)
        guard let after = try? JSONSerialization.jsonObject(with: result) as? NSDictionary,
              let expected = before.mutableCopy() as? NSMutableDictionary,
              let info = (before["global_info"] as? NSDictionary)?.mutableCopy() as? NSMutableDictionary else {
            throw Problem.wouldChangeMore(path)
        }
        for (key, value) in values { info[key] = value }
        expected["global_info"] = info
        guard after.isEqual(expected) else { throw Problem.wouldChangeMore(path) }
        return result
    }

    /// Writes the description into the manifest file. The file as it was before the manager's first
    /// change is kept beside it as `game_mod_config.before-edit.json`.
    public static func apply(_ description: GameDescription, to manifest: URL) throws {
        guard let old = try? Data(contentsOf: manifest) else { throw Problem.unreadable(manifest.path) }
        let new = try edited(old, to: description, path: manifest.path)
        guard new != old else { return }
        let keep = manifest.deletingLastPathComponent().appendingPathComponent("game_mod_config.before-edit.json")
        if !FileManager.default.fileExists(atPath: keep.path) {
            try old.write(to: keep, options: .atomic)
        }
        try new.write(to: manifest, options: .atomic)
    }

    static func encode(_ value: String) throws -> [UInt8] {
        let encoder = JSONEncoder()
        encoder.outputFormatting = [.withoutEscapingSlashes]
        return [UInt8](try encoder.encode(value))
    }

    /// Just enough of a JSON reader to find where a member's value stands in the text.
    struct Scanner {
        let bytes: [UInt8]
        struct Malformed: Error {}

        func skipSpace(_ at: Int) -> Int {
            var at = at
            while at < bytes.count, [0x20, 0x09, 0x0A, 0x0D].contains(bytes[at]) { at += 1 }
            return at
        }

        /// The first byte of the document's value (after a byte order mark and white space).
        func start() -> Int {
            let bom = bytes.starts(with: [0xEF, 0xBB, 0xBF]) ? 3 : 0
            return skipSpace(bom)
        }

        /// The index after the string that starts at `at`.
        func endOfString(_ at: Int) throws -> Int {
            guard at < bytes.count, bytes[at] == UInt8(ascii: "\"") else { throw Malformed() }
            var at = at + 1
            while at < bytes.count {
                if bytes[at] == UInt8(ascii: "\\") { at += 2; continue }
                if bytes[at] == UInt8(ascii: "\"") { return at + 1 }
                at += 1
            }
            throw Malformed()
        }

        /// The index after the value that starts at `at`.
        func endOfValue(_ at: Int) throws -> Int {
            guard at < bytes.count else { throw Malformed() }
            switch bytes[at] {
            case UInt8(ascii: "\""):
                return try endOfString(at)
            case UInt8(ascii: "{"), UInt8(ascii: "["):
                var depth = 0, at = at
                while at < bytes.count {
                    switch bytes[at] {
                    case UInt8(ascii: "\""):
                        at = try endOfString(at)
                        continue
                    case UInt8(ascii: "{"), UInt8(ascii: "["):
                        depth += 1
                    case UInt8(ascii: "}"), UInt8(ascii: "]"):
                        depth -= 1
                        if depth == 0 { return at + 1 }
                    default:
                        break
                    }
                    at += 1
                }
                throw Malformed()
            default:
                var at = at
                while at < bytes.count, ![UInt8(ascii: ","), UInt8(ascii: "}"), UInt8(ascii: "]"), 0x20, 0x09, 0x0A, 0x0D].contains(bytes[at]) {
                    at += 1
                }
                return at
            }
        }

        /// Where the value of member `name` of the object at `at` stands. Throws when there is none.
        func member(_ name: String, ofObjectAt at: Int) throws -> Range<Int> {
            guard at < bytes.count, bytes[at] == UInt8(ascii: "{") else { throw Malformed() }
            let wanted = Array("\"\(name)\"".utf8)
            var at = skipSpace(at + 1)
            while at < bytes.count, bytes[at] != UInt8(ascii: "}") {
                let keyEnd = try endOfString(at)
                let key = Array(bytes[at..<keyEnd])
                at = skipSpace(keyEnd)
                guard at < bytes.count, bytes[at] == UInt8(ascii: ":") else { throw Malformed() }
                let valueStart = skipSpace(at + 1)
                let valueEnd = try endOfValue(valueStart)
                if key == wanted { return valueStart..<valueEnd }
                at = skipSpace(valueEnd)
                if at < bytes.count, bytes[at] == UInt8(ascii: ",") { at = skipSpace(at + 1) }
            }
            throw Malformed()
        }
    }
}
