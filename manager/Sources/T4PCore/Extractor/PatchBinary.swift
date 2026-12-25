import Foundation

/// trle_patch_binary.py: what a patched tomb4.exe (TREP, FLEP) or a FLEP `patches.bin` says, read value by value at fixed
/// offsets and kept where it differs from the stock engine's. The order of the reads and of the keys is the Python's.
/// (The Python's `print` lines - values it notices and does not write into the manifest - are left out.)
enum PatchBinaryType { case trepExe, flepExe, flepExternalBinary }

struct PatchData {
    var audio = PyDict(), bars = PyDict(), font = PyDict(), gfx = PyDict(), objects = PyDict(), environment = PyDict()
    var lara = PyDict(), stat = PyDict(), creature = PyDict(), camera = PyDict(), misc = PyDict()
    // "meta_info": not written into the manifest
    var esseFileLoading = false, esseScriptedParams = false, esseMultipleMirrors = false, furrSupport = false
}

enum PatchBinary {
    private enum Gradient { case normal, tr5, flat }

    static func read(_ url: URL, isExtendedExeSize: Bool, isUsingRemappedMemory: Bool, type: PatchBinaryType) throws -> PatchData {
        let f = try PyFile(url)
        var data = PatchData()
        data.audio = try audioInfo(f, isUsingRemappedMemory, type)
        data.bars = try barsInfo(f, type)
        data.font = try fontInfo(f)
        data.gfx = try gfxInfo(f, type)
        data.objects = try objectsInfo(f, type)
        data.environment = try environmentInfo(f, type)
        data.lara = PyDict()
        data.stat = try statInfo(f, type)
        data.creature = try creatureInfo(f)
        data.camera = try cameraInfo(f, type)
        data.misc = try miscInfo(f, type)
        try weaponInfo(f, type)
        try extendedInfo(f, isExtendedExeSize, isUsingRemappedMemory, &data, type)
        return data
    }

    // MARK: objects

    /// data_tables.keyed_object_customization: only the customized slots, each naming its slot first.
    static func keyed(_ bySlot: [PyDict]) -> [PyValue] {
        bySlot.enumerated().compactMap { slot, fields in
            guard !fields.isEmpty else { return nil }
            var entry = PyDict([("object_id", .int(slot))])
            for key in fields.keys { entry[key] = fields[key] }
            return .dict(entry)
        }
    }

    private static func objectsInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        var customization = [PyDict](repeating: PyDict(), count: ExtractorTables.objectCount)

        if type == .trepExe {
            for row in ExtractorTables.enemyHealth {
                try f.seek(row.address)
                let health = f.readS16()
                if health != row.standard { customization[row.slot]["hit_points"] = .int(health) }
            }
            // Small Scorpion
            if try f.compare(0x0005BF66, [0xE9, 0x8D, 0x5A, 0x05, 0x00, 0x90, 0x90]) {
                let health = try f.s16(0x000B19FF)
                if health != 8 { customization[106]["hit_points"] = .int(health) }
            }

            // Darts
            let dartsInterval = try f.s16(0x00013E69)
            if dartsInterval != 24 { info["darts_interval"] = .int(dartsInterval) }
            let dartsSpeed = try f.s16(0x00013F3E)
            if dartsSpeed != 256 { info["darts_speed"] = .int(dartsSpeed) }
            let dartsColor = try f.bgr(0x0008B121)
            if dartsColor.isNot(120, 60, 20) { info["darts_color"] = dartsColor.value }

            // Falling block
            let fallingBlockTimer = try f.s16(0x00013A9F)
            if fallingBlockTimer != 60 { info["falling_block_timer"] = .int(fallingBlockTimer) }
            let tremble = try f.s16(0x00013AEF)
            _ = try f.s16(0x00013B02)
            if tremble != 1023 { info["falling_block_tremble"] = .int(tremble) }

            for row in ExtractorTables.enemyDamage {
                try f.seek(row.address)
                var damage = 0
                if row.size == 1 { damage = f.readS8() } else if row.size == 2 { damage = f.readS16() }
                if row.invert { damage = -damage }
                if damage != row.standard {
                    for slot in row.slots {
                        switch row.damage {
                        case 1: customization[slot]["damage_1"] = .int(damage)
                        case 2: customization[slot]["damage_2"] = .int(damage)
                        case 3: customization[slot]["damage_3"] = .int(damage)
                        default: break
                        }
                    }
                }
            }
            _ = try f.s16(0x0000E3EC)       // beetle dispersion
            _ = try f.s8(0x0003A7AD)        // magical attack divider
            _ = try f.u8(0x000042CC)        // mutant locust attack
        }

        // Only include the array if any objects were customized.
        let list = keyed(customization)
        if !list.isEmpty { info["object_customization"] = .list(list) }
        return info
    }

    // MARK: font, creatures, camera, misc, statistics

    private static func fontInfo(_ f: PyFile) throws -> PyDict {
        var info = PyDict()
        let blink = try f.u8(0x000521B0)
        if blink != 5 { info["text_or_critical_bar_blink_interval"] = .int(blink) }
        func color(_ key: String, _ at: Int, _ r: Int, _ g: Int, _ b: Int) throws {
            let c = try f.rgb(at)
            if c.isNot(r, g, b) { info[key] = c.value }
        }
        try color("main_font_main_color", 0x000ADEF8, 128, 128, 128)
        try color("main_font_fade_color", 0x000ADEFC, 128, 128, 128)
        try color("options_title_font_main_color", 0x000ADF18, 192, 128, 64)
        try color("options_title_font_fade_color", 0x000ADF1C, 64, 16, 0)
        try color("inventory_title_font_main_color", 0x000ADF28, 224, 192, 0)
        try color("inventory_title_font_fade_color", 0x000ADF2C, 64, 32, 0)
        try color("inventory_item_font_main_color", 0x000ADF10, 128, 128, 128)
        try color("inventory_item_font_fade_color", 0x000ADF14, 16, 16, 16)
        return info
    }

    private static func creatureInfo(_ f: PyFile) throws -> PyDict {
        var info = PyDict()
        if try f.isNop(0x0003F1F3, 0x0003F1F4) { info["disable_sentry_flame_attack"] = .bool(true) }
        return info
    }

    private static func cameraInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .trepExe {
            func value(_ key: String, _ at: Int, _ standard: Int) throws {
                let v = try f.s16(at)
                if v != standard { info[key] = .int(v) }
            }
            try value("chase_camera_vertical_orientation", 0x00042DB9, -1820)
            try value("look_camera_distance", 0x0004387C, -1024)
            try value("add_on_battle_camera_top", 0x000444C5, 256)
            try value("camera_speed", 0x00044574, 10)
            try value("normal_camera_distance", 0x0004459C, 1536)
            // "Unify normal and battle camera" is only noticed: three reads, the later ones only while the earlier hold.
            if try f.s8(0x0002D6FE) == 0, try f.s8(0x0002D729) == 0 { _ = try f.s8(0x0002D7EE) }
        }
        return info
    }

    private static func miscInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        let blink = try f.u8(0x000521B0)
        if blink != 5 { info["text_or_critical_bar_blink_interval"] = .int(blink) }
        let legendTimer = try f.u8(0x00050F59)
        if legendTimer != 150 { info["legend_timer"] = .int(legendTimer) }

        if type == .trepExe {
            _ = try f.u8(0x0001D0C0)                                    // look transparency: noticed only
            // Lara impales on spikes
            if try f.isNop(0x000160ED, 0x000160EE) { info["lara_impales_on_spikes"] = .bool(true) }
            _ = try f.u16(0x0004D013); _ = try f.u16(0x0004D019)        // static shatter range: noticed only
            // Poison Dart Bugfix
            if try f.compare(0x00014044, [0xF2]) { info["darts_poison_fix"] = .bool(true) }
            _ = try f.s16(0x00014048)                                   // poison dart value: noticed only
            if try !f.isNop(0x0002B7C1, 0x0002B7CB) { _ = try f.isNop(0x0002B845, 0x0002B84F) }   // fix holsters: noticed only
            // Always Exit From Statistics Screen
            if try f.u8(0x0007AD9B) == 0xC6,
               try f.compare(0x0007ADA2, [0xE8, 0x99, 0x36, 0xFE, 0xFF, 0x83, 0xC4, 0x0C, 0xB0, 0x01, 0xC3]) {
                info["always_exit_from_statistics_screen"] = .bool(true)
            }
        }
        // Disable Motorbike headlights
        if try f.u8(0x000639F0) == 0xC3 { info["disable_motorbike_headlights"] = .bool(true) }
        return info
    }

    private static func statInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .trepExe {
            let secrets = try Py.int(try f.fixedString(0x000B1785, 2))
            if secrets != 70 { info["secret_count"] = .int(secrets) }

            var equipment: [PyValue] = []
            func modifier(_ object: Int, _ amount: Int) {
                equipment.append(.dict(PyDict([("object_id", .int(object)), ("amount", .int(amount))])))
            }
            if try f.isNop(0x0005B426, 0x0005B42B) { modifier(349, 0) }               // pistols removed
            if try f.u8(0x0005B455) <= 0 { modifier(371, 0) }                         // no binoculars
            if try f.isNop(0x0005B475, 0x0005B476) { modifier(246, 1) }               // crowbar
            let largeMedipacks = try f.s16(0x0005B469)
            if largeMedipacks != 1 { modifier(368, largeMedipacks) }

            var smallMedipacks = 3, flares = 3
            if try f.u8(0x0005B443) == 0xB4 {
                smallMedipacks = try f.u8(0x0005B446)
                flares = try f.u8(0x0005B444)
            } else {
                smallMedipacks = try f.s32(0x0005B444)
                flares = try f.s32(0x0005B444)
            }
            if smallMedipacks != 3 { modifier(369, smallMedipacks) }
            if flares != 3 { modifier(373, flares) }
            if !equipment.isEmpty { info["equipment_modifiers"] = .list(equipment) }
        }
        return info
    }

    // MARK: bars

    private static func updateBarBackgroundColors(_ f: PyFile, _ bar: inout PyDict) throws {
        let address1 = try f.u8(0x00079083), address2 = try f.u8(0x0007B316)
        // The Python holds 0xffffffff for "stock" and a colour dictionary otherwise; the two are compared as they are.
        var border1: PyColor?, border2: PyColor?
        if address1 != 0x83 { border1 = try f.bgr(0x00079084) }
        if address2 != 0x83 { border2 = try f.bgr(0x0007B317) }
        if border1 != border2 { return }                // "Border color: MISMATCH."
        if let border1 {
            var rect = PyDict()
            for corner in ["upper_left_color", "upper_right_color", "lower_right_color", "lower_left_color"] { rect[corner] = border1.value }
            bar["border_rect"] = .dict(rect)
        }
    }

    private static func constructBar(_ bar: inout PyDict, _ main: PyValue, _ fade: PyValue, _ type: Gradient) {
        let black = PyValue.dict(PyDict([("r", .int(0)), ("g", .int(0)), ("b", .int(0))]))
        let corners = ["upper_left_color", "upper_right_color", "lower_right_color", "lower_left_color"]
        let upper: [PyValue], lower: [PyValue]
        switch type {
        case .normal: upper = [fade, fade, main, main]; lower = [main, main, fade, fade]
        case .tr5: upper = [black, black, fade, main]; lower = [main, fade, black, black]
        case .flat: upper = [main, fade, fade, main]; lower = [main, fade, fade, main]
        }
        bar["upper_rect"] = .dict(PyDict(Array(zip(corners, upper))))
        bar["lower_rect"] = .dict(PyDict(Array(zip(corners, lower))))
    }

    private static func healthBar(_ f: PyFile, _ type: Gradient) throws -> PyDict {
        var bar = PyDict()
        let main = try f.bgr(0x0007B5B0), fade = try f.bgr(0x0007B5BA), alternative = try f.bgr(0x0007B5AB)
        if main.isNot(255, 0, 0) || fade.isNot(0, 0, 0) || alternative.isNot(0, 255, 0) || type != .normal {
            constructBar(&bar, main.value, fade.value, type)
        }
        try updateBarBackgroundColors(f, &bar)
        let width = try f.s16(0x0007B5C5)
        if width != 150 { bar["width"] = .int(width) }
        let height = try f.u8(0x0007B5C3)
        if height != 12 { bar["height"] = .int(height) }
        if try f.compare(0x0007B5CC, [0x50, 0xD7]) { bar["is_animated"] = .bool(true) }
        return bar
    }

    private static func poisonBar(_ f: PyFile, _ type: Gradient) throws -> PyDict {
        var bar = PyDict()
        let main = try f.bgr(0x0007B5B0), fade = try f.bgr(0x0007B5BA), alternative = try f.bgr(0x0007B5AB)
        if main.isNot(255, 0, 0) || fade.isNot(0, 0, 0) || alternative.isNot(0, 255, 0) || type != .normal {
            // The Python starts the poison colour from black (keys r, g, b) and adds the alternative colour to it.
            let poison = PyColor(r: min(alternative.r, 255), g: min(alternative.g, 255), b: min(alternative.b, 255), bgrOrder: false)
            constructBar(&bar, poison.value, fade.value, type)
        }
        try updateBarBackgroundColors(f, &bar)
        let width = try f.s16(0x0007B5C5)
        if width != 150 { bar["width"] = .int(width) }
        let height = try f.u8(0x0007B5C3)
        if height != 12 { bar["height"] = .int(height) }
        if try f.compare(0x0007B5CC, [0x50, 0xD7]) { bar["is_animated"] = .bool(true) }
        return bar
    }

    private static func airBar(_ f: PyFile, _ type: Gradient) throws -> PyDict {
        var bar = PyDict()
        let main = try f.bgr(0x0007B565), fade = try f.bgr(0x0007B56D)
        if main.isNot(0, 0, 255) || fade.isNot(0, 0, 0) || type != .normal { constructBar(&bar, main.value, fade.value, type) }
        try updateBarBackgroundColors(f, &bar)
        let width = try f.s16(0x0007B579)
        if width != 150 { bar["width"] = .int(width) }
        let height = try f.u8(0x0007B575)
        if height != 12 { bar["height"] = .int(height) }
        let x = try f.s16(0x0007B57F)
        if x != 490 { bar["x_offset"] = .int(x) }
        if try f.compare(0x0007B587, [0x95, 0xD7]) { bar["is_animated"] = .bool(true) }
        return bar
    }

    private static func sprintBar(_ f: PyFile, _ type: Gradient) throws -> PyDict {
        var bar = PyDict()
        let main = try f.bgr(0x0007B523), fade = try f.bgr(0x0007B528)
        if main.isNot(0, 255, 0) || fade.isNot(0, 0, 0) || type != .normal { constructBar(&bar, main.value, fade.value, type) }
        try updateBarBackgroundColors(f, &bar)
        let width = try f.s16(0x0007B538)
        if width != 150 { bar["width"] = .int(width) }
        let height = try f.u8(0x0007B536)
        if height != 12 { bar["height"] = .int(height) }
        let x = try f.s16(0x0007B531)
        if x != 490 { bar["x_offset"] = .int(x) }
        if try f.compare(0x0007B541, [0xDB, 0xD7]) { bar["is_animated"] = .bool(true) }
        return bar
    }

    private static func loadingBar(_ f: PyFile, _ type: Gradient) throws -> PyDict {
        var bar = PyDict()
        let main = try f.bgr(0x0007B65A), fade = try f.bgr(0x0007B65F)
        if main.isNot(159, 31, 128) || fade.isNot(0, 0, 0) || type != .normal { constructBar(&bar, main.value, fade.value, type) }
        try updateBarBackgroundColors(f, &bar)
        let width = try f.s16(0x0007B693)
        if width != 600 { bar["width"] = .int(width) }
        let height = try f.u8(0x0007B68F)
        if height != 15 { bar["height"] = .int(height) }
        if try f.isNop(0x0007B601, 0x0007B604) { bar["hidden"] = .bool(true) }
        return bar
    }

    private static func barsInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .trepExe {
            let byte = try f.u8(0x0007B0F9)
            let gradient: Gradient = byte == 0x74 ? .tr5 : (byte == 0x6C ? .flat : .normal)
            let health = try healthBar(f, gradient)
            if !health.isEmpty { info["health_bar"] = .dict(health) }
            let poison = try poisonBar(f, gradient)
            if !poison.isEmpty { info["poison_bar"] = .dict(poison) }
            let air = try airBar(f, gradient)
            if !air.isEmpty { info["air_bar"] = .dict(air) }
            let sprint = try sprintBar(f, gradient)
            if !sprint.isEmpty { info["sprint_bar"] = .dict(sprint) }
            let loading = try loadingBar(f, gradient)
            if !loading.isEmpty { info["loading_bar"] = .dict(loading) }
        }
        return info
    }

    // MARK: graphics

    private static func bloodInfo(_ f: PyFile) throws -> PyDict {
        var info = PyDict()
        func value(_ key: String, _ at: Int, _ standard: Int) throws {
            let v = try f.u8(at)
            if v != standard { info[key] = .int(v) }
        }
        try value("blood_size", 0x00038A18, 0x08)
        try value("blood_intensity", 0x0003891C, 0x30)
        try value("blood_speed", 0x00038894, 0x05)
        try value("blood_intensity", 0x0003892C, 0x18)      // the same key a second time, as in the Python
        try value("blood_spread_factor_x", 0x000389A8, 0x07)
        try value("blood_spread_factor_y", 0x000389AB, 0x07)
        return info
    }

    private static func vaporCustomization(_ f: PyFile, _ jumpAddress: Int, _ index: Int) throws -> PyValue {
        var v = PyDict()
        v["start_color"] = try f.readColor(bgr: false).value
        v["start_time"] = .int(f.readS8()); try f.skip(1)
        v["end_color"] = try f.readColor(bgr: false).value
        v["end_time"] = .int(f.readS8()); try f.skip(1)
        v["blending_mode"] = .int(f.readS8()); try f.skip(1)
        v["lifetime"] = .int(f.readS8()); try f.skip(1)
        v["size_variation_lower_byte"] = .int(f.readU8()); try f.skip(1)
        v["size_variation_higher_byte"] = .int(f.readU8()); try f.skip(1)
        v["size_multiplier"] = .int(f.readU8()); try f.skip(1)
        v["rotation"] = .int(f.readU8()); try f.skip(1)
        v["flags"] = .int(f.readU16()); try f.skip(1)
        v["sprite_id"] = .int(f.readU8()); try f.skip(1)
        v["horizontal_speed"] = .int(f.readS8()); try f.skip(1)
        v["horizontal_curve"] = .int(f.readS8()); try f.skip(1)
        v["vertical_speed_1"] = .int(f.readS32()); try f.skip(1)
        v["vertical_speed_2"] = .int(f.readS8())
        let last = f.tell()
        try f.seek(jumpAddress + index * 4)
        v["spawn_interval"] = .int(f.readS8())
        try f.seek(last + 10)
        return .dict(v)
    }

    /// FLEP's vapor code cave: sixteen 47-byte blocks for fifteen OCBs - block 9 is dead code (see the Python's comment).
    private static func vaporOcbBlocks(_ f: PyFile, _ firstBlock: Int, _ spawnIntervalTable: Int) throws -> PyValue {
        try f.seek(firstBlock)
        var presets: [PyValue] = []
        for block in 0..<16 {
            let preset = try vaporCustomization(f, spawnIntervalTable, min(presets.count, 14))
            if block == 9 { continue }
            presets.append(preset)
        }
        return .list(presets)
    }

    private static func vaporInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .flepExe || type == .flepExternalBinary {
            if try !f.isNop(0x000C53E0, 0x000C5C83) {
                try f.seek(0x000C5B21)
                let steam = try vaporCustomization(f, 0x000C5498, 0)
                info["steam_emitters_for_ocb"] = .list([PyValue](repeating: steam, count: 15))
                info["white_smoke_emitters_for_ocb"] = try vaporOcbBlocks(f, 0x000C54E0, 0x000C5408)
                info["black_smoke_emitters_for_ocb"] = try vaporOcbBlocks(f, 0x000C5805, 0x000C5458)
            }
        }
        return info
    }

    private static func gfxInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        let blood = try bloodInfo(f)
        if !blood.isEmpty { info["blood_info"] = .dict(blood) }
        let vapor = try vaporInfo(f, type)
        if !vapor.isEmpty { info["vapor_info"] = .dict(vapor) }
        return info
    }

    // MARK: audio, environment, weapons

    private static func audioInfo(_ f: PyFile, _ remapped: Bool, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .trepExe {
            if remapped {
                if try !f.isNop(0x000F66C0, 0x000F6E7E) {
                    info["new_audio_system"] = .bool(true)
                    info["old_cd_trigger_system"] = .bool(false)
                }
            }
            if try f.compare(0x0000B02A, [0x90, 0x90, 0x90, 0x90, 0x90]) { info["disable_lara_hit_sfx"] = .bool(true) }
            let laraHit = try f.s8(0x0000B029)
            if laraHit != 50 { info["lara_hit_sfx"] = .int(laraHit) }
            if try f.compare(0x0002D814, [0x90, 0x90, 0x90, 0x90, 0x90]) { info["disable_no_ammo_sfx"] = .bool(true) }
            let noAmmo = try f.s8(0x0002D813)
            if noAmmo != 48 { info["no_ammo_sfx"] = .int(noAmmo) }
            let insideJeep = try f.u8(0x000663FE)
            if insideJeep != 98 { info["inside_jeep_track"] = .int(insideJeep) }
            let outsideJeep = try f.u8(0x00066EAD)
            if outsideJeep != 110 { info["outside_jeep_track"] = .int(outsideJeep) }
            let secret = try f.u8(0x0004AACC)
            if secret != 5 { info["secret_track"] = .int(secret) }
            // The patch removes the stock upper bound, so every track from the first one up loops.
            if try f.isNop(0x0004BE2C, 0x0004BE3C) {
                info["first_looped_audio_track"] = .int(try f.u8(0x0004BE28))
                info["last_looped_audio_track"] = .int(127)
            }
        }
        return info
    }

    private static func environmentInfo(_ f: PyFile, _ type: PatchBinaryType) throws -> PyDict {
        var info = PyDict()
        if type == .trepExe {
            if try f.u8(0x000702A6) == 0xEB, try f.u8(0x00070492) == 0xEB, try f.u8(0x000706A8) != 0 {
                info["disable_distance_limit"] = .bool(true)
            }
            // Drawing Distance Range
            let fogEnd = try Py.int(try f.float(0x000B249C))
            if fogEnd != .int(20480) {
                info["far_view"] = fogEnd
                info["fog_end_range"] = fogEnd
            }
            _ = try f.u32(0x00075107); _ = try f.u32(0x0008CE33)          // hard clipping range: noticed only
            // Distant Fog Range
            let fogStart = try Py.int(try f.float(0x000B2498))
            if fogStart != .int(12288) { info["fog_start_range"] = fogStart }
        }
        return info
    }

    /// read_weapon_info: its values are gathered by the Python and never written; only the reads (and their errors) remain.
    private static func weaponInfo(_ f: PyFile, _ type: PatchBinaryType) throws {
        if type == .trepExe {
            for at in [0x000AB876, 0x000AB8C2, 0x000AB89C, 0x000AB877, 0x000AB8C3, 0x000AB89D, 0x000AB871, 0x000AB8BD,
                       0x000AB897, 0x000AB878, 0x000AB8C4, 0x000AB89E, 0x000AB8EA, 0x000AB934] { _ = try f.u8(at) }
        }
    }

    // MARK: the extended exe

    private static func hasGunRicochetEffect(_ f: PyFile) throws -> Bool {
        for (i, byte) in [0xE9, 0xB5, 0x0F, 0x3E, 0x00, 0x90, 0x90].enumerated() {
            if try f.u8(0x00033FC6 + i) != byte { return false }
        }
        return true
    }

    private static func extendedInfo(_ f: PyFile, _ isExtendedExeSize: Bool, _ remapped: Bool, _ data: inout PatchData,
                                     _ type: PatchBinaryType) throws {
        data.esseFileLoading = false
        data.esseScriptedParams = false
        data.esseMultipleMirrors = false
        data.furrSupport = false
        guard isExtendedExeSize else { return }

        if type == .trepExe {
            // FURR support
            if try !f.isNop(0x000C1000, 0x000C2FFF) { data.furrSupport = true }
            // eSSe file loading
            if try !f.isNop(0x000EFBA0, 0x000EFBC8) { data.esseFileLoading = true } else { data.esseFileLoading = try !f.isNop(0x000EFFE0, 0x000F0002) }
            if data.esseFileLoading {
                if try !f.isNop(0x000F0010, 0x000F0A3D) { data.esseScriptedParams = true }
                if try !f.isNop(0x000F5E10, 0x000F6113) { data.esseMultipleMirrors = true }
            }
            if data.esseFileLoading, remapped {
                // Cold breath
                if try !f.isNop(0x000F6550, 0x000F66B8) {
                    data.gfx["cold_breath"] = .string("enabled_in_cold_rooms_only")
                    data.environment["room_cold_flag"] = .int(0x1000)
                    for at in [0x000F6639, 0x000F6645, 0x000F6653, 0x000F6661, 0x000F668F, 0x000F66A0] { _ = try f.u32(at) }
                    _ = try f.u8(0x000F663E)
                }
            }
        }

        // Draw Legend on Flybys
        if try !f.isNop(0x000EF7C0, 0x000EF7F3) { data.misc["draw_legend_on_flyby"] = .bool(true) }
        _ = try f.isNop(0x000EFD90, 0x000EFDCB)                         // HP bar in the inventory: noticed only

        if type == .trepExe {
            // Ricochet SFX
            if try !f.isNop(0x000EE422, 0x000EE43E) { data.misc["enable_ricochet_sound_effect"] = .bool(true) }
            _ = try f.isNop(0x000EFEC0, 0x000EFEDC)                     // revolver shell casings: noticed only
            _ = try f.isNop(0x000EFFC0, 0x000EFFDA)                     // crossbow shell casings: noticed only
            // Custom Switch Animation OCB
            if try !f.isNop(0x000EFBD0, 0x000EFD2D) {
                data.misc["trep_switch_maker"] = .bool(true)
                data.misc["trep_switch_on_ocb_1_anim"] = .int(try f.s16(0x000EFC6E))
                data.misc["trep_switch_off_ocb_1_anim"] = .int(try f.s16(0x000EFD00))
                data.misc["trep_switch_on_ocb_2_anim"] = .int(try f.s16(0x000EFC00))
                data.misc["trep_switch_off_ocb_2_anim"] = .int(try f.s16(0x000EFC96))
                data.misc["trep_switch_on_ocb_5_anim"] = .int(try f.s16(0x000EFC42))
                data.misc["trep_switch_off_ocb_5_anim"] = .int(try f.s16(0x000EFCD8))
                data.misc["trep_switch_on_ocb_6_anim"] = .int(try f.s16(0x000EFC56))
                data.misc["trep_switch_off_ocb_6_anim"] = .int(try f.s16(0x000EFCEC))
            }
            // Rollingball Smash and Kill
            if try !f.isNop(0x000EEDE0, 0x000EEE17) { data.misc["enable_smashing_and_killing_rolling_balls"] = .bool(true) }
            // Teeth spikes kill enemies
            if try !f.isNop(0x000EF3F0, 0x000EF406) { data.misc["enable_teeth_spikes_kill_enemies"] = .bool(true) }
            // Standing Pushables
            if try !f.isNop(0x000EE43F, 0x000EE9DE) { data.misc["enable_standing_pushables"] = .bool(true) }
            // Lara Crawlspace Jump
            if try !f.isNop(0x000EEA72, 0x000EEC3B) {
                data.lara["crawlspace_jump_animation"] = .int(try f.s16(0x000EEBB8))
                data.lara["crawlspace_jump_pit_deepness_threshold"] = .int(try f.s16(0x000EEBAB))
            }
            // Lara Ledge Climb Control
            if try !f.isNop(0x000EF1E0, 0x000EF22A) {
                data.lara["ledge_to_jump_state"] = .int(try f.s16(0x000EF1FC))
                data.lara["ledge_to_down_state"] = .int(try f.s16(0x000EF224))
            }
        } else {
            // Ricochet SFX
            if try hasGunRicochetEffect(f) { data.misc["enable_ricochet_sound_effect"] = .bool(true) }
        }
    }
}
