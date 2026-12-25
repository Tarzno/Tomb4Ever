import Foundation

/// The engine's settings that the manager's settings window offers - the rows of the engine's own
/// start-up dialog (`specific/setup_dialog.mm`) and the savegame folder. All of them live in
/// `config.ini`, which the engine reads at every start: what is set here holds for the command
/// line too, and what the game's own options menu writes there (keys, volume) is left alone.
public struct EngineSettings: Equatable {
    /// `[System] VideoWidth` / `VideoHeight`: the window's size. In full screen the engine takes
    /// the display's own resolution.
    public var width: Int
    public var height: Int
    public var windowed: Bool
    public var filter: Bool
    public var bumpMapping: Bool
    public var volumetric: Bool
    /// `[tomb4] narration_font`: 1 automatic, 2 the game's own font, 3 smooth TrueType.
    public var narrationFont: Int
    /// `[tomb4] ffmpeg_path`: the FFmpeg the player chose; nil = the engine looks for one.
    public var ffmpegPath: String?
    /// `[paths] game_data`: the folder of every game's saves folder; nil = `game_data/` in the data folder.
    public var gameData: String?

    /// The engine's defaults for a key that is not in the file (`LoadSettings`, `winmain.h`).
    public init(ini: IniFile) {
        width = ini.int("System", "VideoWidth", default: 640)
        height = ini.int("System", "VideoHeight", default: 480)
        windowed = ini.bool("System", "Window", default: true)
        filter = ini.bool("System", "Filter", default: true)
        bumpMapping = ini.bool("System", "BumpMapping", default: true)
        volumetric = ini.bool("System", "Volumetric", default: true)
        let font = ini.int("tomb4", "narration_font", default: 1)
        narrationFont = (1...3).contains(font) ? font : 1
        ffmpegPath = ini.value("tomb4", "ffmpeg_path").flatMap { $0.isEmpty ? nil : $0 }
        gameData = ini.value("paths", "game_data").flatMap { $0.isEmpty ? nil : $0 }
    }

    /// Writes what differs from `old` - and only that, so a key the player never touched is not
    /// pinned to today's default.
    public func write(into ini: inout IniFile, changedFrom old: EngineSettings) {
        if width != old.width { ini.set("System", "VideoWidth", width) }
        if height != old.height { ini.set("System", "VideoHeight", height) }
        if windowed != old.windowed { ini.set("System", "Window", windowed) }
        if filter != old.filter { ini.set("System", "Filter", filter) }
        if bumpMapping != old.bumpMapping { ini.set("System", "BumpMapping", bumpMapping) }
        if volumetric != old.volumetric { ini.set("System", "Volumetric", volumetric) }
        if narrationFont != old.narrationFont { ini.set("tomb4", "narration_font", narrationFont) }
        if ffmpegPath != old.ffmpegPath {
            if let ffmpegPath, !ffmpegPath.isEmpty { ini.set("tomb4", "ffmpeg_path", ffmpegPath) } else { ini.remove("tomb4", "ffmpeg_path") }
        }
        if gameData != old.gameData {
            if let gameData, !gameData.isEmpty { ini.set("paths", "game_data", gameData) } else { ini.remove("paths", "game_data") }
        }
    }
}

public extension DataRoot {
    /// The engine's settings as the file has them now.
    func engineSettings() throws -> EngineSettings {
        EngineSettings(ini: try IniFile.load(configFile))
    }

    /// Reads the file, lets `change` alter the settings, and writes back the keys that changed.
    /// The file is read anew each time: the engine writes it too (at every start, and when the
    /// player changes keys or volume in a game).
    @discardableResult
    func updateEngineSettings(_ change: (inout EngineSettings) -> Void) throws -> EngineSettings {
        var ini = try IniFile.load(configFile)
        let old = EngineSettings(ini: ini)
        var new = old
        change(&new)
        guard new != old else { return old }
        let before = ini
        new.write(into: &ini, changedFrom: old)
        if ini != before { try ini.write(to: configFile) }
        return new
    }
}
