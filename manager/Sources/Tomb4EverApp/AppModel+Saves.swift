import AppKit
import SwiftUI
import T4PCore

/// The question before savegames go to the Trash.
struct SaveTrashRequest: Identifiable {
    let id = UUID()
    let game: UUID
    let slots: [Int]
}

/// The backups sheet: a game's backups, the one chosen, and the savegames in it.
struct BackupSession: Identifiable {
    struct Row: Identifiable, Equatable {
        var save: SaveGame
        var standing: SaveBackups.Standing
        var id: Int { save.slot }
    }

    let id: UUID          // the game's
    var title: String
    var backups: [SaveBackup] = []
    var chosen: String?
    /// The chosen backup, unpacked into a temporary folder.
    var unpacked: URL?
    var rows: [Row] = []
    var selection: Set<Int> = []
    var problem: String?
    /// What the last action in the sheet did.
    var result: String?
}

extension AppModel {
    // MARK: where

    /// The game's savegame folder, to be written into - nil (with `message` set) when the savegame
    /// folder of the settings is not there. The folder itself may not exist before the first run.
    func savesFolderToChange(_ game: LibraryGame) -> URL? {
        guard let directory = game.manifest?.userDirectory, !directory.isEmpty else { return nil }
        if let problem = root.gameDataProblem {
            message = problem + "\n\nThe folder is set in Settings > Folders."
            return nil
        }
        return root.savesFolder(userDirectory: directory)
    }

    /// Savegames are not copied, moved or put back while their game runs: the game writes there.
    func canChangeSaves(_ game: LibraryGame) -> Bool {
        game.manifest != nil && runningID != game.id
    }

    func newestSave(_ game: LibraryGame) -> SaveGame? {
        game.saves.max { $0.modified == $1.modified ? $0.counter < $1.counter : $0.modified < $1.modified }
    }

    private func slotsText(_ slots: [Int]) -> String {
        let sorted = slots.sorted()
        return (sorted.count == 1 ? "slot " : "slots ") + sorted.map(String.init).joined(separator: ", ")
    }

    // MARK: one folder

    func duplicateSaves(_ game: LibraryGame, slots: Set<Int>) {
        guard canChangeSaves(game), let folder = savesFolderToChange(game) else { return }
        var made: [Int] = [], problem: String?
        for slot in slots.sorted() {
            do { made.append(try SaveStore.duplicate(slot: slot, in: folder)) } catch {
                problem = String(describing: error)
                break
            }
        }
        refresh()
        if !made.isEmpty { saveSelection = Set(made) }
        var parts: [String] = []
        if made.count == 1, let slot = slots.sorted().first { parts.append("Slot \(slot) was copied to slot \(made[0]).") }
        else if !made.isEmpty { parts.append("Copied \(made.count) savegames to \(slotsText(made)).") }
        if let problem { parts.append(problem) }
        notice = parts.joined(separator: " ")
    }

    func askToTrashSaves(_ game: LibraryGame, slots: Set<Int>) {
        guard canChangeSaves(game), !slots.isEmpty else { return }
        saveTrashPending = SaveTrashRequest(game: game.id, slots: slots.sorted())
    }

    func trashPendingSaves() {
        guard let request = saveTrashPending else { return }
        saveTrashPending = nil
        guard let game = game(request.game) else { return }
        trashSaves(game, slots: request.slots)
    }

    func trashSaves(_ game: LibraryGame, slots: [Int]) {
        guard canChangeSaves(game), let folder = savesFolderToChange(game) else { return }
        let before = Set(game.saves.map(\.slot)).intersection(slots)
        let problems = SaveStore.trash(slots: slots, in: folder)
        refresh()
        let moved = before.subtracting(self.game(game.id)?.saves.map(\.slot) ?? []).count
        var text = moved == 1 ? "1 savegame was moved to the Trash." : "\(moved) savegames were moved to the Trash."
        if !problems.isEmpty { text += " Not moved: " + problems.joined(separator: "; ") }
        notice = text
    }

    // MARK: another folder

    func chooseExportFolder(_ game: LibraryGame, slots: Set<Int>) {
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = false
        panel.canCreateDirectories = true
        panel.prompt = "Export"
        let what = slots.isEmpty ? "all savegames" : (slots.count == 1 ? "the selected savegame" : "the \(slots.count) selected savegames")
        panel.message = "Choose where \(what) of \(game.title) go: the game's folder on the Windows side (the one with its tomb4.exe), or any folder. If it has a \"save\" folder, they go in there. Nothing is replaced."
        if panel.runModal() == .OK, let folder = panel.url {
            exportSaves(game, slots: slots, to: folder)
        }
    }

    /// Copies the savegames of these slots (all, when none is named) into a folder laid out as the
    /// Windows original lays out a game's folder.
    @discardableResult
    func exportSaves(_ game: LibraryGame, slots: Set<Int>, to folder: URL) -> [SaveStore.Transfer] {
        guard let directory = game.manifest?.userDirectory else { return [] }
        guard GameFolder.isFolder(folder) else {
            message = "\(folder.path) is not a folder."
            return []
        }
        let source = root.savesFolder(userDirectory: directory)
        let saves = game.saves.filter { slots.isEmpty || slots.contains($0.slot) }
        let place = SaveStore.windowsPlace(for: saves, from: .ours(source), in: folder)
        let results = SaveStore.carry(saves, from: .ours(source), to: place, limit: 100)
        var text = SaveStore.summary(of: results, verb: "Exported") + " Folder: \(place.saves.path)"
        let high = results.compactMap { result -> Int? in
            if case .copied(let slot) = result.outcome, slot >= SaveStore.windowsListLength { return slot }
            return nil
        }
        if !high.isEmpty {
            text += "\n\nThe save list of the Windows original has \(SaveStore.windowsListLength) slots, 0 to \(SaveStore.windowsListLength - 1), unless the game brings its own save screen: there it may not show \(slotsText(high)). Rename such a file to a lower number that is free."
        }
        if results.contains(where: { if case .copied = $0.outcome { return true } else { return false } }) {
            text += "\n\nOn Windows, use the same game folder the savegames were made with: the README's part \"Saves and the Windows original\" says what crosses."
        }
        notice = SaveStore.summary(of: results, verb: "Exported")
        message = text
        return results
    }

    func chooseSavesToImport(_ game: LibraryGame) {
        guard canChangeSaves(game) else { return }
        let panel = NSOpenPanel()
        panel.canChooseDirectories = true
        panel.canChooseFiles = true
        panel.allowsMultipleSelection = true
        panel.prompt = "Import"
        panel.message = "Choose the folder that holds the savegames (a game's folder on Windows, a backup), or the savegame files themselves. They are copied into free slots of \(game.title); nothing is replaced."
        if let folder = game.folder?.root { panel.directoryURL = folder }
        if panel.runModal() == .OK {
            importSaves(game, from: panel.urls)
        }
    }

    /// Copies the savegames found in what was chosen into free slots of the game.
    @discardableResult
    func importSaves(_ game: LibraryGame, from chosen: [URL]) -> [SaveStore.Transfer] {
        guard canChangeSaves(game), let folder = savesFolderToChange(game) else { return [] }
        guard let found = SaveStore.found(in: chosen) else {
            message = "No savegame (a file called savegame.0, savegame.1, …) was found in what you chose."
            return []
        }
        // Its own saves as they are go into a backup first, as before a start.
        _ = backUpBeforeStart(game)
        let levels = info[game.id]?.levels?.map(\.name)
        let results = SaveStore.carry(found.saves, from: found.place, to: .ours(folder), levelNames: levels)
        refresh()
        let arrived = results.compactMap { result -> Int? in
            if case .copied(let slot) = result.outcome { return slot }
            return nil
        }
        if !arrived.isEmpty { saveSelection = Set(arrived) }
        let text = SaveStore.summary(of: results, verb: "Imported")
        notice = text
        if results.contains(where: { if case .copied = $0.outcome { return false } else { return true } }) { message = text }
        return results
    }

    // MARK: backups

    private func backupsFolder(_ game: LibraryGame) -> URL? {
        guard let directory = game.manifest?.userDirectory, !directory.isEmpty, !directory.contains("/"),
              directory != ".", directory != ".." else { return nil }
        return SaveBackups.folder(root: root, userDirectory: directory)
    }

    /// Before a game starts: its savegames into a backup, unless the newest one holds them already.
    /// Returns what went wrong, for the status line - a start does not wait on a backup.
    func backUpBeforeStart(_ game: LibraryGame) -> String? {
        guard let directory = game.manifest?.userDirectory, let folder = backupsFolder(game), root.gameDataProblem == nil else { return nil }
        do {
            try SaveBackups.make(of: root.savesFolder(userDirectory: directory), in: folder)
            return nil
        } catch {
            return "Its savegames could not be backed up first: \(String(describing: error))"
        }
    }

    /// A backup the player asked for: kept until they remove it themselves.
    @discardableResult
    func backUpNow(_ game: LibraryGame) -> String {
        guard let directory = game.manifest?.userDirectory, let folder = backupsFolder(game) else { return "This game has no savegame folder." }
        if let problem = root.gameDataProblem { return problem }
        do {
            switch try SaveBackups.make(of: root.savesFolder(userDirectory: directory), in: folder, kept: true) {
            case .made(let backup): return "Backup made: \(backup.url.lastPathComponent). It is kept until you remove it."
            case .unchanged(let backup): return "These savegames are in a kept backup already (\(backup.date.formatted(date: .numeric, time: .shortened)))."
            case .nothing: return "There is no savegame to back up."
            }
        } catch {
            return String(describing: error)
        }
    }

    func beginBackups(_ game: LibraryGame) {
        guard let folder = backupsFolder(game) else { return }
        closeBackups()
        var session = BackupSession(id: game.id, title: game.title)
        session.backups = SaveBackups.list(in: folder)
        backupSession = session
        if let first = session.backups.first { chooseBackup(first.id) }
    }

    func closeBackups() {
        if let unpacked = backupSession?.unpacked { SaveBackups.discard(unpacked: unpacked) }
        backupSession = nil
    }

    /// Unpacks the backup and compares its savegames with the slots as they are.
    func chooseBackup(_ id: String?) {
        guard var session = backupSession, let game = game(session.id), let directory = game.manifest?.userDirectory else { return }
        if let unpacked = session.unpacked { SaveBackups.discard(unpacked: unpacked) }
        session.unpacked = nil
        session.rows = []
        session.selection = []
        session.problem = nil
        session.chosen = id
        if let backup = session.backups.first(where: { $0.id == id }) {
            do {
                let unpacked = try SaveBackups.unpack(backup)
                let saves = root.savesFolder(userDirectory: directory)
                session.unpacked = unpacked
                let codePage = game.folder.map { levelCache.codePage(of: $0) } ?? 1252
                session.rows = SaveGame.list(in: unpacked, codePage: codePage).map {
                    BackupSession.Row(save: $0, standing: SaveBackups.standing(slot: $0.slot, unpacked: unpacked, saves: saves))
                }
                // What a restore is for: the savegames that are gone or were saved over.
                session.selection = Set(session.rows.filter { $0.standing != .same }.map(\.id))
            } catch {
                session.problem = String(describing: error)
            }
        }
        backupSession = session
    }

    func backUpNowInSheet() {
        guard let session = backupSession, let game = game(session.id), let folder = backupsFolder(game) else { return }
        let result = backUpNow(game)
        backupSession?.backups = SaveBackups.list(in: folder)
        backupSession?.result = result
        if backupSession?.chosen == nil || backupSession?.backups.contains(where: { $0.id == session.chosen }) == false {
            chooseBackup(backupSession?.backups.first?.id)
            backupSession?.result = result
        }
    }

    func showBackupsInFinder() {
        guard let session = backupSession, let game = game(session.id), let folder = backupsFolder(game) else { return }
        if let chosen = session.backups.first(where: { $0.id == session.chosen }) {
            NSWorkspace.shared.activateFileViewerSelecting([chosen.url])
        } else if GameFolder.isFolder(folder) {
            NSWorkspace.shared.open(folder)
        }
    }

    /// Puts the selected savegames of the chosen backup back into their slots. What is in those
    /// slots now goes into a backup first and then to the Trash; no other slot is touched.
    @discardableResult
    func restoreSelected() -> [SaveStore.Transfer] {
        guard let session = backupSession, let unpacked = session.unpacked, let game = game(session.id),
              canChangeSaves(game), let saves = savesFolderToChange(game), let folder = backupsFolder(game) else { return [] }
        let slots = session.selection.sorted()
        guard !slots.isEmpty else { return [] }
        if let problem = backUpBeforeStart(game) {
            backupSession?.problem = problem + " Nothing was put back."
            return []
        }
        let results = SaveBackups.restore(slots: slots, from: unpacked, to: saves)
        refresh()
        let text = SaveStore.summary(of: results, verb: "Put back")
        notice = text
        backupSession?.backups = SaveBackups.list(in: folder)
        chooseBackup(session.chosen)
        backupSession?.result = text
        return results
    }

    // MARK: the command line

    private func report(_ what: String, _ results: [SaveStore.Transfer]) {
        for result in results {
            print("MANAGER_SAVE: \(what) | slot \(result.slot) | \(result.name) | \(result.outcome)")
        }
    }

    func runSaveOptions() {
        guard let game = selected else { return }
        if !options.saveSelect.isEmpty { saveSelection = Set(options.saveSelect).intersection(game.saves.map(\.slot)) }
        if let slot = options.saveDuplicate {
            duplicateSaves(game, slots: [slot])
            print("MANAGER_SAVE: duplicate | \(notice ?? "")")
        }
        if !options.saveTrash.isEmpty {
            trashSaves(game, slots: options.saveTrash)
            print("MANAGER_SAVE: trash | \(notice ?? "")")
        }
        if !options.saveTrashShow.isEmpty { askToTrashSaves(game, slots: Set(options.saveTrashShow)) }
        if let path = options.saveExport, let game = selected {
            report("export", exportSaves(game, slots: saveSelection, to: URL(fileURLWithPath: path)))
            print("MANAGER_SAVE: export | \((message ?? "").replacingOccurrences(of: "\n", with: " ¶ "))")
            message = nil
        }
        if let path = options.saveImport, let game = selected {
            // The game's level names (asked of the engine when it was selected) tell whose saves these are.
            let wait = info[game.id]?.levels == nil ? 1.5 : 0
            DispatchQueue.main.asyncAfter(deadline: .now() + wait) {
                guard let game = self.selected else { return }
                self.report("import", self.importSaves(game, from: [URL(fileURLWithPath: path)]))
                print("MANAGER_SAVE: import | \((self.message ?? self.notice ?? "").replacingOccurrences(of: "\n", with: " ¶ "))")
                self.message = nil
            }
        }
        if options.backupNow, let game = selected { print("MANAGER_BACKUP: now | \(backUpNow(game))") }
        if options.backupsShow, let game = selected {
            beginBackups(game)
            if let number = options.backupChoose, let session = backupSession, session.backups.indices.contains(number - 1) {
                chooseBackup(session.backups[number - 1].id)
            }
            for backup in backupSession?.backups ?? [] {
                print("MANAGER_BACKUP: \(backup.id) | \(backup.kept ? "kept" : "automatic") | \(backup.size) bytes\(backup.id == backupSession?.chosen ? " | chosen" : "")")
            }
            for row in backupSession?.rows ?? [] {
                print("MANAGER_BACKUP: slot \(row.save.slot) | \(row.save.name) | \(row.standing)\(backupSession?.selection.contains(row.id) == true ? " | selected" : "")")
            }
            if let problem = backupSession?.problem { print("MANAGER_BACKUP: problem | \(problem)") }
            if let wanted = options.backupRestore {
                switch wanted {
                case "all": backupSession?.selection = Set(backupSession?.rows.map(\.id) ?? [])
                case "differing": break
                default: backupSession?.selection = Set(LaunchOptions.slots(wanted))
                }
                report("restore", restoreSelected())
                print("MANAGER_BACKUP: restore | \(backupSession?.result ?? backupSession?.problem ?? "")")
            }
        }
    }
}
