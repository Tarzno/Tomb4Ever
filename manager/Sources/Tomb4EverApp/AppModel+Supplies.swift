import SwiftUI
import T4PCore

/// The supplies sheet: a savegame's medipacks, flares and ammunition, and the counts the player sets.
struct SupplySession: Identifiable {
    let id: UUID          // the game's
    var title: String
    var slot: Int
    var levelName: String
    /// What the engine read; nil while it reads, and when it could not.
    var supplies: SaveSupplies?
    /// The counts as the sheet shows them now (-1 = unlimited), by the engine's key.
    var values: [String: Int] = [:]
    /// The free slot the changed savegame would go into.
    var target: Int?
    var problem: String?
    var busy = true

    var changes: [String: Int] { supplies?.changes(to: values) ?? [:] }
    var canApply: Bool { !busy && target != nil && supplies?.isProtected == false && !changes.isEmpty }
}

extension AppModel {
    /// Supplies are changed where savegames may be changed, and by the engine.
    func canEditSupplies(_ game: LibraryGame) -> Bool {
        canChangeSaves(game) && engine != nil && game.folder?.hasManifest == true
    }

    /// Opens the supplies sheet for one savegame and asks the engine what is in it.
    func beginSupplies(_ game: LibraryGame, slot: Int) {
        guard canEditSupplies(game), let engine, let folder = game.folder,
              let save = game.saves.first(where: { $0.slot == slot }),
              let saves = savesFolderToChange(game) else { return }
        supplySession = SupplySession(id: game.id, title: game.title, slot: slot, levelName: save.name,
                                      target: SaveStore.freeSlots(in: saves).first)
        if supplySession?.target == nil { supplySession?.problem = String(describing: SaveStore.Problem.noFreeSlot) + " Move a savegame to the Trash first: the changed savegame needs a slot of its own." }
        let url = save.url, id = game.id
        DispatchQueue.global(qos: .userInitiated).async {
            let answer = Result { try SaveSupplies.read(url, game: folder, install: engine) }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    guard self.supplySession?.id == id, self.supplySession?.slot == slot else { return }
                    self.supplySession?.busy = false
                    switch answer {
                    case .success(let supplies):
                        self.supplySession?.supplies = supplies
                        self.supplySession?.values = Dictionary(uniqueKeysWithValues: supplies.supplies.map { ($0.key, $0.value) })
                        if supplies.isProtected { self.supplySession?.problem = SaveSupplies.protectedText }
                    case .failure(let error):
                        self.supplySession?.problem = String(describing: error)
                    }
                }
            }
        }
    }

    func setSupply(_ key: String, to count: Int) {
        guard let supply = supplySession?.supplies?.supplies.first(where: { $0.key == key }) else { return }
        supplySession?.values[key] = count < 0 ? -1 : min(count, supply.most)
    }

    func resetSupplies() {
        guard let supplies = supplySession?.supplies else { return }
        supplySession?.values = Dictionary(uniqueKeysWithValues: supplies.supplies.map { ($0.key, $0.value) })
    }

    /// Has the engine write the changed savegame, puts it into the free slot and closes the sheet.
    func applySupplies(then done: (@MainActor (String) -> Void)? = nil) {
        guard let session = supplySession, session.canApply, let supplies = session.supplies, let engine,
              let game = game(session.id), canChangeSaves(game), let folder = game.folder,
              let saves = savesFolderToChange(game) else { return }
        let changes = session.changes, slot = session.slot, id = session.id
        supplySession?.busy = true
        supplySession?.problem = nil
        DispatchQueue.global(qos: .userInitiated).async {
            let answer = Result { try SaveEditor.apply(changes, to: supplies, slot: slot, in: saves, game: folder, install: engine) }
            DispatchQueue.main.async {
                MainActor.assumeIsolated {
                    switch answer {
                    case .success(let result):
                        self.refresh()
                        if self.selected?.id == id { self.saveSelection = [result.slot] }
                        let text = "Slot \(slot) was copied to slot \(result.slot) with other supplies: \(supplies.summary(of: changes))."
                        self.notice = text
                        if self.supplySession?.id == id { self.supplySession = nil }
                        done?(text)
                    case .failure(let error):
                        let text = String(describing: error)
                        if self.supplySession?.id == id {
                            self.supplySession?.busy = false
                            self.supplySession?.problem = text
                        } else {
                            self.message = text
                        }
                        done?(text)
                    }
                }
            }
        }
    }

    // MARK: the command line

    /// --supplies-show <slot> [--supplies-set "key=count,..."] [--supplies-apply]
    func runSupplyOptions() {
        guard let slot = options.suppliesShow, let game = selected else { return }
        beginSupplies(game, slot: slot)
        guard supplySession != nil else {
            print("MANAGER_SUPPLIES: no sheet for slot \(slot)")
            return
        }
        // The engine answers in a fraction of a second.
        DispatchQueue.main.asyncAfter(deadline: .now() + 1.5) {
            guard let session = self.supplySession else { return }
            print("MANAGER_SUPPLIES: slot \(session.slot) | \(session.levelName) | target \(session.target.map(String.init) ?? "-") | protected \(session.supplies?.isProtected == true) | problem \(session.problem ?? "-")")
            for supply in session.supplies?.supplies ?? [] {
                print("MANAGER_SUPPLY: \(supply.key) | \(SaveSupplies.label(for: supply.key)) | \(supply.name) | \(supply.value) | most \(supply.most) | carried \(supply.carried.map(String.init) ?? "-")")
            }
            for entry in (self.options.suppliesSet ?? "").split(separator: ",") {
                let parts = entry.split(separator: "=")
                if parts.count == 2, let count = Int(parts[1]) { self.setSupply(String(parts[0]), to: count) }
            }
            if self.options.suppliesSet != nil {
                print("MANAGER_SUPPLIES: set | \(self.supplySession?.supplies?.summary(of: self.supplySession?.changes ?? [:]) ?? "") | can apply \(self.supplySession?.canApply == true)")
            }
            if self.options.suppliesApply {
                guard self.supplySession?.canApply == true else {
                    print("MANAGER_SUPPLIES: applied | nothing: \(self.supplySession?.problem ?? "no change")")
                    return
                }
                self.applySupplies { text in
                    print("MANAGER_SUPPLIES: applied | \(text)")
                    for save in self.selected?.saves ?? [] { print("MANAGER_SAVE: after | \(save.slot) | \(save.name) | \(save.counter)") }
                }
            }
        }
    }
}

/// A savegame's supplies, to be changed: each count with a field, a stepper and "Unlimited".
struct SupplySheet: View {
    @EnvironmentObject private var model: AppModel
    /// The count a row had before "Unlimited" was ticked, to come back to.
    @State private var counts: [String: Int] = [:]

    var body: some View {
        if let session = model.supplySession {
            VStack(alignment: .leading, spacing: 12) {
                VStack(alignment: .leading, spacing: 2) {
                    Text("Supplies in Slot \(session.slot)")
                        .font(.headline)
                    Text("\(session.levelName)  ·  \(session.title)")
                        .font(.callout)
                        .foregroundStyle(.secondary)
                        .lineLimit(1)
                }
                if let supplies = session.supplies {
                    Grid(alignment: .leadingFirstTextBaseline, horizontalSpacing: 10, verticalSpacing: 5) {
                        heading("Supplies")
                        ForEach(supplies.supplies.filter { !$0.isAmmunition }) { row($0, session: session) }
                        heading("Ammunition")
                            .padding(.top, 6)
                        ForEach(supplies.supplies.filter(\.isAmmunition)) { row($0, session: session) }
                    }
                    .disabled(supplies.isProtected || session.busy)
                } else if session.busy {
                    ProgressView().controlSize(.small).frame(maxWidth: .infinity, minHeight: 120)
                }
                if let problem = session.problem {
                    Label(problem, systemImage: "exclamationmark.triangle")
                        .foregroundStyle(.orange)
                        .fixedSize(horizontal: false, vertical: true)
                } else if let target = session.target, session.supplies != nil {
                    Text("The changed savegame goes into slot \(target), which is free; slot \(session.slot) stays as it is. Lara's health is not among the supplies: a medipack restores it in the game.")
                        .font(.caption)
                        .foregroundStyle(.secondary)
                        .fixedSize(horizontal: false, vertical: true)
                }
                HStack {
                    Button("Reset") { model.resetSupplies() }
                        .disabled(session.changes.isEmpty || session.busy)
                    Spacer()
                    Button("Cancel", role: .cancel) { model.supplySession = nil }
                        .keyboardShortcut(.cancelAction)
                    Button(session.target.map { "Save as Slot \($0)" } ?? "Save") { model.applySupplies() }
                        .keyboardShortcut(.defaultAction)
                        .disabled(!session.canApply)
                }
            }
            .padding(20)
            .frame(width: 540)
        }
    }

    private func heading(_ text: String) -> some View {
        GridRow {
            Text(text)
                .font(.subheadline.weight(.semibold))
                .foregroundStyle(.secondary)
                .gridCellColumns(4)
        }
    }

    @ViewBuilder
    private func row(_ supply: SaveSupplies.Supply, session: SupplySession) -> some View {
        let value = session.values[supply.key] ?? supply.value
        let changed = value != supply.value
        GridRow {
            VStack(alignment: .leading, spacing: 0) {
                Text(SaveSupplies.label(for: supply.key))
                    .fontWeight(changed ? .semibold : .regular)
                Text(remark(supply, changed: changed))
                    .font(.caption)
                    .foregroundStyle(.secondary)
                    .lineLimit(1)
            }
            TextField("", value: count(supply), format: .number.grouping(.never))
                .textFieldStyle(.roundedBorder)
                .multilineTextAlignment(.trailing)
                .monospacedDigit()
                .frame(width: 70)
                .disabled(value < 0)
                .opacity(value < 0 ? 0.4 : 1)
            Stepper("", value: count(supply), in: 0...supply.most)
                .labelsHidden()
                .disabled(value < 0)
            Toggle("Unlimited", isOn: unlimited(supply))
                .toggleStyle(.checkbox)
        }
    }

    /// The game's own name for it, whether the weapon is carried, and what the count was.
    private func remark(_ supply: SaveSupplies.Supply, changed: Bool) -> String {
        var parts: [String] = []
        if !supply.name.isEmpty { parts.append("“\(supply.name)”") }
        if supply.carried == false { parts.append("weapon not carried") }
        if changed { parts.append("was " + (supply.value < 0 ? "unlimited" : String(supply.value))) }
        return parts.isEmpty ? " " : parts.joined(separator: "  ·  ")
    }

    private func count(_ supply: SaveSupplies.Supply) -> Binding<Int> {
        Binding(get: { max(0, model.supplySession?.values[supply.key] ?? supply.value) },
                set: { model.setSupply(supply.key, to: max(0, $0)) })
    }

    private func unlimited(_ supply: SaveSupplies.Supply) -> Binding<Bool> {
        Binding(get: { (model.supplySession?.values[supply.key] ?? supply.value) < 0 },
                set: { on in
                    let now = model.supplySession?.values[supply.key] ?? supply.value
                    if on {
                        if now >= 0 { counts[supply.key] = now }
                        model.setSupply(supply.key, to: -1)
                    } else {
                        model.setSupply(supply.key, to: counts[supply.key] ?? max(0, supply.value))
                    }
                })
    }
}
