# Plugin_ParticleSystem inside Tomb4Plus

This folder is **Plugin_ParticleSystem** by KrysB4k and asasas9500
(https://github.com/KrysB4k/Plugin_ParticleSystem, GPL-3.0 - `LICENSE.Plugin_ParticleSystem`),
a Lua-scriptable particle engine for TRNG, compiled into the engine instead of loaded as a DLL.

* **Revision:** commit `d08f170` (2025-10-11) - the one the DLL of the installed game that uses the
  plugin (*Secrets of Cleopatra's Tomb*) was built from, found by the Lua names in that DLL. The
  plugin's API changed afterwards (`colorFadeTime` -> `colFadeTime`, `killPartsOfGroup` -> `killParts`,
  `laraBurn` -> `burnLara`, Lua 5.4 -> 5.5 ...); a game built for a later revision needs that revision.
* **`lua/`** is Lua 5.4.8 as the plugin ships it (MIT licence, see `lua/lua.h`), with the plugin's own
  `luaconf.h`: 32-bit integers and float numbers (`LUA_32BITS`). `lua.c` / `luac.c` are left out.
* **Taken unchanged in substance:** `particle.*`, `luabridge.*`, `luafunctions.cpp`, `luaglobals.cpp`,
  `luahelpers.cpp`, `luaparticles.cpp`, `utilities.*`, `noise.*`, `vector3f.*`, `script.*`, `logger.h`.
* **Changed for this engine** (each change is commented `Tomb4Plus` at its place):
  * `ps_tomb4.h` replaces the plugin's `StdAfx.h`, `definitions/*.h` and `trng/trng.h`: the plugin reads
    tomb4 through exe addresses and 32-bit structures, the engine has the same routines and globals by
    name. Field names follow the engine (`pos.x_pos` for `pos.xPos`); `long` became `int32_t`.
  * `ps_slots.h` is the `SLOT_` list of the plugin's `Tomb_NextGeneration.h`.
  * `ps_main.cpp` replaces `Plugin_ParticleSystem.cpp` (TRNG callbacks, two code patches, savegame).
  * `logger.cpp` writes to the engine's log instead of a Windows console or a dated file.
  * `script.cpp` finds and reads `levelscripts/` and `modulescripts/` through the engine's
    case-insensitive file lookup.
  * `particle.cpp`: the sprite projection uses the engine's float view matrix; the DIAGNOSTICS timing
    is stubbed; a mesh particle's draw is marked as a plugin's, which FLEP's vertex shader rules leave
    alone (log 898).
  * `utilities.cpp`: dynamic lights come from the engine's list; `luaglobals.cpp`: TRNG's variables are
    read and written through a copy in TRNG's layout (`PSPort::TrngVars`).
