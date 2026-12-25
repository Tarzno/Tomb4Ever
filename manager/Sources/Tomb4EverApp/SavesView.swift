import SwiftUI
import T4PCore

/// How wide the column "Saved" has to be: "28.10.2026, 22:58" is short, "10/28/2026, 10:58 AM" is not (log 1342). Measured once,
/// in the date format of this Mac, over the widest month and both halves of the day.
@MainActor enum SavedColumn {
    static let width: CGFloat = {
        let font = NSFont.systemFont(ofSize: NSFont.systemFontSize), calendar = Calendar(identifier: .gregorian)
        let dates = (1...12).flatMap { month in
            [10, 22].compactMap { calendar.date(from: DateComponents(year: 2026, month: month, day: 28, hour: $0, minute: 58)) }
        }
        let widest = dates.map { ($0.formatted(date: .numeric, time: .shortened) as NSString).size(withAttributes: [.font: font]).width }.max() ?? 0
        return max(short, widest.rounded(.up) + 4)
    }()
    /// What it takes beyond the short form: "Level" gives that up, so that the table still fits into the window's first size.
    static var extra: CGFloat { width - short }
    private static let short: CGFloat = 116
}

/// The savegames of the game shown: the table, and what can be done with them. A double-click
/// starts the game from a savegame; the rest is in the bar under the table and in the right-click menu.
struct SavegamesView: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame

    private var chosen: Set<Int> { model.saveSelection.intersection(game.saves.map(\.slot)) }
    private var canChange: Bool { model.canChangeSaves(game) }

    var body: some View {
        Group {
            if game.saves.isEmpty {
                ContentUnavailableView("No savegames yet", systemImage: "square.and.arrow.down",
                                       description: Text("Savegames appear here once the game has been saved. Savegames from Windows or from a backup come in through the ··· menu below."))
            } else {
                table
            }
        }
        .safeAreaInset(edge: .bottom, spacing: 0) { bar }
    }

    private var table: some View {
        Table(game.saves, selection: $model.saveSelection) {
            TableColumn("Slot") { Text("\($0.slot)").monospacedDigit() }
                .width(min: 34, ideal: 40, max: 50)
            TableColumn("Level") { Text($0.name) }
                .width(min: 100, ideal: 180 - SavedColumn.extra)
            TableColumn("Played") { Text(SaveGame.playedText($0.played)).monospacedDigit() }
                .width(min: 64, ideal: 76, max: 110)
            TableColumn("Saved") { Text($0.modified.formatted(date: .numeric, time: .shortened)) }
                .width(min: SavedColumn.width, ideal: SavedColumn.width + 8)
            TableColumn("No.") { Text("\($0.counter)").monospacedDigit() }
                .width(min: 34, ideal: 46, max: 60)
        }
        .contextMenu(forSelectionType: Int.self) { slots in
            if slots.count == 1, let slot = slots.first {
                Button("Play from This Savegame") { model.play(game, fromSlot: slot) }
                    .disabled(!model.canPlay(game))
                Divider()
            }
            if !slots.isEmpty {
                Button(slots.count == 1 ? "Duplicate" : "Duplicate \(slots.count) Savegames") { model.duplicateSaves(game, slots: slots) }
                    .disabled(!canChange)
                if slots.count == 1, let slot = slots.first {
                    Button("Edit Supplies…") { model.beginSupplies(game, slot: slot) }
                        .disabled(!model.canEditSupplies(game))
                }
                Button(slots.count == 1 ? "Export…" : "Export \(slots.count) Savegames…") { model.chooseExportFolder(game, slots: slots) }
                Divider()
                Button(slots.count == 1 ? "Move to Trash…" : "Move \(slots.count) Savegames to Trash…") { model.askToTrashSaves(game, slots: slots) }
                    .disabled(!canChange)
            } else {
                Button("Import Savegames…") { model.chooseSavesToImport(game) }
                    .disabled(!canChange)
                Button("Backups…") { model.beginBackups(game) }
            }
        } primaryAction: { slots in
            if slots.count == 1, let slot = slots.first, model.canPlay(game) { model.play(game, fromSlot: slot) }
        }
        .onDeleteCommand { model.askToTrashSaves(game, slots: chosen) }
    }

    private var countText: String {
        let all = game.saves.count == 1 ? "1 savegame" : "\(game.saves.count) savegames"
        return chosen.isEmpty ? all : "\(chosen.count) of \(all)"
    }

    private var bar: some View {
        HStack(spacing: 6) {
            Text(countText)
                .font(.caption)
                .foregroundStyle(.secondary)
                .lineLimit(1)
            Spacer(minLength: 4)
            Button { if let slot = chosen.first { model.play(game, fromSlot: slot) } } label: { Image(systemName: "play.fill") }
                .disabled(chosen.count != 1 || !model.canPlay(game))
                .help("Play from the selected savegame")
            Button { model.duplicateSaves(game, slots: chosen) } label: { Image(systemName: "plus.square.on.square") }
                .disabled(chosen.isEmpty || !canChange)
                .help("Copy the selected savegames to free slots")
            Button { if let slot = chosen.first { model.beginSupplies(game, slot: slot) } } label: { Image(systemName: "cross.case") }
                .disabled(chosen.count != 1 || !model.canEditSupplies(game))
                .help("Edit the supplies of the selected savegame: medipacks, flares, ammunition. The changed savegame goes into a free slot")
            Button { model.askToTrashSaves(game, slots: chosen) } label: { Image(systemName: "trash") }
                .disabled(chosen.isEmpty || !canChange)
                .help("Move the selected savegames to the Trash")
            Menu {
                Button(chosen.isEmpty ? "Export All Savegames…" : (chosen.count == 1 ? "Export the Selected Savegame…" : "Export \(chosen.count) Savegames…")) {
                    model.chooseExportFolder(game, slots: chosen)
                }
                .disabled(game.saves.isEmpty)
                Button("Import Savegames…") { model.chooseSavesToImport(game) }
                    .disabled(!canChange)
                Divider()
                Button("Backups…") { model.beginBackups(game) }
                Divider()
                Button("Show Savegames in Finder") { model.showSaves(game) }
                    .disabled(model.savesFolder(game) == nil)
            } label: {
                Image(systemName: "ellipsis.circle")
            }
            .menuStyle(.borderlessButton)
            .menuIndicator(.hidden)
            .fixedSize()
            .help("Export, import, backups")
        }
        .buttonStyle(.borderless)
        .padding(.horizontal, 10)
        .padding(.vertical, 5)
        .background(.bar)
    }
}

/// The backups of a game's savegames: on the left the backups, on the right the savegames of the
/// chosen one, each with how it stands to the slot as it is now.
struct BackupsSheet: View {
    @EnvironmentObject private var model: AppModel
    @State private var asking = false

    var body: some View {
        if let session = model.backupSession {
            VStack(alignment: .leading, spacing: 12) {
                Text("Backups of \(session.title)")
                    .font(.headline)
                Text("The savegames are backed up each time the game is started here, unless nothing has changed since the last backup. The newest \(SaveBackups.kept) stay, and every backup you make yourself.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                if session.backups.isEmpty {
                    ContentUnavailableView("No backup yet", systemImage: "clock.arrow.circlepath",
                                           description: Text("The first one is made when the game is next started, or now with Back Up Now."))
                        .frame(height: 260)
                } else {
                    HStack(alignment: .top, spacing: 10) {
                        List(session.backups, selection: chosenBinding) { backup in
                            VStack(alignment: .leading, spacing: 1) {
                                Text(backup.date.formatted(date: .abbreviated, time: .standard))
                                Text(ByteCountFormatter.string(fromByteCount: Int64(backup.size), countStyle: .file) + (backup.kept ? "  ·  kept" : ""))
                                    .font(.caption)
                                    .foregroundStyle(.secondary)
                            }
                            .tag(backup.id)
                        }
                        .frame(width: 215)
                        Table(session.rows, selection: selectionBinding) {
                            TableColumn("Slot") { Text("\($0.save.slot)").monospacedDigit() }
                                .width(min: 30, ideal: 36, max: 44)
                            TableColumn("Level") { Text($0.save.name) }
                                .width(min: 90, ideal: 170)
                            TableColumn("Played") { Text(SaveGame.playedText($0.save.played)).monospacedDigit() }
                                .width(min: 60, ideal: 70, max: 100)
                            TableColumn("Saved") { Text($0.save.modified.formatted(date: .numeric, time: .shortened)) }
                                .width(min: SavedColumn.width, ideal: SavedColumn.width + 4)
                            TableColumn("Now") { row in
                                Text(Self.label(row.standing))
                                    .foregroundStyle(row.standing == .same ? .secondary : .primary)
                            }
                            .width(min: 90, ideal: 116)
                        }
                    }
                    .frame(height: 260)
                }
                if let text = session.problem ?? session.result {
                    Text(text)
                        .font(.callout)
                        .foregroundStyle(session.problem == nil ? Color.secondary : Color.orange)
                        .fixedSize(horizontal: false, vertical: true)
                }
                HStack {
                    Button("Back Up Now") { model.backUpNowInSheet() }
                        .help("Makes a backup of the savegames as they are, and keeps it")
                    Button("Show in Finder") { model.showBackupsInFinder() }
                        .disabled(session.backups.isEmpty)
                    Spacer()
                    Button("Close") { model.closeBackups() }
                        .keyboardShortcut(.cancelAction)
                    Button(restoreLabel(session)) { asking = true }
                        .keyboardShortcut(.defaultAction)
                        .disabled(restorable(session).isEmpty || !canRestore(session))
                        .help(canRestore(session) ? "Puts the selected savegames back into their slots" : "Not while the game is running")
                }
            }
            .padding(20)
            .frame(width: 900)
            .confirmationDialog(question(session), isPresented: $asking) {
                Button("Put Back") { model.restoreSelected() }
                Button("Cancel", role: .cancel) {}
            } message: {
                Text(consequence(session))
            }
        }
    }

    static func label(_ standing: SaveBackups.Standing) -> String {
        switch standing {
        case .same: return "the same"
        case .differs: return "another save"
        case .absent: return "slot is empty"
        }
    }

    private var chosenBinding: Binding<String?> {
        Binding(get: { model.backupSession?.chosen }, set: { if $0 != model.backupSession?.chosen { model.chooseBackup($0) } })
    }

    private var selectionBinding: Binding<Set<Int>> {
        Binding(get: { model.backupSession?.selection ?? [] }, set: { model.backupSession?.selection = $0 })
    }

    private func canRestore(_ session: BackupSession) -> Bool {
        model.game(session.id).map(model.canChangeSaves) ?? false
    }

    /// The selected savegames that a restore would change.
    private func restorable(_ session: BackupSession) -> [BackupSession.Row] {
        session.rows.filter { session.selection.contains($0.id) && $0.standing != .same }
    }

    private func restoreLabel(_ session: BackupSession) -> String {
        let count = restorable(session).count
        return count <= 1 ? "Put Back Selected…" : "Put Back \(count) Savegames…"
    }

    private func question(_ session: BackupSession) -> String {
        let rows = restorable(session)
        return rows.count == 1 ? "Put the savegame of slot \(rows[0].save.slot) back?" : "Put \(rows.count) savegames back into their slots?"
    }

    private func consequence(_ session: BackupSession) -> String {
        let replaced = restorable(session).filter { $0.standing == .differs }.map { "\($0.save.slot)" }
        if replaced.isEmpty { return "The slots are empty now. No other savegame is touched." }
        let slots = (replaced.count == 1 ? "slot " : "slots ") + replaced.joined(separator: ", ")
        return "What is in \(slots) now goes into a backup first and then to the Trash. No other savegame is touched."
    }
}
