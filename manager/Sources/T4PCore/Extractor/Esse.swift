import Foundation

enum EsseKind { case float, bool, byte, bytei, word, wordi, dword, hex, string, fixed_string }
enum EsseDefault { case int(Int), bool(Bool), text(String) }

/// esse.py: SCRIPT2.DAT of an eSSe game (TREP's "extended script"): one block of settings per level. Every field is read in
/// the Python's order, so a file that ends early fails here where it failed there; only a few fields reach the manifest.
enum Esse {
    /// What `data[key]` holds after a read.
    private enum Field {
        case number(Int)
        case real(Double)
        case flag(Bool)
        case text(String)
        /// A FLOAT beyond a short block: the Python holds a one-element tuple there, which `int()` then refuses.
        case tuple

        var isTrue: Bool {
            switch self {
            case .number(let n): return n != 0
            case .real(let d): return d != 0
            case .flag(let b): return b
            case .text(let s): return !s.isEmpty
            case .tuple: return true
            }
        }
    }

    static func read(_ url: URL, patch: PatchData) throws -> [PyValue] {
        let f = try PyFile(url)
        let levelCount = Py.intLE(try f.exactly(1), signed: false)
        try f.seek(1)
        let blockSize = Py.intLE(try f.exactly(4), signed: false)
        var levels: [PyValue] = []

        for level in 0..<levelCount {
            let base = 5 + blockSize * level
            var data: [String: Field] = [:]
            for field in ExtractorTables.esseFields {
                try f.seek(base + field.offset)
                func standard() -> Field {
                    switch field.standard {
                    case .int(let n): return .number(n)
                    case .bool(let b): return .flag(b)
                    case .text(let s): return .text(s)
                    }
                }
                func fits(_ size: Int) -> Bool { field.offset + size <= blockSize }
                let value: Field
                switch field.kind {
                case .float: value = fits(4) ? .real(try f.readFloat()) : .tuple
                case .bool: value = fits(1) ? .flag(Py.intLE(try f.exactly(1), signed: false) != 0) : standard()
                case .byte: value = fits(1) ? .number(Py.intLE(try f.exactly(1), signed: false)) : standard()
                case .bytei: value = fits(1) ? .number(Py.intLE(try f.exactly(1), signed: true)) : standard()
                case .word: value = fits(2) ? .number(Py.intLE(try f.exactly(2), signed: false)) : standard()
                case .wordi: value = fits(2) ? .number(Py.intLE(try f.exactly(2), signed: true)) : standard()
                case .dword: value = fits(4) ? .number(Py.intLE(try f.exactly(4), signed: false)) : standard()
                case .hex:
                    // Beyond a short block the Python's read_data returns the string '#000000' in place of its
                    // dictionary, and the next field's assignment fails on it.
                    guard fits(3) else { throw ExtractorError.broke("TypeError: 'str' object does not support item assignment") }
                    let three = Array(try f.exactly(3))
                    value = .text(String(format: "#%02x%02x%02x", three[0], three[1], three[2]))
                case .string: value = .text(cp1252(f.readToEnd()))
                case .fixed_string: value = fits(field.width) ? .text(cp1252(f.read(field.width))) : standard()
                }
                data[field.key] = value
            }

            func whole(_ key: String) throws -> PyValue {
                switch data[key]! {
                case .number(let n): return .int(n)
                case .real(let d): return try Py.int(d)
                case .flag(let b): return .int(b ? 1 : 0)
                case .text(let s): return .int(try Py.int(s))
                case .tuple: throw ExtractorError.broke("TypeError: int() argument must be a string, a bytes-like object or a real number, not 'tuple'")
                }
            }
            func isNot(_ key: String, _ standard: Int) -> Bool {
                switch data[key]! {
                case .number(let n): return n != standard
                case .real(let d): return d != Double(standard)
                case .flag(let b): return (b ? 1 : 0) != standard
                case .text, .tuple: return true
                }
            }
            func plain(_ key: String) -> PyValue {
                switch data[key]! {
                case .number(let n): return .int(n)
                case .real(let d): return .float(d)
                case .flag(let b): return .bool(b)
                case .text(let s): return .string(s)
                case .tuple: return .none
                }
            }

            var levelInfo = PyDict(), gfx = PyDict()
            if data["ColdBreath"]!.isTrue { gfx["cold_breath"] = .string("enabled_outside_and_in_cold_rooms") }

            if patch.esseScriptedParams {
                var environment = PyDict(), objects = PyDict()
                // Darts
                if isNot("DartsInterval", 24) { objects["darts_interval"] = try whole("DartsInterval") }
                if isNot("DartsSpeed", 256) { objects["darts_speed"] = try whole("DartsSpeed") }
                // Falling block
                if isNot("FallingBlockTimeout", 60) { objects["falling_block_timer"] = try whole("FallingBlockTimeout") }
                if isNot("FallingBlockTremble", 1023) { objects["falling_block_tremble"] = try whole("FallingBlockTremble") }
                // Object customization
                objects["object_customization"] = .list([])
                var customization = [PyDict](repeating: PyDict(), count: ExtractorTables.objectCount)

                environment["fog_start_range"] = try whole("DF")
                environment["fog_end_range"] = try whole("DFThresh")
                environment["far_view"] = try whole("DD")

                for row in ExtractorTables.enemyHealth where data[row.name] != nil {
                    customization[row.slot] = PyDict([("hit_points", plain(row.name))])
                }
                objects["object_customization"] = .list(PatchBinary.keyed(customization))

                levelInfo["environment_info"] = .dict(environment)
                levelInfo["objects_info"] = .dict(objects)
            }

            if patch.esseMultipleMirrors {
                var mirrors: [PyValue] = []
                func mirror(_ name: String, _ direction: String) {
                    let room = plain(name)
                    if room != .int(255) {
                        mirrors.append(.dict(PyDict([("room_number", room), ("plane_position", plain(name + "Room")),
                                                     ("plane_direction", .string(direction))])))
                    }
                }
                for i in 1...20 { mirror(String(format: "HorMirror%02d", i), "z") }
                for i in 1...50 { mirror(String(format: "VertMirror%02d", i), "y") }
                gfx["mirror_customization"] = .list(mirrors)
            }

            levelInfo["gfx_info"] = .dict(gfx)
            levels.append(.dict(levelInfo))
        }
        return levels
    }

    /// `bytes.decode('cp1252', errors='replace')`.
    private static func cp1252(_ bytes: ArraySlice<UInt8>) -> String {
        var out = String.UnicodeScalarView()
        for byte in bytes {
            if byte < 0x80 || byte >= 0xA0 { out.append(Unicode.Scalar(byte)); continue }
            let high: [UInt32] = [0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152,
                                  0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122,
                                  0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178]
            out.append(Unicode.Scalar(high[Int(byte) - 0x80])!)
        }
        return String(out)
    }
}
