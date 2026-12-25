import Foundation

// The manifest generator (this folder) is tomb4_feature_extractor rewritten in Swift, statement by statement, so that the app
// needs no Python (log 1290). The original is by Saracen (MIT licence; github.com/SaracenOne/tomb4_feature_extractor), with
// this project's corrections; it stays in the project as the reference, and `ExtractorTests` compares the two outputs BYTE FOR
// BYTE on every engine program of every installed game. Where the Python has a quirk, the quirk is kept and named.
//
// This file: the few Python things the manifest's text depends on - a dictionary that keeps its order, json.dumps with
// indent=4 and separators (',', ':'), repr() of a float, round(x, 6), int() of a float and of a string.

/// A value as Python's `json.dumps` sees it.
indirect enum PyValue: Equatable {
    case none
    case bool(Bool)
    case int(Int)
    /// An integer too large for `Int` (Python's `int()` of a huge float), as its digits.
    case bigInt(String)
    case float(Double)
    case string(String)
    case list([PyValue])
    case dict(PyDict)

    static func == (a: PyValue, b: PyValue) -> Bool {
        switch (a, b) {
        case (.none, .none): return true
        case (.bool(let x), .bool(let y)): return x == y
        case (.int(let x), .int(let y)): return x == y
        case (.bigInt(let x), .bigInt(let y)): return x == y
        case (.float(let x), .float(let y)): return x == y || (x.isNaN && y.isNaN)
        case (.string(let x), .string(let y)): return x == y
        case (.list(let x), .list(let y)): return x == y
        case (.dict(let x), .dict(let y)): return x == y
        default: return false
        }
    }

    /// Python's truth of a container: `bool(d)`.
    var isEmptyContainer: Bool {
        switch self {
        case .dict(let d): return d.isEmpty
        case .list(let l): return l.isEmpty
        default: return false
        }
    }
}

/// A Python dictionary: the keys stay in the order they were first set.
struct PyDict: Equatable {
    private(set) var keys: [String] = []
    private var values: [String: PyValue] = [:]

    init() {}
    init(_ pairs: [(String, PyValue)]) { for (key, value) in pairs { self[key] = value } }

    var isEmpty: Bool { keys.isEmpty }

    subscript(key: String) -> PyValue? {
        get { values[key] }
        set {
            if let newValue {
                if values[key] == nil { keys.append(key) }
                values[key] = newValue
            } else if values[key] != nil {
                values[key] = nil
                keys.removeAll { $0 == key }
            }
        }
    }

    /// `d[key][inner] = value` for a dictionary held under `key`.
    mutating func set(_ key: String, _ inner: String, _ value: PyValue) {
        var held = PyDict()
        if case .dict(let d)? = self[key] { held = d }
        held[inner] = value
        self[key] = .dict(held)
    }

    static func == (a: PyDict, b: PyDict) -> Bool { a.keys == b.keys && a.values == b.values }
}

/// What ends a run of the generator. `refused` is Python's `SystemExit(message)`: a plain sentence for the player.
/// `broke` is an exception the Python would have died of (its name and text): this game's files cannot be read.
public enum ExtractorError: Error, Equatable, CustomStringConvertible {
    case refused(String)
    case broke(String)

    public var description: String {
        switch self {
        case .refused(let message): return message
        case .broke(let what): return "the manifest generator cannot read this game's files (\(what))."
        }
    }
}

enum Py {
    // MARK: json.dumps(value, indent=4, separators=(',', ':'))

    static func json(_ value: PyValue) -> String {
        var out = ""
        write(value, level: 0, into: &out)
        return out
    }

    private static func write(_ value: PyValue, level: Int, into out: inout String) {
        switch value {
        case .none: out += "null"
        case .bool(let b): out += b ? "true" : "false"
        case .int(let i): out += String(i)
        case .bigInt(let digits): out += digits
        case .float(let d): out += repr(d)
        case .string(let s): out += quoted(s)
        case .list(let items):
            if items.isEmpty { out += "[]"; return }
            let inner = String(repeating: " ", count: 4 * (level + 1))
            out += "[\n" + inner
            for (i, item) in items.enumerated() {
                if i > 0 { out += ",\n" + inner }
                write(item, level: level + 1, into: &out)
            }
            out += "\n" + String(repeating: " ", count: 4 * level) + "]"
        case .dict(let d):
            if d.isEmpty { out += "{}"; return }
            let inner = String(repeating: " ", count: 4 * (level + 1))
            out += "{\n" + inner
            for (i, key) in d.keys.enumerated() {
                if i > 0 { out += ",\n" + inner }
                out += quoted(key) + ":"
                write(d[key]!, level: level + 1, into: &out)
            }
            out += "\n" + String(repeating: " ", count: 4 * level) + "}"
        }
    }

    /// A string as json.dumps writes it with ensure_ascii: everything outside space ... ~ as \uXXXX (UTF-16 units).
    static func quoted(_ s: String) -> String {
        var out = "\""
        for unit in s.utf16 {
            switch unit {
            case 0x22: out += "\\\""
            case 0x5C: out += "\\\\"
            case 0x0A: out += "\\n"
            case 0x0D: out += "\\r"
            case 0x09: out += "\\t"
            case 0x08: out += "\\b"
            case 0x0C: out += "\\f"
            case 0x20...0x7E: out.unicodeScalars.append(Unicode.Scalar(UInt8(unit)))
            default: out += String(format: "\\u%04x", unit)
            }
        }
        return out + "\""
    }

    /// `repr(float)`: the shortest digits that give the value back; fixed notation while the decimal point lies within
    /// (-4, 16], else `d.ddde+XX` with at least two exponent digits. json.dumps writes NaN and Infinity as words.
    static func repr(_ value: Double) -> String {
        if value.isNaN { return "NaN" }
        if value.isInfinite { return value < 0 ? "-Infinity" : "Infinity" }
        if value == 0 { return value.sign == .minus ? "-0.0" : "0.0" }
        // Swift's description is the shortest round-trip text too; take its digits and exponent and lay them out as Python does.
        var text = "\(abs(value))"
        var exponent = 0
        if let e = text.firstIndex(where: { $0 == "e" || $0 == "E" }) {
            exponent = Int(text[text.index(after: e)...]) ?? 0
            text = String(text[..<e])
        }
        let parts = text.split(separator: ".", omittingEmptySubsequences: false)
        let whole = String(parts[0]), fraction = parts.count > 1 ? String(parts[1]) : ""
        var digits = whole + fraction
        var point = whole.count + exponent                  // the decimal point's place, counted in `digits`
        let leading = digits.prefix { $0 == "0" }.count
        digits.removeFirst(leading)
        point -= leading
        while digits.count > 1, digits.last == "0" { digits.removeLast() }
        let sign = value < 0 ? "-" : ""
        if point > -4, point <= 16 {
            if point <= 0 { return sign + "0." + String(repeating: "0", count: -point) + digits }
            if point >= digits.count { return sign + digits + String(repeating: "0", count: point - digits.count) + ".0" }
            return sign + String(digits.prefix(point)) + "." + String(digits.dropFirst(point))
        }
        let e = point - 1
        let mantissa = digits.count > 1 ? String(digits.prefix(1)) + "." + String(digits.dropFirst()) : digits
        return sign + mantissa + "e" + (e < 0 ? "-" : "+") + String(format: "%02d", abs(e))
    }

    /// `round(x, places)`: the nearest decimal with that many places, as a double.
    static func round(_ value: Double, _ places: Int) -> Double {
        if value.isNaN || value.isInfinite { return value }
        return Double(String(format: "%.\(places)f", value)) ?? value
    }

    /// `int(x)` of a float: cut towards zero; an integer of any size; NaN and infinity are errors.
    static func int(_ value: Double) throws -> PyValue {
        if value.isNaN { throw ExtractorError.broke("ValueError: cannot convert float NaN to integer") }
        if value.isInfinite { throw ExtractorError.broke("OverflowError: cannot convert float infinity to integer") }
        let cut = value.rounded(.towardZero)
        if abs(cut) < 9.0e18 { return .int(Int(cut)) }
        return .bigInt(String(format: "%.0f", cut))
    }

    /// The same where the result is compared or used as a number here; a value beyond `Int` is an error we name.
    static func smallInt(_ value: Double) throws -> Int {
        if case .int(let i) = try int(value) { return i }
        throw ExtractorError.broke("a number in this game's files is out of any range (\(value))")
    }

    /// `int(text)`: spaces around it, a sign, digits (single underscores between them).
    static func int(_ text: String) throws -> Int {
        let trimmed = text.trimmingCharacters(in: .whitespacesAndNewlines)
        var body = Substring(trimmed)
        var negative = false
        if let first = body.first, first == "+" || first == "-" { negative = first == "-"; body = body.dropFirst() }
        let groups = body.split(separator: "_", omittingEmptySubsequences: false)
        let plain = groups.joined()
        guard !plain.isEmpty, !groups.contains(where: \.isEmpty), plain.allSatisfy({ $0.isASCII && $0.isNumber }),
              let number = Int(plain) else {
            throw ExtractorError.broke("ValueError: invalid literal for int() with base 10: '\(text)'")
        }
        return negative ? -number : number
    }

    /// `int.from_bytes(bytes, byteorder='little', signed=...)` - of any length, none included.
    static func intLE(_ bytes: ArraySlice<UInt8>, signed: Bool) -> Int {
        var value: UInt64 = 0
        for (i, byte) in bytes.prefix(8).enumerated() { value |= UInt64(byte) << UInt64(8 * i) }
        let bits = 8 * min(bytes.count, 8)
        if signed, bits > 0, bits < 64, value & (1 << UInt64(bits - 1)) != 0 { return Int(Int64(bitPattern: value | (~0 << UInt64(bits)))) }
        return Int(Int64(bitPattern: value))
    }

    /// `sequence[start:end]` with Python's rules: a negative index counts from the end, anything outside is cut off.
    static func slice(_ bytes: [UInt8], _ start: Int, _ end: Int?) -> [UInt8] {
        let count = bytes.count
        func place(_ index: Int) -> Int { index < 0 ? max(0, count + index) : min(index, count) }
        let from = place(start), to = end.map(place) ?? count
        return from < to ? Array(bytes[from..<to]) : []
    }
}

/// A file opened `'rb'`: a place in it, `seek`, and `read` that gives fewer bytes at the end instead of failing.
final class PyFile {
    let bytes: [UInt8]
    private(set) var position = 0

    init(_ url: URL) throws {
        do { bytes = [UInt8](try Data(contentsOf: url)) } catch {
            throw ExtractorError.broke("OSError: \(url.lastPathComponent) cannot be read")
        }
    }
    init(bytes: [UInt8]) { self.bytes = bytes }

    func seek(_ to: Int) throws {
        guard to >= 0 else { throw ExtractorError.broke("OSError: [Errno 22] Invalid argument") }
        position = to
    }
    func skip(_ count: Int) throws { try seek(position + count) }
    func tell() -> Int { position }

    func read(_ count: Int) -> ArraySlice<UInt8> {
        let from = min(position, bytes.count), to = min(bytes.count, from + max(0, count))
        position = max(position, to)
        if from < to { position = to }
        return bytes[from..<to]
    }
    func readToEnd() -> ArraySlice<UInt8> { read(max(0, bytes.count - position)) }

    // binary_funcs.py
    func readU8() -> Int { Py.intLE(read(1), signed: false) }
    func readS8() -> Int { Py.intLE(read(1), signed: true) }
    func readU16() -> Int { Py.intLE(read(2), signed: false) }
    func readS16() -> Int { Py.intLE(read(2), signed: true) }
    func readU32() -> Int { Py.intLE(read(4), signed: false) }
    func readS32() -> Int { Py.intLE(read(4), signed: true) }

    /// `struct.unpack(format, f.read(size))`: the whole size or an error.
    func exactly(_ count: Int) throws -> ArraySlice<UInt8> {
        let got = read(count)
        guard got.count == count else { throw ExtractorError.broke("struct.error: unpack requires a buffer of \(count) bytes") }
        return got
    }
    func readFloat() throws -> Double { Double(Float(bitPattern: UInt32(truncatingIfNeeded: Py.intLE(try exactly(4), signed: false)))) }

    func u8(_ at: Int) throws -> Int { try seek(at); return readU8() }
    func s8(_ at: Int) throws -> Int { try seek(at); return readS8() }
    func u16(_ at: Int) throws -> Int { try seek(at); return readU16() }
    func s16(_ at: Int) throws -> Int { try seek(at); return readS16() }
    func u32(_ at: Int) throws -> Int { try seek(at); return readU32() }
    func s32(_ at: Int) throws -> Int { try seek(at); return readS32() }
    func float(_ at: Int) throws -> Double { try seek(at); return try readFloat() }

    func compare(_ at: Int, _ block: [UInt8]) throws -> Bool {
        try seek(at)
        return Array(read(block.count)) == block
    }
    /// True when every byte read from the range is 0x90 - so also when the range lies beyond the file's end.
    func isNop(_ from: Int, _ to: Int) throws -> Bool {
        try seek(from)
        return !read(to - from + 1).contains { $0 != 0x90 }
    }
    func readColor(bgr: Bool) throws -> PyColor {
        let three = read(3)
        guard three.count == 3 else { throw ExtractorError.broke("IndexError: index out of range") }
        let a = Int(three[three.startIndex]), b = Int(three[three.startIndex + 1]), c = Int(three[three.startIndex + 2])
        return bgr ? PyColor(r: c, g: b, b: a, bgrOrder: true) : PyColor(r: a, g: b, b: c, bgrOrder: false)
    }
    func bgr(_ at: Int) throws -> PyColor { try seek(at); return try readColor(bgr: true) }
    func rgb(_ at: Int) throws -> PyColor { try seek(at); return try readColor(bgr: false) }

    /// `get_fixed_string_at`: the bytes up to the first NUL, which must be ASCII.
    func fixedString(_ at: Int, _ length: Int) throws -> String {
        try seek(at)
        let text = read(length).prefix { $0 != 0 }
        guard !text.contains(where: { $0 > 127 }) else { throw ExtractorError.broke("UnicodeDecodeError: 'ascii' codec can't decode") }
        return String(decoding: text, as: UTF8.self)
    }
}

/// A colour as the Python holds it: a dictionary whose key order is the order of the bytes in the file.
struct PyColor: Equatable {
    var r: Int, g: Int, b: Int
    var bgrOrder: Bool

    var value: PyValue {
        .dict(PyDict(bgrOrder ? [("b", .int(b)), ("g", .int(g)), ("r", .int(r))] : [("r", .int(r)), ("g", .int(g)), ("b", .int(b))]))
    }
    func isNot(_ r: Int, _ g: Int, _ b: Int) -> Bool { self.r != r || self.g != g || self.b != b }
}
