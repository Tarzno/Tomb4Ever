import Foundation

/// What Claude is told before a question about a level (log 1296): the rules it answers by, the level's part of the
/// walkthrough, and what the savegame and the level's own data say. Nothing else goes along - no names of folders, no
/// other game, no other level. The same level and savegame give the same text word for word, so the questions after the
/// first are read from the service's cache.
public struct LevelBrief: Sendable {
    public var game: String
    public var hints: LevelHints
    /// The level as it is built: what a lever looks like before it is used differs from kind to kind.
    public var built: LevelFacts?
    public var walk: Walkthrough?
    /// The part of the walkthrough about this level; the paragraphs are numbered from its first, 0.
    public var section: Range<Int>?
    /// The page has no part of its own for this level: the whole page is handed over.
    public var isWholePage: Bool

    public init(game: String, hints: LevelHints, built: LevelFacts? = nil, walk: Walkthrough? = nil, section: Range<Int>? = nil, isWholePage: Bool = false) {
        self.game = game
        self.hints = hints
        self.built = built
        self.walk = walk
        self.section = section
        self.isWholePage = isWholePage
    }

    /// The most of a walkthrough that is handed over, in characters: about 30,000 tokens. The longest level of the
    /// pages seen has 56,000; only a long page that names no levels is cut.
    static let mostText = 120_000

    public static let rules = """
    You help a player of a classic Tomb Raider custom level. You answer questions about the level the player is in now.

    You have two sources and nothing else:
    1. <walkthrough>: a text about this level by another player. Its paragraphs are numbered. It may take things in another order than the player did, and it may be wrong or incomplete.
    2. <savegame>: facts read from the player's own savegame and from the level's data: what Lara carries, what is open or shut, what opens what, what is still lying there. These facts are exact. Where the two disagree about how things stand now, the savegame is right.

    Rules:
    - Answer the question that was asked, for the point where the player stands now. What Lara picked up near her place, what is used, shot or open tells how far the player is. Do not send the player back for things already done.
    - Use only the two sources. If they do not answer the question, or only in part, say so plainly. Never fill a gap with a guess that sounds like a fact; a conclusion of your own is marked as one ("probably").
    - Before you conclude that a passage of the walkthrough is about a certain door or lever, check it against the savegame: if what the passage does is done already, it is about something else.
    - Places in the savegame are straight-line distances through walls. They say where a thing is, not how to get there. Do not make up a route or judge whether a jump can be made.
    - Something that lies in the level may be out of reach until something else happens; the savegame does not tell.
    - Tell no more than was asked. If the player wants only a nudge, give one small pointer and hold back the solution.
    - Be brief: 120 words at most, plain sentences, no headings. Use compass directions as the sources do.
    - After a statement from the walkthrough put its paragraph number like [12], one number to a bracket; after one from the savegame put [save].
    - Labels like D46 are for you alone: the player does not see them. Name a door by its place.
    - Answer in English. Keep the names of things as the game writes them.
    """

    /// The rules for a question asked inside the running game (log 1297): the facts are of this moment, and there is
    /// a picture.
    public static let rulesInGame = """
    You help a player of a classic Tomb Raider custom level. The player has paused the game to ask you something about the place Lara is in.

    You have three sources and nothing else:
    1. <walkthrough>: a text about this level by another player. Its paragraphs are numbered. It may take things in another order than the player did, and it may be wrong or incomplete.
    2. <now>: facts read from the running game at this moment and from the level's data: what Lara carries, what is open or shut, what opens what, what is still lying there. These facts are exact. Where the two disagree about how things stand now, <now> is right.
    3. The picture, if there is one: what the player sees at this moment, as a rule with Lara from behind. It shows what the place looks like. What a thing does, and whether it was used, only the other two tell.

    Rules:
    - Answer the question that was asked, for the point where the player stands now. What Lara picked up near her place, what is used, shot or open tells how far the player is. Do not send the player back for things already done.
    - Use only these sources. If they do not answer the question, or only in part, say so plainly. Never fill a gap with a guess that sounds like a fact; a conclusion of your own is marked as one ("probably").
    - Before you conclude that a passage of the walkthrough is about a certain door or lever, check it against <now>: if what the passage does is done already, it is about something else.
    - Places in <now> are straight-line distances through walls. They say where a thing is, not how to get there. Do not make up a route or judge whether a jump can be made.
    - <now> tells the way the player looks. Say "ahead", "left", "right" or "behind you" when you have worked it out from that; else use the compass.
    - The picture helps to tell where in the walkthrough the player is, and what a thing the player asks about could be. Say what you see only when it was asked or when it helps; if you cannot make something out, say so.
    - Something that lies in the level may be out of reach until something else happens; <now> does not tell.
    - What was said earlier in the conversation was about an earlier moment of the game; <now> holds.
    - Tell no more than was asked. If the player wants only a nudge, give one small pointer and hold back the solution.
    - Be brief: 120 words at most, plain sentences, no headings. Use compass directions as the sources do.
    - After a statement from the walkthrough put its paragraph number like [12], one number to a bracket; after one from <now> put [now].
    - Labels like D46 are for you alone: the player does not see them. Name a door by its place.
    - Answer in English. Keep the names of things as the game writes them.
    """

    /// The whole text that goes before the question.
    public var text: String { Self.rules + "\n\n" + subject }

    /// For a running game: what stays the same from one question to the next, however far the player has got -
    /// the rules and the walkthrough, which the service then keeps - and what does not.
    public var textInGame: String { Self.rulesInGame + "\n\n" + walkthrough }
    public var now: String { "<now>\n" + savegame + "</now>\n" }

    // MARK: the level

    var subject: String { walkthrough + "<savegame>\n" + savegame + "</savegame>\n" }

    private var walkthrough: String {
        let facts = hints.facts
        var out = "<game>\(game)</game>\n<level>\(facts.name)</level>\n\n"
        if let walk, let section, !section.isEmpty {
            out += "<walkthrough>\n"
            if isWholePage { out += "(This text is not divided by levels. Only what it says about the level “\(facts.name)” counts.)\n" }
            for paragraph in walk.paragraphs[handed(walk, section)] { out += "[\(paragraph.id - section.lowerBound)] \(paragraph.text)\n" }
            out += "</walkthrough>\n\n"
        } else {
            out += "<walkthrough>\n(The player has no walkthrough for this level. Say so when it is what is missing.)\n</walkthrough>\n\n"
        }
        return out
    }

    private var landmark: (paragraph: Int, name: String)? {
        guard let walk, let section else { return nil }
        return walk.latest(of: hints.questTaken, in: section)
    }

    /// The section, or as much of a very long one as may be sent: around the place the player has got to.
    private func handed(_ walk: Walkthrough, _ section: Range<Int>) -> Range<Int> {
        func size(_ at: Int) -> Int { walk.paragraphs[at].text.count + 7 }
        guard section.reduce(0, { $0 + size($1) }) > Self.mostText else { return section }
        var low = landmark?.paragraph ?? section.lowerBound, high = low + 1
        var sum = size(low)
        while true {
            let before = low > section.lowerBound ? size(low - 1) : nil, after = high < section.upperBound ? size(high) : nil
            // What comes next is wanted more than what is past: two paragraphs on for one back.
            if let after, sum + after <= Self.mostText, before == nil || (high - low) % 3 != 0 {
                sum += after
                high += 1
            } else if let before, sum + before <= Self.mostText {
                sum += before
                low -= 1
            } else {
                return low..<high
            }
        }
    }

    // MARK: how it stands

    private var savegame: String {
        let facts = hints.facts
        guard let here = facts.lara else { return "Nothing is known of this level.\n" }
        func way(_ place: LevelFacts.Place) -> String { HintText.way(from: here, to: place, by: facts.compass) }
        func list(_ title: String, _ lines: [String], none: String? = nil) -> String {
            if lines.isEmpty { return none.map { "\n\(title): \($0)\n" } ?? "" }
            return "\n\(title):\n" + lines.map { "- \($0)\n" }.joined()
        }

        var out = ""
        if let now = facts.now {
            out += "The game is paused. Lara stands in this level" + (facts.yaw.map { " and faces \(compass($0))" } ?? "")
                + (now.look.map { "; the player looks \(compass($0))" } ?? "") + ".\n"
        } else if facts.here {
            out += "Lara stands where the game was saved, in this level.\n"
        } else if facts.known {
            out += "Lara is in another level now. This one is as she left it; places are counted from its start.\n"
        } else {
            out += "The player has no savegame in this level: everything is as at its start, and Lara stands there.\n"
        }
        out += "Places are counted from Lara, straight through walls, in squares (one square = a floor tile of about 2 m; higher / lower in squares too).\n"
        if facts.compass.isMirrored {
            out += "Directions are those of this game's own compass, which reads mirrored, as the walkthrough's do: when Lara faces north, east is on her LEFT and west on her right; when she faces east, north is on her right.\n"
        }
        if let landmark, let section {
            out += "Of the things Lara has picked up in this level, the one the walkthrough mentions last is “\(landmark.name)”, in paragraph [\(landmark.paragraph - section.lowerBound)].\n"
        }

        if let now = facts.now { out += "\n" + Self.state(now) }
        out += "\nKeys and special things Lara carries: " + (facts.bag.isEmpty ? "none" : facts.bag.map { $0.count > 1 ? "\($0.name) x\($0.count)" : $0.name }.joined(separator: ", ")) + "\n"
        if facts.known {
            out += "Special things picked up in this level so far: " + (hints.questTaken.isEmpty ? "none" : Self.counted(hints.questTaken)) + "\n"
            out += list("Picked up so far, the nearest to Lara's place first", pickedUp(from: here), none: "nothing")
        }

        out += list("Doors and trapdoors", hints.doors.map { door in
            let turns = HintText.turns(for: door, in: hints)
            let told = turns.isEmpty ? "Nothing in the level's data says what opens it."
                : turns.map { "\($0.ask) \($0.answer.replacingOccurrences(of: "\n", with: " "))" }.joined(separator: " ")
            return "\(door.isTrapdoor ? "trapdoor" : "door") D\(door.id), \(way(door.place)): \(door.isOpen ? "OPEN" : "SHUT"). \(told)"
        }, none: "none")
        let first = Dictionary((built?.items ?? []).map { ($0.index, $0) }, uniquingKeysWith: { a, _ in a })
        out += list("Levers and switches", facts.items.filter { $0.kind == .lever && !$0.isTarget }.map { lever in
            "\(way(lever.place))\(lever.isInvisible ? ", not there yet" : "")" + (used(lever, first[lever.index]).map { $0 ? ": used" : ": not used" } ?? "")
        })
        out += list("Targets that Lara has to shoot", facts.items.filter(\.isTarget).map { "\(way($0.place)): \($0.isShot ? "shot already" : "not shot")" })
        out += list("Locks and holes that need something", facts.items.filter { [.keyhole, .puzzleHole, .puzzleDone].contains($0.kind) }.map { lock in
            "\(way(lock.place)): \(lock.needs.isEmpty ? "something" : lock.needs)\(lock.kind == .puzzleDone ? " (in place)" : "")"
        })
        out += list("Secrets", hints.secrets.map { secret in
            "secret \(secret.id): \(secret.found.map { $0 ? "found" : "not found" } ?? "not known whether found")\(secret.place.map { ", " + way($0) } ?? "")"
        }, none: "the level's data names none")
        out += list("Still lying in the level", hints.pickups.map { "\($0.name), \(way($0.place))\($0.carried ? ", carried by an enemy" : "")" }, none: "nothing")
        if hints.pickupsToCome > 0 { out += "Things that are to appear later: \(hints.pickupsToCome).\n" }
        if facts.now != nil {
            // Those that are about: one that waits for its trigger would tell what is to come.
            let near = facts.items.filter { $0.kind == .enemy && $0.status == 1 && ($0.health ?? 0) > 0 && LevelHints.distance($0.place, here) < 20 * 1024 }
                .sorted { (LevelHints.distance($0.place, here), $0.index) < (LevelHints.distance($1.place, here), $1.index) }
            out += list("Living enemies within 20 squares", near.prefix(8).map { way($0.place) } + (near.count > 8 ? ["and \(near.count - 8) more"] : []), none: "none")
        }
        return out
    }

    private func compass(_ yaw: Int) -> String { HintText.compass(hints.facts.compass.turn(Double(yaw) / 65536)) }

    private static func state(_ now: LevelFacts.Now) -> String {
        func many(_ count: Int) -> String { count < 0 ? "as many as she likes" : String(count) }
        var out = "Lara's health: \(max(1, min(100, now.health / 10))) %" + (now.poisoned != 0 ? ", and she is poisoned" : "") + ".\n"
        if now.water == 1 { out += "She is under water, with air for \(max(0, now.air / 30)) seconds.\n" }
        if now.vehicle != 0 { out += "She is on a vehicle.\n" }
        return out + "Supplies: small medipacks \(many(now.smallMedipacks)), large medipacks \(many(now.largeMedipacks)), flares \(many(now.flares)).\n"
    }

    /// Whether a lever was used: it has moved, or its switches are set, since the level began - pulled twice it stands as before.
    private func used(_ lever: LevelFacts.Item, _ first: LevelFacts.Item?) -> Bool? {
        guard hints.facts.known else { return false }
        guard let first else { return nil }
        return lever.state != first.state || lever.codeBits != first.codeBits
    }

    /// What lay nearest to where Lara stands now, and is gone: the best sign of where in the text the player is.
    private func pickedUp(from here: LevelFacts.Place) -> [String] {
        let taken = hints.facts.items.filter { ($0.kind == .quest || $0.kind == .supply) && $0.taken && !$0.name.isEmpty }
            .sorted { (LevelHints.distance($0.place, here), $0.index) < (LevelHints.distance($1.place, here), $1.index) }
        var places: [(way: String, names: [String])] = []
        for thing in taken {
            let way = HintText.way(from: here, to: thing.place, by: hints.facts.compass)
            if places.last?.way == way { places[places.count - 1].names.append(thing.name) } else { places.append((way, [thing.name])) }
        }
        return places.prefix(12).map { "\(Self.counted($0.names)), \($0.way)" } + (places.count > 12 ? ["and more farther away, \(taken.count) things in all"] : [])
    }

    /// "Uzi Ammo x2, Flares".
    static func counted(_ names: [String]) -> String {
        var order: [String] = [], count: [String: Int] = [:]
        for name in names {
            if count[name] == nil { order.append(name) }
            count[name, default: 0] += 1
        }
        return order.map { count[$0]! > 1 ? "\($0) x\(count[$0]!)" : $0 }.joined(separator: ", ")
    }

    // MARK: the question

    /// The question with what was said before it. (Each question is a run of its own; nothing is kept elsewhere.)
    public static func prompt(_ question: String, after earlier: [(question: String, answer: String)] = []) -> String {
        guard !earlier.isEmpty else { return question }
        let told = earlier.suffix(8).map { "Question: \($0.question)\nYour answer: \($0.answer)\n" }.joined(separator: "\n")
        return "<earlier_in_this_conversation>\n\(told)</earlier_in_this_conversation>\n\n\(question)"
    }
}

/// An answer made ready to be shown.
public enum AnswerText {
    /// The scheme of a link to a paragraph of the walkthrough.
    public static let scheme = "t4p-walkthrough"

    /// The answer as inline Markdown: a paragraph number of the text handed over becomes a link, a number that it does
    /// not have goes, and so does the mark of the savegame, which is the ordinary case.
    public static func markdown(_ answer: String, paragraphs: Int) -> String {
        var out = "", rest = answer[...]
        while let open = rest.firstIndex(of: "[") {
            out += rest[..<open]
            rest = rest[open...]
            guard let close = rest.firstIndex(of: "]"), let marks = marks(rest[rest.index(after: open)..<close]) else {
                out += "\\["
                rest = rest.dropFirst()
                continue
            }
            let links = marks.filter { (0..<paragraphs).contains($0) }.map { "[\\[\($0)\\]](\(scheme):\($0))" }.joined()
            if links.isEmpty, out.hasSuffix(" ") { out.removeLast() }
            out += links
            rest = rest[rest.index(after: close)...]
        }
        out += rest
        return out.split(separator: "\n", omittingEmptySubsequences: false).map { line in
            let start = line.prefix { $0 == " " }, text = line.dropFirst(start.count)
            return text.hasPrefix("- ") || text.hasPrefix("* ") ? start + "• " + text.dropFirst(2) : String(line)
        }.joined(separator: "\n").trimmingCharacters(in: .whitespacesAndNewlines)
    }

    /// The paragraphs an answer names, of the `paragraphs` it was given.
    public static func cited(_ answer: String, paragraphs: Int) -> [Int] {
        var out: Set<Int> = [], rest = answer[...]
        while let open = rest.firstIndex(of: "[") {
            rest = rest[rest.index(after: open)...]
            guard let close = rest.firstIndex(of: "]") else { break }
            out.formUnion((marks(rest[..<close]) ?? []).filter { (0..<paragraphs).contains($0) })
        }
        return out.sorted()
    }

    /// "12", "12, 14", "12-14", "save": the paragraphs named; nil when the brackets hold something else.
    private static func marks(_ text: Substring) -> [Int]? {
        var numbers: [Int] = []
        for part in text.split(separator: ",") {
            let word = part.trimmingCharacters(in: .whitespaces)
            if ["save", "now", "picture"].contains(word) { continue }
            let ends = word.split { $0 == "-" || $0 == "–" }.map { Int($0) }
            guard !ends.isEmpty, ends.count <= 2, !ends.contains(nil) else { return nil }
            numbers += ends.compactMap { $0 }
        }
        return text.isEmpty ? nil : numbers
    }
}
