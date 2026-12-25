import Foundation

/// Lara's supplies in a savegame - medipacks, flares, ammunition - as the engine reads them
/// (`tomb4ever-cli PATH=<game> SAVE=info`), and a copy of the savegame with other counts
/// (`SAVE=edit`). The engine does both, with no window: it knows where the counts lie, the
/// checksum's rule and what a TRNG save keeps beside them (`tomb4/save_edit.cpp`, log 1291).
///
/// Nothing here changes a savegame: an edit is a new file, which `SaveEditor` puts into a free slot.
public struct SaveSupplies: Decodable, Equatable, Sendable {
    public struct Supply: Decodable, Equatable, Identifiable, Sendable {
        /// The engine's word for it: `small_medipack`, `uzi_ammo`, ...
        public var key: String
        /// What the game itself calls it (its language file).
        public var name: String
        /// The count as the inventory shows it; -1 is the game's "unlimited".
        public var value: Int
        /// The most the save can hold.
        public var most: Int
        /// Ammunition only: whether Lara carries the weapon.
        public var carried: Bool?

        public var id: String { key }
        public var isUnlimited: Bool { value < 0 }
        public var isAmmunition: Bool { carried != nil }

        public init(key: String, name: String, value: Int, most: Int, carried: Bool? = nil) {
            self.key = key
            self.name = name
            self.value = value
            self.most = most
            self.carried = carried
        }
    }

    /// The level the save was made in (the script's number), and its name.
    public var level: Int
    public var levelName: String?
    /// The game's author protects its savegames (TRNG's SET_BLIND_SAVEGAMES): they can be read, not changed.
    public var isProtected: Bool
    public var supplies: [Supply]

    enum CodingKeys: String, CodingKey {
        case level, levelName = "level_name", isProtected = "protected", supplies
    }

    public init(level: Int, levelName: String?, isProtected: Bool, supplies: [Supply]) {
        self.level = level
        self.levelName = levelName
        self.isProtected = isProtected
        self.supplies = supplies
    }

    public static let protectedText = "The author of this game protects its savegames against changes made outside the game, so the editor leaves them as they are."

    /// A plain name for a count, whatever the game calls it.
    public static func label(for key: String) -> String {
        switch key {
        case "small_medipack": return "Small medipacks"
        case "large_medipack": return "Large medipacks"
        case "flares": return "Flares"
        case "pistols_ammo": return "Pistols"
        case "uzi_ammo": return "Uzis"
        case "revolver_ammo": return "Revolver"
        case "shotgun_normal": return "Shotgun, normal shells"
        case "shotgun_wideshot": return "Shotgun, wideshot shells"
        case "grenade_normal": return "Grenade gun, normal"
        case "grenade_super": return "Grenade gun, super"
        case "grenade_flash": return "Grenade gun, flash"
        case "crossbow_normal": return "Crossbow, normal bolts"
        case "crossbow_poison": return "Crossbow, poison bolts"
        case "crossbow_explosive": return "Crossbow, explosive bolts"
        default: return key
        }
    }

    /// The counts that differ from these, as the engine is to set them: key to count.
    public func changes(to values: [String: Int]) -> [String: Int] {
        var changed: [String: Int] = [:]
        for supply in supplies {
            if let wanted = values[supply.key], wanted != supply.value { changed[supply.key] = wanted }
        }
        return changed
    }

    /// "Small medipacks 3 → 8, Flares 12 → unlimited", in the order of the list.
    public func summary(of changes: [String: Int]) -> String {
        func text(_ count: Int) -> String { count < 0 ? "unlimited" : String(count) }
        return supplies.compactMap { supply in
            changes[supply.key].map { "\(Self.label(for: supply.key)) \(text(supply.value)) → \(text($0))" }
        }.joined(separator: ", ")
    }

    // MARK: the engine

    /// The answer in the engine's output: the line that starts with the marker, its "save" part.
    public static func parse(output: String) throws -> SaveSupplies {
        guard let line = output.split(separator: "\n").last(where: { $0.hasPrefix(EngineInfo.marker) }) else {
            throw EngineInfo.Problem.noAnswer("no answer line")
        }
        let data = Data(line.dropFirst(EngineInfo.marker.count).utf8)
        struct Failure: Decodable { var error: String }
        if let failure = try? JSONDecoder().decode(Failure.self, from: data) {
            throw EngineInfo.Problem.engine(failure.error.trimmingCharacters(in: .whitespacesAndNewlines))
        }
        struct Answer: Decodable { var save: SaveSupplies }
        do {
            return try JSONDecoder().decode(Answer.self, from: data).save
        } catch {
            throw EngineInfo.Problem.noAnswer("unreadable answer")
        }
    }

    /// The engine's "name=count,name=count", in the order of the list.
    func setText(_ changes: [String: Int]) -> String {
        supplies.compactMap { supply in changes[supply.key].map { "\(supply.key)=\($0)" } }.joined(separator: ",")
    }

    private static func ask(_ mode: String, game: GameFolder, install: EngineInstall, files: [String: String]) throws -> SaveSupplies {
        let process = Process()
        process.executableURL = install.binary
        process.currentDirectoryURL = install.workingDirectory
        process.arguments = ["PATH=" + game.root.path + "/", "SAVE=" + mode]
        // The files go by the environment: the engine finds its arguments by the words in them,
        // and a savegame's path can hold any word.
        var environment = ProcessInfo.processInfo.environment
        for name in ["T4P_SAVE_FILE", "T4P_SAVE_OUT", "T4P_SAVE_SET"] { environment[name] = nil }
        environment.merge(files) { _, new in new }
        process.environment = environment
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            throw EngineInfo.Problem.noAnswer(error.localizedDescription)
        }
        let said = String(decoding: output.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        return try parse(output: said)
    }

    /// Reads a savegame's supplies. Opens no window and changes nothing.
    public static func read(_ save: URL, game: GameFolder, install: EngineInstall) throws -> SaveSupplies {
        try ask("info", game: game, install: install, files: ["T4P_SAVE_FILE": save.path])
    }

    /// Writes a copy of `save` with these counts to `target`, where no file may be, and returns the
    /// copy's supplies as the engine read them back. `save` itself is only read.
    public func edited(_ save: URL, changes: [String: Int], to target: URL, game: GameFolder,
                       install: EngineInstall) throws -> SaveSupplies {
        try Self.ask("edit", game: game, install: install,
                     files: ["T4P_SAVE_FILE": save.path, "T4P_SAVE_OUT": target.path, "T4P_SAVE_SET": setText(changes)])
    }
}

/// The savegame editor's one act: a savegame with other supplies, in a free slot.
public enum SaveEditor {
    public struct Result: Equatable {
        /// The slot the changed copy went into.
        public var slot: Int
        public var supplies: SaveSupplies
    }

    /// Makes a copy of the save of `slot` with these counts and puts it into the lowest free slot of
    /// the folder. The save of `slot` stays as it is; nothing is replaced. The engine writes the copy
    /// into a temporary folder first, so the savegame folder sees a finished file or none.
    public static func apply(_ changes: [String: Int], to supplies: SaveSupplies, slot: Int, in folder: URL,
                             game: GameFolder, install: EngineInstall) throws -> Result {
        guard let save = SaveStore.file(named: SaveStore.saveName(slot), in: folder) else { throw SaveStore.Problem.noSuchSave(slot) }
        guard !SaveStore.freeSlots(in: folder).isEmpty else { throw SaveStore.Problem.noFreeSlot }
        let files = FileManager.default
        let workshop = try files.url(for: .itemReplacementDirectory, in: .userDomainMask, appropriateFor: folder, create: true)
        defer { try? files.removeItem(at: workshop) }   // a folder made a moment ago, and only for this
        let made = workshop.appendingPathComponent("savegame.edited")
        let after = try supplies.edited(save, changes: changes, to: made, game: game, install: install)
        let free = try SaveStore.install(made, asCopyOf: slot, in: folder)
        return Result(slot: free, supplies: after)
    }
}
