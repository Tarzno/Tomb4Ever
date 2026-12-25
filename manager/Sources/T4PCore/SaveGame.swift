import Foundation

/// One savegame as its first 87 bytes describe it - what the game's own save panel shows.
///
/// The header is the classic one (`S_SaveGame`, specific/gamemain.cpp): the level's name in 75
/// bytes, the save counter as int32, then days, hours, minutes and seconds of play as int16 each.
/// It is the same in a save written by the Windows original.
public struct SaveGame: Equatable, Identifiable {
    public let url: URL
    public let slot: Int
    /// The level's name as the game wrote it.
    public let name: String
    /// How many saves the player had made when this one was written.
    public let counter: Int
    /// Play time in seconds.
    public let played: Int
    public let modified: Date

    public var id: Int { slot }

    public static let headerLength = 87

    /// The slot number of a file called `savegame.<number>`, and of nothing else: the folder also
    /// holds `savegame.N.tmp`, TREP's `trepsave.N` and whatever a player keeps there.
    public static func slot(ofFileNamed name: String) -> Int? {
        let prefix = "savegame."
        guard name.lowercased().hasPrefix(prefix) else { return nil }
        let digits = name.dropFirst(prefix.count)
        guard !digits.isEmpty, digits.count <= 4, digits.allSatisfy({ $0.isASCII && $0.isNumber }) else { return nil }
        return Int(digits)
    }

    /// The header's fields, or nil when the bytes are too few or say nothing sensible (the game
    /// shows such a file as an empty slot).
    /// `codePage` is what the game's language file is written in (`EngineInfo.codePage`).
    public static func parseHeader(_ data: Data, codePage: Int = 1252) -> (name: String, counter: Int, played: Int)? {
        guard data.count >= headerLength else { return nil }
        let bytes = [UInt8](data.prefix(headerLength))
        let nameBytes = bytes[0..<75].prefix(while: { $0 != 0 })
        // Level names come from the game's language file: Windows-1252 in every game but one that
        // speaks another script.
        let name = String(bytes: nameBytes, encoding: encoding(codePage: codePage))
            ?? String(decoding: nameBytes, as: UTF8.self)
        func int16(_ at: Int) -> Int { Int(Int16(bitPattern: UInt16(bytes[at]) | UInt16(bytes[at + 1]) << 8)) }
        let counter = Int(Int32(bitPattern: UInt32(bytes[75]) | UInt32(bytes[76]) << 8
                                | UInt32(bytes[77]) << 16 | UInt32(bytes[78]) << 24))
        let days = int16(79), hours = int16(81), minutes = int16(83), seconds = int16(85)
        guard counter >= 0, days >= 0, (0..<24).contains(hours), (0..<60).contains(minutes),
              (0..<60).contains(seconds) else { return nil }
        return (name.trimmingCharacters(in: .whitespaces), counter, ((days * 24 + hours) * 60 + minutes) * 60 + seconds)
    }

    static func encoding(codePage: Int) -> String.Encoding {
        guard codePage != 1252, let page = UInt32(exactly: codePage) else { return .windowsCP1252 }
        let encoding = CFStringConvertWindowsCodepageToEncoding(page)
        guard encoding != kCFStringEncodingInvalidId else { return .windowsCP1252 }
        return String.Encoding(rawValue: CFStringConvertEncodingToNSStringEncoding(encoding))
    }

    public static func read(_ url: URL, codePage: Int = 1252) -> SaveGame? {
        guard let slot = slot(ofFileNamed: url.lastPathComponent),
              let handle = try? FileHandle(forReadingFrom: url) else { return nil }
        defer { try? handle.close() }
        guard let data = try? handle.read(upToCount: headerLength), let header = parseHeader(data, codePage: codePage) else { return nil }
        let modified = (try? url.resourceValues(forKeys: [.contentModificationDateKey]))?.contentModificationDate
        return SaveGame(url: url, slot: slot, name: header.name, counter: header.counter,
                        played: header.played, modified: modified ?? .distantPast)
    }

    /// The readable saves of a folder, by slot. A folder that does not exist has none.
    public static func list(in folder: URL, codePage: Int = 1252) -> [SaveGame] {
        guard let names = try? FileManager.default.contentsOfDirectory(atPath: folder.path) else { return [] }
        return names.compactMap { read(folder.appendingPathComponent($0), codePage: codePage) }.sorted { $0.slot < $1.slot }
    }

    /// "14:08:14", or "1d 02:03:04" from a day on.
    public static func playedText(_ seconds: Int) -> String {
        let days = seconds / 86400, hours = seconds / 3600 % 24, minutes = seconds / 60 % 60, rest = seconds % 60
        let clock = String(format: "%02d:%02d:%02d", hours, minutes, rest)
        return days > 0 ? "\(days)d \(clock)" : clock
    }
}
