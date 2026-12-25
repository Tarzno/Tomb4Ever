import Foundation

/// `config.ini` as the engine writes it (SimpleIni): sections, `key = value` lines, two empty
/// lines between sections, UTF-8 with a byte-order mark.
///
/// The file is kept LINE BY LINE and only the line of a changed key is touched: keys this app
/// does not know (the engine's own, a later version's, a player's by hand), their order, comments
/// and the byte-order mark come out as they went in. What it adds it writes the way the engine
/// would, so the engine's next save changes nothing either. Section and key names are compared
/// without regard to case, as SimpleIni compares them.
public struct IniFile: Equatable {
    public private(set) var lines: [String]
    public var hasBOM: Bool
    public var lineEnd: String
    public private(set) var endsWithLineEnd: Bool

    /// An empty file, as the engine would start one.
    public init() {
        lines = []
        hasBOM = true
        lineEnd = "\n"
        endsWithLineEnd = true
    }

    public init(text: String) {
        var body = Substring(text)
        hasBOM = body.unicodeScalars.first == "\u{FEFF}"
        if hasBOM { body = body.dropFirst() }
        lineEnd = body.contains("\r\n") ? "\r\n" : "\n"
        var parts = body.replacingOccurrences(of: "\r\n", with: "\n").components(separatedBy: "\n")
        endsWithLineEnd = parts.last == ""
        if endsWithLineEnd { parts.removeLast() }
        lines = parts
        if text.isEmpty { hasBOM = true }   // nothing there yet: what is written will be the engine's kind of file
    }

    /// The file's bytes. The byte-order mark is looked for in the BYTES: a string made from data
    /// may or may not keep it.
    public init?(data: Data) {
        let mark: [UInt8] = [0xEF, 0xBB, 0xBF]
        let marked = data.starts(with: mark)
        guard let body = String(data: marked ? data.dropFirst(3) : data, encoding: .utf8) else { return nil }
        self.init(text: body)
        hasBOM = marked || data.isEmpty
    }

    /// The file at `url`; a file that is not there is an empty one. One that cannot be read as
    /// text is an error - it must not be written over with what little this app knows.
    public static func load(_ url: URL) throws -> IniFile {
        guard FileManager.default.fileExists(atPath: url.path) else { return IniFile() }
        guard let file = IniFile(data: try Data(contentsOf: url)) else {
            throw CocoaError(.fileReadInapplicableStringEncoding, userInfo: [NSFilePathErrorKey: url.path])
        }
        return file
    }

    /// The file's text, with the byte-order mark as its first character when it has one.
    public var text: String {
        lines.isEmpty ? "" : (hasBOM ? "\u{FEFF}" : "") + lines.joined(separator: lineEnd) + (endsWithLineEnd ? lineEnd : "")
    }

    public var data: Data { Data(text.utf8) }

    /// Writes the file in one step (a temporary file, then a rename).
    public func write(to url: URL) throws {
        try FileManager.default.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        try data.write(to: url, options: .atomic)
    }

    // MARK: reading

    private enum Line {
        case section(String)
        case key(String, String)
        case other   // empty, a comment, something else
    }

    private static func parse(_ line: String) -> Line {
        let trimmed = line.trimmingCharacters(in: .whitespaces)
        if trimmed.isEmpty || trimmed.hasPrefix(";") || trimmed.hasPrefix("#") { return .other }
        if trimmed.hasPrefix("["), let close = trimmed.lastIndex(of: "]") {
            return .section(String(trimmed[trimmed.index(after: trimmed.startIndex)..<close]).trimmingCharacters(in: .whitespaces))
        }
        guard let equals = trimmed.firstIndex(of: "=") else { return .other }
        return .key(String(trimmed[..<equals]).trimmingCharacters(in: .whitespaces),
                    String(trimmed[trimmed.index(after: equals)...]).trimmingCharacters(in: .whitespaces))
    }

    private static func same(_ a: String, _ b: String) -> Bool {
        a.caseInsensitiveCompare(b) == .orderedSame
    }

    /// The line of `key` in `section` (the last one, which is the one SimpleIni keeps), the
    /// section's last header, and where a new key of that section would go.
    private func locate(_ section: String, _ key: String) -> (keyLine: Int?, header: Int?, insertAt: Int?) {
        var current: String?
        var keyLine: Int?, header: Int?, lastContent: Int?
        for (index, line) in lines.enumerated() {
            switch Self.parse(line) {
            case .section(let name):
                current = name
                if Self.same(name, section) {
                    header = index
                    lastContent = index
                }
            case .key(let name, _):
                guard let current, Self.same(current, section) else { continue }
                lastContent = index
                if Self.same(name, key) { keyLine = index }
            case .other:
                // A comment inside the section belongs to it; empty lines after it do not.
                if let current, Self.same(current, section), !line.trimmingCharacters(in: .whitespaces).isEmpty {
                    lastContent = index
                }
            }
        }
        return (keyLine, header, lastContent.map { $0 + 1 })
    }

    public func value(_ section: String, _ key: String) -> String? {
        guard let line = locate(section, key).keyLine, case .key(_, let value) = Self.parse(lines[line]) else { return nil }
        return value
    }

    /// SimpleIni's `GetBoolValue`: t / y / 1 / "on" are true, f / n / 0 / "of" are false.
    public func bool(_ section: String, _ key: String, default fallback: Bool) -> Bool {
        guard let value = value(section, key)?.lowercased(), let first = value.first else { return fallback }
        switch first {
        case "t", "y", "1": return true
        case "f", "n", "0": return false
        case "o": return value.hasPrefix("on") ? true : value.hasPrefix("of") ? false : fallback
        default: return fallback
        }
    }

    /// SimpleIni's `GetLongValue`: decimal, or hexadecimal after `0x`; anything else is the default.
    public func int(_ section: String, _ key: String, default fallback: Int) -> Int {
        guard let value = value(section, key), !value.isEmpty else { return fallback }
        if value.lowercased().hasPrefix("0x") { return Int(value.dropFirst(2), radix: 16) ?? fallback }
        return Int(value) ?? fallback
    }

    public var sections: [String] {
        var found: [String] = []
        for line in lines {
            if case .section(let name) = Self.parse(line), !found.contains(where: { Self.same($0, name) }) { found.append(name) }
        }
        return found
    }

    // MARK: changing

    /// Sets a value. A key that is there keeps its place (and its spelling); a new one goes to
    /// the end of its section; a new section to the end of the file. Setting the value a key
    /// has already changes nothing at all.
    public mutating func set(_ section: String, _ key: String, _ value: String) {
        let clean = value.replacingOccurrences(of: "\r", with: " ").replacingOccurrences(of: "\n", with: " ")
            .trimmingCharacters(in: .whitespaces)
        let place = locate(section, key)
        if let line = place.keyLine {
            guard case .key(let name, let old) = Self.parse(lines[line]), old != clean else { return }
            lines[line] = "\(name) = \(clean)"
        } else if let insertAt = place.insertAt {
            lines.insert("\(key) = \(clean)", at: insertAt)
        } else {
            while let last = lines.last, last.trimmingCharacters(in: .whitespaces).isEmpty { lines.removeLast() }
            if !lines.isEmpty { lines.append(contentsOf: ["", ""]) }
            lines.append(contentsOf: ["[\(section)]", "\(key) = \(clean)"])
            endsWithLineEnd = true
        }
    }

    public mutating func set(_ section: String, _ key: String, _ value: Bool) {
        // Not rewritten when the file says the same in other words ("1", "yes").
        if self.value(section, key) != nil, bool(section, key, default: !value) == value { return }
        set(section, key, value ? "true" : "false")
    }

    public mutating func set(_ section: String, _ key: String, _ value: Int) {
        if self.value(section, key) != nil, int(section, key, default: value &+ 1) == value { return }
        set(section, key, String(value))
    }

    /// Removes a key - and its section, when nothing is left in it (as the engine's own
    /// `REG_DeleteKey` does).
    public mutating func remove(_ section: String, _ key: String) {
        var current: String?
        var removed = false
        lines = lines.filter { line in
            switch Self.parse(line) {
            case .section(let name): current = name
            case .key(let name, _):
                if let current, Self.same(current, section), Self.same(name, key) {
                    removed = true
                    return false
                }
            case .other: break
            }
            return true
        }
        guard removed else { return }

        // A section of this name with nothing but empty lines after its header goes too.
        var index = 0
        while index < lines.count {
            guard case .section(let name) = Self.parse(lines[index]), Self.same(name, section) else {
                index += 1
                continue
            }
            var end = index + 1
            while end < lines.count, lines[end].trimmingCharacters(in: .whitespaces).isEmpty { end += 1 }
            let empty = end == lines.count || { if case .section = Self.parse(lines[end]) { return true } else { return false } }()
            if empty {
                lines.removeSubrange(index..<end)
            } else {
                index += 1
            }
        }
        while let last = lines.last, last.trimmingCharacters(in: .whitespaces).isEmpty { lines.removeLast() }
    }
}
