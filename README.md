<div align="center">

<img src="Images/icon.png" width="128" alt="The Tomb4Ever app icon: the dark silhouette of a woman adventurer on a gray plate">

# Tomb4Ever

**Classic Tomb Raider custom levels, native on your Mac.**<br>
An open-source engine for the levels fans have built with the Tomb Raider Level Editor since 2000,<br>
and an app that keeps them all in one library. No Windows, no Wine, no virtual machine.

![macOS 14 or later](https://img.shields.io/badge/macOS-14%2B-111111?logo=apple&logoColor=white)
![Apple silicon](https://img.shields.io/badge/Apple%20silicon-M--series-7d4cdb)
![Graphics: Metal](https://img.shields.io/badge/graphics-Metal-8a8a8a)
![C++ and Swift](https://img.shields.io/badge/C%2B%2B%20and-Swift-F05138?logo=swift&logoColor=white)
![License: GPL-3.0](https://img.shields.io/badge/license-GPL--3.0-2ea44f)

<a href="../../releases/latest"><img src="https://img.shields.io/badge/Download-for%20macOS-ffb84d?style=for-the-badge&logo=apple&logoColor=black" alt="Download for macOS"></a>
&nbsp;
<a href="README.txt"><img src="https://img.shields.io/badge/Player's%20guide-keys%20%26%20tips-7d4cdb?style=for-the-badge" alt="Read the player's guide"></a>

<br><br>

<img src="Images/scenes.webp" width="860" alt="Six scenes from custom levels running in Tomb4Ever: a camel at a temple stair, a market street, clouds at sunrise, a train in the desert, a tomb front in a cave, and an airplane over mountains at night">

<sub>Dark Secrets of Abydos by Tolle87 &nbsp;·&nbsp; Peak Pyramid by Loch &nbsp;·&nbsp; Movement at the Monastery by Loch<br>
The Plain of Jars by Richard Lawther and Titak &nbsp;·&nbsp; Beyond the Falls of Wadi El-Rayan by shabaobab &nbsp;·&nbsp; Himalayan Mysteries by Titak</sub>

</div>

> **Unofficial fan project, free of charge.** The original game, Tomb Raider: The Last Revelation, was developed by
> Core Design Ltd. and published by Eidos Interactive. Today Tomb Raider and Lara Croft belong to Crystal Dynamics or
> its affiliates. The studio is part of Embracer Group's Fellowship Entertainment. This project is not affiliated
> with, sponsored by, or endorsed by any of these companies. It contains no game data.

## Levels that outgrew their game

In 2000 a level editor came with a Tomb Raider game, and people have not stopped building since. Their levels long
ago left the original behind: new moves and vehicles, enemies of their own, weather, cutscenes, whole adventures of
many hours. Almost all of them are free to download from [trle.net](https://www.trle.net).

They were made for Windows, and for patched versions of a program from 1999. Tomb4Ever runs them natively on a Mac
with Apple silicon.

It all began with [TOMB4](https://github.com/Trxyebeep/TOMB4), Troye's open reimplementation of the Tomb Raider IV engine.
SaracenOne's fork of it, [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus), made it an engine for custom levels.
Tomb4Ever is a fork of Tomb4Plus. It brings the engine to the Mac and rebuilds what the levels expect from the tools they
were made with: **TRNG** and its plugins, **FLEP**, and **TREP**.

## Play in three steps

1. **Get a game.** Pick one on [trle.net](https://www.trle.net) that says "Engine: TR4" and download it.
2. **Add it.** Drag the archive onto the list of games in Tomb4Ever and click **Add**. You do not have to unpack it.
3. **Play.** Select the game and click **Play**. The next time, **Continue** takes you back to your newest savegame.

| Key | Action | Key | Action |
| :--- | :--- | :--- | :--- |
| Arrow keys | Move and turn | <kbd>Ctrl</kbd> | Action, grab |
| <kbd>⇧</kbd> | Walk | <kbd>⌥</kbd> | Jump |
| <kbd>Space</kbd> | Draw weapon | <kbd>End</kbd> | Roll |
| <kbd>Esc</kbd> | Inventory, back | <kbd>F5</kbd> <kbd>F6</kbd> | Save, load |
| <kbd>.</kbd> <kbd>/</kbd> | Duck, sprint | <kbd>F12</kbd> | Take a picture |

You can change the keys in the game's options. The full guide is in the app under **Help**, and here as
[`README.txt`](README.txt).

## The library

<p align="center">
  <img src="Images/library.webp" width="860" alt="The Tomb4Ever window: the list of games with a sign for each one's progress, the savegames of the selected game, and its levels with those already completed">
</p>

- **All your games in one place.** Drop a folder or a .zip, .7z, or .rar archive on the list. The app finds the game in
  it, sets it up, and tells you if it was made for another engine.
- **See how far you are.** Every game shows its progress, level by level, with your play time.
- **Savegames you can trust.** They are backed up each time you start a game from the app. Start from any of them,
  duplicate them, or put an older one back.
- **To Windows and back.** Savegames work in both directions between Tomb4Ever and the original engine.
- **Stuck?** The app can tell you what is still lying around, which doors are shut and what opens them, and how many
  secrets are left: one question at a time, so nothing is given away that you did not ask for. It can also fetch the
  walkthrough from trle.net and open it at your level.
- **Know your game.** Link a game to its page on trle.net to see its cover, rating, and difficulty in the app.
- **Pictures.** <kbd>F12</kbd> takes one while you play. The slideshow turns them into a screen full of memories.
- **Ask Claude** (an experiment, off by default). If you use [Claude Code](https://claude.com/claude-code), you can ask
  Claude for a nudge in the right direction, even in the middle of a game.

There is no account and no tracking. The app goes online only when you ask it to: for a game's page on trle.net, or for
a question to Claude.

## Which games run?

Games for the **Tomb Raider 4 engine**: plain ones made with the Level Editor, and those that use TRNG, FLEP, or TREP.
Games for TombEngine, TR1X, or Tomb Raider 2, 3, and 5 do not run; the app says so when you add one.

Tomb4Ever was tested with 37 games, from 2002 to 2026. All of them start and all their 245 levels load. Twelve have been
played to the end; much of the rest was checked in test runs only. A game nobody has tried here may ask for something
that is still missing, so reports are very welcome: see [below](#something-looks-wrong).

<details>
<summary><b>The 37 tested games</b></summary>
<br>

| Game | By | Year |
| :--- | :--- | :--- |
| Another Bloody Christmas | BradTRe | 2024 |
| Coyote Creek 2 | GMac, Titak, Cowboy, EssGee | 2012 |
| The Cursed Conundrum | 911 | 2024 |
| Easter Gardens | AgentXP | 2026 |
| Henschel Mysteries | Clara, Sponge | 2026 |
| Himalayan Mysteries | Titak | 2008 |
| The Jerusalem Project - Prologue: Wessely's Last Will | Clara, Sponge | 2010 |
| The Jerusalem Project - The Cherubim are Calling | Clara, Masha, Sponge | 2011 |
| Kitten Adventure: Ultimate Meow! | Delca | 2023 |
| Lair of the Monkey King | Cowboy | 2024 |
| Louvre Galleries (Demo) | Delca | 2021 |
| Mist of Avalon - First Clues | Titak | 2011 |
| Movement at the Monastery | Loch | 2021 |
| The Plain of Jars | Richard Lawther, Titak | 2005 |
| The Quest of Gold | Thibault Chatelus | 2008 |
| Sanctuary Of Water Ice And Fire | Rene Brooymans | 2002 |
| Secrets of Cleopatra's Tomb | Thor2010 | 2026 |
| Shadow of Darkness | OverRaider | 2020 |
| Tomb Raider - Biohazard | BradTRe | 2021 |
| Tomb Raider Redux | Angel of Darkness | 2023 |
| Tomb Raider Requiem | vinraider | 2016 |

From the *Beyond the Basics 2024* competition: Ashes beyond Time (DHermogenes), Beyond the Falls of Wadi El-Rayan (shabaobab), Challenge of the Highpriest (Nina Croft), Dark Secrets of Abydos (Tolle87), Gardens of Ash (LOTRKingluis), Goddess of Time (Mr XY), A Legacy from the Past (PhryneCroft), Legend of the Lion Prince (JimmyBeon), Magic Amulet of Bastet (Die Basis), Moonlight Temple (illyaine), Mystery of the Dark Pyramid (abbath81), Peak Pyramid (Loch), Protecting Isis (Uzi Master), The Secret of the Sphinx (Mikki), The Tale Of Hatshepsut (PedroCroft_), Temple of Amon-Rat (JoeArruffo).

</details>

## Get it

### Requirements

- A Mac with an **Apple M-series processor** (Apple silicon)
- **macOS 14 Sonoma** or later. Tomb4Ever is developed and tested on macOS 27; older versions back to macOS 14 should
  work but have not been tried.
- [FFmpeg](https://ffmpeg.org) only for games that show videos: `brew install ffmpeg`. Without it, they run and skip
  the videos.

### Download

Get the disk image from the [Releases](../../releases/latest) page, open it, and drag **Tomb4Ever** onto the
Applications folder.

The app is not signed with an Apple developer certificate, so macOS blocks a downloaded copy the first time you open
it. Either allow it under **System Settings → Privacy & Security → Open Anyway**, or remove the download flag in
Terminal:

```sh
xattr -dr com.apple.quarantine /Applications/Tomb4Ever.app
```

### Build it yourself

You need a recent Xcode (Swift 5.10 or newer) and two packages from [Homebrew](https://brew.sh):

```sh
brew install cmake sdl2-compat
```

Then, in your clone of this repository:

```sh
cmake -S Tomb4Plus -B Tomb4Plus/build -DCMAKE_BUILD_TYPE=Release
cmake --build Tomb4Plus/build -j 8      # → the engine, Tomb4Plus/build/TOMB4/tomb4ever-cli
manager/make_app.sh                     # → the app, manager/build/Tomb4Ever.app
```

The first line downloads the other libraries, in fixed versions, and the last one the two SDL libraries that go into the
app. The first build takes a few minutes and about 4 GB of disk space.

`manager/make_dmg.sh` packs the app into a disk image, `dist/Tomb4Ever-<version>-macos-arm64.dmg`.

### From the command line

The engine also runs without the app. It uses the same savegames and settings, but makes no backups.

```sh
./run_trle.sh "<game folder>"                # play
./run_trle.sh "<game folder>" 1920 1080      # in a window of this size
./run_trle.sh "<game folder>" fullscreen
./run_trle.sh --setup "<game folder>"        # with the settings window first
```

A game needs a manifest, a small file that says which engine features it uses. The app writes it when you add the game.
Without the app, this does the same:

```sh
swift run -c release --package-path manager tomb4ever-manifest "<game folder>"
```

## Something looks wrong?

Tomb4Ever is a spare-time project, and the time for support is limited. The complete source code is here, so the
quickest way to a fix is usually a direct one:

1. **Check the guide.** Some oddities are what the level's author built; section 15 of the
   [player's guide](README.txt) describes them.
2. **Let an AI model look into it.** Clone this repository and point a coding agent with a current frontier model at it.
   Tomb4Ever itself was developed this way. The agent needs the name of the game and level, a description of what
   happens, a savegame from just before, and the logs. **Save Problem Report** in the game's **About** part packs those
   into one file; nothing is sent by itself. [Build it yourself](#build-it-yourself) explains how to try the result.
3. **Share what turns out to be a real bug.** A pull request with a fix that was tried in the game helps most. An issue
   is fine as well, ideally with the findings from step 2. A reply may take a while.

Please do not attach the game itself; a link to its page on trle.net is enough.

## Under the hood

- **The engine** is C++: SDL for window and input, [bgfx](https://github.com/bkaradzic/bgfx) for drawing through Metal,
  [miniaudio](https://miniaud.io) for sound.
- **The app** is plain Swift and SwiftUI, built with the Swift Package Manager. There is no Xcode project and no
  third-party package. It starts the engine as a program of its own.
- **Every game is its own dialect.** Authors changed the engine by patching the Windows program itself. The manifest
  generator reads those patches from the game's `tomb4.exe`, and the engine does what they did. Nothing of the Windows
  program is ever run.
- **Plugins are rebuilt, not loaded.** TRNG's plugins are Windows libraries. The engine has their behavior built in and
  turns on what a game ships.
- **Tested.** `swift test` in `manager/` checks the app: import, savegames, manifests, hints, and the guide.

```
Tomb4Plus/                   the engine: SaracenOne's Tomb4Plus with this port's changes
  TOMB4/game/trng/           TRNG, its plugins, and FLEP
  TOMB4/game/trep/           TREP, FURR, and eSSe
  TOMB4/specific/            window, drawing, sound, and what is special to macOS
manager/                     the app, a Swift package
  Sources/T4PCore/           everything without a window: library, savegames, hints
    Extractor/               the manifest generator
  Sources/Tomb4EverApp/      the windows
  Sources/ManifestTool/      tomb4ever-manifest, the generator for the command line
  Resources/                 start-up pictures, icon, fonts, manifests of the tested games
  make_app.sh                puts the app together
run_trle.sh                  starts a game from the command line
README.txt                   the player's guide; the app shows it as its Help
Images/                      pictures for this page
```

More about the engine: [its own page](Tomb4Plus/README.md), [every option it has](Tomb4Plus/USING.md), and
[what changed](Tomb4Plus/CHANGELOG.md), version by version.

## Credits

Tomb4Ever stands on the work of many people:

- **SaracenOne** for [Tomb4Plus](https://github.com/SaracenOne/Tomb4Plus) and its manifest generator, and **Troye** for
  [TOMB4](https://github.com/Trxyebeep/TOMB4), on which Tomb4Plus is built, with asasas9500, who worked on it too.
- **Paolone** for Tomb Raider Next Generation (TRNG), and for publishing its sources.
- **Lwmte** and the FlexiblePatcher project for FLEP, and the authors of TREP, FURR, and eSSe.
- **The plugin authors**, among them AkyV, TokyoSU, ChocolateFan, Krys, and Jacques Niemand.
- **XProger**, whose [OpenLara](https://github.com/XProger/OpenLara) showed what an open Tomb Raider engine can be.
- **The level builders**, for a quarter of a century of adventures, and [trle.net](https://www.trle.net), which keeps
  them.

This port: idea, direction, and play testing by Tarzno; written by Anthropic Claude.

## License

Tomb4Ever is free software under the [GNU General Public License, version 3](LICENSE). This port's changes are
Copyright © 2026 Tarzno and Anthropic Claude. The parts that come from other projects, with their licenses, are listed in
[`THIRD_PARTY_NOTICES.md`](Tomb4Plus/THIRD_PARTY_NOTICES.md).

The app's start-up pictures and its icon are **not** under the GPL. They are fan art that shows Lara Croft: free to
share, not for sale. Whoever sells copies of the program has to take them out. The scenes at the top of this page show
the work of the levels' authors, and it stays theirs.
