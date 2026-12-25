import Foundation

/// tomb4_feature_extractor.py, as the game manager calls it (`--user_dir ... --out ...`): reads a game folder and its engine
/// program and returns the text of `game_mod_config.json`. Nothing is written and nothing is asked.
public enum FeatureExtractor {
    /// Increment this every time the manifest format changes incompatibly (the Python's MANIFEST_VERSION).
    static let manifestVersion = 1
    static let exeDefaultSize = 790_528
    static let exeTrepExtendedSize = 1_314_816

    /// - Parameters:
    ///   - furrSyntax: 1 = final TREP, 2 = early TREP, 3 = T4Larson, 0 = the one of the three that reads the most.
    /// - Throws: `ExtractorError`.
    public static func manifest(folder: URL, exe: String?, name: String, authors: String, releaseDate: String,
                                userDirectory: String?, furrSyntax: Int = 0) throws -> Data {
        Data(Py.json(try build(folder: folder, exe: exe, name: name, authors: authors, releaseDate: releaseDate,
                               userDirectory: userDirectory, furrSyntax: furrSyntax)).utf8)
    }

    private static func exists(_ url: URL) -> Bool { FileManager.default.fileExists(atPath: url.path) }

    /// A manifest describes patches to tomb4.exe; a game built on another engine has none to extract.
    static func foreignEngine(_ folder: URL) -> String? {
        guard let walker = FileManager.default.enumerator(at: folder, includingPropertiesForKeys: [.isDirectoryKey], options: []) else { return nil }
        for case let url as URL in walker {
            if (try? url.resourceValues(forKeys: [.isDirectoryKey]).isDirectory) == true { continue }
            let lower = url.lastPathComponent.lowercased()
            if lower.hasSuffix(".ten") || lower == "tombengine.exe" { return "TombEngine (TEN)" }
            if lower == "tr1x.exe" || lower == "tomb1main.exe" { return "TR1X" }
        }
        return nil
    }

    /// Launcher-style releases keep the real game in Engine/, which is the path to pass.
    static func engineFolderHint(_ folder: URL) -> String {
        let engine = folder.appendingPathComponent("Engine")
        if exists(engine.appendingPathComponent("tomb4.exe")) {
            return "This release keeps its game in a subfolder. Run again with: --path \"\(engine.path)\" --exe_file tomb4.exe"
        }
        return "No tomb4.exe was found in its Engine/ subfolder either."
    }

    /// validate_date: the four ways the Python takes a date, in its order; the answer is dd/mm/yyyy.
    static func validDate(_ text: String) -> String? {
        let day = "(3[0-1]|[1-2]\\d|0[1-9]|[1-9]| [1-9])", month = "(1[0-2]|0[1-9]|[1-9])", year = "(\\d\\d\\d\\d)"
        let formats: [(pattern: String, order: [Character])] = [
            ("^\(day)/\(month)/\(year)$", ["d", "m", "y"]), ("^\(day)-\(month)-\(year)$", ["d", "m", "y"]),
            ("^\(year)-\(month)-\(day)$", ["y", "m", "d"]), ("^\(month)/\(day)/\(year)$", ["m", "d", "y"]),
        ]
        for format in formats {
            guard let expression = try? NSRegularExpression(pattern: format.pattern),
                  let match = expression.firstMatch(in: text, range: NSRange(text.startIndex..., in: text)) else { continue }
            var parts: [Character: Int] = [:]
            for (i, part) in format.order.enumerated() {
                guard let range = Range(match.range(at: i + 1), in: text),
                      let number = Int(text[range].trimmingCharacters(in: .whitespaces)) else { parts = [:]; break }
                parts[part] = number
            }
            guard let d = parts["d"], let m = parts["m"], let y = parts["y"], y >= 1 else { continue }
            let leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0
            let days = [31, leap ? 29 : 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31]
            guard d <= days[m - 1] else { continue }
            return String(format: "%02d/%02d/%04d", d, m, y)
        }
        return nil
    }

    static func build(folder: URL, exe exeGiven: String?, name: String, authors: String, releaseDate: String,
                      userDirectory: String?, furrSyntax: Int) throws -> PyValue {
        let path = folder.path
        var isDirectory: ObjCBool = false
        guard FileManager.default.fileExists(atPath: path, isDirectory: &isDirectory), isDirectory.boolValue else {
            throw ExtractorError.refused("The directory \(path) does not exist.")
        }
        var exeFile = (exeGiven ?? "").isEmpty ? "tomb4.exe" : exeGiven!
        let named = folder.appendingPathComponent(exeFile).path
        if !exeFile.lowercased().hasSuffix(".exe") { exeFile += ".exe" }
        let exe = folder.appendingPathComponent(exeFile)
        guard exists(exe) else { throw ExtractorError.refused("The file \(named) does not exist. \(engineFolderHint(folder))") }

        if let foreign = foreignEngine(folder) {
            throw ExtractorError.refused("\(path) is a \(foreign) game, not a tomb4 one. Tomb4Ever cannot run it, so no manifest was generated.")
        }

        let exeBytes: [UInt8]
        do { exeBytes = [UInt8](try Data(contentsOf: exe)) } catch { throw ExtractorError.broke("OSError: \(exeFile) cannot be read") }
        let size = exeBytes.count

        // A level's launcher is a .NET program; no tomb4 engine is one.
        if PEFile(exeBytes)?.isDotNet == true {
            throw ExtractorError.refused("\(exeFile) is a .NET program - a launcher, not a tomb4 engine - so there is nothing to read from it. \(engineFolderHint(folder))")
        }
        if size < exeDefaultSize {
            throw ExtractorError.refused("\(exeFile) is smaller than any tomb4 engine (\(exeDefaultSize) bytes), so it is probably a launcher. \(engineFolderHint(folder))")
        }
        let isExtendedExeSize = size == exeTrepExtendedSize

        // Is this binary using memory remapping?
        let isUsingRemappedMemory = exeBytes[0x122] == 0x76

        // Tomb_NextGeneration.dll's version: "1, 3, 0, 7" cut at ", "
        var trngVersion: [String]?
        let dll = folder.appendingPathComponent("Tomb_NextGeneration.dll")
        if exists(dll), let version = PEFile(contentsOf: dll)?.fileVersion { trngVersion = version.components(separatedBy: ", ") }

        let hasEffectsBin = exists(folder.appendingPathComponent("effects.bin"))

        let patchesBin = folder.appendingPathComponent("patches.bin")
        var patch: PatchData
        if exists(patchesBin) {
            patch = try PatchBinary.read(patchesBin, isExtendedExeSize: true, isUsingRemappedMemory: false, type: .flepExternalBinary)
        } else if size == exeTrepExtendedSize || size == exeDefaultSize {
            patch = try PatchBinary.read(exe, isExtendedExeSize: isExtendedExeSize, isUsingRemappedMemory: isUsingRemappedMemory, type: .trepExe)
        } else {
            patch = try PatchBinary.read(exe, isExtendedExeSize: isExtendedExeSize, isUsingRemappedMemory: isUsingRemappedMemory, type: .flepExe)
        }

        try FontTable.read(exe, into: &patch.font)

        var esseLevels: [PyValue] = []
        if patch.esseFileLoading {
            let script2 = folder.appendingPathComponent("script2.dat")
            if exists(script2) { esseLevels = try Esse.read(script2, patch: patch) }
        }

        var furr = PyDict()
        if isExtendedExeSize, patch.furrSupport {
            furr = try FurrSyntax.read(exe, remapped: isUsingRemappedMemory, choice: furrSyntax)
        }

        // The manifest
        var global = PyDict()
        global["manifest_compatibility_version"] = .int(manifestVersion)

        var date = releaseDate
        if !date.isEmpty {
            guard let valid = validDate(date) else { throw ExtractorError.refused("The release date '\(date)' is not a date (dd/mm/yyyy).") }
            date = valid
        }
        guard let userDirectory, !userDirectory.isEmpty else { throw ExtractorError.refused("No user directory name was given (--user_dir).") }
        global["game_name"] = .string(name)
        global["authors"] = .string(authors)
        global["release_date"] = .string(date)
        global["game_user_dir_name"] = .string(userDirectory)

        global["trng_version_major"] = .int(0)
        global["trng_version_minor"] = .int(0)
        global["trng_version_maintainence"] = .int(0)
        global["trng_version_build"] = .int(0)
        global["trng_version_is_plus"] = .int(0)

        if !furr.isEmpty { global["furr_data"] = .dict(furr) }

        if size != exeDefaultSize, size != exeTrepExtendedSize {
            if let v = trngVersion, v.count == 4 {
                global["trng_version_major"] = .int(try Py.int(v[0]))
                global["trng_version_minor"] = .int(try Py.int(v[1]))
                global["trng_version_maintainence"] = .int(try Py.int(v[2]))
                // extract_integer: every digit of the last part in a row ("7" of "7", "17" of "1+7")
                let digits = v[3].filter { $0.isASCII && $0.isNumber }
                guard let build = Int(digits) else { throw ExtractorError.broke("ValueError: invalid literal for int() with base 10: ''") }
                global["trng_version_build"] = .int(build)
                global["trng_version_is_plus"] = .bool(v[3].contains("+"))
            }
        } else {
            global["trng_flipeffects_enabled"] = .bool(false)
            global["trng_rollingball_extended_ocb"] = .bool(false)
            global["trng_statics_extended_ocb"] = .bool(false)
            global["trng_pushable_extended_ocb"] = .bool(false)
            if isExtendedExeSize {
                let from = 0x000E_F800, to = 0x000E_F922
                let range = exeBytes[min(from, size)..<min(to + 1, size)]
                if range.contains(where: { $0 != 0x90 }) { global["trep_using_extended_saves"] = .bool(true) }
                // The engine reads what TREP patched into this exe from the exe itself.
                global["flep_exe_file"] = .string(exeFile)
            }
        }
        if hasEffectsBin {
            global["tomo_enable_weather_flipeffect"] = .bool(true)
            global["tomo_swap_whitelight_for_teleporter"] = .bool(true)
        }

        var levelInfo = PyDict()
        for (key, info) in [("audio_info", patch.audio), ("bars_info", patch.bars), ("gfx_info", patch.gfx),
                            ("environment_info", patch.environment), ("creature_info", patch.creature), ("camera_info", patch.camera),
                            ("misc_info", patch.misc), ("stat_info", patch.stat), ("font_info", patch.font), ("lara_info", patch.lara),
                            ("objects_info", patch.objects)] where !info.isEmpty {
            levelInfo[key] = .dict(info)
        }

        var manifest = PyDict()
        if !global.isEmpty { manifest["global_info"] = .dict(global) }
        if !levelInfo.isEmpty { manifest["global_level_info"] = .dict(levelInfo) }
        if !esseLevels.isEmpty { manifest["levels"] = .list(esseLevels) }
        return .dict(manifest)
    }
}
