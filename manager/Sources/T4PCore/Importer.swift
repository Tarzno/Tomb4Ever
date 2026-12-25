import Foundation

/// What happens to a game's folder when it is added.
public enum ImportMode: String, CaseIterable, Identifiable, Sendable {
    /// The game stays where it is; the library only remembers the place.
    case link
    /// A copy goes into the games folder; the original is not touched.
    case copy
    /// The folder itself goes into the games folder.
    case move

    public var id: String { rawValue }

    public var label: String {
        switch self {
        case .link: return "Leave in place"
        case .copy: return "Copy into the games folder"
        case .move: return "Move into the games folder"
        }
    }
}

/// Where a game's manifest comes from.
public enum ManifestPlan: Equatable, Sendable {
    /// The game has one.
    case own
    /// It is a release the app knows: the app's own manifest for it is used.
    case tuned(ManifestLibrary.Tuned, URL)
    /// One is made from the game's engine program; `exes` are the programs that can be it.
    case generate(exes: [String])
    /// None can be made - the game is added, but cannot be started.
    case impossible(String)
}

/// One game found in what the player dropped, with what the import will do about it.
public struct ImportCandidate: Identifiable, Equatable, Sendable {
    public let id: UUID
    /// The game where it is now (in the player's folder, or in the unpacked archive).
    public var game: GameFolder
    /// The folder that is copied or moved for it: the game with what belongs to it (a launcher, readme files).
    public var unit: URL
    public var manifest: ManifestPlan
    /// Shown for every game; written into the manifest when one is made.
    public var description: GameDescription
    /// The folder under `game_data/` for its saves. Fixed by a manifest that exists; proposed otherwise.
    public var userDirectory: String
    /// The engine program a manifest is made from.
    public var exe: String?
    /// The same folder is in the library already.
    public var inLibrary: Bool
    /// The title of a library game that keeps its saves in the same folder.
    public var sharesSavesWith: String?
    /// Savegames already in that folder.
    public var existingSaves: Int
    public var include: Bool

    public var makesManifest: Bool {
        if case .generate = manifest { return true }
        return false
    }

    /// One line on where the manifest comes from.
    public var manifestText: String {
        switch manifest {
        case .own: return "Has its own manifest."
        case .tuned: return "A release the app knows: it gets the app's tested manifest."
        case .generate: return "A manifest will be made from \(exe ?? "its engine program")."
        case .impossible(let reason): return "Cannot be started: \(reason)"
        }
    }
}

/// What was found in one dropped folder or archive.
public struct ImportInspection: Identifiable, Sendable {
    public let id = UUID()
    public var source: URL
    public var isArchive: Bool
    /// The unpacked archive (a hidden folder inside the games folder), to be removed when done.
    public var staging: URL?
    /// The folder the games were looked for in.
    public var scanned: URL
    public var candidates: [ImportCandidate]
    /// Folders with a script that are not Tomb Raider 4 games, and why nothing was found.
    public var refusals: [String]

    public init(source: URL, isArchive: Bool, staging: URL?, scanned: URL, candidates: [ImportCandidate], refusals: [String]) {
        self.source = source
        self.isArchive = isArchive
        self.staging = staging
        self.scanned = scanned
        self.candidates = candidates
        self.refusals = refusals
    }
}

public struct ImportOutcome: Identifiable, Equatable, Sendable {
    public let id = UUID()
    public var title: String
    /// The new library entry, when one was made.
    public var entry: UUID?
    /// What the player should know: a manifest that could not be made, level files that are missing.
    public var notes: [String]

    public init(title: String, entry: UUID?, notes: [String]) {
        self.title = title
        self.entry = entry
        self.notes = notes
    }

    public static func == (a: ImportOutcome, b: ImportOutcome) -> Bool {
        a.title == b.title && a.entry == b.entry && a.notes == b.notes
    }
}

/// Brings games into the library. It is handed to a background queue for the long steps (copying,
/// unpacking); the library it changes there is not read by anyone else meanwhile - the app does
/// not refresh its list while an import is at work.
public struct Importer: @unchecked Sendable {
    public let library: Library
    public let gamesFolder: URL
    public let manifests: ManifestLibrary?
    public let generator: ManifestGenerator?
    public let engine: EngineInstall?

    public init(library: Library, gamesFolder: URL, manifests: ManifestLibrary?, generator: ManifestGenerator?,
                engine: EngineInstall?) {
        self.library = library
        self.gamesFolder = gamesFolder.standardizedFileURL
        self.manifests = manifests
        self.generator = generator
        self.engine = engine
    }

    static let stagingPrefix = ".import-"

    // MARK: looking

    /// Looks at a folder or an archive and says what an import would do. An archive is unpacked
    /// for this (into a hidden folder inside the games folder); `discard` removes that again.
    public func inspect(_ source: URL) -> ImportInspection {
        let source = source.standardizedFileURL
        var inspection = ImportInspection(source: source, isArchive: Archive.isArchive(source), staging: nil,
                                          scanned: source, candidates: [], refusals: [])
        if inspection.isArchive {
            let staging = gamesFolder.appendingPathComponent(Self.stagingPrefix + UUID().uuidString)
            let unpacked = staging.appendingPathComponent(Self.fileName(source.deletingPathExtension().lastPathComponent))
            do {
                try Archive.extract(source, into: unpacked)
            } catch {
                removeStaging(staging)
                inspection.refusals.append(String(describing: error))
                return inspection
            }
            inspection.staging = staging
            inspection.scanned = Archive.content(of: unpacked)
        } else if !GameFolder.isFolder(source) {
            inspection.refusals.append("\(source.lastPathComponent) is neither a folder nor a .zip, .7z or .rar archive.")
            return inspection
        }

        var found: [GameFolder] = []
        for game in Library.scan(inspection.scanned) {
            if let foreign = GameInspection.problem(with: game) {
                inspection.refusals.append("\(game.displayName) is \(foreign)")
            } else {
                found.append(game)
            }
        }
        if found.isEmpty && inspection.refusals.isEmpty {
            inspection.refusals = Self.refusals(for: inspection.scanned, named: source.lastPathComponent)
        }

        var taken = Set(library.games().compactMap { $0.manifest?.userDirectory.lowercased() })
        let users = library.games()
        for game in found {
            // An archive's own name is usually the better one ("Author-Title.zip" around a folder
            // called anything); with several games in it, each folder's name tells them apart.
            let archiveName = inspection.isArchive && found.count == 1 ? [source.deletingPathExtension().lastPathComponent] : []
            var candidate = candidate(for: game, unit: unit(of: game, among: found, in: inspection),
                                      first: archiveName, taken: &taken)
            candidate.inLibrary = !inspection.isArchive && library.contains(game)
            candidate.include = !candidate.inLibrary   // nothing to add; the player may still tick it to copy or move it
            candidate.sharesSavesWith = users.first {
                $0.manifest?.userDirectory.lowercased() == candidate.userDirectory.lowercased()
                    && $0.folder?.root.standardizedFileURL != game.root.standardizedFileURL
            }?.title
            if candidate.makesManifest { candidate.sharesSavesWith = nil }   // its folder name was made unique
            inspection.candidates.append(candidate)
        }
        return inspection
    }

    /// A game the library has already, which lacks a manifest: what making one needs.
    public func candidate(forExisting game: GameFolder) -> ImportCandidate {
        var taken = Set(library.games().compactMap { $0.manifest?.userDirectory.lowercased() })
        let unit = game.root.lastPathComponent.lowercased() == "engine" ? game.root.deletingLastPathComponent() : game.root
        return candidate(for: game, unit: unit, first: [], taken: &taken)
    }

    private func candidate(for game: GameFolder, unit: URL, first: [String], taken: inout Set<String>) -> ImportCandidate {
        let names = first + [Self.unitName(unit), game.displayName]
        var plan: ManifestPlan
        var description = GameDescription(name: "", authors: "", releaseDate: "")
        var userDirectory = ""
        var exe: String?

        if game.hasManifest {
            if let own = GameManifest.read(for: game) {
                plan = .own
                description = GameDescription(name: own.name, authors: own.authors, releaseDate: own.releaseDate)
                userDirectory = own.userDirectory
            } else {
                plan = .impossible("its game_mod_config.json is not a manifest the engine can use.")
            }
        } else if let match = manifests?.tuned(for: game) {
            plan = .tuned(match.entry, match.file)
            description = GameDescription(name: match.entry.name, authors: match.entry.authors, releaseDate: match.entry.date)
            userDirectory = match.entry.userDirectory
        } else {
            let exes = GameInspection.engineExecutables(in: game)
            if exes.isEmpty {
                plan = .impossible("no tomb4.exe (or other engine program) is in its folder, so no manifest can be made.")
            } else if generator == nil {
                plan = .impossible("this copy of the app has no manifest generator.")
            } else {
                plan = .generate(exes: exes)
                exe = exes[0]
            }
            let guess = Self.guess(names: names, game: game, known: manifests)
            description = guess.description
            userDirectory = Self.unique(guess.userDirectory, taken: taken)
            if case .generate = plan { taken.insert(userDirectory.lowercased()) }
        }
        if description.name.isEmpty { description.name = Self.readable(names[0]) }
        let saves = userDirectory.isEmpty ? 0 : SaveGame.list(in: library.root.savesFolder(userDirectory: userDirectory)).count
        return ImportCandidate(id: UUID(), game: game, unit: unit, manifest: plan, description: description,
                               userDirectory: userDirectory, exe: exe, inLibrary: false, sharesSavesWith: nil,
                               existingSaves: saves, include: true)
    }

    /// The folder that goes along with a game: its own, or - when that is an `Engine` folder - the
    /// one around it, with the launcher and the readme files. Never more than that: somebody who
    /// drops a folder that merely CONTAINS a game does not mean the whole folder to be copied or
    /// moved. An unpacked archive is ours and stays in one piece.
    private func unit(of game: GameFolder, among all: [GameFolder], in inspection: ImportInspection) -> URL {
        let top = inspection.scanned.standardizedFileURL
        if inspection.isArchive { return top }
        let root = game.root.standardizedFileURL
        if root.path != top.path, root.lastPathComponent.lowercased() == "engine" {
            let parent = root.deletingLastPathComponent()
            // Not when the folder around it holds another game as well.
            let others = all.filter { $0.root != game.root }.map { $0.root.standardizedFileURL.path + "/" }
            if !others.contains(where: { $0.hasPrefix(parent.path + "/") }) { return parent }
        }
        return root
    }

    /// Why nothing in a folder can be added. A folder that only HOLDS several such games (a
    /// collection of TombEngine levels) is not itself "a TombEngine game": each is named.
    static func refusals(for folder: URL, named name: String) -> [String] {
        if GameInspection.classify(GameInspection.names(below: folder, maxDepth: 0)) == .nothing {
            let children = (try? FileManager.default.contentsOfDirectory(
                at: folder, includingPropertiesForKeys: nil, options: [.skipsHiddenFiles])) ?? []
            let each = children.filter { GameFolder.isFolder($0) }
                .sorted { $0.lastPathComponent.localizedStandardCompare($1.lastPathComponent) == .orderedAscending }
                .map { (name: $0.lastPathComponent, kind: GameInspection.foreign($0)) }
                .filter { $0.kind != .nothing }
            if each.count > 1 { return each.map { "\($0.name) is \($0.kind)" } }
        }
        return ["\(name) is \(GameInspection.foreign(folder))"]
    }

    // MARK: guessing a description

    /// "LairOfTheMonkeyKing" and "Lair_of_the-Monkey King" as words.
    static func readable(_ text: String) -> String {
        var out = ""
        var previous: Character?
        for character in text {
            if character == "_" {
                out.append(" ")
            } else {
                if let previous, character.isUppercase, previous.isLowercase { out.append(" ") }
                out.append(character)
            }
            previous = character
        }
        return out.split(separator: " ").joined(separator: " ")
    }

    /// A folder name for savegames: what a path component and a shell take without trouble.
    public static func userDirectoryName(from text: String) -> String {
        let allowed = CharacterSet(charactersIn: "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.")
        var name = String(text.unicodeScalars.map { allowed.contains($0) ? Character($0) : "_" })
        while name.contains("__") { name = name.replacingOccurrences(of: "__", with: "_") }
        name = name.trimmingCharacters(in: CharacterSet(charactersIn: "_."))
        return name.isEmpty ? "game" : String(name.prefix(80))
    }

    static func fileName(_ text: String) -> String {
        let cleaned = text.replacingOccurrences(of: "/", with: "-").replacingOccurrences(of: ":", with: "-")
            .trimmingCharacters(in: .whitespaces)
        return cleaned.isEmpty || cleaned.hasPrefix(".") ? "game" : cleaned
    }

    static func unique(_ name: String, taken: Set<String>) -> String {
        if !taken.contains(name.lowercased()) { return name }
        var number = 2
        while taken.contains("\(name)-\(number)".lowercased()) { number += 1 }
        return "\(name)-\(number)"
    }

    /// The description to start the form with: the extractor's own `metadata.ini` if the folder has
    /// one, a known game of that name, or the folder's name read as "Author-Title".
    static func guess(names: [String], game: GameFolder, known: ManifestLibrary?) -> (description: GameDescription, userDirectory: String) {
        if let ini = GameFolder.entry(named: "metadata.ini", in: game.root), let text = try? String(contentsOf: ini, encoding: .utf8) {
            var values: [String: String] = [:]
            for line in text.split(separator: "\n") {
                guard let equals = line.firstIndex(of: "=") else { continue }
                values[line[..<equals].trimmingCharacters(in: .whitespaces).lowercased()] =
                    line[line.index(after: equals)...].trimmingCharacters(in: .whitespaces)
            }
            if let name = values["game_name"], !name.isEmpty {
                let directory = values["game_user_dir_name"].flatMap { $0.isEmpty ? nil : $0 } ?? names[0]
                return (GameDescription(name: name, authors: values["authors"] ?? "", releaseDate: values["release_date"] ?? ""),
                        userDirectoryName(from: directory))
            }
        }
        if let match = known?.known(matching: names) {
            return (GameDescription(name: match.name, authors: match.authors, releaseDate: match.date),
                    userDirectoryName(from: match.userDirectory.isEmpty ? match.dir : match.userDirectory))
        }
        let name = names[0]
        var title = name, authors = ""
        let parts = name.split(separator: "-", maxSplits: 1).map(String.init)
        if parts.count == 2, !parts[0].contains(" "), !parts[0].isEmpty, parts[1].count >= 3 {
            authors = readable(parts[0])
            title = parts[1].contains(" ") ? parts[1] : parts[1].replacingOccurrences(of: "-", with: " ")
        }
        return (GameDescription(name: readable(title), authors: authors, releaseDate: ""), userDirectoryName(from: name))
    }

    // MARK: doing

    private func uniqueDestination(_ name: String) -> URL {
        let base = Self.fileName(name)
        var destination = gamesFolder.appendingPathComponent(base)
        var number = 2
        while FileManager.default.fileExists(atPath: destination.path) {
            destination = gamesFolder.appendingPathComponent("\(base) \(number)")
            number += 1
        }
        return destination
    }

    private func isInsideGamesFolder(_ url: URL) -> Bool {
        url.standardizedFileURL.path.hasPrefix(gamesFolder.path + "/")
    }

    /// Adds the inspection's included candidates. `progress` is told each step, in words.
    /// The library is saved; the archive's unpacked folder is removed.
    public func perform(_ inspection: ImportInspection, mode: ImportMode,
                        progress: (String) -> Void = { _ in }) -> [ImportOutcome] {
        let files = FileManager.default
        var outcomes: [ImportOutcome] = []
        /// Where each unit went (or why it did not), so that games sharing one are moved once.
        var placed: [String: Result<URL, ImportFailure>] = [:]

        for candidate in inspection.candidates where candidate.include {
            let title = candidate.description.name
            var notes: [String] = []
            var game = candidate.game
            var managed: URL?

            let bringsFolder = inspection.isArchive || (mode != .link && !isInsideGamesFolder(candidate.unit))
            if bringsFolder {
                // Both paths are taken while the folder is still there: a path that no longer
                // exists is not standardized the same way (/var against /private/var).
                let key = candidate.unit.standardizedFileURL.path
                let inside = String(candidate.game.root.standardizedFileURL.path.dropFirst(key.count))
                    .trimmingCharacters(in: CharacterSet(charactersIn: "/"))
                let known = mode == .move && !inspection.isArchive ? library.entry(for: candidate.game) : nil
                if placed[key] == nil {
                    let name = inspection.isArchive ? inspection.source.deletingPathExtension().lastPathComponent
                                                    : Self.unitName(candidate.unit)
                    let destination = uniqueDestination(name)
                    do {
                        try files.createDirectory(at: gamesFolder, withIntermediateDirectories: true)
                        if inspection.isArchive || mode == .move {
                            progress("Moving \(title)…")
                            try files.moveItem(at: candidate.unit, to: destination)
                        } else {
                            progress("Copying \(title)…")
                            try files.copyItem(at: candidate.unit, to: destination)
                        }
                        placed[key] = .success(destination)
                    } catch {
                        placed[key] = .failure(ImportFailure(text: error.localizedDescription))
                    }
                }
                switch placed[key]! {
                case .failure(let failure):
                    outcomes.append(ImportOutcome(title: title, entry: nil,
                                                  notes: ["It could not be brought into the games folder: \(failure.text)"]))
                    continue
                case .success(let destination):
                    let root = inside.isEmpty ? destination : destination.appendingPathComponent(inside)
                    guard let moved = try? GameFolder.resolve(root) else {
                        outcomes.append(ImportOutcome(title: title, entry: nil, notes: ["The game was not found again after it was brought over."]))
                        continue
                    }
                    // A game the library had where it lay, now moved: the entry follows it.
                    if let old = known {
                        library.update(old.id) {
                            $0.path = moved.root.path
                            $0.managedFolder = destination.path
                        }
                        outcomes.append(ImportOutcome(title: title, entry: old.id, notes: []))
                        continue
                    }
                    game = moved
                    managed = destination
                }
            } else if library.contains(game) {
                outcomes.append(ImportOutcome(title: title, entry: nil, notes: ["It is in the library already."]))
                continue
            }

            notes += makeManifest(for: &game, candidate: candidate, progress: progress)
            if game.hasManifest { notes += check(game) }

            if library.add(game, managedFolder: managed?.path) {
                outcomes.append(ImportOutcome(title: GameManifest.read(for: game)?.name.nonEmpty ?? title,
                                              entry: library.entries.last?.id, notes: notes))
            } else {
                outcomes.append(ImportOutcome(title: title, entry: nil, notes: ["It is in the library already."] + notes))
            }
        }
        do {
            try library.save()
        } catch {
            outcomes.append(ImportOutcome(title: "The library", entry: nil, notes: ["It could not be saved: \(error.localizedDescription)"]))
        }
        discard(inspection)
        return outcomes
    }

    struct ImportFailure: Error { var text: String }

    private static func unitName(_ unit: URL) -> String {
        unit.lastPathComponent.lowercased() == "engine" ? unit.deletingLastPathComponent().lastPathComponent : unit.lastPathComponent
    }

    /// Gives `game` its manifest as the candidate plans it. Returns what went wrong, in words.
    public func makeManifest(for game: inout GameFolder, candidate: ImportCandidate,
                             progress: (String) -> Void = { _ in }) -> [String] {
        var notes: [String] = []
        let target = game.root.appendingPathComponent(GameFolder.manifestName)
        switch candidate.manifest {
        case .own:
            break
        case .impossible(let reason):
            notes.append("It cannot be started yet: \(reason)")
        case .tuned(_, let file):
            do {
                if GameFolder.entry(named: GameFolder.manifestName, in: game.root) == nil {
                    try FileManager.default.copyItem(at: file, to: target)
                }
            } catch {
                notes.append("The app's manifest for it could not be put into its folder: \(error.localizedDescription)")
            }
        case .generate(let exes):
            guard let generator, let exe = candidate.exe ?? exes.first else {
                notes.append("It cannot be started yet: no manifest generator.")
                break
            }
            progress("Making the manifest of \(candidate.description.name)…")
            do {
                try generator.generate(for: game, exe: exe, description: candidate.description,
                                       userDirectory: candidate.userDirectory)
            } catch {
                notes.append("It cannot be started yet. \(error)")
            }
        }
        if let again = try? GameFolder.resolve(game.root) { game = again }
        return notes
    }

    /// What the engine says about the folder: an error of its own, or level files that are missing.
    public func check(_ game: GameFolder) -> [String] {
        guard let engine else { return [] }
        do {
            let info = try EngineInfo.read(game, install: engine)
            let missing = info.missing
            if info.playable.isEmpty { return ["Its script names no level."] }
            if !missing.isEmpty {
                let names = missing.prefix(3).compactMap(\.file).joined(separator: ", ")
                return ["\(missing.count) of its \(info.playable.count) level files \(missing.count == 1 ? "is" : "are") missing (\(names)\(missing.count > 3 ? ", …" : "")). The game may be incomplete."]
            }
            return []
        } catch {
            return ["The engine cannot start it yet: \(error)"]
        }
    }

    /// Removes what an inspection unpacked. Nothing else is ever deleted by the importer.
    public func discard(_ inspection: ImportInspection) {
        if let staging = inspection.staging { removeStaging(staging) }
    }

    private func removeStaging(_ staging: URL) {
        // Only a folder this importer made: `<games folder>/.import-<id>`.
        guard staging.deletingLastPathComponent().standardizedFileURL.path == gamesFolder.path,
              staging.lastPathComponent.hasPrefix(Self.stagingPrefix) else { return }
        try? FileManager.default.removeItem(at: staging)
    }

    /// Unpacked archives left behind by an import that never finished (the app was quit meanwhile).
    public func leftovers() -> [URL] {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: gamesFolder.path)) ?? []
        return names.filter { $0.hasPrefix(Self.stagingPrefix) }.map { gamesFolder.appendingPathComponent($0) }
    }
}

extension String {
    var nonEmpty: String? { isEmpty ? nil : self }
}
