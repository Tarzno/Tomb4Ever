import Foundation

/// A file a game brings along for its player to read: a readme, a manual, a list of secrets.
public struct GameDocument: Equatable, Identifiable, Sendable {
    public enum Kind: Equatable, Sendable {
        /// Plain text: shown in the app.
        case text
        /// RTF: shown in the app.
        case richText
        /// PDF, a word processor's file, a web page: opened with the Mac's own program for it.
        case other
    }

    public var url: URL
    /// The path below the game's folder: "Readme.txt", "Read_Me/Credits.pdf".
    public var name: String
    public var kind: Kind

    public var id: String { url.path }

    static let extensions: [String: Kind] = [
        "txt": .text, "nfo": .text, "md": .text, "rtf": .richText,
        "pdf": .other, "doc": .other, "docx": .other, "odt": .other, "htm": .other, "html": .other,
    ]

    /// Files that are text and say nothing to a player: the hosting site's note, logs, the tools'
    /// own files, the script's sources.
    static func isNoise(_ name: String) -> Bool {
        let lower = name.lowercased()
        if ["readmehost.txt", "script.txt", "help_buttonswindow.txt", "settings.txt", "log.txt", "tomb4.log",
            "db_patches_crash.txt", "last_crash.txt"].contains(lower) { return true }
        if lower.hasSuffix("_log.txt") || lower.hasSuffix(".log") || lower.contains("warm_up") || lower.contains("crash") { return true }
        // The language files beside a script (english.txt, german.txt ...) hold every text of the game.
        let languages = ["english", "french", "german", "italian", "spanish", "us", "japan", "dutch", "strings", "language"]
        return languages.contains { lower == $0 + ".txt" }
    }

    /// Folders of a game that hold its data, not its papers.
    static let dataFolders: Set<String> = [
        "data", "audio", "sound", "sounds", "sfx", "music", "graphics", "logo", "logs", "script", "scripts", "fmv", "pix",
        "save", "saves", "savegame", "savegames", "patches", "wads", "wad", "textures", "maps", "levelscripts",
        "modulescripts", "screens", "screenshots", "engine",
    ]

    /// The important ones first: a readme, then what calls itself important, a manual, the rest by name.
    static func rank(_ name: String) -> Int {
        let lower = name.lowercased().replacingOccurrences(of: "_", with: " ")
        let file = (lower as NSString).lastPathComponent
        if file.contains("readme") || file.contains("read me") || file.contains("liesmich") || file.contains("lisezmoi") { return 0 }
        if file.contains("important") { return 1 }
        if file.contains("manual") || file.contains("install") || file.contains("setup") { return 2 }
        if file.contains("secret") || file.contains("spoiler") || file.contains("walkthrough") || lower.contains("spoiler") { return 4 }
        return 3
    }

    /// The papers of a game: what lies in its folder, in the folder around an `Engine` folder, and one
    /// folder deeper in either (a `Read_Me` folder) - but not in another game that is kept inside
    /// (a second mode with its own script) and not among the game's data.
    public static func find(in game: GameFolder, limit: Int = 40) -> [GameDocument] {
        let files = FileManager.default
        let root = game.root.standardizedFileURL
        let top = root.lastPathComponent.lowercased() == "engine" ? root.deletingLastPathComponent() : root
        var found: [GameDocument] = []

        func take(_ folder: URL, depth: Int) {
            guard let children = try? files.contentsOfDirectory(at: folder, includingPropertiesForKeys: [.isDirectoryKey],
                                                               options: [.skipsHiddenFiles]) else { return }
            for child in children {
                let isFolder = (try? child.resourceValues(forKeys: [.isDirectoryKey]))?.isDirectory == true
                if isFolder {
                    guard depth == 0, !dataFolders.contains(child.lastPathComponent.lowercased()),
                          child.standardizedFileURL != root,
                          GameFolder.entry(named: "script.dat", in: child) == nil else { continue }
                    take(child, depth: 1)
                } else if let kind = extensions[child.pathExtension.lowercased()], !isNoise(child.lastPathComponent) {
                    let name = String(child.standardizedFileURL.path.dropFirst(top.path.count + 1))
                    if !found.contains(where: { $0.url == child }) { found.append(GameDocument(url: child, name: name, kind: kind)) }
                }
            }
        }
        take(top, depth: 0)
        if top != root { take(root, depth: 0) }
        return Array(found.sorted {
            let a = rank($0.name), b = rank($1.name)
            return a == b ? $0.name.localizedStandardCompare($1.name) == .orderedAscending : a < b
        }.prefix(limit))
    }

    /// A text file's words: UTF-8 (or UTF-16 with its mark) when it is that, else Windows-1252 -
    /// what the readme of a game from 2005 is written in.
    public static func text(of url: URL, limit: Int = 400_000) -> String? {
        guard let handle = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? handle.close() }
        guard let data = try? handle.read(upToCount: limit) else { return nil }
        let text: String?
        if data.starts(with: [0xFF, 0xFE]) || data.starts(with: [0xFE, 0xFF]) {
            text = String(data: data, encoding: .utf16)
        } else if data.starts(with: [0xEF, 0xBB, 0xBF]) {
            text = String(data: data.dropFirst(3), encoding: .utf8)
        } else {
            text = String(data: data, encoding: .utf8) ?? String(data: data, encoding: .windowsCP1252)
                ?? String(data: data, encoding: .isoLatin1)
        }
        return text?.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n")
    }
}

/// What this port's own guide says about a game: its part of the guide's section "NOTES ON TESTED GAMES"
/// (`README.txt`, which the app carries), found through `notes_index.json` - a list of which
/// heading belongs to which game (by the folder its saves live in).
public struct GameNotes: Equatable, Sendable {
    public struct Note: Equatable, Sendable {
        public var heading: String
        public var text: String
    }

    public var notes: [Note]
    /// Heading -> the games (their `game_user_dir_name`) it is about.
    public var index: [String: [String]]

    /// The parts of the guide's section NOTES ON TESTED GAMES, whatever its number: a heading is a line in capitals with a line of dashes
    /// under it, both indented by two spaces; the section ends at the next numbered section.
    public static func sections(ofGuide text: String) -> [Note] {
        let lines = text.replacingOccurrences(of: "\r\n", with: "\n").components(separatedBy: "\n")
        guard let start = lines.firstIndex(where: { $0.range(of: #"^\d+\. NOTES ON TESTED GAMES"#, options: .regularExpression) != nil }) else { return [] }
        let end = lines[(start + 1)...].firstIndex(where: { $0.range(of: #"^\d+\. [A-Z]"#, options: .regularExpression) != nil }) ?? lines.count
        var notes: [Note] = []
        var heading: String?
        var body: [String] = []
        func close() {
            if let heading {
                while let last = body.last, last.trimmingCharacters(in: .whitespaces).isEmpty { body.removeLast() }
                while let first = body.first, first.trimmingCharacters(in: .whitespaces).isEmpty { body.removeFirst() }
                // The section's own indentation of two spaces goes.
                let text = body.map { $0.hasPrefix("  ") ? String($0.dropFirst(2)) : $0 }.joined(separator: "\n")
                notes.append(Note(heading: heading, text: text))
            }
            body = []
        }
        var i = start + 1
        while i < end {
            let line = lines[i]
            let next = i + 1 < end ? lines[i + 1] : ""
            if line.hasPrefix("  "), !line.hasPrefix("   "), next.range(of: #"^  -{3,}\s*$"#, options: .regularExpression) != nil {
                close()
                heading = line.trimmingCharacters(in: .whitespaces)
                i += 2
                continue
            }
            if line.range(of: #"^-{20,}\s*$"#, options: .regularExpression) == nil { body.append(line) }
            i += 1
        }
        close()
        return notes
    }

    /// A piece of a note as the pane sets it: a paragraph or one point of a list, its lines joined
    /// (the guide is wrapped at 80 columns; the pane has its own width).
    public struct Paragraph: Equatable, Sendable {
        public var bullet: Bool
        public var text: String
    }

    public static func paragraphs(of text: String) -> [Paragraph] {
        var found: [Paragraph] = []
        var current: Paragraph?
        func close() {
            if let current, !current.text.isEmpty { found.append(current) }
            current = nil
        }
        for line in text.components(separatedBy: "\n") {
            let trimmed = line.trimmingCharacters(in: .whitespaces)
            if trimmed.isEmpty {
                close()
            } else if trimmed.hasPrefix("* ") {
                close()
                current = Paragraph(bullet: true, text: String(trimmed.dropFirst(2)))
            } else if current != nil {
                current!.text += " " + trimmed
            } else {
                current = Paragraph(bullet: false, text: trimmed)
            }
        }
        close()
        return found
    }

    public init(guide: String, index: [String: [String]]) {
        notes = Self.sections(ofGuide: guide)
        self.index = index
    }

    /// The guide and the index from the app's resources (`guide/README.txt`, `guide/notes_index.json`).
    public static func load(resources: URL) -> GameNotes? {
        let folder = resources.appendingPathComponent("guide")
        guard let guide = try? String(contentsOf: folder.appendingPathComponent("README.txt"), encoding: .utf8),
              let data = try? Data(contentsOf: folder.appendingPathComponent("notes_index.json")),
              let index = try? JSONDecoder().decode([String: [String]].self, from: data) else { return nil }
        return GameNotes(guide: guide, index: index)
    }

    /// The guide's notes on the game whose saves live in this folder (most games have one, a few two).
    public func notes(forUserDirectory directory: String) -> [Note] {
        let found = notes.filter { note in
            index[note.heading]?.contains { $0.caseInsensitiveCompare(directory) == .orderedSame } == true
        }
        // What is about this game alone comes before what it shares with others.
        return found.filter { index[$0.heading]?.count == 1 } + found.filter { index[$0.heading]?.count != 1 }
    }
}

/// What the log of a game's last run says about features the engine lacks.
public struct RunLogSummary: Equatable, Sendable {
    /// Lines that name something unimplemented or unsupported.
    public var unimplemented: Int
    /// The different such lines, in the order they came (a line repeated every frame counts once here).
    public var examples: [String]
    public var modified: Date?

    static let marks = ["unimplemented", "nglogerror", "unsupported", "not implemented"]

    public static func parse(_ text: String, exampleLimit: Int = 12) -> RunLogSummary {
        var count = 0
        var examples: [String] = []
        for line in text.split(whereSeparator: \.isNewline) {
            let lower = line.lowercased()
            guard marks.contains(where: { lower.contains($0) }) else { continue }
            count += 1
            let clean = line.trimmingCharacters(in: .whitespaces)
            if examples.count < exampleLimit, !examples.contains(clean) { examples.append(clean) }
        }
        return RunLogSummary(unimplemented: count, examples: examples)
    }

    public static func read(_ url: URL) -> RunLogSummary? {
        guard let data = try? Data(contentsOf: url) else { return nil }
        var summary = parse(String(decoding: data, as: UTF8.self))
        summary.modified = (try? url.resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate
        return summary
    }
}
