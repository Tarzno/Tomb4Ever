import CryptoKit
import Foundation

/// The savegames of a folder as FILES: copying one to another slot, moving one to the Trash, and
/// carrying saves to and from another folder (a game folder on Windows, in the first place).
///
/// A slot is `savegame.N`, and in a TREP game also `trepsave.N` beside it (TREP's own block: the
/// one-shot flags of its scripts, the weather - `game/trep/trepsave.cpp`). The two travel together.
/// On Windows the first lies in the game's folder and the second in its `save` folder.
///
/// Nothing here replaces a file: a copy goes to a number that is free, and what must give way is
/// handed to `trash` (the Trash). None of it is for a game that is running.
public enum SaveStore {
    /// The slots the game's own list shows, 0 to 31 (`MAX_SAVEGAMES`).
    public static let slotCount = 32
    /// The slots the save list of the Windows original shows unless a game brings its own save
    /// screen (TRNG's `SavegamePanel=`): 0 to 14.
    public static let windowsListLength = 15

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case noSuchSave(Int)
        case noFreeSlot
        case notAFolder(String)

        public var description: String {
            switch self {
            case .noSuchSave(let slot): return "There is no savegame in slot \(slot)."
            case .noFreeSlot: return "All \(SaveStore.slotCount) slots are in use."
            case .notAFolder(let path): return "\(path) is not a folder."
            }
        }
    }

    public static func saveName(_ slot: Int) -> String { "savegame.\(slot)" }
    public static func companionName(_ slot: Int) -> String { "trepsave.\(slot)" }

    /// The slot number of a file called `trepsave.<number>`.
    static func companionSlot(ofFileNamed name: String) -> Int? {
        let prefix = "trepsave."
        guard name.lowercased().hasPrefix(prefix) else { return nil }
        let digits = name.dropFirst(prefix.count)
        guard !digits.isEmpty, digits.count <= 4, digits.allSatisfy({ $0.isASCII && $0.isNumber }) else { return nil }
        return Int(digits)
    }

    private static func names(in folder: URL) -> [String] {
        (try? FileManager.default.contentsOfDirectory(atPath: folder.path)) ?? []
    }

    /// The file of a folder with this name, whatever its case (a folder from Windows).
    static func file(named name: String, in folder: URL) -> URL? {
        let wanted = name.lowercased()
        guard let found = names(in: folder).first(where: { $0.lowercased() == wanted }) else { return nil }
        let url = folder.appendingPathComponent(found)
        return GameFolder.isFolder(url) ? nil : url
    }

    /// The slots that are taken: every number a `savegame.N` or a `trepsave.N` carries, readable or
    /// not (a save the game shows as an empty slot is still the player's file).
    public static func usedSlots(in folder: URL, companions: URL? = nil) -> Set<Int> {
        var used = Set(names(in: folder).compactMap { SaveGame.slot(ofFileNamed: $0) ?? companionSlot(ofFileNamed: $0) })
        if let companions { used.formUnion(names(in: companions).compactMap { companionSlot(ofFileNamed: $0) }) }
        return used
    }

    /// The lowest free slot numbers below `limit`.
    public static func freeSlots(in folder: URL, companions: URL? = nil, limit: Int = slotCount) -> [Int] {
        let used = usedSlots(in: folder, companions: companions)
        return (0..<limit).filter { !used.contains($0) }
    }

    /// SHA-256 of a file, or nil when it cannot be read.
    public static func digest(of url: URL) -> String? {
        guard let data = try? Data(contentsOf: url, options: .mappedIfSafe) else { return nil }
        return SHA256.hash(data: data).map { String(format: "%02x", $0) }.joined()
    }

    private static func same(_ a: URL?, _ b: URL?) -> Bool {
        switch (a, b) {
        case (nil, nil): return true
        case let (a?, b?): return digest(of: a) != nil && digest(of: a) == digest(of: b)
        default: return false
        }
    }

    // MARK: one folder

    /// Copies the save of `slot` (and its TREP file) to the lowest free slot and returns that slot.
    /// The copy keeps the date of the save it was made of.
    @discardableResult
    public static func duplicate(slot: Int, in folder: URL) throws -> Int {
        guard let save = file(named: saveName(slot), in: folder) else { throw Problem.noSuchSave(slot) }
        guard let free = freeSlots(in: folder).first else { throw Problem.noFreeSlot }
        let files = FileManager.default
        let target = folder.appendingPathComponent(saveName(free))
        try files.copyItem(at: save, to: target)
        if let companion = file(named: companionName(slot), in: folder) {
            do {
                try files.copyItem(at: companion, to: folder.appendingPathComponent(companionName(free)))
            } catch {
                try? files.removeItem(at: target)   // the copy made a moment ago, nobody's save yet
                throw error
            }
        }
        return free
    }

    /// Puts a savegame file that was made elsewhere (the editor's changed copy of `slot`'s save) into
    /// the lowest free slot and returns that slot. The file is moved there; the TREP file of `slot`
    /// goes with it as a copy. Nothing is replaced.
    @discardableResult
    public static func install(_ made: URL, asCopyOf slot: Int, in folder: URL) throws -> Int {
        guard let free = freeSlots(in: folder).first else { throw Problem.noFreeSlot }
        let files = FileManager.default
        let target = folder.appendingPathComponent(saveName(free))
        try files.moveItem(at: made, to: target)   // fails where a file is: nothing is replaced
        if let companion = file(named: companionName(slot), in: folder) {
            do {
                try files.copyItem(at: companion, to: folder.appendingPathComponent(companionName(free)))
            } catch {
                try? files.removeItem(at: target)   // the file put there a moment ago, nobody's save yet
                throw error
            }
        }
        return free
    }

    /// Moves the saves of these slots (and their TREP files) to the Trash. Returns what could not be moved.
    public static func trash(slots: [Int], in folder: URL,
                             trash: (URL) throws -> Void = { try Trash.move($0) }) -> [String] {
        var problems: [String] = []
        for slot in slots.sorted() {
            for name in [saveName(slot), companionName(slot)] {
                guard let url = file(named: name, in: folder) else { continue }
                do { try trash(url) } catch { problems.append("\(name): \(error.localizedDescription)") }
            }
        }
        return problems
    }

    // MARK: between folders

    /// What became of one save that was to be carried.
    public struct Transfer: Equatable {
        public enum Outcome: Equatable {
            /// Copied, into this slot of the target.
            case copied(Int)
            /// The same save is in the target already, in this slot.
            case alreadyThere(Int)
            /// The target has no free slot left.
            case noRoom
            /// Its level is none of the game's: a save of another game.
            case otherGame
            case failed(String)
        }

        public var slot: Int
        public var name: String
        public var outcome: Outcome

        public init(slot: Int, name: String, outcome: Outcome) {
            self.slot = slot
            self.name = name
            self.outcome = outcome
        }
    }

    /// Where a folder keeps its saves and their TREP files.
    public struct Place: Equatable {
        public var saves: URL
        /// Where `trepsave.N` is looked for, in this order; a new one is written into the first.
        public var companions: [URL]

        /// A savegame folder of this engine: both kinds of file side by side.
        public static func ours(_ folder: URL) -> Place { Place(saves: folder, companions: [folder]) }

        /// A game folder of the Windows original. The stock program keeps `savegame.N` directly in it;
        /// FLEP's patch "Save Folder" and the TREP programs make that `save\savegame.N` (and
        /// `save\trepsave.N`), so a game that has a `save` folder keeps everything in there (log 1330:
        /// eleven of the installed games, each checked in its program or `patches.bin`). `trep`: the
        /// saves have TREP files, so the folder belongs there even when it is not there yet. The
        /// `save` folder itself may be the one that was chosen. TREP files are also looked for beside
        /// the saves of a folder without one (copied from a Mac).
        public static func windows(_ folder: URL, trep: Bool = false) -> Place {
            if folder.lastPathComponent.lowercased() == "save" { return ours(folder) }
            let inner = SaveStore.names(in: folder).first { $0.lowercased() == "save" && GameFolder.isFolder(folder.appendingPathComponent($0)) }
            guard inner != nil || trep else { return ours(folder) }
            let save = folder.appendingPathComponent(inner ?? "save")
            return Place(saves: save, companions: [save, folder])
        }

        func companion(_ slot: Int) -> URL? {
            companions.lazy.compactMap { SaveStore.file(named: SaveStore.companionName(slot), in: $0) }.first
        }

        func used() -> Set<Int> {
            var used = SaveStore.usedSlots(in: saves)
            for folder in companions { used.formUnion(SaveStore.usedSlots(in: folder)) }
            return used
        }
    }

    /// Copies `saves` from one place to another. A save keeps its number when that is free in the
    /// target, and takes the lowest free number below `limit` otherwise; a save the target holds
    /// already (the same bytes, in whatever slot) is not copied again. Nothing in the target changes.
    /// `levelNames`, when given, are the game's: a save of a level that is none of them is left out.
    public static func carry(_ saves: [SaveGame], from source: Place, to target: Place,
                             limit: Int = slotCount, levelNames: [String]? = nil) -> [Transfer] {
        let files = FileManager.default
        var used = target.used()
        // What the target holds, by content.
        var present: [String: Int] = [:]
        for save in SaveGame.list(in: target.saves) {
            if let digest = digest(of: save.url) { present[digest] = present[digest] ?? save.slot }
        }
        var results: [Transfer] = []
        for save in saves.sorted(by: { $0.slot < $1.slot }) {
            func result(_ outcome: Transfer.Outcome) { results.append(Transfer(slot: save.slot, name: save.name, outcome: outcome)) }
            if let levelNames, !levelNames.isEmpty,
               !levelNames.contains(where: { EngineText.sameName($0, save.name) || EngineText.sameName(EngineText.decoded($0), save.name) }) {
                result(.otherGame)
                continue
            }
            guard let digest = digest(of: save.url) else {
                result(.failed("the file cannot be read"))
                continue
            }
            let companion = source.companion(save.slot)
            if let there = present[digest], same(companion, target.companion(there)) {
                result(.alreadyThere(there))
                continue
            }
            let wanted = !used.contains(save.slot) && save.slot < limit ? save.slot : (0..<limit).first { !used.contains($0) }
            guard let slot = wanted else {
                result(.noRoom)
                continue
            }
            let copy = target.saves.appendingPathComponent(saveName(slot))
            do {
                try files.createDirectory(at: target.saves, withIntermediateDirectories: true)
                try files.copyItem(at: save.url, to: copy)
                if let companion, let folder = target.companions.first {
                    do {
                        try files.createDirectory(at: folder, withIntermediateDirectories: true)
                        try files.copyItem(at: companion, to: folder.appendingPathComponent(companionName(slot)))
                    } catch {
                        try? files.removeItem(at: copy)   // the copy made a moment ago
                        throw error
                    }
                }
                used.insert(slot)
                present[digest] = slot
                result(.copied(slot))
            } catch {
                result(.failed(error.localizedDescription))
            }
        }
        return results
    }

    /// The place in a folder of the Windows original where these savegames belong.
    public static func windowsPlace(for saves: [SaveGame], from source: Place, in folder: URL) -> Place {
        .windows(folder, trep: saves.contains { source.companion($0.slot) != nil })
    }

    /// The savegames among what was chosen for an import: the `savegame.N` files of a folder - of its
    /// `save` folder first, where some games keep them on Windows -, or the chosen files that are
    /// savegames themselves. With the place they are read from (one place: the first that holds any).
    public static func found(in chosen: [URL]) -> (saves: [SaveGame], place: Place)? {
        for url in chosen where GameFolder.isFolder(url) {
            let inner = Place.windows(url)
            for place in [inner, Place(saves: url, companions: inner.companions)] {
                let saves = SaveGame.list(in: place.saves)
                if !saves.isEmpty { return (saves, place) }
            }
        }
        let single = chosen.filter { !GameFolder.isFolder($0) }.compactMap { SaveGame.read($0) }
        guard let first = single.first else { return nil }
        let folder = first.url.deletingLastPathComponent()
        var seen = Set<Int>()
        let saves = single.filter { $0.url.deletingLastPathComponent() == folder && seen.insert($0.slot).inserted }
        return (saves.sorted { $0.slot < $1.slot }, .windows(folder))
    }

    /// One sentence per kind of outcome: "Copied 3 savegames (slot 4 as slot 9). 1 was there already."
    public static func summary(of transfers: [Transfer], verb: String) -> String {
        var copied: [String] = [], renumbered: [String] = [], there = 0, noRoom = 0, other = 0, failed: [String] = []
        for transfer in transfers {
            switch transfer.outcome {
            case .copied(let slot):
                copied.append("\(slot)")
                if slot != transfer.slot { renumbered.append("slot \(transfer.slot) as slot \(slot)") }
            case .alreadyThere: there += 1
            case .noRoom: noRoom += 1
            case .otherGame: other += 1
            case .failed(let reason): failed.append("slot \(transfer.slot): \(reason)")
            }
        }
        var parts: [String] = []
        if !copied.isEmpty {
            let extra = renumbered.isEmpty ? "" : " (\(renumbered.joined(separator: ", ")))"
            parts.append("\(verb) \(copied.count) \(copied.count == 1 ? "savegame" : "savegames")\(extra).")
        } else if transfers.isEmpty {
            parts.append("No savegame found.")
        }
        if there > 0 { parts.append("\(there) \(there == 1 ? "was" : "were") there already.") }
        if noRoom > 0 { parts.append("\(noRoom) found no free slot.") }
        if other > 0 { parts.append("\(other) \(other == 1 ? "is" : "are") of a level this game does not have and \(other == 1 ? "was" : "were") left out.") }
        if !failed.isEmpty { parts.append("Not copied: \(failed.joined(separator: "; ")).") }
        return parts.joined(separator: " ")
    }
}
