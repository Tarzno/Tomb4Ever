import CryptoKit
import Foundation

/// One backup of a game's savegames: a zip file the Finder opens, named by its moment and by what
/// it holds - `saves-20261221-114533-1a2b3c4d5e6f.zip`, with `-kept` before `.zip` for one the
/// player asked for (those are never cleared away).
public struct SaveBackup: Identifiable, Equatable {
    public let url: URL
    public let date: Date
    /// The first 12 hex digits of the fingerprint of the files inside.
    public let fingerprint: String
    public let kept: Bool
    public var id: String { url.lastPathComponent }

    /// The file's size in bytes.
    public var size: Int { (try? url.resourceValues(forKeys: [.fileSizeKey]))?.fileSize ?? 0 }

    static let stamp: DateFormatter = {
        let formatter = DateFormatter()
        formatter.locale = Locale(identifier: "en_US_POSIX")
        formatter.dateFormat = "yyyyMMdd-HHmmss"
        return formatter
    }()

    static func name(date: Date, fingerprint: String, kept: Bool) -> String {
        "saves-\(stamp.string(from: date))-\(fingerprint)\(kept ? "-kept" : "").zip"
    }

    /// The backup a file name describes, or nil for any other file (the folder is the player's too).
    init?(url: URL) {
        var parts = url.deletingPathExtension().lastPathComponent.split(separator: "-").map(String.init)
        guard url.pathExtension.lowercased() == "zip", parts.first == "saves" else { return nil }
        let kept = parts.last == "kept"
        if kept { parts.removeLast() }
        guard parts.count == 4, parts[3].count == 12, parts[3].allSatisfy(\.isHexDigit),
              let date = Self.stamp.date(from: parts[1] + "-" + parts[2]) else { return nil }
        self.url = url
        self.date = date
        self.fingerprint = parts[3]
        self.kept = kept
    }
}

/// The backups of the savegames, made before every start of a game through the app.
///
/// They lie in `backups/<game>/` of the data folder - not in the savegame folder, so that a
/// savegame folder on another disk or in a synchronised folder has its backups on this Mac. A
/// backup holds the files directly in the game's `saves/` folder (every `savegame.N`, a TREP game's
/// `trepsave.N`, TRNG's named backups); not the folders in it, and not a `.tmp` an interrupted save
/// left. A backup is not made twice of the same files, the newest ten are kept beside those the
/// player made, and one is put in its place only after it was unpacked again and compared.
public enum SaveBackups {
    public static let kept = 10

    public enum Problem: Error, Equatable, CustomStringConvertible {
        case zip(String)
        case differs

        public var description: String {
            switch self {
            case .zip(let reason): return "The backup could not be written: \(reason)"
            case .differs: return "The backup did not unpack to the files it was made of, and was not kept."
            }
        }
    }

    public enum Outcome: Equatable {
        case made(SaveBackup)
        /// The newest backup holds exactly these files already.
        case unchanged(SaveBackup)
        /// There is no savegame to back up.
        case nothing
    }

    public static func folder(root: DataRoot, userDirectory: String) -> URL {
        root.url.appendingPathComponent("backups").appendingPathComponent(userDirectory)
    }

    /// The backups of a folder, the newest first.
    public static func list(in folder: URL) -> [SaveBackup] {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: folder.path)) ?? []
        return names.compactMap { SaveBackup(url: folder.appendingPathComponent($0)) }
            .sorted { $0.date == $1.date ? $0.id > $1.id : $0.date > $1.date }
    }

    /// The files a backup takes, by name.
    static func files(of saves: URL) -> [URL] {
        let names = (try? FileManager.default.contentsOfDirectory(atPath: saves.path)) ?? []
        return names.sorted().compactMap { name in
            guard !name.hasPrefix("."), !name.lowercased().hasSuffix(".tmp") else { return nil }
            let url = saves.appendingPathComponent(name)
            let values = try? url.resourceValues(forKeys: [.isRegularFileKey])
            return values?.isRegularFile == true ? url : nil
        }
    }

    /// What the files of a savegame folder are, in 12 hex digits: their names and contents (not
    /// their dates). nil when there is none.
    public static func fingerprint(of saves: URL) -> String? {
        let files = files(of: saves)
        guard !files.isEmpty else { return nil }
        var hash = SHA256()
        for url in files {
            guard let data = try? Data(contentsOf: url, options: .mappedIfSafe) else { return nil }
            hash.update(data: Data(url.lastPathComponent.lowercased().utf8))
            hash.update(data: Data([0]))
            hash.update(data: Data("\(data.count)".utf8))
            hash.update(data: Data([0]))
            hash.update(data: data)
        }
        return String(hash.finalize().map { String(format: "%02x", $0) }.joined().prefix(12))
    }

    private static func ditto(_ arguments: [String]) throws {
        let process = Process()
        process.executableURL = URL(fileURLWithPath: "/usr/bin/ditto")
        process.arguments = arguments
        let errors = Pipe()
        process.standardError = errors
        process.standardOutput = FileHandle.nullDevice
        do { try process.run() } catch { throw Problem.zip(error.localizedDescription) }
        let said = String(decoding: errors.fileHandleForReading.readDataToEndOfFile(), as: UTF8.self)
        process.waitUntilExit()
        if process.terminationStatus != 0 {
            let line = said.split(separator: "\n").last.map(String.init)
            throw Problem.zip(line ?? "ditto ended with status \(process.terminationStatus)")
        }
    }

    private static func scratch() throws -> URL {
        let folder = FileManager.default.temporaryDirectory.appendingPathComponent("Tomb4Ever-backup-" + UUID().uuidString)
        try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
        return folder
    }

    /// Makes a backup of `saves` in `folder`, unless the newest backup holds the same files. With
    /// `kept` the backup is the player's own: it is made (or the newest, when it holds the same,
    /// becomes one) and is never cleared away.
    @discardableResult
    public static func make(of saves: URL, in folder: URL, kept: Bool = false, now: Date = Date()) throws -> Outcome {
        guard let fingerprint = fingerprint(of: saves) else { return .nothing }
        let files = FileManager.default
        if let newest = list(in: folder).first, newest.fingerprint == fingerprint {
            guard kept, !newest.kept else { return .unchanged(newest) }
            let renamed = folder.appendingPathComponent(SaveBackup.name(date: newest.date, fingerprint: fingerprint, kept: true))
            try files.moveItem(at: newest.url, to: renamed)
            return SaveBackup(url: renamed).map(Outcome.made) ?? .nothing
        }
        try files.createDirectory(at: folder, withIntermediateDirectories: true)

        // The files are copied aside first (on APFS that takes no room), so that the zip holds a
        // folder "saves" with nothing but them.
        let work = try scratch()
        defer { try? files.removeItem(at: work) }
        let staged = work.appendingPathComponent("saves")
        try files.createDirectory(at: staged, withIntermediateDirectories: true)
        for url in self.files(of: saves) {
            try files.copyItem(at: url, to: staged.appendingPathComponent(url.lastPathComponent))
        }
        let zip = work.appendingPathComponent("backup.zip")
        try ditto(["-c", "-k", "--norsrc", "--noextattr", "--keepParent", staged.path, zip.path])

        // Unpacked again and compared, before it counts as a backup.
        let check = work.appendingPathComponent("check")
        try ditto(["-x", "-k", zip.path, check.path])
        guard self.fingerprint(of: check.appendingPathComponent("saves")) == fingerprint else { throw Problem.differs }

        // A second backup in one second takes the next.
        var date = Date(timeIntervalSince1970: now.timeIntervalSince1970.rounded(.down))
        var target = folder.appendingPathComponent(SaveBackup.name(date: date, fingerprint: fingerprint, kept: kept))
        while list(in: folder).contains(where: { SaveBackup.stamp.string(from: $0.date) == SaveBackup.stamp.string(from: date) }) {
            date += 1
            target = folder.appendingPathComponent(SaveBackup.name(date: date, fingerprint: fingerprint, kept: kept))
        }
        try files.moveItem(at: zip, to: target)
        prune(in: folder)
        guard let backup = SaveBackup(url: target) else { throw Problem.zip("the name \(target.lastPathComponent) cannot be read back") }
        return .made(backup)
    }

    /// Clears away the automatic backups beyond the newest `keep`. The player's own stay.
    public static func prune(in folder: URL, keep: Int = kept) {
        let automatic = list(in: folder).filter { !$0.kept }
        for old in automatic.dropFirst(max(keep, 1)) {
            try? FileManager.default.removeItem(at: old.url)
        }
    }

    /// Unpacks a backup into a new temporary folder and returns the folder with its files. The
    /// caller removes it (`discard`).
    public static func unpack(_ backup: SaveBackup) throws -> URL {
        let work = try scratch()
        do {
            try ditto(["-x", "-k", backup.url.path, work.path])
        } catch {
            try? FileManager.default.removeItem(at: work)
            throw error
        }
        let inner = work.appendingPathComponent("saves")
        return GameFolder.isFolder(inner) ? inner : work
    }

    /// Removes a folder `unpack` made (and nothing else: the name is checked).
    public static func discard(unpacked: URL) {
        var folder = unpacked.standardizedFileURL
        if folder.lastPathComponent == "saves" { folder = folder.deletingLastPathComponent() }
        guard folder.lastPathComponent.hasPrefix("Tomb4Ever-backup-") else { return }
        try? FileManager.default.removeItem(at: folder)
    }

    /// How a save of a backup stands to the savegame folder as it is now.
    public enum Standing: Equatable {
        /// The slot holds the same save.
        case same
        /// The slot holds another save.
        case differs
        /// The slot is empty.
        case absent
    }

    public static func standing(slot: Int, unpacked: URL, saves: URL) -> Standing {
        let now = SaveStore.file(named: SaveStore.saveName(slot), in: saves)
        let nowCompanion = SaveStore.file(named: SaveStore.companionName(slot), in: saves)
        if now == nil && nowCompanion == nil { return .absent }
        func equal(_ name: String, _ present: URL?) -> Bool {
            let old = SaveStore.file(named: name, in: unpacked)
            switch (old, present) {
            case (nil, nil): return true
            case let (old?, present?): return SaveStore.digest(of: old) != nil && SaveStore.digest(of: old) == SaveStore.digest(of: present)
            default: return false
            }
        }
        return equal(SaveStore.saveName(slot), now) && equal(SaveStore.companionName(slot), nowCompanion) ? .same : .differs
    }

    /// Puts the saves of these slots back from an unpacked backup. A slot that holds the same save
    /// is left alone; one that holds another gives it to `trash` first. No other slot is touched.
    public static func restore(slots: [Int], from unpacked: URL, to saves: URL,
                               trash: (URL) throws -> Void = { try Trash.move($0) }) -> [SaveStore.Transfer] {
        let files = FileManager.default
        var results: [SaveStore.Transfer] = []
        for slot in slots.sorted() {
            let name = SaveGame.read(unpacked.appendingPathComponent(SaveStore.saveName(slot)))?.name ?? ""
            func result(_ outcome: SaveStore.Transfer.Outcome) { results.append(.init(slot: slot, name: name, outcome: outcome)) }
            guard let old = SaveStore.file(named: SaveStore.saveName(slot), in: unpacked) else {
                result(.failed("the backup has no savegame in this slot"))
                continue
            }
            if standing(slot: slot, unpacked: unpacked, saves: saves) == .same {
                result(.alreadyThere(slot))
                continue
            }
            do {
                try files.createDirectory(at: saves, withIntermediateDirectories: true)
                for present in [SaveStore.saveName(slot), SaveStore.companionName(slot)].compactMap({ SaveStore.file(named: $0, in: saves) }) {
                    try trash(present)
                }
                try files.copyItem(at: old, to: saves.appendingPathComponent(SaveStore.saveName(slot)))
                if let companion = SaveStore.file(named: SaveStore.companionName(slot), in: unpacked) {
                    try files.copyItem(at: companion, to: saves.appendingPathComponent(SaveStore.companionName(slot)))
                }
                result(.copied(slot))
            } catch {
                result(.failed(error.localizedDescription))
            }
        }
        return results
    }
}
