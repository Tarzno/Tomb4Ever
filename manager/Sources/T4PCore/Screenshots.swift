import Foundation

/// A picture the player took in a game with F12. The engine names it "<level> - <date> <time>.png" and puts
/// it into the game's own `screenshots` folder, beside `saves`.
public struct Screenshot: Identifiable, Equatable, Hashable {
    public var url: URL
    /// The level it was taken in, from the file's name ("" for a picture named otherwise).
    public var level: String
    /// When it was taken: the name's date, else the file's.
    public var taken: Date
    /// The game's title - filled in by whoever lists the pictures of several games.
    public var game: String

    public var id: String { url.path }

    public init(url: URL, level: String, taken: Date, game: String = "") {
        self.url = url
        self.level = level
        self.taken = taken
        self.game = game
    }

    /// "The Snowy Mountains - 2026-12-21 15.50.52" (also with " (2)" behind it) -> the level and the moment.
    public static func parse(name: String) -> (level: String, taken: Date)? {
        let stem = (name as NSString).deletingPathExtension
        guard let pattern = try? NSRegularExpression(pattern: #"^(.*) - (\d{4}-\d{2}-\d{2} \d{2}\.\d{2}\.\d{2})(?: \(\d+\))?$"#),
              let match = pattern.firstMatch(in: stem, range: NSRange(stem.startIndex..., in: stem)),
              let level = Range(match.range(at: 1), in: stem), let stamp = Range(match.range(at: 2), in: stem) else { return nil }
        let format = DateFormatter()
        format.locale = Locale(identifier: "en_US_POSIX")
        format.dateFormat = "yyyy-MM-dd HH.mm.ss"
        guard let date = format.date(from: String(stem[stamp])) else { return nil }
        return (String(stem[level]), date)
    }

    /// "The Snowy Mountains", "Coyote Creek 2 - The Snowy Mountains": what a slideshow writes under the picture.
    public var caption: String {
        [game, level].filter { !$0.isEmpty }.joined(separator: " - ")
    }
}

public enum Screenshots {
    public static let extensions: Set<String> = ["png", "jpg", "jpeg"]

    public static func folder(root: DataRoot, userDirectory: String) -> URL {
        root.gameData.appendingPathComponent(userDirectory).appendingPathComponent("screenshots")
    }

    /// The pictures in a folder, the newest first. Other files, hidden files and folders are passed over.
    public static func list(in folder: URL, game: String = "") -> [Screenshot] {
        let keys: [URLResourceKey] = [.isRegularFileKey, .contentModificationDateKey]
        guard let files = try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: keys,
                                                                       options: [.skipsHiddenFiles]) else { return [] }
        return files.compactMap { url -> Screenshot? in
            guard extensions.contains(url.pathExtension.lowercased()),
                  let values = try? url.resourceValues(forKeys: Set(keys)), values.isRegularFile == true else { return nil }
            if let parsed = Screenshot.parse(name: url.lastPathComponent) {
                return Screenshot(url: url, level: parsed.level, taken: parsed.taken, game: game)
            }
            return Screenshot(url: url, level: "", taken: values.contentModificationDate ?? .distantPast, game: game)
        }
        .sorted { $0.taken == $1.taken ? $0.url.lastPathComponent < $1.url.lastPathComponent : $0.taken > $1.taken }
    }

    /// The order a slideshow shows them in: as they are, from `first` on - or mixed, with `first` still first.
    public static func order(_ pictures: [Screenshot], shuffled: Bool, first: Screenshot? = nil,
                             using generator: inout some RandomNumberGenerator) -> [Screenshot] {
        guard !pictures.isEmpty else { return [] }
        if shuffled {
            var rest = pictures.filter { $0 != first }.shuffled(using: &generator)
            if let first, pictures.contains(first) { rest.insert(first, at: 0) }
            return rest
        }
        guard let first, let index = pictures.firstIndex(of: first) else { return pictures }
        return Array(pictures[index...] + pictures[..<index])
    }
}

/// The music a slideshow plays: the sound files of one folder the player chooses.
public enum SlideshowMusic {
    public static let extensions: Set<String> = ["mp3", "m4a", "aac", "wav", "aif", "aiff", "flac", "caf"]

    public static func tracks(in folder: URL) -> [URL] {
        guard let files = try? FileManager.default.contentsOfDirectory(at: folder, includingPropertiesForKeys: [.isRegularFileKey],
                                                                       options: [.skipsHiddenFiles]) else { return [] }
        return files.filter { extensions.contains($0.pathExtension.lowercased()) }
            .sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
    }
}
