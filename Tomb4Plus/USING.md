# Using the engine

The [player's guide](../README.txt) explains how to play: keys, savegames, the narration font, and the settings worth
knowing. This page completes it: how to start the engine without the app, and every option it has.

## Starting a game without the app

The script at the top of the repository is the short way:

```sh
./run_trle.sh "<game folder>"                # play
./run_trle.sh "<game folder>" 1920 1080      # in a window of this size
./run_trle.sh "<game folder>" fullscreen
./run_trle.sh --setup "<game folder>"        # with the settings window first
```

The game folder is the one with `script.dat` in it, often a folder called `Engine` inside the game. It needs a
manifest, `game_mod_config.json`, which says what the engine has to turn on. The app writes it when you add a game.
Without the app, this does:

```sh
swift run -c release --package-path manager tomb4ever-manifest "<game folder>"
```

### The engine's own arguments

`tomb4ever-cli` has to be started in the folder it was built in, because it looks for its shaders there.

| Argument | What it does |
| :--- | :--- |
| `PATH=<game folder>/` | the game to run |
| `LOAD=<slot>` | start from that savegame |
| `SETUP` | open the settings window first, as holding Ctrl does |
| `NOFMV` | skip every video |

These answer a question, show no window, and end. The app uses them. The answer is one line of JSON after a marker
such as `T4P_INFO_JSON:`, among the lines of the log.

| Argument | What it tells |
| :--- | :--- |
| `INFO=json` | the game's levels, and where its savegames are |
| `INFO=ffmpeg` | which FFmpeg would play the videos |
| `FACTS=<slot>`, `FACTS=:<level>` | what is in a level, as that savegame has it or as it was built |
| `SAVE=info` | what is in the savegame named by the environment variable `T4P_SAVE_FILE` |

### Settings and savegames of their own

With an empty file called `portable.txt` in the folder the engine is started in, settings and savegames are kept there
instead of in `~/Library/Application Support/Tomb4Ever`. That is useful for trying something out.

## The options

At the bottom of the game's Options screen, **tomb4 options** opens two pages. What you choose is kept in `config.ini`,
section `[tomb4]`, under the name in the last column. "As the game" means what the game's own `tomb4.exe` does.

### First page

| Option | Default | What it does | `config.ini` |
| :--- | :--- | :--- | :--- |
| Footprints | on | Lara leaves footprints where the ground takes them | `footprints` |
| Shadow mode | as the game | Lara's shadow: original (eight sides), circle, faded circle, PSX, or as the game | `shadow_style` = 1, 2, 3, 4, 5 |
| Crawl Tilting | on | Lara leans with the slope while she crawls | `crawltilt` |
| Flexible Crawling | on | she can crawl on a moment sooner after stopping | `flex_crawl` |
| Fix Climb Up Delay | off | on: she never waits before she pulls herself up from a ledge. Games with FLEP's patch for it do that anyway. | `no_climb_up_delay` |
| Gameover Menu | on | a menu after Lara's death | `gameover` |
| Bar Mode | Custom | colors of the bars: original, TR5, PSX, or Custom, which is as the game | `barMode` = 1, 2, 3, 4 |
| Bar Positions | Custom | their places: original, improved (air and dash bar change places), PSX, or Custom, which is as the game | `bar_pos` = 1, 2, 3, 4 |
| Enemy Bars | off | a health bar for the enemy Lara aims at | `enemy_bar` |
| Cutscene Skipper | off | Esc skips cutscenes and runs quickly through flybys | `cutseq_skipper` |
| Cheats | off | the extra cheats, see [below](#cheats) | `cheats` |
| Loading text | on | the text on loading screens. Only in the retail game: custom levels have their own loading screens. | `loadtxt` |
| Mono Screen Style | original | the picture behind the inventory: original (gray), TR5 (yellowish), or clear (in color) | `inv_bgM` = 1, 2, 3 |
| Loadbar Style | TR4 | the loading bar: TR4 (large) or TR5 (small) | `tr5LB` = false, true |

### Second page

| Option | Default | What it does | `config.ini` |
| :--- | :--- | :--- | :--- |
| Look Transparency | default | Lara turns see-through when she looks around: default (as the game), on, or off | `ltransparency` = 1, 2, 3 |
| Ammo Counter | off | a counter for the weapon in hand. Games that have a counter of their own show it anyway. | `ammo_counter` |
| Ammotype Hotkeys | on | with a shotgun, grenade gun, or crossbow in hand, its number key changes the ammunition | `ammotype_hotkeys` |
| Combat Cam Tilt | on | the camera tilts a little when Lara draws a weapon | `combat_tilt` |
| Show Healthbar in Inventory | off | the health bar appears beside the medipacks | `inv_hpbar` |
| Light Static Objects | off | on: flares, gun flashes, and fires light furniture and plants in every game, not only where the game does so | `light_static_objects` |
| Reverb | as the game | room echo: off, or as the game | `reverb_mode` = 1, 2 |
| Minimum Clip Range | 0 | the least distance, in squares, that is drawn. 0 leaves it to the level. | `minimum_clip_range` |
| Bars Scale | 1.0 | size of the bars and texts on the screen | `UIScale` |
| Freeze When Game Unfocused | on | the game pauses while another window has the keyboard | `hang_game_thread` |
| Shade Inventory Items | default | on: light falls on the items in the inventory from one side; default and off: evenly, as in the original | `pickup_lighting` = 1, 2, 3 |
| Volumetric Flash Grenades | default | how a flash grenade blinds: default, flash, volumetric, or both. It matters only with Volumetric FX. | `volumetric_flash_grenades` = 1, 2, 3, 4 |

The other lines of `config.ini`, among them the narration font, the window, and the savegame folder, are explained in
section 8 of the [player's guide](../README.txt).

### Cheats

The original's cheats are always there, unless a game takes them away: face north, open the inventory, select the item,
and hold the letters. **GUNS** on the small medipack, **BITS** on the large medipack, **HELP** on Load.

The option adds these:

* **HEAL** in the inventory, on Save, in the same way: full health
* **STUF**, held during play: every weapon, and ammunition without end
* **DOZY**, held during play: Lara flies. Action gives light, Roll turns her around.
* any level can be chosen on the title screen
