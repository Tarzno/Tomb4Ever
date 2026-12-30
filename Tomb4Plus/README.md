# The engine of Tomb4Ever

This folder holds the engine: [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus) by SaracenOne, brought to macOS
and changed since 2026 for [Tomb4Ever](../README.md). It runs custom levels made with the Tomb Raider Level Editor,
and what authors added to them with TRNG, its plugins, FLEP, and TREP.

If you want to play, start with the [main page](../README.md): the app brings this engine along and sets everything
up. This page is for people who build the engine, start it by hand, or change it.

* [USING.md](USING.md): starting the engine without the app, and every setting it knows
* [CHANGELOG.md](CHANGELOG.md): what changed, in Tomb4Ever and before it in Tomb4Plus
* [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md): everything in here that is other people's work

## How it differs from Tomb4Plus

The changes start from Tomb4Plus' branch `level_editor_v2` at commit `2aa15f6` (October 24th 2025), whose whole
history is part of this repository.

| | Tomb4Plus | here |
| :--- | :--- | :--- |
| Runs on | Windows | macOS 14 or later on Apple silicon. The Windows code is still in the sources, but nobody builds or tests it here. |
| Drawing | through bgfx | through bgfx, with Metal |
| Program | `tomb4plus_x64_release.exe` | `tomb4ever-cli` |
| Settings and savegames | `%APPDATA%\Tomb4Plus` | `~/Library/Application Support/Tomb4Ever` |
| Manifest of a game | made with [tomb4_feature_extractor](https://github.com/SaracenOne/tomb4_feature_extractor) | written by the app, or by `tomb4ever-manifest`, a rewrite of that tool in Swift |
| TRNG's plugins | support begun | rebuilt inside the engine, 27 of them; a game's own DLLs are never run |
| Savegames | TRNG's format begun | TRNG's format in both directions: the Windows original loads ours, and ours loads its |
| Shadow, climb-up delay, light on furniture, echo | the improved form in every game | as each game's own engine has them; the improved form is an option |

Taken out were only files for Windows: the program's resources and icon, and the Discord library.

**If you are looking for a version for Windows,** use [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus) itself.

## Building

You need Xcode and two packages from [Homebrew](https://brew.sh): `brew install cmake sdl2-compat`. Then, from the
top folder of the repository:

```sh
cmake -S Tomb4Plus -B Tomb4Plus/build -DCMAKE_BUILD_TYPE=Release
cmake --build Tomb4Plus/build -j 8          # → Tomb4Plus/build/TOMB4/tomb4ever-cli
```

The source files are found by CMake when it is set up. After you add one, run the first line again.

## Where things are

| Folder | What |
| :--- | :--- |
| `TOMB4/game/` | the game itself, file by file as in the original: Lara, enemies, objects, camera, inventory, savegames |
| `TOMB4/game/trng/` | TRNG's triggers, script commands, and savegame format; its plugins; FLEP's patches |
| `TOMB4/game/trep/` | TREP: FURR scripts and eSSe |
| `TOMB4/specific/` | window, drawing, sound, input, videos, settings, and what is special to macOS |
| `TOMB4/tomb4/` | the game's manifest, the options, and what the app asks the engine for |
| `TOMB4/shaders/` | the shaders; they are compiled with the engine |

Comments often name a **log number** ("log 707") or a file in `docs/`. Those are the project's working notes. They are
not part of the repository; what matters for the code stands in the comment itself.

Many places can report what they do. `T4P_GETENV("T4P_DEBUG_...")` in the sources shows the name of the environment
variable that turns a report on.

## Contributing

The most helpful contribution is a [pull request](https://github.com/Tarzno/Tomb4Ever/pulls) with a fix that was tried
in the game, also for games that are not on the list of tested ones. A coding agent with a current frontier model is a
good way to get there. A real bug without a fix can go into the [issues](https://github.com/Tarzno/Tomb4Ever/issues);
the time for support is limited, so a reply may take a while. Two rules decide how a feature is built:

* **The original is the measure:** `tomb4.exe` as that game patched it, with the plugins it brings along. A guess that
  looks right in one game is often wrong in the next.
* **An error of the original may be corrected, its design is followed.**

So a pull request or an issue should say what the original does, and name the game and the level. A savegame from just
before helps, and so does a picture from Windows. Please do not attach the game itself.

What concerns Tomb4Plus on Windows belongs [there](https://github.com/SaracenOne/Tomb4Plus).

## License

This project is licensed under the GNU General Public License, version 3: see [LICENSE](LICENSE).

Tomb4Plus is a fork of [TOMB4](https://github.com/Trxyebeep/TOMB4), Troye's open reimplementation of the engine of
*Tomb Raider: The Last Revelation*. This port's changes are Copyright (C) 2026 Tarzno and Anthropic Claude, also under
GPL-3.0. Every component from other projects, its license and what a release must carry:
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

This is an unofficial fan project, free of charge. The original game, Tomb Raider: The Last Revelation, was developed by Core Design Ltd.
and published by Eidos Interactive. Today Tomb Raider and Lara Croft belong to Crystal Dynamics or its affiliates. The studio is part of
Embracer Group's Fellowship Entertainment. This project is not affiliated with, sponsored by, or endorsed by any of these companies.
