import SwiftUI
import T4PCore

/// Hints for the level the player is in: the walkthrough at this level, and what the level's own data says about
/// its shut doors, its secrets and what still lies about. Nothing is told that was not asked for.
struct HintsSection: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame

    private var session: HintSession? { model.hintSessions[game.id] }

    var body: some View {
        VStack(alignment: .leading, spacing: 14) {
            origin
            walkthrough
            if let hints = session?.hints {
                if model.askOn { AskSection(game: game, hints: hints) }
                SecretHints(game: game, hints: hints)
                PickupHints(game: game, hints: hints)
                DoorHints(game: game, hints: hints)
                if !model.askOn {
                    Button("Ask Claude About This Level…") { model.showAskSettings() }
                        .buttonStyle(.link)
                        .help("An experiment, off until you turn it on in the settings")
                }
            } else if let problem = session?.problem {
                Label(problem, systemImage: "exclamationmark.triangle")
                    .foregroundStyle(.orange)
                    .fixedSize(horizontal: false, vertical: true)
            } else if game.status == .noManifest || game.status == .missing {
                Text("Hints are there once the game can be started.").foregroundStyle(.secondary)
            } else if model.engine == nil {
                Text("The engine is missing from this copy of the app.").foregroundStyle(.secondary)
            } else {
                HStack(spacing: 8) {
                    ProgressView().controlSize(.small)
                    Text("Reading the level…").foregroundStyle(.secondary)
                }
            }
        }
        // Asked again when another savegame is selected, one was written, or the levels are known.
        .task(id: "\(game.id) \(model.hintSave(game)?.slot ?? -1) \(model.hintSave(game)?.modified.timeIntervalSince1970 ?? 0) \(model.info[game.id]?.levels?.count ?? 0)") {
            model.loadHints(game)
        }
    }

    // MARK: which level

    private var level: Int? { session?.hints?.facts.level ?? session?.question.level }

    @ViewBuilder private var origin: some View {
        let rows = model.hintLevels(game)
        VStack(alignment: .leading, spacing: 4) {
            HStack(alignment: .firstTextBaseline) {
                Text(session?.hints?.facts.name ?? "Hints")
                    .font(.headline)
                    .lineLimit(2)
                Spacer(minLength: 6)
                if rows.count > 1 {
                    Menu {
                        if let save = model.hintSave(game) {
                            Button("The Level of Savegame \(save.slot)") { model.chooseHintLevel(game, nil) }
                            Divider()
                        }
                        ForEach(rows.filter { $0.state != .notReached }) { row in
                            Button(row.name.isEmpty ? "Level \(row.index)" : row.name) { model.chooseHintLevel(game, row.index) }
                        }
                        let ahead = rows.filter { $0.state == .notReached }
                        if !ahead.isEmpty {
                            Menu("Levels Not Reached Yet") {
                                ForEach(ahead) { row in
                                    Button(row.name.isEmpty ? "Level \(row.index)" : row.name) { model.chooseHintLevel(game, row.index) }
                                }
                            }
                        }
                    } label: {
                        Text("Level")
                    }
                    .menuStyle(.borderlessButton)
                    .fixedSize()
                    .help("Hints for another level")
                }
            }
            Text(source)
                .font(.callout)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private var source: String {
        guard let session else { return "What a savegame and the level’s own data can tell." }
        guard let slot = session.question.slot else { return "As the level is at its start: this game has no savegame yet." }
        let save = game.saves.first { $0.slot == slot }
        let when = save.map { ", \($0.modified.formatted(date: .abbreviated, time: .shortened))" } ?? ""
        guard let facts = session.hints?.facts else { return "Savegame \(slot)\(when)" }
        if facts.here { return "As in savegame \(slot)\(when). Select another savegame in the table for its level." }
        return facts.known ? "As you left it, from savegame \(slot)\(when)." : "As the level is at its start: savegame \(slot) has not been there."
    }

    // MARK: the walkthrough

    @ViewBuilder private var walkthrough: some View {
        VStack(alignment: .leading, spacing: 6) {
            HintTitle(text: "Walkthrough")
            if game.entry.trle == nil {
                Text("Link the game to its page on trle.net (under About), and its walkthrough can be read here.")
                    .foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
            } else {
                HStack(spacing: 8) {
                    Button(model.hasWalkthrough(game) ? "Read at This Level" : "Get It from trle.net") {
                        model.openWalkthrough(game, level: level)
                    }
                    .testTarget("Walk")
                    .disabled(model.walkBusy.contains(game.id) || session?.busy == true)
                    .help(model.hasWalkthrough(game) ? "Opens the walkthrough at this level, a paragraph at a time"
                          : "Fetches the walkthrough’s page once and keeps it on this Mac")
                    if model.walkBusy.contains(game.id) { ProgressView().controlSize(.small) }
                }
                if let problem = model.walkProblem[game.id] {
                    Text(problem).foregroundStyle(.orange).fixedSize(horizontal: false, vertical: true)
                }
            }
        }
    }
}

struct HintTitle: View {
    let text: String

    var body: some View {
        Text(text)
            .font(.subheadline.weight(.semibold))
            .foregroundStyle(.secondary)
            .textCase(.uppercase)
    }
}

private struct Bullet: View {
    let text: String

    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 6) {
            Text("•")
            Text(text).fixedSize(horizontal: false, vertical: true)
        }
        .foregroundStyle(.secondary)
    }
}

private struct SecretHints: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let hints: LevelHints

    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            HintTitle(text: "Secrets")
            let found = hints.secrets.filter { $0.found == true }.count
            if hints.secrets.isEmpty {
                Text("The level’s data names no secret.").foregroundStyle(.secondary)
            } else if !hints.facts.known {
                Text(hints.secrets.count == 1 ? "1 in this level" : "\(hints.secrets.count) in this level")
            } else {
                Text(found == hints.secrets.count ? (found == 1 ? "The one secret is found" : found == 2 ? "Both found" : "All \(found) found") : "\(found) of \(hints.secrets.count) found")
            }
            let left = hints.secrets.filter { $0.found != true && $0.place != nil }
            if !left.isEmpty, let here = hints.facts.lara {
                if model.told(game, "secrets") == 0 {
                    Button(left.count == 1 ? "Where is it?" : "Where are the others?") { model.tell(game, "secrets") }
                        .buttonStyle(.link)
                } else {
                    ForEach(left) { secret in
                        Bullet(text: HintText.way(from: here, to: secret.place!, by: hints.facts.compass))
                    }
                }
            }
        }
    }
}

private struct PickupHints: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let hints: LevelHints

    var body: some View {
        VStack(alignment: .leading, spacing: 5) {
            HintTitle(text: "Still to pick up")
            let quest = hints.pickups.filter(\.isQuest), supplies = hints.pickups.filter { !$0.isQuest }
            if hints.pickups.isEmpty {
                Text("Nothing is lying about.").foregroundStyle(.secondary)
            }
            if !quest.isEmpty { list(quest, "quest", quest.count == 1 ? "1 key or special thing" : "\(quest.count) keys and special things") }
            if !supplies.isEmpty { list(supplies, "supplies", supplies.count == 1 ? "1 medipack, weapon or ammunition" : "\(supplies.count) medipacks, weapons, ammunition") }
            if hints.pickupsToCome > 0 {
                Text(hints.pickupsToCome == 1 ? "1 more appears later" : "\(hints.pickupsToCome) more appear later")
                    .font(.callout)
                    .foregroundStyle(.secondary)
            }
        }
    }

    @ViewBuilder private func list(_ things: [LevelHints.Pickup], _ name: String, _ title: String) -> some View {
        HStack(alignment: .firstTextBaseline) {
            Text(title)
            Spacer(minLength: 6)
            if model.told(game, name) == 0 {
                Button("Show") { model.tell(game, name) }.buttonStyle(.link)
            }
        }
        if model.told(game, name) > 0, let here = hints.facts.lara {
            ForEach(things.prefix(limit(name))) { thing in
                Bullet(text: "\(thing.name): \(HintText.way(from: here, to: thing.place, by: hints.facts.compass))\(thing.carried ? ", carried by an enemy" : "")")
            }
            if things.count > limit(name) {
                Button("\(things.count - limit(name)) more") { model.tell(game, name) }.buttonStyle(.link)
            }
        }
    }

    private func limit(_ name: String) -> Int { model.told(game, name) > 1 ? .max : 10 }
}

private struct DoorHints: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let hints: LevelHints

    var body: some View {
        let shut = hints.doors.filter { !$0.isOpen && $0.isExplained }
        let silent = hints.doors.filter { !$0.isOpen && !$0.isExplained }.count
        let limit = 6 * (1 + model.told(game, "doors"))
        VStack(alignment: .leading, spacing: 8) {
            HintTitle(text: "Shut doors, the nearest first")
            if shut.isEmpty {
                Text("No shut door that the level’s data can explain.").foregroundStyle(.secondary)
            }
            ForEach(shut.prefix(limit)) { DoorRow(game: game, hints: hints, door: $0) }
            if shut.count > limit {
                Button("Show more (\(shut.count - limit))") { model.tell(game, "doors") }.buttonStyle(.link)
            }
            Text(footnote(silent))
                .font(.caption)
                .foregroundStyle(.secondary)
                .fixedSize(horizontal: false, vertical: true)
        }
    }

    private func footnote(_ silent: Int) -> String {
        var text = "Directions are counted from \(HintText.origin(hints.facts)), in floor squares and by the compass, straight through walls."
        if silent > 0 {
            text += silent == 1 ? " One more shut door is scenery, or opens in a way the level’s data does not tell."
                : " \(silent) more shut doors are scenery, or open in a way the level’s data does not tell."
        }
        return text
    }
}

private struct DoorRow: View {
    @EnvironmentObject private var model: AppModel
    let game: LibraryGame
    let hints: LevelHints
    let door: LevelHints.Door

    var body: some View {
        let turns = HintText.turns(for: door, in: hints), told = model.told(game, "door \(door.id)")
        VStack(alignment: .leading, spacing: 3) {
            HStack(alignment: .firstTextBaseline, spacing: 6) {
                Image(systemName: door.isTrapdoor ? "square.bottomhalf.filled" : "door.left.hand.closed")
                    .foregroundStyle(.secondary)
                    .frame(width: 16)
                Text("\(door.isTrapdoor ? "Trapdoor" : "Door"), \(hints.facts.lara.map { HintText.way(from: $0, to: door.place, by: hints.facts.compass) } ?? "")")
                    .fixedSize(horizontal: false, vertical: true)
            }
            VStack(alignment: .leading, spacing: 3) {
                ForEach(Array(turns.prefix(told).enumerated()), id: \.offset) { at, turn in
                    // The first answer speaks for itself; a later one says what it answers.
                    (at == 0 ? Text(turn.answer) : Text(turn.ask).foregroundStyle(.tertiary) + Text(turn.answer.hasPrefix("•") ? "\n" : " ") + Text(turn.answer))
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                if told < turns.count {
                    Button(turns[told].ask) { model.tell(game, "door \(door.id)") }
                        .buttonStyle(.link)
                        .testTarget("Door \(door.id)")
                }
            }
            .padding(.leading, 22)
        }
    }
}

/// The walkthrough, a level at a time and a paragraph at a time.
struct WalkthroughView: View {
    @EnvironmentObject private var model: AppModel
    @State private var places = PagePlaces()

    private var scale: Double { model.readingSize.scale }

    var body: some View {
        if let session = model.walkSession {
            NavigationSplitView {
                List(selection: Binding(get: { Optional(session.section) }, set: { if let at = $0, at != session.section { model.goToSection(at) } })) {
                    ForEach(Array(session.sections.enumerated()), id: \.offset) { at, section in
                        Text(section.title).font(.system(size: 13 * min(scale, 1.5))).lineLimit(3).padding(.vertical, 2).tag(at)
                    }
                }
                .frame(minWidth: 200)
                .navigationSplitViewColumnWidth(min: 200, ideal: 240, max: 340)
            } detail: {
                VStack(spacing: 0) {
                    text(session)
                    Divider()
                    bar(session)
                }
            }
            .navigationTitle("Walkthrough: \(session.title)")
            .toolbar { ToolbarItem(placement: .primaryAction) { ReadingSizeButtons() } }
            .frame(minWidth: 700, minHeight: 420)
        } else {
            ContentUnavailableView("No walkthrough is open", systemImage: "text.book.closed",
                                   description: Text("Open one from a game’s Hints."))
                .frame(minWidth: 700, minHeight: 420)
        }
    }

    private func text(_ session: WalkSession) -> some View {
        let section = session.sections[session.section], place = places.page(session.section)
        return ScrollViewReader { reader in
            ScrollView {
                VStack(alignment: .leading, spacing: 10) {
                    ForEach(session.walk.paragraphs[section.paragraphs.lowerBound...min(session.upTo, section.paragraphs.upperBound - 1)]) { paragraph in
                        styled(paragraph, first: paragraph.id == section.paragraphs.lowerBound)
                            .fixedSize(horizontal: false, vertical: true)
                            .opacity(paragraph.id < (session.landmarkAt ?? 0) ? 0.75 : 1)
                            .pageBlock(paragraph.id, place)
                    }
                    Group {
                    if let name = session.landmark, session.upTo == session.landmarkAt {
                        Text("The text is open up to where it tells of “\(name)”, which you have picked up.")
                            .foregroundStyle(.secondary)
                            .padding(.top, 4)
                    }
                    if let note = session.note { Text(note).foregroundStyle(.secondary) }
                    }
                    .font(.system(size: 12 * scale))
                    Color.clear.frame(height: 1).id(-1)
                }
                .textSelection(.enabled)
                .frame(maxWidth: 680 * scale, alignment: .leading)
                .padding(.horizontal, 36)
                .padding(.vertical, 24)
                .frame(maxWidth: .infinity, alignment: .leading)
                .pageContent(place)
            }
            .keepsPlace(place, reader, size: model.readingSize)
            .background(Color(nsColor: .textBackgroundColor))
            .onAppear { if session.jumped { DispatchQueue.main.async { reader.scrollTo(-1, anchor: .bottom) } } }
            .onChange(of: session.upTo) { _, _ in DispatchQueue.main.async { withAnimation { reader.scrollTo(-1, anchor: .bottom) } } }
            .id(session.section)
        }
    }

    private func styled(_ paragraph: Walkthrough.Paragraph, first: Bool) -> Text {
        let text = paragraph.runs.reduce(Text("")) { $0 + ($1.bold && !paragraph.isHeading ? Text($1.text).bold() : Text($1.text)) }
        if first && paragraph.isHeading { return text.font(.system(size: 17 * scale, weight: .semibold)) }
        return text.font(.system(size: 13 * scale, weight: paragraph.isHeading ? .semibold : .regular))
    }

    private func bar(_ session: WalkSession) -> some View {
        let section = session.sections[session.section], left = section.paragraphs.upperBound - 1 - session.upTo
        return HStack(spacing: 10) {
            Button("Next Paragraph") { model.showMoreOfWalkthrough() }
                .keyboardShortcut(.defaultAction)
                .disabled(left <= 0)
            Button("Show All") { model.showMoreOfWalkthrough(all: true) }
                .disabled(left <= 0)
            Text(left <= 0 ? "The end of this part" : left == 1 ? "1 paragraph more" : "\(left) paragraphs more")
                .foregroundStyle(.secondary)
                .font(.callout)
                .lineLimit(1)
            Spacer(minLength: 8)
            Button(session.walk.author.map { "By \($0), on trle.net" } ?? "On trle.net") { model.openInBrowser(session.trle.walkthrough) }
                .buttonStyle(.link)
                .lineLimit(1)
                .help("Opens the page in your browser")
        }
        .padding(.horizontal, 16)
        .padding(.vertical, 9)
        .background(.bar)
    }
}
