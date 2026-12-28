import Foundation

/// What a level holds and how it stands in a savegame, as the engine reads it
/// (`tomb4ever-cli PATH=<game> FACTS=<slot>` - `tomb4/level_facts.cpp`, log 1294). The engine loads the
/// level with no window, no sound and without writing anything, so this may be asked while a game runs.
/// Nothing is judged here; `LevelHints` makes answers of it.
public struct LevelFacts: Decodable, Equatable, Sendable {
    /// A place in the level, in the engine's units: 1024 to a square, x grows to the east, z to the north, y DOWN.
    public struct Place: Decodable, Equatable, Hashable, Sendable {
        public var room: Int
        public var x: Int
        public var y: Int
        public var z: Int

        public init(room: Int, x: Int, y: Int, z: Int) {
            self.room = room
            self.x = x
            self.y = y
            self.z = z
        }

        public init(from decoder: Decoder) throws {
            var list = try decoder.unkeyedContainer()
            room = try list.decode(Int.self)
            x = try list.decode(Int.self)
            y = try list.decode(Int.self)
            z = try list.decode(Int.self)
        }
    }

    public enum Kind: String, Decodable, Sendable {
        case quest, supply, door, handDoor = "hand_door", trapdoor, handTrapdoor = "hand_trapdoor"
        case lever = "switch", keyhole, puzzleHole = "puzzlehole", puzzleDone = "puzzledone", keypad, pushable, enemy, other

        public init(from decoder: Decoder) throws {
            self = Kind(rawValue: try decoder.singleValueContainer().decode(String.self)) ?? .other
        }
    }

    public struct Item: Decodable, Equatable, Sendable {
        public var index: Int
        /// The object's slot number (TR4's own list).
        public var slot: Int
        public var kind: Kind
        public var place: Place
        public var flags: Int
        public var state: Int
        public var status: Int
        public var ocb: Int
        /// The item an enemy drops.
        public var carries: Int?
        /// A thing to pick up: the game's own name for it.
        public var name: String
        public var taken: Bool
        /// A lock: the slot of the object that fits, and its name.
        public var fits: Int?
        public var needs: String
        /// An enemy's hit points.
        public var health: Int?

        enum CodingKeys: String, CodingKey {
            case index = "i", slot, kind, place = "at", flags, state, status, ocb, carries, name, taken, fits, needs, health = "hp"
        }

        public init(from decoder: Decoder) throws {
            let values = try decoder.container(keyedBy: CodingKeys.self)
            index = try values.decode(Int.self, forKey: .index)
            slot = try values.decode(Int.self, forKey: .slot)
            kind = try values.decodeIfPresent(Kind.self, forKey: .kind) ?? .other
            place = try values.decode(Place.self, forKey: .place)
            flags = try values.decode(Int.self, forKey: .flags)
            state = try values.decode(Int.self, forKey: .state)
            status = try values.decode(Int.self, forKey: .status)
            ocb = try values.decodeIfPresent(Int.self, forKey: .ocb) ?? 0
            carries = try values.decodeIfPresent(Int.self, forKey: .carries)
            name = LevelFacts.text(try values.decodeIfPresent(String.self, forKey: .name))
            taken = try values.decodeIfPresent(Int.self, forKey: .taken) == 1
            fits = try values.decodeIfPresent(Int.self, forKey: .fits)
            needs = LevelFacts.text(try values.decodeIfPresent(String.self, forKey: .needs))
            health = try values.decodeIfPresent(Int.self, forKey: .health)
        }

        /// The object flags' bits (`IFL_...` in the engine).
        public var isGone: Bool { flags & 0x8000 != 0 }
        public var isPlacedOpen: Bool { flags & 0x4000 != 0 }
        public var codeBits: Int { (flags >> 9) & 0x1F }
        public var isInvisible: Bool { status == 3 }
        /// A thing on a wall or under a ceiling that Lara shoots (SWITCH_TYPE7 and 8); the engine counts it among the levers.
        public var isTarget: Bool { kind == .lever && (slot == 312 || slot == 313) }
        /// It was shot: it can be only once.
        public var isShot: Bool { isTarget && codeBits == 31 && flags & 0x40 != 0 }
    }

    /// A trigger of the floor (`trigger_types` and `trigobj_types` in the engine's types.h).
    public struct Trigger: Decodable, Equatable, Sendable {
        public enum Kind: Int, Sendable {
            case walk, pad, lever, key, pickup, heavy, antiPad, combat, dummy, anti, heavySwitch, heavyAnti, condition
        }

        public struct Act: Decodable, Equatable, Sendable {
            public var what: Int
            public var value: Int
            public var extra: Int?

            public init(what: Int, value: Int, extra: Int? = nil) {
                self.what = what
                self.value = value
                self.extra = extra
            }

            public init(from decoder: Decoder) throws {
                var list = try decoder.unkeyedContainer()
                what = try list.decode(Int.self)
                value = try list.decode(Int.self)
                extra = list.isAtEnd ? nil : try list.decode(Int.self)
            }
        }

        public struct Square: Decodable, Equatable, Sendable {
            public var x: Int
            public var z: Int
            public var floor: Int

            public init(from decoder: Decoder) throws {
                var list = try decoder.unkeyedContainer()
                x = try list.decode(Int.self)
                z = try list.decode(Int.self)
                floor = try list.decode(Int.self)
            }
        }

        public var room: Int
        public var type: Int
        public var setup: Int
        public var condition: Int?
        public var acts: [Act]
        public var squares: [Square]

        enum CodingKeys: String, CodingKey { case room, type, setup, condition = "cond", acts = "do", squares = "on" }

        public var kind: Kind? { Kind(rawValue: type) }
        public var seconds: Int { Int(Int8(truncatingIfNeeded: setup & 0xFF)) }
        public var mask: Int { (setup >> 9) & 0x1F }
    }

    /// One step of a TRNG TriggerGroup: [plugin, flags, object, timer, item].
    public struct Step: Decodable, Equatable, Sendable {
        public var plugin: Int
        public var flags: Int
        public var object: Int
        public var timer: Int
        public var item: Int

        public init(from decoder: Decoder) throws {
            var list = try decoder.unkeyedContainer()
            plugin = try list.decode(Int.self)
            flags = try list.decode(Int.self)
            object = try list.decode(Int.self)
            timer = try list.decode(Int.self)
            item = try list.decode(Int.self)
        }

        var isCommand: Bool { flags & 3 == 3 }
        public var isCondition: Bool { !isCommand && flags & 0x8000 != 0 }
        public var isAction: Bool { !isCommand && flags & 0xC000 == 0x4000 }
        public var isFlipeffect: Bool { !isCommand && flags & 0xE000 == 0x2000 }
    }

    /// A TRNG GlobalTrigger: `group` is performed when its event happens.
    public struct Global: Decodable, Equatable, Sendable {
        public var id: Int
        public var type: Int
        public var param: Int
        public var group: Int
        public var item: Int?
        public var name: String?

        enum CodingKeys: String, CodingKey { case id, type, param, group = "do", item, name }
    }

    /// Something Lara carries: [slot, how many, name].
    public struct Carried: Decodable, Equatable, Sendable {
        public var slot: Int
        public var count: Int
        public var name: String

        public init(from decoder: Decoder) throws {
            var list = try decoder.unkeyedContainer()
            slot = try list.decode(Int.self)
            count = try list.decode(Int.self)
            name = LevelFacts.text(try list.decode(String.self))
        }
    }

    /// What only a running game tells (`T4PFactsNow`, log 1297): how Lara is at this moment.
    public struct Now: Decodable, Equatable, Sendable {
        /// Of 1000.
        public var health: Int
        /// Frames, 30 to a second.
        public var air: Int
        /// `lara_water_status`: 1 under water.
        public var water: Int
        public var poisoned: Int
        public var vehicle: Int
        /// -1: as many as she likes.
        public var smallMedipacks: Int
        public var largeMedipacks: Int
        public var flares: Int
        /// The way the player looks, as `yaw`.
        public var look: Int?

        enum CodingKeys: String, CodingKey {
            case health = "hp", air, water, poisoned, vehicle, smallMedipacks = "small", largeMedipacks = "large", flares, look
        }
    }

    /// How the game's own compass names the ways of the level (engine: `compass_sense.cpp`, log 1351): the letter under
    /// the needle's red end while Lara faces that way. In most games north is where z grows and east where x grows; a
    /// few turn the needle the other way round or have another needle.
    public struct Compass: Decodable, Equatable, Sendable {
        public enum Way: String, Decodable, Sendable {
            case zUp = "+z", xUp = "+x", zDown = "-z", xDown = "-x"
            /// In quarter turns, as `yaw` counts.
            var quarter: Int {
                switch self { case .zUp: 0; case .xUp: 1; case .zDown: 2; case .xDown: 3 }
            }
        }
        public var north: Way
        public var east: Way

        public static let usual = Compass(north: .zUp, east: .xUp)

        public init(north: Way, east: Way) { self.north = north; self.east = east }

        public init(from decoder: Decoder) throws {
            var list = try decoder.unkeyedContainer()
            (north, east) = (try list.decode(Way.self), try list.decode(Way.self))
            guard (north.quarter + east.quarter) % 2 == 1 else {
                throw DecodingError.dataCorruptedError(in: list, debugDescription: "north and east on one line")
            }
        }

        /// Facing north, she has east on her left.
        public var isMirrored: Bool { (north.quarter + 1) % 4 != east.quarter }

        /// A direction by the compass, from one in the level's own terms: a part of a whole turn, 0 where z grows and
        /// 0.25 where x grows; back comes 0 for north and 0.25 for east.
        public func turn(_ turn: Double) -> Double {
            let fromNorth = turn - Double(north.quarter) / 4
            return isMirrored ? -fromNorth : fromNorth
        }
    }

    /// The slot asked for; -1 for a level as it is built, and for a running game.
    public var slot: Int
    public var level: Int
    public var name: String
    /// The savegame knows this level: what stands here is the player's own game.
    public var known: Bool
    /// The savegame was made in this level.
    public var here: Bool
    /// Where Lara stands: where the game was saved, or where the level starts.
    public var lara: Place?
    /// The way she faces: 65536 to a turn, 0 where z grows, 16384 where x grows.
    public var yaw: Int?
    public var compass: Compass
    /// Only from a running game.
    public var now: Now?
    /// The numbers of the secrets found since Lara came into the level, one bit each.
    public var secrets: Int?
    /// The keys, puzzle pieces and tools Lara carries.
    public var bag: [Carried]
    /// Each room: x, z, lowest floor, highest ceiling, squares along z, squares along x, flags, its flipped twin.
    public var rooms: [[Int]]
    public var items: [Item]
    public var triggers: [Trigger]
    public var groups: [String: [Step]]
    public var globals: [Global]
    public var organizers: [String: [Int]]

    enum CodingKeys: String, CodingKey {
        case slot, level, name, known, here, lara, yaw, compass, now, secrets, bag, rooms, items, triggers, groups, globals, organizers
    }

    public init(from decoder: Decoder) throws {
        let values = try decoder.container(keyedBy: CodingKeys.self)
        slot = try values.decode(Int.self, forKey: .slot)
        level = try values.decode(Int.self, forKey: .level)
        name = Self.text(try values.decodeIfPresent(String.self, forKey: .name))
        known = try values.decode(Bool.self, forKey: .known)
        here = try values.decode(Bool.self, forKey: .here)
        lara = try values.decodeIfPresent(Place.self, forKey: .lara)
        yaw = try values.decodeIfPresent(Int.self, forKey: .yaw)
        // A level without a compass, or an engine from before log 1351, tells none.
        compass = (try? values.decodeIfPresent(Compass.self, forKey: .compass)) ?? .usual
        now = try values.decodeIfPresent(Now.self, forKey: .now)
        secrets = try values.decodeIfPresent(Int.self, forKey: .secrets)
        bag = try values.decodeIfPresent([Carried].self, forKey: .bag) ?? []
        rooms = try values.decode([[Int]].self, forKey: .rooms)
        items = try values.decode([Item].self, forKey: .items)
        triggers = try values.decode([Trigger].self, forKey: .triggers)
        groups = try values.decodeIfPresent([String: [Step]].self, forKey: .groups) ?? [:]
        globals = try values.decodeIfPresent([Global].self, forKey: .globals) ?? []
        organizers = try values.decodeIfPresent([String: [Int]].self, forKey: .organizers) ?? [:]
    }

    static func text(_ text: String?) -> String {
        // On one line, and without the frames some games draw around a name.
        EngineText.decoded(text ?? "").split { $0.isWhitespace }
            .filter { word in word.contains { $0.isLetter || $0.isNumber } || word == "-" || word == "&" }
            .joined(separator: " ")
    }

    /// The middle of a trigger's square.
    public func place(of square: Trigger.Square, in room: Int) -> Place? {
        guard rooms.indices.contains(room), rooms[room].count >= 2 else { return nil }
        return Place(room: room, x: rooms[room][0] + square.x * 1024 + 512, y: square.floor * 256, z: rooms[room][1] + square.z * 1024 + 512)
    }

    // MARK: the engine

    public static let marker = "T4P_FACTS: "

    public static func parse(output: Data) throws -> LevelFacts {
        // The run prints its log too, in whatever bytes the game's texts have; the answer is the last such line.
        let mark = Data(("\n" + marker).utf8)
        var body = output[...]
        if let range = output.range(of: mark, options: .backwards) {
            body = output[range.upperBound...]
        } else if output.starts(with: Data(marker.utf8)) {
            body = output.dropFirst(marker.utf8.count)
        } else {
            throw EngineInfo.Problem.noAnswer("no answer line")
        }
        if let end = body.firstIndex(of: 0x0A) { body = body[..<end] }
        let data = Data(body)
        struct Failure: Decodable { var error: String }
        if let failure = try? JSONDecoder().decode(Failure.self, from: data) {
            throw EngineInfo.Problem.engine(failure.error.trimmingCharacters(in: .whitespacesAndNewlines))
        }
        do {
            return try JSONDecoder().decode(LevelFacts.self, from: data)
        } catch {
            throw EngineInfo.Problem.noAnswer("unreadable answer")
        }
    }

    /// Asks the engine: `slot` alone for the level of that savegame, `level` too for another level as that
    /// savegame remembers it, `level` alone for the level as it is built. About half a second.
    public static func read(_ game: GameFolder, slot: Int?, level: Int? = nil, install: EngineInstall,
                            patience: TimeInterval = 60) throws -> LevelFacts {
        let process = Process()
        process.executableURL = install.binary
        process.currentDirectoryURL = install.workingDirectory
        process.arguments = ["PATH=" + game.root.path + "/", "FACTS=" + (slot.map(String.init) ?? "") + (level.map { ":\($0)" } ?? "")]
        let output = Pipe()
        process.standardOutput = output
        process.standardError = FileHandle.nullDevice
        do {
            try process.run()
        } catch {
            throw EngineInfo.Problem.noAnswer(error.localizedDescription)
        }
        // A level that never comes up must not hold the pane for ever; only this run is ended.
        let watchdog = DispatchWorkItem { if process.isRunning { process.terminate() } }
        DispatchQueue.global().asyncAfter(deadline: .now() + patience, execute: watchdog)
        let said = output.fileHandleForReading.readDataToEndOfFile()
        process.waitUntilExit()
        watchdog.cancel()
        return try parse(output: said)
    }
}
