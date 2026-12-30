# Changelog

Tomb4Ever continues Tomb4Plus. Its own versions come first; below them stands what Tomb4Plus had done before.

# Tomb4Ever

## [0.1.1](https://github.com/Tarzno/Tomb4Ever/releases/tag/v0.1.1) (December 30th 2026)

Corrections and small improvements.

- Directions in the app's hints, and in answers from Claude, are those of the game's own compass. They were wrong in
  The Quest of Gold, Tomb Raider Redux, Tomb Raider - Biohazard, Movement at the Monastery, and Shadow of Darkness.
- `config.ini` is written only when a setting has changed, and never in place: a second game that starts at the same
  moment can no longer find it empty and put the standard settings into it. A setting the app takes out while a game
  runs stays out, and a file that cannot be read is left alone.
- A torch that lies on the ground rests on it and leans with a slope; it was partly sunk in, as in the original. A thrown
  torch that hits something no longer jumps to where Lara stands, an error of the original.
- The app's progress sign and its list of levels follow the way through the game instead of the order of its script. In
  a game that is played in another order, like The Quest of Gold, far too many levels counted as completed. A level that
  begins again after a mistake no longer counts as finished, and a level without its file is not counted. A time that
  is not all of the time spent in a level says "over."
- The app marks a game as completed by itself also when it ends before the last level of its script, as Tomb Raider Redux
  and The Cherubim are Calling do. A completed mark that was taken off stays off.
- The hints for The Cherubim are Calling come at once. The engine played the game's opening video to its end, unseen, each
  time the app asked it about a level.
- The engine's own documents ([README](README.md), [USING](USING.md), and this one) describe Tomb4Ever.
- The player's guide: the HEAL cheat needs the "Cheats" option.

## [0.1](https://github.com/Tarzno/Tomb4Ever/releases/tag/v0.1) (December 26th 2026)

The first release. What is new since Tomb4Plus:

**On the Mac**

- Runs natively on Apple silicon, macOS 14 or later, drawing with Metal.
- An app that keeps the games in one library, sets them up, backs up savegames, and gives hints.
- A settings window before the game (hold Ctrl), like the original's setup program.
- Videos, played with the FFmpeg installed on the Mac.
- Pictures with F12.
- Settings and savegames are in `~/Library/Application Support/Tomb4Ever`. The program is called `tomb4ever-cli`.

**TRNG**

- Every flipeffect, action, and condition trigger and every animation command that is known of TRNG, up to version
  1.3.1.0: among them diaries, the input box, keypads, elevators, demos, cutscene actors, mirrors, speech, the
  binoculars' instruments, scaled objects, and the global triggers.
- Its script commands, except four that no tested game uses: `SoundSettings=`, `LogItem=`, `DiagnosticType=`, and
  `NewSoundEngine=DISABLED`. The log names them when a game does.
- Its enemies, vehicles, and other objects.
- Texts as TRNG draws them, with the fonts of the script or a clear font of the port's own.
- Its savegame format, in both directions between Tomb4Ever and Windows.

**Plugins,** rebuilt inside the engine: AkyVMix01, AkyVMix02, AkyVMix03, AODfanChocolateFanChronicles,
AODfanChocolateFanTR1, AutomaticFov, BASS, Blade, Camera, ChocolateFanFlareSFX, ClassicInventory, Cleaner, Cranes,
DesertEagle, Drones, FlexiblePatcher, Fog, footprints, Freeclimbing_Krystian, Kitten, MechWarrior, ObjectHelper,
ParticleSystem, Rollingball, SW_Robot, TokyoSU, and Video.

**FLEP and TREP**

- FLEP's patches are read from the game's own files and followed, also those a level builder made by hand in
  `tomb4.exe`.
- FURR scripts, and eSSe with its script of its own (`SCRIPT2.DAT`).

**Closer to the original**

- Hundreds of the game's own routines were compared with `tomb4.exe`, and where they differed, corrected: movement,
  enemies, vehicles, pushable blocks, camera, light, fog, water, sprites, and sound.
- Lara's shadow, the delay before she pulls herself up, light on furniture, and echo are now as in each game. Before,
  the improved form was on for every game; it is an option now.

**Safer**

- A savegame is written beside the old one and then takes its place, so a crash or a full disk costs nothing.
- Damaged or unusual level files, scripts, and savegames are checked before they are used.

**For other programs**

- New arguments: `LOAD=`, `SETUP`, and some that answer a question without a window (see [USING](USING.md)).
- Files that only the Windows version needs were taken out, among them the Discord library.

# Tomb4Plus

## After 0.2.2.0-alpha (August 2024 to October 2025, not released)

Work on Tomb4Plus' branch `level_editor_v2`, on which Tomb4Ever is built. Put together from its history.

- Moved the build to CMake and updated SDL2.
- Began writing and reading TRNG's savegame format.
- Moved timed TRNG effects (rotation, blocked and simulated keys) to progressive actions.
- Added more TRNG triggers, among them attracting Lara up and down, and more arithmetic and variables.
- Added FURR commands: INC_SPRINT, LARA_DRIP, ENVIRONMENT, IF_PRESSED, IF_NOT_PRESSED, IF_CARRY_GUNS,
  IF_NOT_CARRY_GUNS, REMOVE_PISTOLS, SET_BINOCULARS, SET_CROWBAR.
- Added the hydra, the doberman, and TR5's chef, and fixed the guardian.
- Added hard collision for static objects, basic support for several mirrors, configurable raising blocks, settings
  for cold breath, and custom font colors and line spacing.
- Added an experimental TR5-style camera, hiding the screen, and seeking in music.
- Fixed climbing around corners on ladders, pathfinding after a pushable block moved, climbable pushable blocks after a
  savegame, alpha blending, and textures in some TRNG levels.

## [0.2.2.0-alpha](https://github.com/SaracenOne/Tomb4Plus/releases/tag/0.2.2.0-alpha) (August 13th 2024)

- Made application aware of high-DPI monitor settings.

## [0.2.1.0-alpha](https://github.com/SaracenOne/Tomb4Plus/releases/tag/0.2.1.0-alpha) (April 17th 2024)

- Fixed major regression when climbing around an inner corner.
- Added WEATHER_SET_X_DISTANCE_FOG_VALUE flipeffect.
- Added WEATHER_SET_X_END_FOG_LIMIT_FOR_DISTANCE_FOG flipeffect.
- Added multiplier when adding shotgun shell equipment.
- Added music track playback when entering a boat.
- Improved accuracy of CREATURE_IS_CURRENTLY condition.
- Improved accuracy of OPEN_OR_CLOSE_ITEM action.
- Improved accuracy of KILL_OBJECT action.
- Improved accuracy of TRNG actions oneshot flag.
- Added log warnings when unsupported OCB codes are used for tightrope.
- Added CUST_KEEP_DEAD_ENEMIES.
- Added CUST_LOOK_TRANSPARENT.
- Fixed CUST_SET_STATIC_DAMAGE.
- Fixed CUST_HAIR_TYPE.
- Added FMOV_HEAVY_AT_END, FMOV_TRIGGERS_ALL, and FMOV_HEAVY_ALL flags.
- Fixed position of audio for when moving statics.
- Added support for alternative sample rates in XAudio2.
- Fixed fog rendering in title level.
- Added dart and falling block customisation.
- Fixed camera targets not reseting when calling triggergroups.

## [0.2.0.0-alpha](https://github.com/SaracenOne/Tomb4Plus/releases/tag/0.2.0.0-alpha) (April 9th 2024)

- Added support for native 64-bit build.
- Added early BGFX OpenGL renderer to replace legacy D3D renderer.
- Added MSAA support to BGFX renderer.
- Added support for volumetric and coloured distance fog in the same level.
- Made application Unicode aware.
- Added optional TR5-style inventory shading.
- Made special object point light ambient calculations more accurate to TR4.
- De-hardcoded static object shatter properties.
- Experimental Chronicles-style coloured fog.
- Replaced Tomb4 distance fog setting with option to speecify a minimum polygon clip range.
- Added movement with analog stick.
- Added freeze camera cheat.
- Improved compatibility with TRNG existing triggers, scripting, animation, MultiEnvConditions, and other features (thanks to Paolone for releasing the TRNG source code).
- Added TRNG standard string print trigger.
- Added Early WIP boat implementation.
- Fixed TRNG fog setting and add support for negative fog values.
- Added support for early SOUND_SET_X_VOLUME_FOR_AUDIO_TRACK_ON_CHANNEL trigger.
- Fixed ng_input_simulate_oneshot.
- Added support for TRNG variable comparison conditionals.
- Added CUST_CAMERA support.
- Added SCREEN_FLASH_SCREEN_WITH_LIGHT_COLOR_FOR_DURATION.
- Added ANIMCOMMAND_ACTIVATE_HEAVY_TRIGGERS_IN_SECTOR_WHERE_LARA_IS.
- Added TRIGGER_SET_X_MOVEABLE_AS_ACTIVE_ITEM.
- Added TRIGGER_REMOVE_X_MOVEABLE_AS_ACTIVE_ITEM.
- Added TRIGGERGROUP_ENABLE_NEWLY_THE_ONESHOT_X_TRIGGERGROUP_ALREADY_PERFORMED.
- Added support for swamp rooms.
- Fixed ItemGroup triggers.
- Improved buggy AssignSlot behaviour.
- Implemented more LARA_IS_PERFORMING_X_ACTION conditional checks.
- Partially implemented CUST_HAIR_TYPE.
- Added GT_LOADED_SAVEGAME.
- Added GT_USED_BIG_MEDIPACK.
- Added GT_USED_LITTLE_MEDIPACK.
- Changed detection method for presence of TRNG triggers.
- Partially implementated ENEMY_EFFECTS_APPLY_ON_X_MOVEABLE_THE_E_EFFECT.
- Added additional StaticFlags support.
- Fix selecting items activating irrelevant inverted global triggers.
- Support for TREP smash and kill rolling balls.
- Added CHANGE_ACCEL FURR opcode.
- Added CHANGE_VERT_ACCEL FURR opcode.
- Added LOAD_LEVEL FURR opcode.
- Added ACTIVATE_ITEM FURR opcode.
- Added DRAW_ITEM FURR opcode.
- Added SWAP_LARA_MESH FURR opcode.
- Added INC_HP FURR opcode.
- Added INC_AIR FURR opcode.
- Added SET_POISON FURR opcode.
- Added ADD_KEY FURR opcode.
- Added REMOVE_KEY FURR opcode.
- Added ADD_QUESTITEM FURR opcode.
- Added REMOVE_QUESTITEM FURR opcode.
- Added SET_WATERSKIN1 FURR opcode.
- Added SET_WATERSKIN2 FURR opcode.
- Added SET_PUZZLEITEM FURR opcode.
- Added ADD_PUZZLEITEM FURR opcode.
- Added ADD_PUZZLECOMBO FURR opcode.
- Added ADD_SUPPLY FURR opcode.
- Added ADD_WEAPON FURR opcode.
- Added REMOVE_WEAPON FURR opcode.
- Added SET_HP FURR opcode.
- Added RESET FURR opcode (incomplete).
- Added IF_LARA opcodes.
- Fixed ROTATE FURR opcode.
- Added disable_sentry_flame_attack toggle.
- Improved bar customisation flexibility.
- Added envmap sprite index customisation.
- Added fallback for invalid Lara meshswaps in savegames.
- Fixed game_data directory creation.
- Reverted default looped audio track range to original.
- Added Workaround for drawing objects with invalid mesh and animation data.
- Fixed Last Revelation cutscene skipper mesh swaps.
- Fixed Lara rotating when interacting with a small switch.
- Improved accuracy of CreatureAnimation function.
- Added optional 'fix_vertical_water_warp' toggle.
- Fixed fog in train levels.

## [0.1.0.1-alpha](https://github.com/SaracenOne/Tomb4Plus/releases/tag/0.1.0.1-alpha) (February 15th 2024)

- Fix typo in README.md file linking to tomb4_feature_extractor.

## [0.1.0.0-alpha](https://github.com/SaracenOne/Tomb4Plus/releases/tag/0.1.0.0-alpha) (February 14th 2024)

Initial release.