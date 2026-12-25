import Foundation

/// What a folder turned out to be, when it is not a game this engine runs. Said to the player as
/// it is: "this is a TombEngine game" helps, "no SCRIPT.DAT" does not.
public enum ForeignGame: Equatable, CustomStringConvertible {
    case tombEngine
    case tr1x
    case otherClassic(String)   // "Tomb Raider 2 or 3", "Tomb Raider 5 (Chronicles)"
    case levelsWithoutScript
    case nothing

    public var description: String {
        switch self {
        case .tombEngine:
            return "a TombEngine (TEN) game. Tomb4Ever runs games made for the Tomb Raider 4 engine (TRLE, TRNG); TombEngine is a different engine with its own player."
        case .tr1x:
            return "a Tomb Raider 1 game (TR1X / Tomb1Main), which this engine cannot run."
        case .otherClassic(let which):
            return "made for the \(which) engine, not for Tomb Raider 4, so this engine cannot run it."
        case .levelsWithoutScript:
            return "level files without a SCRIPT.DAT - a single level that needs the Level Editor's own files around it. It cannot be started as it is."
        case .nothing:
            return "not a Tomb Raider level: no SCRIPT.DAT and no level file was found in it."
        }
    }
}

public enum GameInspection {
    /// No tomb4 engine is smaller than the stock one; what is smaller is a launcher or a tool (flep.exe).
    public static let smallestEngine = 790_528

    /// File names (lower case) below `folder`, to `maxDepth`, at most `limit` of them.
    static func names(below folder: URL, maxDepth: Int = 5, limit: Int = 20_000) -> [String] {
        var found: [String] = []
        func visit(_ directory: URL, depth: Int) {
            guard found.count < limit,
                  let children = try? FileManager.default.contentsOfDirectory(
                    at: directory, includingPropertiesForKeys: [.isDirectoryKey, .isSymbolicLinkKey], options: []) else { return }
            for child in children {
                let values = try? child.resourceValues(forKeys: [.isDirectoryKey, .isSymbolicLinkKey])
                if values?.isSymbolicLink == true { continue }
                if values?.isDirectory == true {
                    if depth < maxDepth { visit(child, depth: depth + 1) }
                } else {
                    found.append(child.lastPathComponent.lowercased())
                }
            }
        }
        visit(folder, depth: 0)
        return found
    }

    /// What a folder WITHOUT a usable game is.
    public static func foreign(_ folder: URL) -> ForeignGame {
        classify(names(below: folder))
    }

    static func classify(_ names: [String]) -> ForeignGame {
        func has(_ test: (String) -> Bool) -> Bool { names.contains(where: test) }
        if has({ $0.hasSuffix(".ten") || $0 == "tombengine.exe" || $0 == "tomb engine.exe" }) { return .tombEngine }
        if has({ $0 == "tr1x.exe" || $0 == "tomb1main.exe" || $0.hasSuffix(".phd") }) { return .tr1x }
        if has({ $0.hasSuffix(".tr2") }) { return .otherClassic("Tomb Raider 2 or 3") }
        if has({ $0.hasSuffix(".trc") }) && !has({ $0.hasSuffix(".tr4") }) { return .otherClassic("Tomb Raider 5 (Chronicles)") }
        if has({ $0.hasSuffix(".tr4") }) { return .levelsWithoutScript }
        return .nothing
    }

    /// Why a folder WITH a `script.dat` is still not a Tomb Raider 4 game, or nil when it is one.
    /// (Tomb Raider 5 levels have a SCRIPT.DAT as well; TombEngine games sometimes keep an old one.)
    public static func problem(with game: GameFolder) -> ForeignGame? {
        let names = names(below: game.root, maxDepth: 3)
        if names.contains(where: { $0.hasSuffix(".tr4") }) { return nil }
        let kind = classify(names)
        return kind == .levelsWithoutScript ? nil : kind
    }

    /// The Windows programs in a game's folder that can be its engine: 32-bit x86, not .NET (the
    /// usual launcher is), not smaller than a tomb4. `tomb4.exe` first.
    public static func engineExecutables(in game: GameFolder) -> [String] {
        guard let names = try? FileManager.default.contentsOfDirectory(atPath: game.root.path) else { return [] }
        let found = names.filter { name in
            guard name.lowercased().hasSuffix(".exe") else { return false }
            return isTomb4Like(game.root.appendingPathComponent(name))
        }
        return found.sorted { a, b in
            let first = a.lowercased() == "tomb4.exe", second = b.lowercased() == "tomb4.exe"
            return first != second ? first : a.localizedStandardCompare(b) == .orderedAscending
        }
    }

    static func isTomb4Like(_ url: URL) -> Bool {
        guard let size = (try? url.resourceValues(forKeys: [.fileSizeKey]))?.fileSize, size >= smallestEngine,
              let handle = try? FileHandle(forReadingFrom: url) else { return false }
        defer { try? handle.close() }
        guard let head = try? handle.read(upToCount: 4096), head.count >= 0x40 else { return false }
        func u16(_ at: Int) -> Int? {
            at + 2 <= head.count ? Int(head[at]) | Int(head[at + 1]) << 8 : nil
        }
        func u32(_ at: Int) -> Int? {
            guard let low = u16(at), let high = u16(at + 2) else { return nil }
            return low | high << 16
        }
        guard head[0] == 0x4D, head[1] == 0x5A, let pe = u32(0x3C), u32(pe) == 0x0000_4550,   // "MZ", "PE\0\0"
              u16(pe + 4) == 0x014C,                                                          // i386
              u16(pe + 24) == 0x010B else { return false }                                    // PE32
        // Data directory 14 is the .NET (CLR) header; a tomb4 has none.
        let optional = pe + 24
        if let count = u32(optional + 92), count > 14, let clr = u32(optional + 96 + 14 * 8), clr != 0 {
            return false
        }
        return true
    }
}
