import Foundation

/// The player's guide (`README.txt`) taken apart for the Help window: its numbered sections, and in each
/// the headings, paragraphs, lists and fixed-width blocks (key tables, commands) the plain text draws
/// with indentation. The same reading serves the acknowledgements in the License window, which are
/// written in the same form.
public struct Guide: Equatable {
    public enum Block: Equatable {
        /// A heading inside a section (the text's "  THE KEYS" over a row of dashes).
        case heading(String)
        case paragraph(String)
        /// A line that names what the indented text under it is about ("Monkey bars: ...").
        case term(String)
        /// Text set in from the margin: the explanation under a term.
        case indented(String)
        case bullets([String])
        /// Lines kept as they are, in a fixed-width font: tables drawn with spaces, commands, paths.
        case fixed(String)

        /// The words of the block, for searching.
        public var text: String {
            switch self {
            case .heading(let text), .paragraph(let text), .term(let text), .indented(let text), .fixed(let text): return text
            case .bullets(let items): return items.joined(separator: "\n")
            }
        }
    }

    public struct Section: Equatable, Identifiable {
        /// 0 for the introduction, else the guide's own number.
        public var number: Int
        public var title: String
        public var blocks: [Block]

        public var id: Int { number }

        public func contains(_ query: String) -> Bool {
            title.localizedStandardContains(query) || blocks.contains { $0.text.localizedStandardContains(query) }
        }
    }

    public var sections: [Section]

    private static func isRule(_ line: Substring, _ mark: Character) -> Bool {
        let trimmed = line.trimmingCharacters(in: .whitespaces)
        return trimmed.count >= 3 && trimmed.allSatisfy { $0 == mark }
    }

    private static func indent(_ line: Substring) -> Int { line.prefix { $0 == " " }.count }

    /// "STARTING A GAME" as the contents list writes it, "Starting a game" - or, without such a list, as it is.
    private static func contents(_ lines: [Substring]) -> [Int: String] {
        var titles: [Int: String] = [:]
        guard let start = lines.firstIndex(where: { $0.trimmingCharacters(in: .whitespaces) == "CONTENTS" }) else { return titles }
        for line in lines[(start + 1)...] {
            let trimmed = line.trimmingCharacters(in: .whitespaces)
            if trimmed.isEmpty { if titles.isEmpty { continue } else { break } }
            let parts = trimmed.split(separator: ".", maxSplits: 1)
            guard parts.count == 2, let number = Int(parts[0]) else { break }
            titles[number] = parts[1].trimmingCharacters(in: .whitespaces)
        }
        return titles
    }

    public init(text: String, introduction: String = "Welcome") {
        let lines = text.replacingOccurrences(of: "\r\n", with: "\n").split(separator: "\n", omittingEmptySubsequences: false)
        let titles = Self.contents(lines)
        var sections: [Section] = []
        var title = introduction, number = 0
        var body: [Substring] = []
        func close() {
            let blocks = Self.blocks(body)
            if !blocks.isEmpty || number > 0 { sections.append(Section(number: number, title: title, blocks: blocks)) }
            body = []
        }
        var i = 0
        while i < lines.count {
            // A section: a row of dashes, "N. TITLE", a row of dashes.
            if Self.isRule(lines[i], "-"), Self.indent(lines[i]) == 0, i + 2 < lines.count, Self.isRule(lines[i + 2], "-") {
                let head = lines[i + 1].trimmingCharacters(in: .whitespaces)
                let parts = head.split(separator: ".", maxSplits: 1)
                if parts.count == 2, let found = Int(parts[0]) {
                    close()
                    number = found
                    title = titles[found] ?? parts[1].trimmingCharacters(in: .whitespaces)
                    i += 3
                    continue
                }
            }
            body.append(lines[i])
            i += 1
        }
        close()
        self.sections = sections
    }

    /// Whether a run of indented lines is a table or a command rather than text: columns set apart by
    /// spaces, or lines too short to be a paragraph's.
    private static func isFixed(_ lines: [Substring]) -> Bool {
        let texts = lines.map { $0.trimmingCharacters(in: .whitespaces) }
        if texts.contains(where: { $0.contains("   ") || $0.hasPrefix("./") || $0.hasPrefix("~/") || $0.hasPrefix("$ ") }) { return true }
        if texts.count == 1 {
            let only = texts[0]
            return !(only.count >= 40 && (only.hasSuffix(".") || only.hasSuffix(":") || only.hasSuffix(")")))
        }
        // A paragraph fills its lines; a list of short things does not.
        return texts.dropLast().contains { $0.count < 45 }
    }

    static func blocks(_ lines: [Substring]) -> [Block] {
        var blocks: [Block] = []
        var i = 0
        func joined(_ run: [Substring]) -> String {
            run.map { $0.trimmingCharacters(in: .whitespaces) }.joined(separator: " ")
        }
        while i < lines.count {
            let line = lines[i]
            let trimmed = line.trimmingCharacters(in: .whitespaces)
            if trimmed.isEmpty || isRule(line, "=") || isRule(line, "-") { i += 1; continue }
            // The banner between the rows of "=" at the very top.
            if i > 0, isRule(lines[i - 1], "="), i + 1 < lines.count, isRule(lines[i + 1], "=") { i += 1; continue }
            // The contents list: the window has its own.
            if trimmed == "CONTENTS" {
                i += 1
                while i < lines.count, lines[i].trimmingCharacters(in: .whitespaces).isEmpty { i += 1 }
                while i < lines.count, !lines[i].trimmingCharacters(in: .whitespaces).isEmpty { i += 1 }
                continue
            }
            let depth = indent(line)
            if depth >= 1, i + 1 < lines.count, isRule(lines[i + 1], "-"), indent(lines[i + 1]) >= 1 {
                blocks.append(.heading(trimmed))
                i += 2
                continue
            }
            if trimmed.hasPrefix("* ") {
                var items: [String] = []
                while i < lines.count {
                    let text = lines[i].trimmingCharacters(in: .whitespaces)
                    if text.hasPrefix("* ") {
                        var run = [Substring(text.dropFirst(2))]
                        i += 1
                        while i < lines.count {
                            let next = lines[i].trimmingCharacters(in: .whitespaces)
                            if next.isEmpty || next.hasPrefix("* ") || indent(lines[i]) < depth + 2 { break }
                            run.append(lines[i])
                            i += 1
                        }
                        items.append(joined(run))
                    } else if text.isEmpty, i + 1 < lines.count, lines[i + 1].trimmingCharacters(in: .whitespaces).hasPrefix("* "),
                              indent(lines[i + 1]) == depth {
                        i += 1          // a blank line between two items of one list
                    } else {
                        break
                    }
                }
                blocks.append(.bullets(items))
                continue
            }
            // A run of lines of this kind (set in or not), up to a blank line or a change of kind.
            var run: [Substring] = []
            let setIn = depth >= 4
            while i < lines.count {
                let text = lines[i].trimmingCharacters(in: .whitespaces)
                if text.isEmpty || text.hasPrefix("* ") || isRule(lines[i], "-") || (indent(lines[i]) >= 4) != setIn { break }
                if !run.isEmpty, i + 1 < lines.count, isRule(lines[i + 1], "-"), indent(lines[i + 1]) >= 1 { break }
                run.append(lines[i])
                i += 1
            }
            if setIn {
                if isFixed(run) {
                    let least = run.map(indent).min() ?? 0
                    let text = run.map { String($0.dropFirst(least)) }.joined(separator: "\n")
                    // Fixed lines parted by one blank line stay one block (a table with a gap).
                    if case .fixed(let before)? = blocks.last, i - run.count - 2 >= 0,
                       lines[i - run.count - 1].trimmingCharacters(in: .whitespaces).isEmpty,
                       indent(lines[i - run.count - 2]) >= 4 {
                        blocks[blocks.count - 1] = .fixed(before + "\n\n" + text)
                    } else {
                        blocks.append(.fixed(text))
                    }
                } else {
                    blocks.append(.indented(joined(run)))
                }
            } else {
                // One line directly over text that is set in names what that text is about.
                let named = run.count == 1 && i < lines.count && indent(lines[i]) >= 4
                    && !lines[i].trimmingCharacters(in: .whitespaces).isEmpty
                blocks.append(named ? .term(joined(run)) : .paragraph(joined(run)))
            }
        }
        return blocks
    }

    /// The guide from the app's resources (`guide/README.txt`).
    public static func load(resources: URL) -> Guide? {
        guard let text = try? String(contentsOf: resources.appendingPathComponent("guide/README.txt"), encoding: .utf8) else { return nil }
        return Guide(text: text)
    }
}
