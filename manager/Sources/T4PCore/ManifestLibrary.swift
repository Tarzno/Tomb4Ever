import CryptoKit
import Foundation

/// The manifests the app brings along (`Resources/manifests/`, built by `tools/collect_manifests.py`).
///
/// *Tuned* manifests are whole: a game that is byte for byte a release we know (same `SCRIPT.DAT`,
/// same engine exe) gets the manifest that was worked on, not a freshly generated one.
/// *Known* games are only described - name, authors, release date - to fill in the form when a
/// game of that name is imported (upstream's own manifests are of a format the engine refuses).
public struct ManifestLibrary: Sendable {
    public struct Tuned: Codable, Equatable, Sendable {
        public var file: String
        public var scriptSHA1: String
        public var exe: String
        public var exeSHA1: String
        public var name: String
        public var authors: String
        public var date: String
        public var userDirectory: String
    }

    public struct Known: Codable, Equatable, Sendable {
        public var dir: String
        public var name: String
        public var authors: String
        public var date: String
        public var userDirectory: String
    }

    private struct Index: Codable {
        var version: Int
        var tuned: [Tuned]
        var known: [Known]
    }

    public let folder: URL
    public let tuned: [Tuned]
    public let known: [Known]

    public init?(folder: URL) {
        guard let data = try? Data(contentsOf: folder.appendingPathComponent("index.json")),
              let index = try? JSONDecoder().decode(Index.self, from: data), index.version == 1 else { return nil }
        self.folder = folder
        tuned = index.tuned
        known = index.known
    }

    /// The library inside the app (`Contents/Resources/manifests`), or the one `T4P_MANIFESTS` names.
    public static func locate(bundleURL: URL = Bundle.main.bundleURL,
                              environment: [String: String] = ProcessInfo.processInfo.environment) -> ManifestLibrary? {
        if let path = environment["T4P_MANIFESTS"], !path.isEmpty {
            return ManifestLibrary(folder: URL(fileURLWithPath: path))
        }
        return ManifestLibrary(folder: bundleURL.appendingPathComponent("Contents/Resources/manifests"))
    }

    public static func sha1(of url: URL) -> String? {
        guard let data = try? Data(contentsOf: url, options: .mappedIfSafe) else { return nil }
        return Insecure.SHA1.hash(data: data).map { String(format: "%02x", $0) }.joined()
    }

    /// The tuned manifest for exactly this release, and where its file is.
    public func tuned(for game: GameFolder) -> (entry: Tuned, file: URL)? {
        guard let script = GameFolder.entry(named: "script.dat", in: game.root),
              let scriptHash = Self.sha1(of: script) else { return nil }
        for entry in tuned where entry.scriptSHA1 == scriptHash {
            guard let exe = GameFolder.entry(named: entry.exe, in: game.root),
                  Self.sha1(of: exe) == entry.exeSHA1 else { continue }
            let file = folder.appendingPathComponent("tuned").appendingPathComponent(entry.file)
            if FileManager.default.fileExists(atPath: file.path) { return (entry, file) }
        }
        return nil
    }

    /// Letters and digits only, lower case: "Lair of the Monkey King" and "LairOfTheMonkeyKing" are one name.
    public static func plain(_ text: String) -> String {
        String(text.lowercased().unicodeScalars.filter { CharacterSet.alphanumerics.contains($0) })
    }

    /// A known game one of the names (a folder's, an archive's) means: the whole name equals the
    /// game's folder name, its title, or authors and title together. Only a suggestion for a form.
    public func known(matching names: [String]) -> Known? {
        let wanted = Set(names.map(Self.plain).filter { $0.count >= 4 })
        guard !wanted.isEmpty else { return nil }
        return known.first { game in
            let forms = [game.dir, game.name, game.authors + game.name, game.userDirectory].map(Self.plain)
            return forms.contains { $0.count >= 4 && wanted.contains($0) }
        }
    }
}
