import Foundation

/// A walkthrough page of trle.net (`walk/<id>.htm`) taken apart: its paragraphs as text, and where each
/// level of the game begins. The pages are written by many hands, most in a word processor; what they
/// share is paragraphs, bold type for what is picked up and for headings, and - in a game of several
/// levels - the level's name on a line of its own.
public struct Walkthrough: Equatable, Sendable {
    public struct Run: Equatable, Sendable {
        public var text: String
        public var bold: Bool

        public init(text: String, bold: Bool) {
            self.text = text
            self.bold = bold
        }
    }

    public struct Paragraph: Equatable, Identifiable, Sendable {
        public var id: Int
        public var runs: [Run]
        /// A short line in bold or underlined type.
        public var isHeading: Bool

        public var text: String { runs.map(\.text).joined() }
    }

    /// A part of the page: the text of one level, or what stands before the first.
    public struct Section: Equatable, Identifiable, Sendable {
        /// The script's number of the level; 0 for the page's opening, or for a page that names no level.
        public var level: Int
        public var title: String
        public var paragraphs: Range<Int>

        public var id: Int { level }
    }

    public var paragraphs: [Paragraph]
    /// "Dutchy and Gerty", when the page says so in the usual words.
    public var author: String?

    // MARK: the page

    public init(html data: Data) {
        let head = String(decoding: data.prefix(4000), as: UTF8.self).lowercased()
        let html: String
        if head.contains("charset=utf-8"), let text = String(data: data, encoding: .utf8) {
            html = text
        } else {
            html = String(data: data, encoding: .windowsCP1252) ?? String(decoding: data, as: UTF8.self)
        }
        self.init(html: html)
    }

    public init(html: String) {
        var reader = PageReader()
        reader.read(html)
        paragraphs = reader.paragraphs.enumerated().map { Paragraph(id: $0.offset, runs: $0.element.runs, isHeading: $0.element.heading) }
        author = Self.author(in: paragraphs)
    }

    public var isEmpty: Bool { paragraphs.isEmpty }

    private static func author(in paragraphs: [Paragraph]) -> String? {
        for paragraph in paragraphs.prefix(60) {
            let text = paragraph.text
            guard let range = text.range(of: #"(?i)\bwalk(through|thru)?\s+(is\s+)?(written\s+)?by:?\s+"#, options: .regularExpression) else { continue }
            var name = text[range.upperBound...]
            guard !name.contains("can be found") else { continue }   // a video's maker, named before the text's
            for stop in [". ", ".", " - ", "(", ",", "  ", " and revised", " and proofed"] {
                if let end = name.range(of: stop) { name = name[..<end.lowerBound] }
            }
            let clean = name.trimmingCharacters(in: .whitespacesAndNewlines)
            if (2...60).contains(clean.count) { return clean }
        }
        return nil
    }

    // MARK: the levels

    /// The words of a line that say which level it names.
    static func words(_ text: String) -> [String] {
        let plain = text.folding(options: [.diacriticInsensitive, .caseInsensitive], locale: Locale(identifier: "en"))
            .replacingOccurrences(of: "'", with: "").replacingOccurrences(of: "’", with: "")
        return plain.split { !($0.isLetter || $0.isNumber) }.map(String.init).filter { !["level", "the", "a", "of"].contains($0) }
    }

    /// How well a line names a level: 1 when it holds all its words and little else, 0 when it does not.
    static func fit(_ line: [String], _ level: [String]) -> Double {
        guard !level.isEmpty, line.count <= level.count + 7 else { return 0 }
        // "Upperfloors" and "Upper Floors".
        if level.joined().count >= 6, line.joined().contains(level.joined()) { return 1 - 0.03 * Double(max(0, line.count - level.count)) }
        let common = level.filter(line.contains).count
        let share = Double(common) / Double(level.count)
        guard share >= 0.6 else { return 0 }
        return share - 0.03 * Double(max(0, line.count - level.count))
    }

    public static func isScene(_ name: String) -> Bool {
        name.range(of: #"(?i)^\s*(cut ?scene|cut|fmv|video|(end )?credits|title)\s*\d*\s*$"#, options: .regularExpression) != nil
    }

    /// The last of these things - what Lara has picked up - that a part of the page tells of, by its place in the
    /// text: about there the player is. A thing the text calls by another name is passed over.
    public func latest(of names: [String], in section: Range<Int>) -> (paragraph: Int, name: String)? {
        func plain(_ text: String) -> String { " " + Self.words(text).joined(separator: " ") + " " }
        // The pages set what is picked up in bold type; a name in plain type may only be spoken of ("you will need ...").
        let lines = paragraphs[section].map { paragraph in
            (id: paragraph.id, text: plain(paragraph.text), bold: plain(paragraph.runs.filter(\.bold).map(\.text).joined(separator: " . ")))
        }
        var latest: (paragraph: Int, name: String)?
        for name in Set(names) {
            let wanted = plain(name)
            guard wanted.count >= 6, !Self.words(name).allSatisfy({ ["secret", "secrets", "key", "item"].contains($0) }),
                  let line = lines.first(where: { $0.bold.contains(wanted) }) ?? lines.first(where: { $0.text.contains(wanted) }) else { continue }
            if latest == nil || line.id > latest!.paragraph || (line.id == latest!.paragraph && name < latest!.name) { latest = (line.id, name) }
        }
        return latest
    }

    /// The paragraph a part of the page is opened up to at first: its headings and the first lines that say something.
    public func opening(of section: Range<Int>) -> Int {
        var said = 0
        for paragraph in paragraphs[section] where !paragraph.isHeading {
            said += paragraph.text.count
            if said >= 160 { return paragraph.id }
        }
        return max(section.lowerBound, section.upperBound - 1)
    }

    /// The paragraph after this one, a heading together with what it heads; the last one at the end.
    public func next(after paragraph: Int, in section: Range<Int>) -> Int {
        var at = paragraph + 1
        while at < section.upperBound - 1, paragraphs[at].isHeading { at += 1 }
        return min(at, section.upperBound - 1)
    }

    /// Divides the page among the game's levels, in the script's order. A level whose name stands on no line of
    /// its own has no section; a game of one level has the whole page. Where a name stands twice - a list of
    /// links at the top - the place with the text after it counts.
    public func sections(levels: [(index: Int, name: String)]) -> [Section] {
        guard !paragraphs.isEmpty else { return [] }
        let whole = 0..<paragraphs.count
        if levels.count == 1 { return [Section(level: levels[0].index, title: levels[0].name, paragraphs: whole)] }

        struct Candidate {
            var at: Int
            var level: Int     // position in `levels`
            var gain: Double
        }
        // A cutscene is a level to the script and nothing to a walkthrough.
        let names = levels.map { Self.isScene($0.name) ? [] : Self.words($0.name) }
        var candidates: [Candidate] = []
        for paragraph in paragraphs {
            let text = paragraph.text
            guard text.count <= 120 else { continue }
            let line = Self.words(text)
            guard !line.isEmpty else { continue }
            // A line stands for the level it names best: "Behind the Falls" is not "Before the Falls".
            let fits = names.map { Self.fit(line, $0) }
            guard let most = fits.max(), most > 0 else { continue }
            for n in fits.indices where fits[n] == most {
                candidates.append(Candidate(at: paragraph.id, level: n, gain: most + (paragraph.isHeading ? 0.3 : 0)))
            }
        }
        // What follows a line up to the next line that names a level says whether it heads a text.
        let places = Array(Set(candidates.map(\.at))).sorted()
        for n in candidates.indices {
            let next = places.first { $0 > candidates[n].at } ?? paragraphs.count
            let length = paragraphs[(candidates[n].at + 1)..<max(next, candidates[n].at + 1)].reduce(0) { $0 + $1.text.count }
            candidates[n].gain += min(1.5, Double(length) / 1000)
        }
        // The best run through the page: levels and lines both only go forward.
        candidates.sort { ($0.at, $0.level) < ($1.at, $1.level) }
        var best = candidates.map(\.gain), from = Array(repeating: -1, count: candidates.count)
        for n in candidates.indices {
            for m in 0..<n where candidates[m].at < candidates[n].at && candidates[m].level < candidates[n].level {
                if best[m] + candidates[n].gain > best[n] {
                    best[n] = best[m] + candidates[n].gain
                    from[n] = m
                }
            }
        }
        guard var at = best.indices.max(by: { best[$0] < best[$1] }) else {
            return [Section(level: 0, title: "The whole walkthrough", paragraphs: whole)]
        }
        var chosen: [Candidate] = []
        while at >= 0 {
            chosen.insert(candidates[at], at: 0)
            at = from[at]
        }
        // A level told out of the script's order (a bonus level at the page's end): its own line with a real text after it.
        for n in names.indices where !chosen.contains(where: { $0.level == n }) {
            let own = candidates.filter { candidate in candidate.level == n && candidate.gain >= 2 && !chosen.contains { $0.at == candidate.at } }
            if let line = own.max(by: { $0.gain < $1.gain }) { chosen.append(line) }
        }
        chosen.sort { $0.at < $1.at }
        var sections: [Section] = []
        if chosen[0].at > 0 { sections.append(Section(level: 0, title: "Introduction", paragraphs: 0..<chosen[0].at)) }
        for (n, candidate) in chosen.enumerated() {
            let end = n + 1 < chosen.count ? chosen[n + 1].at : paragraphs.count
            sections.append(Section(level: levels[candidate.level].index, title: levels[candidate.level].name, paragraphs: candidate.at..<end))
        }
        // Two levels of one name - a place seen twice - share the text when it is told once.
        for n in names.indices where !names[n].isEmpty && !chosen.contains(where: { $0.level == n }) {
            if let twin = chosen.first(where: { names[$0.level] == names[n] }),
               let section = sections.first(where: { $0.level == levels[twin.level].index }) {
                sections.append(Section(level: levels[n].index, title: levels[n].name, paragraphs: section.paragraphs))
            }
        }
        return sections
    }
}

/// Reads HTML as a person would see it: paragraphs of plain and bold text.
private struct PageReader {
    var paragraphs: [(runs: [Walkthrough.Run], heading: Bool)] = []
    private var runs: [Walkthrough.Run] = []
    private var bold = 0, underlined = 0
    /// Whether any visible text of the paragraph is neither bold nor underlined.
    private var plainText = false

    mutating func read(_ html: String) {
        var rest = html[...]
        if let body = rest.range(of: "<body", options: .caseInsensitive) { rest = rest[body.lowerBound...] }
        while let open = rest.firstIndex(of: "<") {
            add(rest[..<open])
            rest = rest[open...]
            if rest.hasPrefix("<!--") {
                rest = rest.range(of: "-->").map { rest[$0.upperBound...] } ?? ""
                continue
            }
            guard let close = rest.firstIndex(of: ">") else { return finish() }
            let tag = rest[rest.index(after: open)..<close]
            rest = rest[rest.index(after: close)...]
            let ends = tag.hasPrefix("/")
            let name = (ends ? tag.dropFirst() : tag).prefix { $0.isLetter || $0.isNumber }.lowercased()
            switch name {
            case "script", "style":
                if !ends { rest = rest.range(of: "</" + name, options: .caseInsensitive).map { rest[$0.lowerBound...] } ?? "" }
            case "b", "strong": bold = max(0, bold + (ends ? -1 : 1))
            case "u": underlined = max(0, underlined + (ends ? -1 : 1))
            case "h1", "h2", "h3", "h4", "h5", "h6":
                finish()
                bold = max(0, bold + (ends ? -1 : 1))
            case "p", "div", "li", "tr", "td", "table", "ul", "ol", "hr", "blockquote", "center": finish()
            case "br": finish()
            default: break
            }
        }
        add(rest)
        finish()
    }

    private mutating func add(_ text: Substring) {
        guard !text.isEmpty else { return }
        let plain = Self.resolve(text)
        var words = plain.split { $0.isWhitespace }.joined(separator: " ")
        guard !words.isEmpty else {
            // A space between two runs.
            if let last = runs.indices.last, plain.contains(where: \.isWhitespace), !runs[last].text.hasSuffix(" ") { runs[last].text += " " }
            return
        }
        if plain.first?.isWhitespace == true, let last = runs.last, !last.text.hasSuffix(" ") { words = " " + words }
        if plain.last?.isWhitespace == true { words += " " }
        if runs.isEmpty { words = String(words.drop { $0 == " " }) }
        if bold == 0 && underlined == 0 && words.contains(where: { $0.isLetter || $0.isNumber }) { plainText = true }
        if let last = runs.indices.last, runs[last].bold == (bold > 0) {
            runs[last].text += words
        } else {
            runs.append(Walkthrough.Run(text: words, bold: bold > 0))
        }
    }

    private mutating func finish() {
        if let last = runs.indices.last { runs[last].text = String(runs[last].text.reversed().drop { $0 == " " }.reversed()) }
        runs.removeAll { $0.text.isEmpty }
        let length = runs.reduce(0) { $0 + $1.text.count }
        if runs.contains(where: { $0.text.contains { $0.isLetter || $0.isNumber } }) {
            paragraphs.append((runs, !plainText && length <= 110))
        }
        runs = []
        plainText = false
    }

    private static let entities: [String: String] = [
        "amp": "&", "lt": "<", "gt": ">", "quot": "\"", "apos": "'", "nbsp": " ", "rsquo": "’", "lsquo": "‘", "rdquo": "”", "ldquo": "“",
        "ndash": "–", "mdash": "—", "hellip": "…", "eacute": "é", "egrave": "è", "agrave": "à", "acute": "´", "auml": "ä", "ouml": "ö",
        "uuml": "ü", "szlig": "ß", "frac12": "½", "frac14": "¼", "deg": "°", "middot": "·", "bull": "•", "ccedil": "ç", "ntilde": "ñ", "copy": "©"]

    static func resolve(_ text: Substring) -> String {
        guard text.contains("&") else { return String(text) }
        var out = "", rest = text
        while let mark = rest.firstIndex(of: "&") {
            out += rest[..<mark]
            rest = rest[mark...]
            guard let end = rest.prefix(12).firstIndex(of: ";") else {
                out += "&"
                rest = rest.dropFirst()
                continue
            }
            let name = String(rest[rest.index(after: mark)..<end])
            var character: String?
            if name.hasPrefix("#x") || name.hasPrefix("#X") {
                character = UInt32(name.dropFirst(2), radix: 16).flatMap(Unicode.Scalar.init).map { String(Character($0)) }
            } else if name.hasPrefix("#") {
                character = UInt32(name.dropFirst()).flatMap(Unicode.Scalar.init).map { String(Character($0)) }
            } else {
                character = entities[name] ?? entities[name.lowercased()]
            }
            if let character {
                out += character
                rest = rest[rest.index(after: end)...]
            } else {
                out += "&"
                rest = rest.dropFirst()
            }
        }
        return out + rest
    }
}
