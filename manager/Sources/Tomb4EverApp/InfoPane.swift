import AppKit
import SwiftUI
import T4PCore

enum InfoTab: String, CaseIterable, Identifiable {
    case progress, hints, about, pictures, notes

    var id: String { rawValue }

    var label: String {
        switch self {
        case .progress: return "Progress"
        case .hints: return "Hints"
        case .about: return "About"
        case .pictures: return "Pictures"
        case .notes: return "Notes"
        }
    }
}

/// The right-hand side of a game: how far the player is, what trle.net and the game's own papers
/// say about it, and what this port's guide notes.
struct InfoPane: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame

    private var info: GameInfo? { model.info[game.id] }
    private var tabs: [InfoTab] { (info?.notes.isEmpty ?? true) ? [.progress, .hints, .about, .pictures] : InfoTab.allCases }
    private var tab: InfoTab { tabs.contains(model.infoTab) ? model.infoTab : .progress }

    var body: some View {
        VStack(spacing: 0) {
            Picker("", selection: Binding(get: { tab }, set: { model.infoTab = $0 })) {
                ForEach(tabs) { Text($0.label).tag($0) }
            }
            .pickerStyle(.segmented)
            .labelsHidden()
            .padding(.horizontal, 12)
            .padding(.vertical, 8)
            Divider()
            ScrollView {
                VStack(alignment: .leading, spacing: 14) {
                    switch tab {
                    case .progress: ProgressSection(game: game, info: info)
                    case .hints: HintsSection(game: game)
                    case .about: AboutSection(game: game, info: info)
                    case .pictures: PicturesSection(game: game)
                    case .notes: NotesSection(notes: info?.notes ?? [])
                    }
                }
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(14)
            }
        }
        .task(id: game.id) { model.loadInfo(game) }
    }
}

/// "2 h 13 min", "13 min", "under a minute".
func durationText(_ seconds: Int) -> String {
    let minutes = seconds / 60
    if minutes < 1 { return "under a minute" }
    if minutes < 60 { return "\(minutes) min" }
    return "\(minutes / 60) h \(String(format: "%02d", minutes % 60)) min"
}

private struct SectionTitle: View {
    let text: String

    var body: some View {
        Text(text)
            .font(.subheadline.weight(.semibold))
            .foregroundStyle(.secondary)
            .textCase(.uppercase)
    }
}

struct ProgressSection: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let info: GameInfo?

    var body: some View {
        let rows = model.levelRows(game)
        VStack(alignment: .leading, spacing: 6) {
            HStack(spacing: 6) {
                if game.entry.completed {
                    Image(systemName: "checkmark.circle.fill").foregroundStyle(.green)
                    Text(completedText).fontWeight(.medium)
                } else {
                    if game.status == .inProgress, let rows, !rows.isEmpty {
                        ProgressPie(share: rows.share)
                    } else {
                        Image(systemName: game.status == .notStarted ? "circle" : "circle.lefthalf.filled").foregroundStyle(.secondary)
                    }
                    Text(game.status == .notStarted ? "Not started" : "Not completed yet").fontWeight(.medium)
                }
            }
            if let rows { Text(rows.summary) }
            ForEach(facts, id: \.self) { Text($0).foregroundStyle(.secondary).font(.callout) }
        }

        VStack(alignment: .leading, spacing: 6) {
            SectionTitle(text: "Levels")
            if let rows {
                if rows.isEmpty {
                    Text("The game's script names no level.").foregroundStyle(.secondary)
                }
                ForEach(rows) { LevelRowView(row: $0) }
                if let began = game.progress.began, rows.contains(where: \.showsPartOfTheTime) {
                    Text("“over”: you had played the level before the game began to note your progress, on \(began.formatted(date: .abbreviated, time: .omitted)). The time before that is not known.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.top, 4)
                }
                if rows.contains(where: { $0.state == .guessed }) {
                    Text("A gray check is an estimate: you have been in a level that comes later in the game's list.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                        .padding(.top, 4)
                }
                if rows.contains(where: { !$0.present }) {
                    Label("A level with a warning sign has no level file in the game's folder: it cannot be played.", systemImage: "exclamationmark.triangle")
                        .font(.caption)
                        .foregroundStyle(.orange)
                        .fixedSize(horizontal: false, vertical: true)
                }
            } else if let problem = info?.levelsProblem {
                Label(problem, systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.orange)
                    .fixedSize(horizontal: false, vertical: true)
            } else if game.status == .noManifest || game.status == .missing {
                Text("The levels are known once the game can be started.").foregroundStyle(.secondary)
            } else if model.engine == nil {
                Text("The engine is missing from this copy of the app.").foregroundStyle(.secondary)
            } else {
                ProgressView().controlSize(.small)
            }
        }
    }

    private var completedText: String {
        if let ended = game.progress.gameEnded(lastLevel: game.progress.lastLevel) {
            return "Completed on \(ended.formatted(date: .abbreviated, time: .omitted))"
        }
        return "Completed"
    }

    private var facts: [String] {
        var facts: [String] = []
        if let last = game.lastActivity {
            facts.append("Last played \(last.formatted(date: .abbreviated, time: .shortened))")
        }
        if let played = game.played {
            facts.append("Longest savegame: \(SaveGame.playedText(played)) of play")
        }
        if game.progress.sessions > 0 {
            let times = game.progress.sessions == 1 ? "Started once" : "Started \(game.progress.sessions) times"
            facts.append("\(times), open for \(durationText(game.progress.seconds))")
        }
        return facts
    }
}

private extension LevelRow {
    /// Its time is shown, and is not all of it.
    var showsPartOfTheTime: Bool { playedBefore && seconds >= 60 }
}

struct LevelRowView: View {
    let row: LevelRow

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 7) {
            mark.frame(width: 16)
            Text(row.name.isEmpty ? "Level \(row.index)" : row.name)
                .lineLimit(2)
            Spacer(minLength: 6)
            if row.seconds >= 60 {
                Text((row.showsPartOfTheTime ? "over " : "") + durationText(row.seconds))
                    .foregroundStyle(.secondary).font(.callout).monospacedDigit()
            }
            if row.saves > 0 {
                Label("\(row.saves)", systemImage: "square.and.arrow.down")
                    .labelStyle(.titleAndIcon)
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .help(row.saves == 1 ? "1 savegame in this level" : "\(row.saves) savegames in this level")
            }
        }
    }

    @ViewBuilder private var mark: some View {
        if !row.present {
            Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.orange).help("Its level file is missing")
        } else {
            switch row.state {
            case .completed:
                Image(systemName: "checkmark.circle.fill").foregroundStyle(.green).help("Finished")
            case .passed:
                Image(systemName: "checkmark.circle.fill").foregroundStyle(.green).help("Behind you, by the way the game takes")
            case .guessed:
                Image(systemName: "checkmark.circle").foregroundStyle(.secondary).help("Behind you, by the order of the game's list")
            case .reached:
                Image(systemName: "circle.lefthalf.filled").foregroundStyle(.secondary).help("Begun")
            case .notReached:
                Image(systemName: "circle").foregroundStyle(.tertiary).help("Not reached yet")
            }
        }
    }
}

struct AboutSection: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let info: GameInfo?

    var body: some View {
        VStack(alignment: .leading, spacing: 8) {
            SectionTitle(text: "trle.net")
            if let level = game.entry.trle {
                linked(level)
            } else {
                Text("Not linked to its page on trle.net yet.")
                    .foregroundStyle(.secondary)
                Button("Find on trle.net…") { model.beginTRLE(game) }
            }
        }

        VStack(alignment: .leading, spacing: 6) {
            SectionTitle(text: "Readme and documents")
            if let documents = info?.documents, !documents.isEmpty {
                ForEach(documents) { document in
                    Button { model.open(document) } label: {
                        Label(document.name, systemImage: document.kind == .other ? "doc.richtext" : "doc.text")
                            .lineLimit(1)
                            .truncationMode(.middle)
                    }
                    .buttonStyle(.link)
                    .help(document.kind == .other ? "Opens in the Mac's own program for it" : "Opens here")
                }
            } else {
                Text(info == nil ? "Looking…" : "The game's folder holds no readme.").foregroundStyle(.secondary)
            }
        }

        VStack(alignment: .leading, spacing: 8) {
            SectionTitle(text: "On this engine")
            if let info {
                Label(info.tuned ? "Tried and tuned on this engine" : "Not tried on this engine yet",
                      systemImage: info.tuned ? "checkmark.seal" : "questionmark.circle")
                    .foregroundStyle(info.tuned ? .primary : .secondary)
                if let log = info.log {
                    if log.unimplemented == 0 {
                        Text("Its last run named nothing the engine lacks.").foregroundStyle(.secondary)
                    } else {
                        DisclosureGroup("Its last run named \(log.unimplemented == 1 ? "1 thing" : "\(log.unimplemented) things") the engine lacks") {
                            VStack(alignment: .leading, spacing: 3) {
                                ForEach(log.examples, id: \.self) { line in
                                    Text(line)
                                        .font(.caption.monospaced())
                                        .foregroundStyle(.secondary)
                                        .textSelection(.enabled)
                                        .fixedSize(horizontal: false, vertical: true)
                                }
                            }
                            .frame(maxWidth: .infinity, alignment: .leading)
                        }
                    }
                }
            }
            if game.manifest != nil {
                Picker("Narration font:", selection: Binding(get: { model.narrationFont(game) },
                                                              set: { model.setNarrationFont(game, $0) })) {
                    Text("As in Settings").tag(0)
                    Text("Automatic").tag(1)
                    Text("The game's own font").tag(2)
                    Text("Smooth TrueType").tag(3)
                }
                .id(model.narrationChanged)
                .frame(maxWidth: 300)
                .help("The font of narration, subtitles and notes in this game only")
            }
            Button("Save Problem Report…") { model.saveReport(game) }
                .disabled(game.folder == nil)
                .help("Packs the logs of the last two runs, the manifest and a list of the game's files into one file. Nothing is sent anywhere.")
        }
    }

    @ViewBuilder private func linked(_ level: TRLELevel) -> some View {
        HStack(alignment: .top, spacing: 10) {
            if let cover = model.cover(game) {
                Image(nsImage: cover)
                    .resizable()
                    .aspectRatio(contentMode: .fit)
                    .frame(width: 120)
                    .clipShape(RoundedRectangle(cornerRadius: 4))
            }
            VStack(alignment: .leading, spacing: 3) {
                Link(level.title, destination: level.page)
                    .fontWeight(.medium)
                    .multilineTextAlignment(.leading)
                if !level.authors.isEmpty {
                    Text(level.authors.joined(separator: ", ")).foregroundStyle(.secondary)
                }
                if let rating = level.rating {
                    Text("Rating \(String(format: "%.2f", rating))" + (level.reviews.map { " · \($0) reviews" } ?? ""))
                }
                let kind = [level.difficulty, level.duration, level.levelClass].filter { !$0.isEmpty }
                if !kind.isEmpty {
                    Text(kind.joined(separator: " · ")).foregroundStyle(.secondary)
                        .help("Difficulty · duration · class, as trle.net lists them")
                }
                if !level.released.isEmpty {
                    Text("Released \(level.released)").foregroundStyle(.secondary).font(.callout)
                }
            }
        }
        HStack {
            Link("Reviews", destination: level.reviewsPage)
                .testTarget("Reviews")
            Link("Walkthrough", destination: level.walkthrough)
                .testTarget("Walkthrough")
                .help("Opens the walkthrough in your browser - it tells everything")
            Spacer()
            Menu {
                Button("Read Again from trle.net") { model.updateTRLE(game) }
                Button("Link to Another Page…") { model.beginTRLE(game) }
                Button("Remove the Link") { model.unlinkTRLE(game) }
            } label: {
                Image(systemName: "ellipsis.circle")
            }
            .menuStyle(.borderlessButton)
            .fixedSize()
            .disabled(model.trleBusy.contains(game.id))
        }
        .font(.callout)
    }
}

struct NotesSection: View {
    let notes: [GameNotes.Note]

    var body: some View {
        Text("From the app's Help, “Notes on tested games”; the section numbers are the Help's.")
            .font(.caption)
            .foregroundStyle(.secondary)
        ForEach(notes, id: \.heading) { note in
            VStack(alignment: .leading, spacing: 7) {
                SectionTitle(text: note.heading)
                ForEach(Array(GameNotes.paragraphs(of: note.text).enumerated()), id: \.offset) { _, paragraph in
                    HStack(alignment: .firstTextBaseline, spacing: 6) {
                        if paragraph.bullet { Text("•").foregroundStyle(.secondary) }
                        Text(paragraph.text)
                            .fixedSize(horizontal: false, vertical: true)
                            .textSelection(.enabled)
                    }
                }
            }
        }
    }
}

/// Finds the game on trle.net: the site's answers, best match first, for the player to confirm.
struct TRLESheet: View {
    @EnvironmentObject private var model: AppModel

    var body: some View {
        if let session = model.trleSession {
            VStack(alignment: .leading, spacing: 12) {
                Text("Find “\(session.gameTitle)” on trle.net")
                    .font(.headline)
                    .lineLimit(2)
                HStack {
                    TextField("A title, a level number or the address of the level's page", text: field(\.query))
                        .textFieldStyle(.roundedBorder)
                        .onSubmit { model.searchTRLE() }
                    Button("Search") { model.searchTRLE() }
                        .disabled(session.busy || session.query.trimmingCharacters(in: .whitespaces).isEmpty)
                }
                ScrollView {
                    VStack(alignment: .leading, spacing: 0) {
                        ForEach(session.results) { level in
                            TRLEResultRow(level: level, chosen: session.chosen == level.id)
                                .contentShape(Rectangle())
                                .onTapGesture { model.trleSession?.chosen = level.id }
                            Divider()
                        }
                    }
                }
                .frame(height: 230)
                .overlay {
                    if session.busy {
                        ProgressView()
                    } else if session.results.isEmpty, session.problem == nil {
                        Text("No answer yet.").foregroundStyle(.secondary)
                    }
                }
                .background(RoundedRectangle(cornerRadius: 6).fill(.background.secondary))
                if let problem = session.problem {
                    Label(problem, systemImage: "exclamationmark.triangle")
                        .foregroundStyle(.orange)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if let fills = session.fills {
                    Toggle("Also fill in \(fills) in the game's info (empty now)", isOn: Binding(
                        get: { model.trleSession?.fill ?? false }, set: { model.trleSession?.fill = $0 }))
                        .toggleStyle(.checkbox)
                }
                Text("trle.net is asked for the game's title, for what you type into the field and for the chosen level's page. Nothing else is sent.")
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack {
                    Spacer()
                    Button("Cancel", role: .cancel) { model.trleSession = nil }
                        .keyboardShortcut(.cancelAction)
                    Button("Link") { model.linkTRLE() }
                        .keyboardShortcut(.defaultAction)
                        .disabled(session.busy || session.chosen == nil)
                }
            }
            .padding(20)
            .frame(width: 600)
        }
    }

    private func field(_ path: WritableKeyPath<TRLESession, String>) -> Binding<String> {
        Binding(get: { model.trleSession?[keyPath: path] ?? "" }, set: { model.trleSession?[keyPath: path] = $0 })
    }
}

struct TRLEResultRow: View {
    let level: TRLELevel
    let chosen: Bool

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 8) {
            Image(systemName: chosen ? "largecircle.fill.circle" : "circle")
                .foregroundStyle(chosen ? AnyShapeStyle(.tint) : AnyShapeStyle(.secondary))
            VStack(alignment: .leading, spacing: 2) {
                Text(level.title).fontWeight(.medium).lineLimit(1)
                Text([level.authors.joined(separator: ", "), level.released, level.engine].filter { !$0.isEmpty }.joined(separator: "  ·  "))
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            Spacer()
            if let rating = level.rating {
                Text(String(format: "%.2f", rating)).monospacedDigit().foregroundStyle(.secondary)
            }
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 6)
        .background(chosen ? AnyShapeStyle(.selection.opacity(0.35)) : AnyShapeStyle(.clear))
    }
}

/// A readme of the game, shown as it is.
struct DocumentSheet: View {
    @EnvironmentObject private var model: AppModel
    let session: DocumentSession

    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            HStack {
                Text(session.document.name)
                    .font(.headline)
                    .lineLimit(1)
                    .truncationMode(.middle)
                Spacer(minLength: 12)
                ReadingSizeButtons()
            }
            TextViewer(text: session.text, rich: session.rich, scale: model.readingSize.scale)
                .frame(minWidth: 620, minHeight: 440)
                .clipShape(RoundedRectangle(cornerRadius: 6))
            HStack {
                Button("Show in Finder") { NSWorkspace.shared.activateFileViewerSelecting([session.document.url]) }
                Button("Open in Its Own Program") { NSWorkspace.shared.open(session.document.url) }
                Spacer()
                Button("Close") { model.documentShown = nil }
                    .keyboardShortcut(.defaultAction)
            }
        }
        .padding(16)
        .frame(width: 700, height: 560)
    }
}

/// A read-only text view: plain text in a fixed-width font (readmes draw tables with spaces), or
/// an RTF as it was written - on white, since its colours were chosen for paper.
struct TextViewer: NSViewRepresentable {
    let text: String?
    let rich: NSAttributedString?
    /// The reading size, 1 for the usual one.
    var scale = 1.0

    final class Coordinator { var scale = 0.0 }
    func makeCoordinator() -> Coordinator { Coordinator() }

    func makeNSView(context: Context) -> NSScrollView {
        let scroll = NSTextView.scrollableTextView()
        guard let view = scroll.documentView as? NSTextView else { return scroll }
        view.isEditable = false
        view.isSelectable = true
        view.textContainerInset = NSSize(width: 10, height: 10)
        if rich != nil {
            view.appearance = NSAppearance(named: .aqua)
            scroll.appearance = NSAppearance(named: .aqua)
            view.backgroundColor = .white
        } else {
            view.textColor = .labelColor
            view.string = text ?? ""
        }
        size(view, context.coordinator)
        return scroll
    }

    /// The text at the wanted size: a readme's own fonts keep their relation to each other.
    private func size(_ view: NSTextView, _ coordinator: Coordinator) {
        guard coordinator.scale != scale else { return }
        coordinator.scale = scale
        guard let rich else {
            view.font = .monospacedSystemFont(ofSize: 11 * scale, weight: .regular)
            return
        }
        let scaled = NSMutableAttributedString(attributedString: rich)
        if scale != 1 {
            rich.enumerateAttribute(.font, in: NSRange(location: 0, length: rich.length)) { value, range, _ in
                let font = value as? NSFont ?? .userFont(ofSize: 12) ?? .systemFont(ofSize: 12)
                scaled.addAttribute(.font, value: NSFont(descriptor: font.fontDescriptor, size: font.pointSize * scale) ?? font, range: range)
            }
        }
        view.textStorage?.setAttributedString(scaled)
    }

    /// A new size keeps the line at the top of the window where it is.
    func updateNSView(_ scroll: NSScrollView, context: Context) {
        guard context.coordinator.scale != scale, let view = scroll.documentView as? NSTextView,
              let layout = view.layoutManager, let container = view.textContainer else { return }
        let inset = view.textContainerInset.height, visible = scroll.contentView.bounds.minY
        let glyph = layout.glyphIndex(for: NSPoint(x: 0, y: max(0, visible - inset)), in: container)
        let place = layout.characterIndexForGlyph(at: glyph)
        size(view, context.coordinator)
        guard visible > inset, place < (view.string as NSString).length else { return }
        layout.ensureLayout(for: container)
        let line = layout.lineFragmentRect(forGlyphAt: layout.glyphIndexForCharacter(at: place), effectiveRange: nil)
        view.scroll(NSPoint(x: 0, y: line.minY + inset))
    }
}
