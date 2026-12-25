import SwiftUI
import T4PCore

/// The main window: the games on the left, the chosen game and its savegames on the right.
struct MainView: View {
    @EnvironmentObject private var model: AppModel
    @Environment(\.openSettings) private var openSettings

    var body: some View {
        NavigationSplitView {
            GameListView()
                .navigationSplitViewColumnWidth(min: 260, ideal: 330, max: 480)
        } detail: {
            if let game = model.selected {
                GameDetailView(game: game)
            } else {
                ContentUnavailableView(
                    model.selection.count > 1 ? "\(model.selection.count) games selected" : "No game selected",
                    systemImage: "gamecontroller",
                    description: Text(model.games.isEmpty ? "Add your games with the + under the list."
                                                          : "Select a game to see its savegames and what is known about it."))
            }
        }
        .toolbar {
            ToolbarItem(placement: .primaryAction) {
                Button { openSettings() } label: { Label("Settings", systemImage: "gearshape") }
                    .help("Settings")
            }
        }
        // The library window is kept invisible while the start-up picture shows.
        .background(WindowHold())
        .onChange(of: model.settingsRequest) { openSettings() }
        .alert(item: $model.failure) { failure in
            Alert(title: Text(failure.title), message: Text(failure.text),
                  primaryButton: .default(Text("Show Log")) { model.show(log: failure.log) },
                  secondaryButton: .cancel(Text("OK")))
        }
        .alert("Tomb4Ever", isPresented: messageShown) {
            Button("OK") { model.message = nil }
        } message: {
            Text(model.message ?? "")
        }
        .sheet(isPresented: removalShown) { RemovalSheet() }
        .sheet(item: $model.importSession) { _ in ImportSheet() }
        .sheet(item: $model.editing) { _ in EditSheet() }
        .sheet(item: $model.trleSession) { _ in TRLESheet() }
        .sheet(item: $model.documentShown) { DocumentSheet(session: $0) }
        .sheet(item: $model.backupSession) { _ in BackupsSheet() }
        .sheet(item: $model.supplySession) { _ in SupplySheet() }
        .confirmationDialog(trashTitle, isPresented: trashShown, presenting: model.saveTrashPending) { _ in
            Button("Move to Trash", role: .destructive) { model.trashPendingSaves() }
            Button("Cancel", role: .cancel) { model.saveTrashPending = nil }
        } message: { _ in
            Text("You can put them back from the Trash. The other savegames are not touched.")
        }
        .frame(minWidth: 960, minHeight: 460)
    }

    private var removalShown: Binding<Bool> {
        Binding(get: { !model.removalPending.isEmpty }, set: { if !$0 { model.cancelRemoval() } })
    }

    private var trashShown: Binding<Bool> {
        Binding(get: { model.saveTrashPending != nil }, set: { if !$0 { model.saveTrashPending = nil } })
    }

    private var trashTitle: String {
        guard let request = model.saveTrashPending else { return "" }
        let name = model.game(request.game)?.title ?? "this game"
        return request.slots.count == 1
            ? "Move the savegame in slot \(request.slots[0]) of \(name) to the Trash?"
            : "Move \(request.slots.count) savegames of \(name) to the Trash?"
    }

    private var messageShown: Binding<Bool> {
        Binding(get: { model.message != nil && model.importSession == nil }, set: { if !$0 { model.message = nil } })
    }
}

/// Asks before games leave the library, and what may go to the Trash with them. Nothing is
/// ticked at first: without a tick only the library forgets the games.
struct RemovalSheet: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        let scope = model.removalScope
        VStack(alignment: .leading, spacing: 12) {
            Text(title)
                .font(.headline)
            Text(explanation(scope))
                .fixedSize(horizontal: false, vertical: true)
            if let scope, !scope.folders.isEmpty {
                Toggle(isOn: $model.removalTrashesFolders) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text(scope.folders.count == 1 ? "Also move the game's folder to the Trash" : "Also move the \(scope.folders.count) game folders to the Trash")
                        Text(scope.folders.map(\.path).joined(separator: "\n"))
                            .font(.caption)
                            .foregroundStyle(.secondary)
                            .lineLimit(4)
                            .truncationMode(.middle)
                    }
                }
            }
            if let scope, !scope.dataFolders.isEmpty {
                Toggle(isOn: $model.removalTrashesData) {
                    VStack(alignment: .leading, spacing: 2) {
                        Text("Also move the savegames to the Trash")
                        Text((scope.saves == 1 ? "1 savegame" : "\(scope.saves) savegames") + ", with the game's screenshots if it has any")
                            .font(.caption)
                            .foregroundStyle(.secondary)
                    }
                }
            }
            HStack {
                Spacer()
                Button("Cancel", role: .cancel) { model.cancelRemoval() }
                    .keyboardShortcut(.cancelAction)
                Button(model.removalTrashesFolders || model.removalTrashesData ? "Remove and Move to Trash" : "Remove from Library",
                       role: .destructive) { model.removePending() }
                    .keyboardShortcut(.defaultAction)
            }
            .padding(.top, 6)
        }
        .toggleStyle(.checkbox)
        .padding(20)
        .frame(width: 480)
    }

    private var title: String {
        if model.removalPending.count == 1, let id = model.removalPending.first, let game = model.game(id) {
            return "Remove “\(game.title)” from the library?"
        }
        return "Remove \(model.removalPending.count) games from the library?"
    }

    private func explanation(_ scope: RemovalScope?) -> String {
        guard let scope else { return "" }
        let count = model.removalPending.count
        if scope.folders.isEmpty {
            return count == 1 ? "The game was added where it lies, so its folder stays there."
                              : "The games were added where they lie, so their folders stay there."
        }
        if scope.inPlace > 0 {
            return "\(scope.inPlace) of them \(scope.inPlace == 1 ? "was" : "were") added where \(scope.inPlace == 1 ? "it lies" : "they lie"); \(scope.inPlace == 1 ? "that folder stays" : "those folders stay") in any case."
        }
        return "Unless you check a box below, the folders and the savegames stay where they are."
    }
}

/// What was found in a dropped folder or archive, and what adding it will do.
struct ImportSheet: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        if let session = model.importSession {
            VStack(alignment: .leading, spacing: 12) {
                switch session.phase {
                case .reading(let text), .working(let text):
                    HStack(spacing: 10) {
                        ProgressView().controlSize(.small)
                        Text(text)
                    }
                    .frame(maxWidth: .infinity, alignment: .leading)
                    .padding(.vertical, 20)
                    if case .reading = session.phase {
                        HStack {
                            Spacer()
                            Button("Cancel", role: .cancel) { model.cancelImport() }
                                .keyboardShortcut(.cancelAction)
                        }
                    }
                case .choosing:
                    choosing(session)
                case .done:
                    done(session)
                }
            }
            .padding(20)
            .frame(width: 560)
        }
    }

    @ViewBuilder private func choosing(_ session: ImportSession) -> some View {
        let count = session.candidates.filter(\.include).count
        Text(session.existing != nil ? "Make the manifest" : session.candidates.count == 1 ? "Add this game" : "Add \(session.candidates.count) games")
            .font(.headline)
        // A few games stand as they are; a long list scrolls. (A scroll view in a sheet that takes
        // its size from its content gets no height of its own.)
        if session.candidates.count + session.refusals.count <= 2 {
            candidateList(session)
        } else {
            ScrollView {
                candidateList(session)
                    .padding(.trailing, 12)
            }
            .frame(height: 340)
        }

        if session.offersMode {
            Picker(session.candidates.count == 1 ? "Its folder:" : "Their folders:", selection: modeBinding) {
                ForEach(ImportMode.allCases) { Text($0.label).tag($0) }
            }
            .pickerStyle(.radioGroup)
        }
        if session.hasArchive || (session.offersMode && session.mode != .link) {
            HStack(spacing: 6) {
                Text(session.hasArchive && !session.offersMode ? "The archive is unpacked into" : "Games folder:")
                    .foregroundStyle(.secondary)
                Text(model.gamesFolder.path)
                    .lineLimit(1)
                    .truncationMode(.head)
                    .help(model.gamesFolder.path)
                Button("Change…") { model.chooseGamesFolder() }
                    .buttonStyle(.link)
            }
            .font(.callout)
        }
        if let problem = session.dateProblem {
            Label(problem, systemImage: "exclamationmark.triangle").foregroundStyle(.orange)
        }
        HStack {
            Spacer()
            Button("Cancel", role: .cancel) { model.cancelImport() }
                .keyboardShortcut(.cancelAction)
            Button(session.existing != nil ? "Make Manifest" : "Add") { model.confirmImport() }
                .keyboardShortcut(.defaultAction)
                .disabled(count == 0)
        }
    }

    private func candidateList(_ session: ImportSession) -> some View {
        VStack(alignment: .leading, spacing: 10) {
            ForEach(session.inspections.indices, id: \.self) { i in
                ForEach(session.inspections[i].candidates.indices, id: \.self) { j in
                    CandidateRow(candidate: binding(i, j), showsToggle: session.candidates.count > 1,
                                 gamesFolder: model.gamesFolder)
                    Divider()
                }
            }
            ForEach(session.refusals, id: \.self) { refusal in
                Label("Not added: \(refusal)", systemImage: "nosign")
                    .foregroundStyle(.secondary)
                    .font(.callout)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }

    @ViewBuilder private func done(_ session: ImportSession) -> some View {
        let remarks = session.outcomes.filter { !$0.notes.isEmpty }.count + session.refusals.count
        Text(model.notice ?? "Done")
            .font(.headline)
        ScrollView {
            VStack(alignment: .leading, spacing: 10) {
                ForEach(session.outcomes.filter { !$0.notes.isEmpty }) { outcome in
                    VStack(alignment: .leading, spacing: 3) {
                        Label(outcome.title, systemImage: outcome.entry == nil ? "xmark.circle" : "exclamationmark.triangle")
                            .foregroundStyle(outcome.entry == nil ? .red : .orange)
                        ForEach(outcome.notes, id: \.self) { note in
                            Text(note)
                                .font(.callout)
                                .foregroundStyle(.secondary)
                                .fixedSize(horizontal: false, vertical: true)
                                .textSelection(.enabled)
                        }
                    }
                }
                ForEach(session.refusals, id: \.self) { refusal in
                    Label("Not added: \(refusal)", systemImage: "nosign")
                        .foregroundStyle(.secondary)
                        .font(.callout)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
            .frame(maxWidth: .infinity, alignment: .leading)
            .padding(.trailing, 12)
        }
        .frame(height: remarks <= 2 ? 150 : 300)
        HStack {
            Spacer()
            Button("OK") { model.importSession = nil }
                .keyboardShortcut(.defaultAction)
        }
    }

    private func binding(_ i: Int, _ j: Int) -> Binding<ImportCandidate> {
        Binding(get: { model.importSession!.inspections[i].candidates[j] },
                set: { model.importSession?.inspections[i].candidates[j] = $0 })
    }

    private var modeBinding: Binding<ImportMode> {
        Binding(get: { model.importSession?.mode ?? .link }, set: { model.importSession?.mode = $0 })
    }
}

/// One game in the import sheet. A game whose manifest is made gets the form for what the manifest
/// should say about it - nothing in the game's own files tells the author or the date.
struct CandidateRow: View {
    @Binding var candidate: ImportCandidate
    let showsToggle: Bool
    let gamesFolder: URL

    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            HStack(alignment: .firstTextBaseline) {
                if showsToggle {
                    Toggle("", isOn: $candidate.include).labelsHidden().toggleStyle(.checkbox)
                }
                Text(candidate.makesManifest ? candidate.game.displayName : candidate.description.name)
                    .fontWeight(.medium)
                    .lineLimit(1)
                if !candidate.makesManifest, !candidate.description.authors.isEmpty {
                    Text(candidate.description.authors).foregroundStyle(.secondary).lineLimit(1)
                }
                Spacer()
            }
            Text(candidate.game.root.path)
                .font(.caption)
                .foregroundStyle(.tertiary)
                .lineLimit(1)
                .truncationMode(.middle)
            Text(candidate.manifestText)
                .font(.callout)
                .foregroundStyle(isProblem ? .orange : .secondary)
                .fixedSize(horizontal: false, vertical: true)
            if candidate.makesManifest {
                form
            }
            ForEach(remarks, id: \.self) { remark in
                Label(remark, systemImage: "info.circle")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            }
        }
        .opacity(candidate.include ? 1 : 0.45)
    }

    private var isProblem: Bool {
        if case .impossible = candidate.manifest { return true }
        return false
    }

    private var form: some View {
        Grid(alignment: .leadingFirstTextBaseline, horizontalSpacing: 8, verticalSpacing: 6) {
            GridRow {
                Text("Title").gridColumnAlignment(.trailing)
                TextField("The game's name", text: $candidate.description.name)
            }
            GridRow {
                Text("Authors")
                TextField("Who built it (may stay empty)", text: $candidate.description.authors)
            }
            GridRow {
                Text("Released")
                TextField("day/month/year (may stay empty)", text: $candidate.description.releaseDate)
                    .frame(maxWidth: 220)
            }
            if case .generate(let exes) = candidate.manifest, exes.count > 1 {
                GridRow {
                    Text("Engine")
                    Picker("", selection: Binding(get: { candidate.exe ?? exes[0] }, set: { candidate.exe = $0 })) {
                        ForEach(exes, id: \.self) { Text($0).tag($0) }
                    }
                    .labelsHidden()
                    .frame(maxWidth: 220)
                }
            }
        }
        .textFieldStyle(.roundedBorder)
        .padding(.top, 2)
        .disabled(!candidate.include)
    }

    private var remarks: [String] {
        var remarks: [String] = []
        if candidate.inLibrary { remarks.append("This folder is in the library already.") }
        if let other = candidate.sharesSavesWith {
            remarks.append("It keeps its savegames in the same folder as “\(other)” (\(candidate.userDirectory)): the two share their savegames.")
        } else if candidate.existingSaves > 0 {
            remarks.append("\(candidate.existingSaves) \(candidate.existingSaves == 1 ? "savegame" : "savegames") from an earlier time \(candidate.existingSaves == 1 ? "is" : "are") in its savegame folder (\(candidate.userDirectory)) and will be its own again.")
        }
        return remarks
    }
}

/// Changes what the manifest says about the game: its name, its authors, its release date.
struct EditSheet: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        VStack(alignment: .leading, spacing: 12) {
            Text("Game Info")
                .font(.headline)
            Grid(alignment: .leadingFirstTextBaseline, horizontalSpacing: 8, verticalSpacing: 6) {
                GridRow {
                    Text("Title").gridColumnAlignment(.trailing)
                    TextField("The game's name", text: field(\.name))
                }
                GridRow {
                    Text("Authors")
                    TextField("Who built it", text: field(\.authors))
                }
                GridRow {
                    Text("Released")
                    TextField("day/month/year", text: field(\.date))
                        .frame(maxWidth: 220)
                }
            }
            .textFieldStyle(.roundedBorder)
            Text("These three values are written into the game's game_mod_config.json; nothing else in it is changed.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
            if let problem = model.editing?.problem {
                Label(problem, systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.orange)
                    .fixedSize(horizontal: false, vertical: true)
            }
            HStack {
                Spacer()
                Button("Cancel", role: .cancel) { model.editing = nil }
                    .keyboardShortcut(.cancelAction)
                Button("Save") { model.saveEdit() }
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(20)
        .frame(width: 460)
    }

    private func field(_ path: WritableKeyPath<EditSession, String>) -> Binding<String> {
        Binding(get: { model.editing?[keyPath: path] ?? "" }, set: { model.editing?[keyPath: path] = $0 })
    }
}

struct GameListView: View {
    @EnvironmentObject private var model: AppModel
    @FocusState private var searching: Bool

    var body: some View {
        ScrollViewReader { scroller in
            list
                .onChange(of: model.reveal) { _, id in
                    if let id {
                        scroller.scrollTo(id, anchor: .center)
                        model.reveal = nil
                    }
                }
        }
    }

    private var list: some View {
        List(model.visibleGames, selection: $model.selection) { game in
            GameRow(game: game, isRunning: model.runningID == game.id, detail: model.sortDetail(game))
        }
        .contextMenu(forSelectionType: UUID.self) { ids in
            let chosen = ids.compactMap { model.game($0) }
            if chosen.count == 1, let game = chosen.first {
                Button("Play") { model.play(game) }
                    .disabled(!model.canPlay(game))
                Divider()
                Button("Show Game in Finder") { model.showInFinder(game) }
                    .disabled(game.folder == nil)
                Button("Show Savegames in Finder") { model.showSaves(game) }
                    .disabled(model.savesFolder(game) == nil)
                Divider()
            }
            if !chosen.isEmpty {
                if chosen.contains(where: { !$0.entry.completed }) {
                    Button("Mark as Completed") { model.setCompleted(ids, true) }
                }
                if chosen.contains(where: { $0.entry.completed }) {
                    Button("Mark as Not Completed") { model.setCompleted(ids, false) }
                }
                Divider()
                if chosen.count == 1, let game = chosen.first {
                    if game.status == .noManifest {
                        Button("Make Manifest…") { model.beginManifest(for: game) }
                    } else {
                        Button("Edit Info…") { model.beginEdit(game) }
                            .disabled(game.manifest == nil)
                    }
                }
                Button("Remove…") { model.askToRemove(ids) }
            }
        } primaryAction: { ids in
            // Double-click, or Return.
            if ids.count == 1, let id = ids.first, let game = model.game(id) {
                model.play(game)
            }
        }
        .onDeleteCommand { model.askToRemove(model.selection) }
        .dropDestination(for: URL.self) { urls, _ in
            let wanted = urls.filter { model.accepts($0) }
            guard !wanted.isEmpty else { return false }
            model.beginImport(wanted)
            return true
        }
        .overlay {
            if model.games.isEmpty {
                ContentUnavailableView {
                    Label("No games yet", systemImage: "tray")
                } description: {
                    Text("Drop a game's folder or a downloaded archive here, or add one with the +.")
                } actions: {
                    Button("Add Games…") { model.chooseGamesToAdd() }
                }
            } else if model.visibleGames.isEmpty {
                ContentUnavailableView.search(text: model.search)
            }
        }
        // Above the list: the search field, and beside it the order of the list (the
        // order belongs to the list it orders, not to the far corner of the window).
        .safeAreaInset(edge: .top, spacing: 0) {
            HStack(spacing: 6) {
                HStack(spacing: 5) {
                    Image(systemName: "magnifyingglass")
                        .foregroundStyle(.secondary)
                    TextField("Title or author", text: $model.search)
                        .textFieldStyle(.plain)
                        .focused($searching)
                        .onExitCommand { model.search = "" }
                    if !model.search.isEmpty {
                        Button { model.search = "" } label: { Image(systemName: "xmark.circle.fill") }
                            .buttonStyle(.plain)
                            .foregroundStyle(.secondary)
                            .help("Clear")
                    }
                }
                .padding(.horizontal, 7)
                .padding(.vertical, 5)
                .background(.quaternary.opacity(0.7), in: RoundedRectangle(cornerRadius: 7))
                Menu {
                    Picker("Sort by", selection: $model.sort) {
                        ForEach(SortKey.allCases) { Text($0.label).tag($0) }
                    }
                    .pickerStyle(.inline)
                } label: {
                    Image(systemName: "arrow.up.arrow.down")
                        .frame(width: 22, height: 22)
                }
                .menuStyle(.borderlessButton)
                .menuIndicator(.hidden)
                .fixedSize()
                .help("Sort the games: \(model.sort.label)")
            }
            .padding(.horizontal, 10)
            .padding(.top, 4)
            .padding(.bottom, 6)
            // Command-F puts the cursor into the search field.
            .background {
                Button("") { searching = true }
                    .keyboardShortcut("f", modifiers: .command)
                    .opacity(0)
                    .accessibilityHidden(true)
            }
        }
        .safeAreaInset(edge: .bottom, spacing: 0) {
            VStack(alignment: .leading, spacing: 0) {
                Divider()
                if let notice = model.notice {
                    // Three lines at most, the whole text as a tooltip. (With "as many lines as it takes"
                    // a long notice made the whole window's contents taller than the window: they slid
                    // up under the toolbar - log 1281.)
                    Text(notice)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .lineLimit(3)
                        .frame(maxWidth: .infinity, alignment: .leading)
                        .help(notice)
                        .padding(.horizontal, 10)
                        .padding(.top, 6)
                }
                HStack(spacing: 2) {
                    Button { model.chooseGamesToAdd() } label: { Image(systemName: "plus").frame(width: 22, height: 20) }
                        .help("Add games")
                    Button { model.askToRemove(model.selection) } label: { Image(systemName: "minus").frame(width: 22, height: 20) }
                        .disabled(model.selection.isEmpty)
                        .help("Remove the selected games")
                    Spacer()
                    Text(countText)
                        .font(.caption)
                        .foregroundStyle(.secondary)
                }
                .buttonStyle(.borderless)
                .padding(.horizontal, 8)
                .padding(.vertical, 5)
            }
            .background(.bar)
        }
    }

    private var countText: String {
        let all = model.games.count, shown = model.visibleGames.count
        if all == shown { return all == 1 ? "1 game" : "\(all) games" }
        return "\(shown) of \(all) games"
    }
}

struct GameRow: View {
    let game: LibraryGame
    let isRunning: Bool
    /// What the list is sorted by, where the row does not show it otherwise (a rating, a date).
    var detail: String?

    var body: some View {
        HStack(spacing: 8) {
            VStack(alignment: .leading, spacing: 2) {
                Text(game.title)
                    .lineLimit(1)
                Text(game.authors.isEmpty ? " " : game.authors)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer(minLength: 4)
            if let detail {
                Text(detail)
                    .font(.caption)
                    .monospacedDigit()
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
                    .layoutPriority(1)
            }
            StatusMark(game: game, isRunning: isRunning)
        }
        .padding(.vertical, 2)
    }
}

/// The small sign at the end of a row: running, completed, how far the game is, or what keeps it from
/// starting.
struct StatusMark: View {
    let game: LibraryGame
    let isRunning: Bool

    var body: some View {
        if isRunning {
            Image(systemName: "play.circle.fill").foregroundStyle(.tint).help("Running")
        } else {
            switch game.status {
            case .completed:
                Image(systemName: "checkmark.circle.fill").foregroundStyle(.green).help("Completed")
            case .inProgress:
                if let rows = game.levelRows, !rows.isEmpty {
                    ProgressPie(share: rows.share)
                        .help("In progress: \(rows.shortSummary)")
                } else {
                    // The levels are not known (yet): begun, no more can be said.
                    Image(systemName: "circle.lefthalf.filled").foregroundStyle(.secondary).help("In progress")
                }
            case .notStarted:
                Image(systemName: "circle").foregroundStyle(.tertiary).help("Not started")
            case .noManifest:
                Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange)
                    .help("No manifest: the game cannot be started yet")
            case .missing:
                Image(systemName: "questionmark.folder.fill").foregroundStyle(.red).help("The game's folder is missing")
            }
        }
    }
}

/// A circle filled clockwise from the top by the share of a game's levels that lie behind the player.
/// A game that was begun shows a first sliver even with no level finished, and a game not marked as
/// completed never shows a full circle - that is the check mark's.
struct ProgressPie: View {
    let share: Double

    static func shown(_ share: Double) -> Double { min(max(share, 0.06), 0.94) }

    var body: some View {
        Canvas { context, size in
            let side = min(size.width, size.height), inset = 0.9
            let box = CGRect(x: (size.width - side) / 2 + inset, y: (size.height - side) / 2 + inset,
                             width: side - 2 * inset, height: side - 2 * inset)
            let centre = CGPoint(x: box.midX, y: box.midY)
            var slice = Path()
            slice.move(to: centre)
            slice.addArc(center: centre, radius: box.width / 2, startAngle: .degrees(-90),
                         endAngle: .degrees(-90 + 360 * Self.shown(share)), clockwise: false)
            slice.closeSubpath()
            context.fill(slice, with: .color(.green))
            context.stroke(Path(ellipseIn: box), with: .color(.green), lineWidth: 1.3)
        }
        .frame(width: 16, height: 16)
        .accessibilityLabel("In progress, \(Int((share * 100).rounded())) percent")
    }
}

struct GameDetailView: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame

    var body: some View {
        VStack(alignment: .leading, spacing: 0) {
            header
                .padding(20)
            Divider()
            // The savegames as the second column, the info pane to the right of them.
            HSplitView {
                savegames
                    .frame(minWidth: 300, idealWidth: 520, maxWidth: .infinity, maxHeight: .infinity)
                    .layoutPriority(1)
                InfoPane(game: game)
                    .frame(minWidth: 330, idealWidth: 360, maxWidth: 440, maxHeight: .infinity)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .topLeading)
    }

    private var isRunning: Bool { model.runningID == game.id }

    private var header: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack(alignment: .firstTextBaseline) {
                Text(game.title)
                    .font(.title.weight(.semibold))
                    .lineLimit(2)
                Spacer()
                StatusMark(game: game, isRunning: isRunning)
                Text(isRunning ? "Running" : game.status.label)
                    .foregroundStyle(.secondary)
            }
            if !facts.isEmpty {
                Text(facts)
                    .foregroundStyle(.secondary)
            }
            Text(game.entry.path)
                .font(.callout)
                .foregroundStyle(.tertiary)
                .lineLimit(1)
                .truncationMode(.middle)
                .help(game.entry.path)
            if let problem {
                HStack(alignment: .firstTextBaseline) {
                    Label(problem, systemImage: "exclamationmark.triangle")
                        .foregroundStyle(.orange)
                        .fixedSize(horizontal: false, vertical: true)
                    if game.status == .noManifest {
                        Button("Make Manifest…") { model.beginManifest(for: game) }
                    }
                }
            }
            HStack {
                if isRunning {
                    Button("Stop") { model.stop() }
                        .help("Ends the running game without saving")
                } else {
                    Button { model.play(game) } label: { Label("Play", systemImage: "play.fill").padding(.horizontal, 6) }
                        .buttonStyle(.borderedProminent)
                        .disabled(!model.canPlay(game))
                        .help("Starts the game at its title screen")
                    if let newest = model.newestSave(game) {
                        Button("Continue") { model.play(game, fromSlot: newest.slot) }
                            .disabled(!model.canPlay(game))
                            .help("Starts from the newest savegame: slot \(newest.slot), \(newest.name), saved \(newest.modified.formatted(date: .numeric, time: .shortened))")
                    }
                }
                Button("Show in Finder") { model.showInFinder(game) }
                    .disabled(game.folder == nil)
                if let log = model.log(game) {
                    Button("Show Log") { model.show(log: log) }
                }
                if game.manifest != nil {
                    Button("Edit Info…") { model.beginEdit(game) }
                }
                Spacer()
                Toggle("Completed", isOn: Binding(get: { game.entry.completed },
                                                   set: { model.setCompleted([game.id], $0) }))
                    .toggleStyle(.checkbox)
            }
            .padding(.top, 4)
        }
    }

    /// "Titak · 24/12/2011 · TRNG 1.3.0.7 · played 14:08:14"
    private var facts: String {
        var parts: [String] = []
        if !game.authors.isEmpty { parts.append(game.authors) }
        if let date = game.manifest?.releaseDate, !date.isEmpty { parts.append(date) }
        if let trng = game.manifest?.trngVersion { parts.append("TRNG " + trng) }
        if let played = game.played { parts.append("played " + SaveGame.playedText(played)) }
        return parts.joined(separator: "  ·  ")
    }

    private var problem: String? {
        switch game.status {
        case .missing:
            return "The folder is not there. If the game is on another disk, connect it; otherwise remove the game from the library."
        case .noManifest:
            return "This game has no manifest (game_mod_config.json), so the engine cannot start it yet."
        default:
            return model.engine == nil ? "The engine is missing from this copy of the app." : nil
        }
    }

    private var savegames: some View { SavegamesView(game: game) }
}
