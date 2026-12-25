import Foundation

/// furr_syntax.py: the FURR flipeffects of a TREP exe. FURR compiles a script command to a run of machine code with its
/// arguments patched in; a syntax file lists, per command, that code as hex with the places of up to two arguments. The exe's
/// flipeffect table (0xC1000, 1024 slots, effects 47..1070) points at runs of such commands, which are matched back against the syntax file.
/// The Python's ways of cutting and comparing are kept exactly - its results are what the engine's FURR layer was built on.
enum FurrSyntax {
    static let maxNops = 128
    static let flipeffectTableAddress = 0xC1000
    static let flipeffectDataAddress = 0xC3100
    static let racetimerEventDataAddress = 0x0010_1000
    static let racetimerEventNotify: [UInt8] = [0xFF, 0x05, 0x46, 0x77, 0x7F, 0x00]
    static let racetimerEventStart: [UInt8] = [0x81, 0x3D, 0x46, 0x77, 0x7F, 0x00]
    static let firstCustomFlipeffect = 47, lastCustomFlipeffect = 512
    static let flipeffectTableSlots = 1024, flipeffectDataEnd = 0x7DF00

    struct Opcode {
        var byteArrays: [[UInt8]]
        var functionName: String
        var reverseArgs: Bool
        var addressTable: [Int]
        var totalLength: Int
        var firstArgType: String?
        var secondArgType: String?
        var thirdArgType: String?
        var argPositions: [Int] = []
        var assembly: [UInt8] = []
    }

    private static func hex(_ text: String) throws -> [UInt8] {
        let digits = Array(text.utf8)
        guard digits.count % 2 == 0 else { throw ExtractorError.broke("ValueError: non-hexadecimal number found in fromhex() arg") }
        var out: [UInt8] = []
        out.reserveCapacity(digits.count / 2)
        for i in stride(from: 0, to: digits.count, by: 2) {
            guard let byte = UInt8(String(decoding: digits[i..<i + 2], as: UTF8.self), radix: 16), digits[i] != 0x2B, digits[i] != 0x2D else {
                throw ExtractorError.broke("ValueError: non-hexadecimal number found in fromhex() arg")
            }
            out.append(byte)
        }
        return out
    }

    static func baseAddress(_ remapped: Bool) -> Int { remapped ? 12_669_184 : 8_474_880 }

    static func oneshotOpcode(_ remapped: Bool) -> [[UInt8]] {
        [remapped ? [0x53, 0x51, 0xB9, 0x00, 0x00, 0xD9, 0x00, 0xBB] : [0x53, 0x51, 0xB9, 0x00, 0x00, 0x99, 0x00, 0xBB],
         [0x2F, 0x00, 0x00, 0x00],
         [0x83, 0xEB, 0x2F, 0xC6, 0x04, 0x19, 0x01, 0x59, 0x5B, 0x66, 0xC7, 0x05, 0xFE, 0xCB, 0x4A, 0x00],
         [0x2F, 0x00]]
    }

    /// split_byte_array: the pieces before, at and between the given places. (The Python marks it "re-examine": the places
    /// are taken in the order given, not sorted, and a place before the running start cuts backwards.)
    static func split(_ bytes: [UInt8], positions: [Int], sizes: [Int]) -> [[UInt8]] {
        var result: [[UInt8]] = []
        var start = 0
        for (position, size) in zip(positions, sizes) {
            if position > start { result.append(Py.slice(bytes, start, position)) }
            result.append(Py.slice(bytes, position, position + size))
            start = position + size
        }
        if start < bytes.count { result.append(Py.slice(bytes, start, nil)) }
        return result
    }

    static func size(ofType type: String?) throws -> Int? {
        switch type {
        case "ASSIGN_BYTE", "SIGNEDBYTE", "UNSIGNEDBYTE": return 1
        case "ASSIGN_INTEGER", "SIGNEDINTEGER", "UNSIGNEDINTEGER": return 2
        case "ASSIGN_LONG", "LONG", "ADDRESS", "FLIPEFFECT", "TIME", "ASSIGN_HEX": return 4
        case nil: return nil
        default: throw ExtractorError.broke("NameError: Unknown type")
        }
    }

    /// read_arg. `arg` is nil where the Python still holds its empty string (no bytes were cut out for it).
    static func readArg(_ arg: [UInt8]?, _ type: String?) throws -> PyValue {
        guard let type else { return .none }
        guard let width = try size(ofType: type) else { return .none }
        guard let arg else { throw ExtractorError.broke("TypeError: a bytes-like object is required, not 'str'") }
        guard arg.count == width else { throw ExtractorError.broke("struct.error: unpack requires a buffer of \(width) bytes") }
        let signed = type == "SIGNEDBYTE" || type == "SIGNEDINTEGER" || type == "LONG"
        return .int(Py.intLE(arg[...], signed: signed))
    }

    static func splitWithArgs(_ bytes: [UInt8], _ firstType: String?, _ secondType: String?, _ firstPosition: Int, _ secondPosition: Int,
                              _ firstIsLocalOffset: Bool, _ secondIsLocalOffset: Bool, _ reverse: Bool) throws -> [[UInt8]] {
        var positions: [Int] = [], sizes: [Int] = []
        var firstPosition = firstPosition, secondPosition = secondPosition
        let firstSize = try size(ofType: firstType)
        if let firstSize {
            if firstIsLocalOffset { firstPosition -= 1 }
            positions.append(firstPosition)
            sizes.append(firstSize)
        }
        if let secondSize = try size(ofType: secondType) {
            if secondIsLocalOffset { secondPosition -= 1 }
            guard let firstSize else { throw ExtractorError.broke("TypeError: unsupported operand type(s) for +: 'int' and 'NoneType'") }
            // To work around both variants being aligned next to each other
            if secondPosition == firstPosition + firstSize {
                positions.append(secondPosition)
                sizes.append(0)
            }
            positions.append(secondPosition)
            sizes.append(secondSize)
        }
        if reverse { positions.reverse(); sizes.reverse() }
        return positions.isEmpty ? [bytes] : split(bytes, positions: positions, sizes: sizes)
    }

    /// find_all_addresses: where the `//` marks stand in a hex string, as byte offsets into the code without the marks.
    static func addresses(in text: String) -> [Int] {
        let characters = Array(text.utf8)
        var found: [Int] = []
        var counted = 0, i = 0
        while i + 1 < characters.count {
            if characters[i] == 0x2F, characters[i + 1] == 0x2F {
                found.append((i - counted) / 2)
                counted += 2
                i += 2
            } else {
                i += 1
            }
        }
        return found
    }

    static func syntaxText(_ choice: Int) -> String {
        switch choice {
        case 1: return ExtractorTables.syntaxTREP
        case 2: return ExtractorTables.syntaxEarly
        default: return ExtractorTables.syntaxT4L
        }
    }

    static func loadSyntax(_ text: String) throws -> [Opcode] {
        var opcodes: [Opcode] = []
        let whitespace: (Character) -> Bool = { $0 == " " || $0 == "\t" || $0 == "\n" || $0 == "\r" || $0 == "\u{0B}" || $0 == "\u{0C}" }
        for line in text.replacingOccurrences(of: "\r\n", with: "\n").replacingOccurrences(of: "\r", with: "\n").split(separator: "\n", omittingEmptySubsequences: false) {
            if line.hasPrefix(";") || line.hasPrefix("!") || line.allSatisfy(whitespace) { continue }
            let tokens = line.split(whereSeparator: whitespace).map(String.init)
            guard tokens.count >= 4 else { throw ExtractorError.broke("IndexError: list index out of range") }
            let addressTable = addresses(in: tokens[0])
            let assembly = tokens[0].replacingOccurrences(of: "//", with: "")
            let firstPosition = try Py.int(tokens[1]), secondPosition = try Py.int(tokens[2])
            let name = tokens[3]
            let firstIsLocalOffset = name == "CALL"          // the Python's "temporary hack"
            let firstType: String? = tokens.count > 4 ? tokens[4] : nil
            let secondType: String? = tokens.count > 5 ? tokens[5] : nil
            // A third argument stands behind the types of the first two: its place, then its type.
            let thirdPosition = tokens.count > 7 ? try Py.int(tokens[6]) : 0
            let thirdType: String? = tokens.count > 7 ? tokens[7] : nil
            let reverse = secondPosition < firstPosition && secondType != nil
            let bytes = try hex(assembly)
            let arrays = try splitWithArgs(bytes, firstType, secondType, firstPosition, secondPosition, firstIsLocalOffset, false, reverse)
            opcodes.append(Opcode(byteArrays: arrays, functionName: name, reverseArgs: reverse, addressTable: addressTable,
                                  totalLength: bytes.count, firstArgType: firstType, secondArgType: secondType, thirdArgType: thirdType,
                                  argPositions: [firstPosition, secondPosition, thirdPosition], assembly: bytes))
        }
        return opcodes
    }

    /// convert_local_addresses_to_global: each marked call address, relative in the exe, becomes the absolute one the
    /// syntax file shows - written high byte first, as the Python does.
    static func globalAddresses(_ command: [UInt8], _ basePosition: Int, _ table: [Int], _ remapped: Bool) throws -> [UInt8] {
        var out = command
        for offset in table where offset <= command.count - 4 {
            let four = Py.slice(command, offset, offset + 4)
            guard four.count == 4 else { throw ExtractorError.broke("struct.error: unpack requires a buffer of 4 bytes") }
            let local = Py.intLE(four[...], signed: false)
            let global = ((local - (remapped ? 0xFF41_3000 : 0xFF81_3000)) + 0x0002_8105 - 0x2100 + (offset - 1) + basePosition) & 0xFFFF_FFFF
            let packed: [UInt8] = [UInt8(global >> 24 & 0xFF), UInt8(global >> 16 & 0xFF), UInt8(global >> 8 & 0xFF), UInt8(global & 0xFF)]
            // bytearray slice assignment: with a negative offset the slice lies at the end
            let from = offset < 0 ? max(0, out.count + offset) : min(offset, out.count)
            let to = offset + 4 < 0 ? max(0, out.count + offset + 4) : min(offset + 4, out.count)
            out.replaceSubrange(from..<max(from, to), with: packed)
        }
        return out
    }

    private struct Possible { var opcode: Opcode; var first: [UInt8]?; var second: [UInt8]?; var third: [UInt8]? }

    private static func possibleCommands(_ f: PyFile, _ opcodes: [Opcode], _ position: Int, _ remapped: Bool) throws -> [Possible] {
        var possible: [Possible] = []
        for opcode in opcodes {
            try f.seek(position)
            let a = opcode.byteArrays
            let original = Array(f.read(opcode.totalLength))
            let fixed = try globalAddresses(original, position - flipeffectTableAddress, opcode.addressTable, remapped)
            var first: [UInt8]?, second: [UInt8]?
            // Three arguments (IF_DISTANCE's family, TRY_MOVETO_LARA): every byte outside them has to match.
            if let thirdType = opcode.thirdArgType {
                guard original.count == opcode.totalLength else { continue }
                var masked = fixed
                var args: [[UInt8]] = []
                for (at, type) in zip(opcode.argPositions, [opcode.firstArgType, opcode.secondArgType, thirdType]) {
                    let width = try size(ofType: type) ?? 0
                    args.append(Py.slice(original, at, at + width))
                    masked.replaceSubrange(at..<at + width, with: opcode.assembly[at..<at + width])
                }
                if masked == opcode.assembly { possible.append(Possible(opcode: opcode, first: args[0], second: args[1], third: args[2])) }
                continue
            }
            guard a[0] == Py.slice(fixed, 0, a[0].count) else { continue }
            if a.count > 1 {
                first = Py.slice(original, a[0].count, a[0].count + a[1].count)
                if a.count > 2 {
                    let two = a[0].count + a[1].count
                    guard a[2] == Py.slice(fixed, two, two + a[2].count) else { continue }
                    if a.count > 3 {
                        let three = two + a[2].count
                        second = Py.slice(original, three, three + a[3].count)
                        if a.count > 4 {
                            let four = three + a[3].count
                            guard a[4] == Py.slice(fixed, four, four + a[4].count) else { continue }
                        }
                    }
                }
            }
            possible.append(Possible(opcode: opcode, first: first, second: second))
        }
        return possible
    }

    /// scan_for_optimal_command. Returns the command (nil: none fits) and whether it was a NOP. When none fits, the file
    /// stays where the last syntax entry's read left it - that is how far the Python steps on, and so do we.
    private static func optimalCommand(_ f: PyFile, _ opcodes: [Opcode], _ position: Int, _ remapped: Bool) throws -> (command: PyValue?, wasNop: Bool) {
        let possible = try possibleCommands(f, opcodes, position, remapped)
        guard !possible.isEmpty else { return (nil, false) }
        // sorted(key=(total_length, -len(byte_arrays)))[-1]: the longest, of those the fewest pieces, of those the last.
        var best = possible[0]
        for candidate in possible.dropFirst() {
            let a = (candidate.opcode.totalLength, -candidate.opcode.byteArrays.count)
            let b = (best.opcode.totalLength, -best.opcode.byteArrays.count)
            if a.0 > b.0 || (a.0 == b.0 && a.1 >= b.1) { best = candidate }
        }
        let opcode = best.opcode
        let entry: PyValue
        if opcode.thirdArgType != nil {
            entry = .list([.string(opcode.functionName), try readArg(best.first, opcode.firstArgType),
                           try readArg(best.second, opcode.secondArgType), try readArg(best.third, opcode.thirdArgType)])
        } else if opcode.reverseArgs {
            let firstTyped = try readArg(best.first, opcode.secondArgType)
            let secondTyped = try readArg(best.second, opcode.firstArgType)
            entry = .list([.string(opcode.functionName), secondTyped, firstTyped])
        } else {
            let firstTyped = try readArg(best.first, opcode.firstArgType)
            let secondTyped = try readArg(best.second, opcode.secondArgType)
            entry = .list([.string(opcode.functionName), firstTyped, secondTyped])
        }
        try f.seek(position + opcode.totalLength)
        return (entry, opcode.functionName == "NOP")
    }

    /// Where the Python would read on for ever (nothing fits and the file has ended), we stop with an error instead.
    private static func guardEnd(_ f: PyFile, _ before: Int) throws {
        if f.tell() <= before { throw ExtractorError.broke("the FURR data runs past the end of the exe") }
    }

    private static func racetimerEvents(_ f: PyFile, _ opcodes: [Opcode], _ remapped: Bool) throws -> [PyValue] {
        try f.seek(racetimerEventDataAddress)
        var events: [PyValue] = []
        guard Array(f.read(racetimerEventNotify.count)) == racetimerEventNotify,
              Array(f.read(racetimerEventStart.count)) == racetimerEventStart else { return events }
        _ = try f.exactly(4)                                  // the time
        try f.skip(6)
        var current: [PyValue] = []
        var nops = 0
        while true {
            if nops > maxNops { events.append(.list(current)); break }
            let position = f.tell()
            if Array(f.read(racetimerEventStart.count)) == racetimerEventStart {
                events.append(.list(current))
                current = []
                _ = try f.exactly(4)
                try f.skip(6)
                continue
            }
            try f.seek(position)
            let result = try optimalCommand(f, opcodes, position, remapped)
            if result.wasNop {
                nops += 1
            } else {
                if let command = result.command {
                    current.append(command)
                } else {
                    // The Python appends this dictionary here (and a plain list in the flipeffect table).
                    current.append(.dict(PyDict([("new_command", .list([.string("UNKNOWN COMMAND")])), ("was_nop", .bool(false))])))
                    try guardEnd(f, position)
                }
                nops = 0
            }
        }
        return events
    }

    private static func flipeffectTable(_ f: PyFile, _ opcodes: [Opcode], _ remapped: Bool) throws -> [[PyValue]] {
        // The list the manifest gets: the usual 465, or up to the last slot in use.
        var count = lastCustomFlipeffect - firstCustomFlipeffect
        let usual = count
        var offsets: [Int] = []
        try f.seek(flipeffectTableAddress)
        for i in 0..<flipeffectTableSlots {
            let address = Py.intLE(try f.exactly(4), signed: false)
            var offset = address == 0 ? -1 : address - baseAddress(remapped)
            if i >= usual, !(0..<flipeffectDataEnd).contains(offset) { offset = -1 }
            offsets.append(offset)
            if i >= usual, offset != -1 { count = i + 1 }
        }

        var table: [[PyValue]] = []
        for i in 0..<count {
            var commands: [PyValue] = []
            var nops = 0
            if offsets[i] != -1 {
                // A routine ends at its RETN and never runs into the next one in the DATA; a slot can point anywhere.
                let end = offsets.filter { $0 > offsets[i] }.min() ?? -1
                try f.seek(flipeffectDataAddress + offsets[i])
                while true {
                    if nops > maxNops { break }                 // we have likely reached the end
                    let position = f.tell()
                    if end > 0, position - flipeffectDataAddress >= end { break }
                    let result = try optimalCommand(f, opcodes, position, remapped)
                    if result.wasNop {
                        nops += 1
                    } else {
                        nops = 0
                        if let command = result.command {
                            commands.append(command)
                            if case .list(let parts) = command, parts.first == .string("RETN") { break }
                        } else {
                            commands.append(.list([.string("UNKNOWN COMMAND")]))
                            try guardEnd(f, position)
                        }
                    }
                }
            }
            table.append(commands)
        }
        return table
    }

    /// postprocess_furr_data: X and Z change places in CHANGE_POSITION_X / _Z - TREP's syntax files name the item's +0x48
    /// X there, and nowhere else.
    private static func postprocess(_ table: [[PyValue]]) throws -> [[PyValue]] {
        let renamed = ["CHANGE_POSITION_X": "CHANGE_POSITION_Z", "CHANGE_POSITION_Z": "CHANGE_POSITION_X"]
        return try table.map { trigger in
            try trigger.map { command in
                guard case .list(let parts) = command, case .string(let name)? = parts.first else { return command }
                if let other = renamed[name] {
                    guard parts.count > 2 else { throw ExtractorError.broke("IndexError: list index out of range") }
                    return .list([.string(other), parts[1], parts[2]])
                }
                return command
            }
        }
    }

    static func unknownCommands(_ flipeffects: [[PyValue]]) -> Int {
        flipeffects.reduce(0) { sum, trigger in
            sum + trigger.filter { if case .list(let parts) = $0 { return parts.first == .string("UNKNOWN COMMAND") } else { return false } }.count
        }
    }

    /// read_exe_file. `choice` 1 - 3 names a syntax file; 0 tries all three and keeps the one that leaves the fewest
    /// commands unread (the first of them when several do).
    static func read(_ exe: URL, remapped: Bool, choice: Int) throws -> PyDict {
        if choice == 0 {
            var best: (unknown: Int, result: PyDict)?
            for candidate in 1...3 {
                let (result, unknown) = try readOne(exe, remapped: remapped, choice: candidate)
                if best == nil || unknown < best!.unknown { best = (unknown, result) }
            }
            return best!.result
        }
        return try readOne(exe, remapped: remapped, choice: choice).0
    }

    private static func readOne(_ exe: URL, remapped: Bool, choice: Int) throws -> (PyDict, Int) {
        var opcodes = try loadSyntax(syntaxText(choice))
        let oneshot = oneshotOpcode(remapped)
        opcodes.append(Opcode(byteArrays: oneshot, functionName: "ONESHOT", reverseArgs: false, addressTable: [],
                              totalLength: oneshot.reduce(0) { $0 + $1.count }, firstArgType: "LONG", secondArgType: "UNSIGNEDINTEGER"))
        let f = try PyFile(exe)
        let flipeffects = try flipeffectTable(f, opcodes, remapped)
        let racetimer = try racetimerEvents(f, opcodes, remapped)
        let processed = try postprocess(flipeffects)
        var result = PyDict()
        result["furr_flipeffects"] = .list(processed.map { .list($0) })
        result["furr_racetimer_events"] = .list(racetimer)
        return (result, unknownCommands(processed))
    }
}
