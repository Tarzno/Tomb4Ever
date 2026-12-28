import Foundation

/// Answers about a level, made from its facts (`LevelFacts`): what opens a door, which secrets are left,
/// what was not picked up. Everything here is read from the level's own data, so it is right or it is
/// missing - a door the data says nothing about is said to be one.
public struct LevelHints: Equatable, Sendable {
    public typealias Place = LevelFacts.Place

    /// What sets something going.
    public struct Cause: Equatable, Sendable {
        public enum Kind: Equatable, Sendable {
            case lever
            /// Something that has to be shot.
            case target
            /// A lock and the name of what fits it.
            case lock(String)
            /// A panel that wants a number.
            case keypad(Int)
            /// Picking this up.
            case pickup(String)
            /// Lara walks over a spot, or stands on it.
            case walk, pad
            /// A spot that something other than Lara has to reach: a pushable object, a rolling ball, a creature.
            case heavy
            /// Lara on the spot with drawn weapons.
            case combat
            /// The spot tests a condition of TRNG.
            case condition
            /// TRNG's global triggers.
            case enemyKilled, itemUsed(String), itemPickedUp(String), near, script
        }

        public enum Effect: Equatable, Sendable { case trigger, untrigger, open, shut }

        public var kind: Kind
        public var effect: Effect
        /// The lever, the lock, the pickup, the enemy, or the nearest square of the spot.
        public var place: Place?
        public var item: Int?
        /// The slot of the object that fits the lock.
        public var fits: Int?
        /// The part of the five switches it sets; all five are needed.
        public var mask: Int
        /// 0: for good.
        public var seconds: Int
        /// By way of the game's script (a TriggerGroup or an Organizer).
        public var scripted: Bool
        /// It has been done already, as far as the savegame tells.
        public var done: Bool
    }

    public struct Door: Equatable, Identifiable, Sendable {
        public var id: Int
        public var place: Place
        public var isTrapdoor: Bool
        public var isOpen: Bool
        /// Lara forces it with the crowbar.
        public var needsCrowbar: Bool
        public var openers: [Cause]

        /// Several levers or spots that each do a part: all of them are needed.
        public var needsSeveral: Bool {
            openers.count > 1 && openers.allSatisfy { $0.mask != 31 }
        }
        public var isExplained: Bool { needsCrowbar || !openers.isEmpty }
    }

    public struct Secret: Equatable, Identifiable, Sendable {
        public var id: Int
        public var place: Place?
        /// nil: the savegame does not say.
        public var found: Bool?
    }

    public struct Pickup: Equatable, Identifiable, Sendable {
        public var id: Int
        public var slot: Int
        public var name: String
        public var place: Place
        /// A key, a puzzle piece, a tool.
        public var isQuest: Bool
        /// An enemy that is still about carries it.
        public var carried: Bool
    }

    public var facts: LevelFacts
    public var doors: [Door] = []
    public var secrets: [Secret] = []
    /// What lies there to be picked up, the nearest first.
    public var pickups: [Pickup] = []
    /// How many things are not there yet: a trigger lets them appear.
    public var pickupsToCome = 0
    public var pickupsTaken = 0

    public init(_ facts: LevelFacts) {
        self.facts = facts
        let causes = Reading(facts).causes
        let here = facts.lara
        doors = facts.items.filter { ($0.kind == .door || $0.kind == .trapdoor) && !$0.isGone }.map { item in
            let opening = causes.items[item.index, default: []].filter { cause in
                switch cause.effect {
                case .open: return true
                case .shut: return false
                case .trigger: return !item.isPlacedOpen
                case .untrigger: return item.isPlacedOpen
                }
            }
            return Door(id: item.index, place: item.place, isTrapdoor: item.kind == .trapdoor, isOpen: Self.isOpen(item, facts),
                        needsCrowbar: item.kind == .door && item.ocb == 2, openers: Self.distinct(opening).map { Self.settled($0, door: item) })
        }
        doors.sort { Self.distance($0.place, here) < Self.distance($1.place, here) }
        secrets = Self.secrets(facts, causes.secrets)
        readPickups()
    }

    static func distance(_ a: Place?, _ b: Place?) -> Double {
        guard let a, let b else { return .greatestFiniteMagnitude }
        let x = Double(a.x - b.x), y = Double(a.y - b.y), z = Double(a.z - b.z)
        return (x * x + y * y + z * z).squareRoot()
    }

    private static func isOpen(_ item: LevelFacts.Item, _ facts: LevelFacts) -> Bool {
        // As built nothing has run yet: a door placed open swings open in the level's first frame. A door that
        // goes up (OCB 1) has one state; its switches tell.
        if !facts.known || item.ocb == 1 { return (item.codeBits == 31) != item.isPlacedOpen }
        return item.state != 0
    }

    private static func distinct(_ causes: [Cause]) -> [Cause] {
        var kept: [Cause] = []
        for cause in causes where !kept.contains(cause) { kept.append(cause) }
        return kept
    }

    /// Whether a lever of several, or a lock, has done its part is told by the door: its share of the five switches is
    /// set. (A lock itself is idle again a moment after the key turned in it.)
    private static func settled(_ cause: Cause, door: LevelFacts.Item) -> Cause {
        guard cause.effect == .trigger, door.codeBits & cause.mask == cause.mask else { return cause }
        var cause = cause
        switch cause.kind {
        case .lever where cause.mask != 31: cause.done = true
        case .lock: cause.done = true
        default: break
        }
        return cause
    }

    private static func secrets(_ facts: LevelFacts, _ places: [Int: [Place]]) -> [Secret] {
        places.map { number, spots in
            let place = spots.min { distance($0, facts.lara) < distance($1, facts.lara) }
            var found: Bool?
            if facts.here, let mask = facts.secrets, number < 16 { found = mask & (1 << number) != 0 }
            // The mask forgets a visit when Lara leaves the level: things gone from the spot tell as well.
            if found != true, facts.known {
                let around = facts.items.filter { item in
                    (item.kind == .supply || item.kind == .quest) && spots.contains { $0.room == item.place.room && distance($0, item.place) < 2100 }
                }
                if !around.isEmpty, around.allSatisfy(\.taken) { found = true }
            }
            return Secret(id: number, place: place, found: found)
        }.sorted { $0.id < $1.id }
    }

    private mutating func readPickups() {
        let carriers = Dictionary(facts.items.compactMap { item in item.carries.map { ($0, item) } }, uniquingKeysWith: { first, _ in first })
        for item in facts.items where (item.kind == .quest || item.kind == .supply) && !item.name.isEmpty {
            if item.taken || item.isGone {
                pickupsTaken += 1
                continue
            }
            var place = item.place, carried = false
            if item.isInvisible {
                guard let carrier = carriers[item.index], !carrier.isGone else {
                    pickupsToCome += 1
                    continue
                }
                place = carrier.place
                carried = true
            }
            pickups.append(Pickup(id: item.index, slot: item.slot, name: item.name, place: place, isQuest: item.kind == .quest, carried: carried))
        }
        let here = facts.lara
        pickups.sort { Self.distance($0.place, here) < Self.distance($1.place, here) }
    }

    /// The keys and special things Lara picked up in this level - not what she brought along: a text about the level
    /// tells where she is by the first, not by the second.
    public var questTaken: [String] {
        facts.known ? facts.items.filter { $0.kind == .quest && $0.taken && !$0.name.isEmpty }.map(\.name) : []
    }

    /// Where the thing that fits a lock is.
    public enum KeyState: Equatable, Sendable {
        case used, held
        case lies([Pickup])
        /// It is not in this level, or not there yet.
        case unknown
    }

    public func key(for cause: Cause) -> KeyState? {
        guard case .lock = cause.kind, let fits = cause.fits else { return nil }
        if cause.done { return .used }
        if facts.bag.contains(where: { $0.slot == fits }) { return .held }
        let lying = pickups.filter { $0.slot == fits }
        return lying.isEmpty ? .unknown : .lies(lying)
    }
}

// MARK: - reading the triggers

private struct Reading {
    struct Causes {
        var items: [Int: [LevelHints.Cause]] = [:]
        var secrets: [Int: [LevelFacts.Place]] = [:]
    }

    /// What a trigger or a group does, in the end.
    private enum Deed: Equatable {
        case item(Int, LevelHints.Cause.Effect, seconds: Int, scripted: Bool)
        case secret(Int)
    }

    let facts: LevelFacts
    private(set) var causes = Causes()

    init(_ facts: LevelFacts) {
        self.facts = facts
        let targets = facts.items.filter(\.isTarget).compactMap { target in self.trigger(under: target).map { (target, $0) } }
        for (target, at) in targets { read(target, facts.triggers[at]) }
        let shot = Set(targets.map(\.1))
        for (at, trigger) in facts.triggers.enumerated() where !shot.contains(at) { read(trigger) }
        for global in facts.globals { read(global) }
    }

    // TRNG's flipeffects and actions that matter here, by their numbers in NG_Center.
    private static let performGroup: Set<Int> = [371, 372, 373]
    private static let startOrganizer: Set<Int> = [127, 376, 377, 378]

    private func deeds(ofFlipeffect number: Int, argument: Int, _ visited: Set<Int>) -> [Deed] {
        let low = argument & 0xFF, whole = argument & 0x7FFF
        if number == 118 { return deeds(ofGroup: low, visited) }
        if Self.performGroup.contains(number) { return deeds(ofGroup: whole, visited) }
        if number == 404 { return [.secret(low & 31)] }
        if number == 290 || Self.startOrganizer.contains(number) {
            let organizer = number == 290 ? low : whole
            return facts.organizers[String(organizer), default: []].flatMap { deeds(ofGroup: $0, visited) }
        }
        return []
    }

    private func deed(ofAction argument: Int, on item: Int, scripted: Bool, floorSeconds: Int) -> Deed? {
        guard item >= 0 else { return nil }
        let extra = (argument >> 8) & 0x7F
        switch argument & 0xFF {
        case 43: return .item(item, .trigger, seconds: extra, scripted: scripted)
        case 44: return .item(item, .untrigger, seconds: extra, scripted: scripted)
        case 26: return .item(item, extra != 0 ? .open : .shut, seconds: scripted ? 0 : max(0, floorSeconds), scripted: scripted)
        default: return nil
        }
    }

    private func deeds(ofGroup id: Int, _ visited: Set<Int>) -> [Deed] {
        guard !visited.contains(id), let steps = facts.groups[String(id)] else { return [] }
        let visited = visited.union([id])
        var deeds: [Deed] = []
        for step in steps where step.plugin == 0 {
            if step.isAction {
                if let deed = deed(ofAction: step.timer, on: step.item, scripted: true, floorSeconds: 0) { deeds.append(deed) }
            } else if step.isFlipeffect {
                deeds += self.deeds(ofFlipeffect: step.object, argument: step.timer, visited)
            }
        }
        return deeds
    }

    private mutating func add(_ deeds: [Deed], _ cause: LevelHints.Cause, undoes: Bool) {
        for deed in deeds {
            switch deed {
            case .item(let item, let effect, let seconds, let scripted):
                var cause = cause
                cause.effect = undoes && effect == .trigger && !scripted ? .untrigger : effect
                cause.seconds = seconds
                cause.scripted = scripted
                if scripted || effect == .open || effect == .shut { cause.mask = 31 }
                causes.items[item, default: []].append(cause)
            case .secret(let number):
                if let place = cause.place { causes.secrets[number, default: []].append(place) }
            }
        }
    }

    /// The trigger on a target's square: in its room (whatever the height - one may sit in a wall), or on the floor of one under it.
    private func trigger(under target: LevelFacts.Item) -> Int? {
        let place = target.place
        let below = facts.triggers.indices.compactMap { at -> (at: Int, sameRoom: Bool, floor: Int)? in
            let trigger = facts.triggers[at]
            for square in trigger.squares {
                guard let spot = facts.place(of: square, in: trigger.room), trigger.room == place.room || spot.y >= place.y - 256,
                      abs(spot.x - place.x) <= 512, abs(spot.z - place.z) <= 512 else { continue }
                return (at, trigger.room == place.room, spot.y)
            }
            return nil
        }
        return below.min { ($0.sameRoom ? 0 : 1, $0.floor) < ($1.sameRoom ? 0 : 1, $1.floor) }?.at
    }

    /// A shot target sets off every object its square names, whatever the trigger's type (the engine's GetSwitchTrigger) -
    /// and one that was placed with some of the five switches set performs a heavy trigger there.
    private mutating func read(_ target: LevelFacts.Item, _ trigger: LevelFacts.Trigger) {
        let part = trigger.kind == .heavySwitch && trigger.mask != 31
        let cause = LevelHints.Cause(kind: .target, effect: .trigger, place: target.place, item: target.index, fits: nil, mask: part ? trigger.mask : 31,
                                     seconds: 0, scripted: false, done: facts.known && target.isShot)
        add(trigger.acts.filter { $0.what == 0 && $0.value != target.index }.map { .item($0.value, .trigger, seconds: 0, scripted: false) }, cause, undoes: false)
    }

    private mutating func read(_ trigger: LevelFacts.Trigger) {
        // A dummy trigger does nothing when Lara reaches it: bridges and trapdoors need one to carry her.
        guard let kind = trigger.kind, kind != .dummy else { return }
        var acts = trigger.acts[...]
        let spots = trigger.squares.compactMap { facts.place(of: $0, in: trigger.room) }
        let nearest = spots.min { LevelHints.distance($0, facts.lara) < LevelHints.distance($1, facts.lara) }
        var cause = LevelHints.Cause(kind: .walk, effect: .trigger, place: nearest, item: nil, fits: nil, mask: trigger.mask, seconds: 0,
                                     scripted: false, done: false)

        switch kind {
        case .walk, .anti: cause.kind = .walk
        case .pad, .antiPad: cause.kind = .pad
        case .combat: cause.kind = .combat
        case .condition: cause.kind = trigger.condition == nil ? .walk : .condition
        case .heavy, .heavySwitch, .heavyAnti: cause.kind = .heavy
        case .dummy: return
        case .lever, .key, .pickup:
            // The first object is the lever, the lock or the pickup itself.
            guard let first = acts.first, first.what == 0, let item = facts.items.first(where: { $0.index == first.value }) else { return }
            acts = acts.dropFirst()
            cause.item = item.index
            cause.place = item.place
            if kind == .lever {
                // With another object in the lever's place (an enemy) it is no lever; what sets it off is not told here.
                guard item.kind == .lever, !item.isTarget else { return }
                cause.kind = .lever
            } else if kind == .key, item.kind == .keypad {
                cause.kind = .keypad(item.ocb)
                cause.done = facts.known && item.status == 2   // the trigger has taken the right number
            } else if kind == .key {
                cause.kind = .lock(item.needs)
                cause.fits = item.fits
                cause.done = facts.known && item.kind == .puzzleDone
            } else {
                cause.kind = .pickup(item.name)
                cause.done = item.taken
            }
        }

        var deeds: [Deed] = []
        for act in acts {
            switch act.what {
            case 0: deeds.append(.item(act.value, .trigger, seconds: max(0, trigger.seconds), scripted: false))
            case 9:
                if let extra = act.extra { deeds += self.deeds(ofFlipeffect: act.value, argument: extra, []) }
            case 10: deeds.append(.secret(act.value))
            case 11:
                if let extra = act.extra, let deed = deed(ofAction: extra, on: act.value, scripted: false, floorSeconds: trigger.seconds) { deeds.append(deed) }
            default: break
            }
        }
        // For levers, locks and pickups an undoing does not exist; the "anti" types take the switches away again.
        add(deeds, cause, undoes: kind == .anti || kind == .heavyAnti || kind == .antiPad)
    }

    private mutating func read(_ global: LevelFacts.Global) {
        let deeds = self.deeds(ofGroup: global.group, [])
        guard !deeds.isEmpty else { return }
        var cause = LevelHints.Cause(kind: .script, effect: .trigger, place: nil, item: nil, fits: nil, mask: 31, seconds: 0, scripted: true, done: false)
        let item = global.item.flatMap { index in facts.items.first { $0.index == index } }
        switch global.type {
        case 0x03:
            cause.kind = .enemyKilled
            cause.place = item?.place
            cause.item = item?.index
            cause.done = facts.known && (item?.isGone ?? false)
        case 0x01: cause.kind = .itemUsed(LevelFacts.text(global.name))
        case 0x29: cause.kind = .itemPickedUp(LevelFacts.text(global.name))
        case 0x0C, 0x0D:
            cause.kind = .near
            cause.place = item?.place
            cause.item = item?.index
        default: break
        }
        add(deeds, cause, undoes: false)
    }
}

// MARK: - in words

public enum HintText {
    /// "12 squares northeast, 3 higher": the way from one place to another as the crow flies. A square is the
    /// level's own floor square, 1024 of its units; the direction is what the game's compass calls it.
    public static func way(from: LevelHints.Place, to: LevelHints.Place, by compass: LevelFacts.Compass) -> String {
        let x = Double(to.x - from.x) / 1024, z = Double(to.z - from.z) / 1024, up = Double(from.y - to.y) / 1024
        let far = (x * x + z * z).squareRoot()
        let height = abs(up) < 0.75 ? 0 : Int(up.rounded())   // half a square up is a step, no other storey
        var text: String
        if far < 0.8 {
            text = height == 0 ? "right here" : ""
        } else {
            let name = self.compass(compass.turn(atan2(x, z) / (2 * .pi)))
            let squares = max(1, Int(far.rounded()))
            text = "\(squares) \(squares == 1 ? "square" : "squares") \(name)"
        }
        if height != 0 {
            let steps = abs(height), word = height > 0 ? "higher" : "lower"
            text += text.isEmpty ? "right here, \(steps) \(steps == 1 ? "square" : "squares") \(word)" : ", \(steps) \(word)"
        }
        return text
    }

    /// A direction by its name; `turn` is a part of a whole turn, 0 north, 0.25 east.
    static func compass(_ turn: Double) -> String {
        let names = ["north", "northeast", "east", "southeast", "south", "southwest", "west", "northwest"]
        return names[((Int((turn * 8).rounded()) % 8) + 8) % 8]
    }

    /// The kind of thing that does it, without the place: the first, gentle hint.
    static func kind(_ cause: LevelHints.Cause) -> String {
        switch cause.kind {
        case .lever: return "a lever or switch"
        case .target: return "something that has to be shot"
        case .lock(let name): return name.isEmpty ? "a lock that something has to be put into" : "a lock for “\(name)”"
        case .keypad: return "a keypad that wants a number"
        case .pickup(let name), .itemPickedUp(let name): return name.isEmpty ? "something that Lara picks up" : "picking up “\(name)”"
        case .walk: return "a spot that Lara walks over"
        case .pad: return "a spot that Lara stands on"
        case .heavy: return "a spot that something other than Lara has to reach (a pushed block, a rolling ball, a creature)"
        case .combat: return "a spot that Lara crosses with her weapons drawn"
        case .condition: return "a spot where a condition has to be met"
        case .enemyKilled: return "the death of an enemy"
        case .itemUsed(let name): return name.isEmpty ? "something used from the inventory" : "using “\(name)” from the inventory"
        case .near: return "coming near something"
        case .script: return "an event in the game’s script"
        }
    }

    /// One turn of the conversation about a door: what the player asks, and the answer. Each tells a little more.
    public struct Turn: Equatable, Sendable {
        public var ask: String
        public var answer: String

        public init(ask: String, answer: String) {
            self.ask = ask
            self.answer = answer
        }
    }

    private static func sentence(_ text: String) -> String {
        guard let first = text.first else { return text }
        let end = text.hasSuffix(".") || text.hasSuffix("?") ? "" : "."
        return first.uppercased() + text.dropFirst() + end
    }

    private static func timed(_ seconds: Int) -> String {
        seconds > 0 ? " - it opens for \(seconds) \(seconds == 1 ? "second" : "seconds") only" : ""
    }

    /// The crowbar's slot in TR4's list of objects.
    static let crowbar = 246

    public static func turns(for door: LevelHints.Door, in hints: LevelHints) -> [Turn] {
        guard let here = hints.facts.lara else { return [] }
        if door.needsCrowbar {
            if hints.facts.bag.contains(where: { $0.slot == crowbar }) {
                return [Turn(ask: "What opens it?", answer: "Lara forces it open with the crowbar. You have it.")]
            }
            var turns = [Turn(ask: "What opens it?", answer: "Lara forces it open with the crowbar. You do not have it\(hints.facts.known ? "" : " at the start").")]
            if let lying = hints.pickups.first(where: { $0.slot == crowbar }) {
                turns.append(Turn(ask: "Where is the crowbar?", answer: sentence(way(from: here, to: lying.place, by: hints.facts.compass) + (lying.carried ? ", carried by an enemy" : ""))))
            }
            return turns
        }

        // Spots of one kind that do the same are one answer; its nearest place is told.
        var kinds: [(cause: LevelHints.Cause, count: Int)] = []
        for cause in door.openers.sorted(by: { LevelHints.distance($0.place, here) < LevelHints.distance($1.place, here) }) {
            if !door.needsSeveral, let same = kinds.firstIndex(where: { $0.cause.kind == cause.kind && $0.cause.fits == cause.fits }) {
                kinds[same].count += 1
            } else {
                kinds.append((cause, 1))
            }
        }
        guard !kinds.isEmpty else { return [] }

        func told(_ cause: LevelHints.Cause) -> String {
            var text = kind(cause) + (door.needsSeveral ? "" : timed(cause.seconds))
            if let key = hints.key(for: cause) {
                switch key {
                case .used: text += " - it is in place already"
                case .held: text += " - you have it"
                case .lies: text += " - you do not have it yet"
                case .unknown: text += " - it is not lying in this level now"
                }
            } else if cause.done {
                text += " - done already"
            }
            return text
        }
        var turns: [Turn] = []
        if door.needsSeveral {
            let open = kinds.filter { !$0.cause.done }.count
            let lines = kinds.map { "• " + sentence(told($0.cause)) }.joined(separator: "\n")
            let count = hints.facts.known && open < kinds.count ? " (\(open) left)" : ""
            if kinds.allSatisfy({ $0.cause.kind == .lever }) {
                turns.append(Turn(ask: "What opens it?", answer: "\(kinds.count) levers or switches together\(count)."))
            } else {
                turns.append(Turn(ask: "What opens it?", answer: "\(kinds.count) things together\(count):\n" + lines))
            }
        } else if kinds.count == 1 {
            turns.append(Turn(ask: "What opens it?", answer: sentence(told(kinds[0].cause))))
        } else {
            turns.append(Turn(ask: "What opens it?", answer: "Any one of these:\n" + kinds.map { "• " + sentence(told($0.cause)) }.joined(separator: "\n")))
        }

        let places = kinds.filter { $0.cause.place != nil && !(door.needsSeveral && $0.cause.done) }
        if !places.isEmpty {
            let lines = places.map { entry -> String in
                let text = sentence(way(from: here, to: entry.cause.place!, by: hints.facts.compass) + (entry.count > 1 ? " - the nearest of \(entry.count)" : ""))
                return places.count == 1 && kinds.count == 1 ? text : "• " + sentence(short(entry.cause) + ": " + text.prefix(1).lowercased() + text.dropFirst())
            }
            turns.append(Turn(ask: "Where?", answer: lines.joined(separator: "\n")))
        }
        for entry in kinds where !entry.cause.done {
            if case .keypad(let number) = entry.cause.kind { turns.append(Turn(ask: "What is the number?", answer: "\(number).")) }
        }
        var asked: Set<Int> = []
        for entry in kinds {
            guard case .lies(let lying)? = hints.key(for: entry.cause), let first = lying.first, asked.insert(first.slot).inserted else { continue }
            let more = lying.count > 1 ? " - the nearest of \(lying.count)" : ""
            turns.append(Turn(ask: "Where is “\(first.name)”?", answer: sentence(way(from: here, to: first.place, by: hints.facts.compass) + (first.carried ? ", carried by an enemy" : "") + more)))
        }
        return turns
    }

    /// A word for the thing in the list of places.
    private static func short(_ cause: LevelHints.Cause) -> String {
        switch cause.kind {
        case .lever: return "lever"
        case .target: return "target"
        case .lock(let name): return name.isEmpty ? "lock" : "lock for “\(name)”"
        case .keypad: return "keypad"
        case .pickup(let name), .itemPickedUp(let name): return name.isEmpty ? "pickup" : "“\(name)”"
        case .enemyKilled: return "the enemy"
        default: return "spot"
        }
    }

    /// "where you saved", "where the level starts": what every direction is counted from.
    public static func origin(_ facts: LevelFacts) -> String {
        facts.here ? "where you saved" : "where the level starts"
    }
}
