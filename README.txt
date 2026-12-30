================================================================================
  TOMB RAIDER - TRLE CUSTOM LEVELS ON macOS          READ ME FIRST (for playing)
================================================================================

This is Tomb4Ever, a fork of SaracenOne's Tomb4Plus, which is itself a fork of
TOMB4, Troye's open reimplementation of the Tomb Raider IV engine (tomb4.exe). A
compatibility layer adds TRNG - the extended engine most custom levels are built
against. Tomb4Ever runs those levels natively on Apple Silicon: no Wine, no
virtual machine.

Tomb4Ever is an unofficial fan project, free of charge. The original game, Tomb
Raider: The Last Revelation, was developed by Core Design Ltd. and published by
Eidos Interactive. Today Tomb Raider and Lara Croft belong to Crystal Dynamics
or its affiliates. The studio is part of Embracer Group's Fellowship
Entertainment. This project is not affiliated with, sponsored by, or endorsed by
any of these companies.

The program is free software under the GPL, version 3; the start-up pictures and
the icon are fan art, not for sale and not covered by the GPL. Whose work all
this stands on: "License" in the app's own menu.

CONTENTS

     1. Quickstart
     2. Keys and moves
     3. The library
     4. Savegames
     5. Hints and Claude
     6. Where your files live
     7. The narration font, and other text on screen
     8. Settings worth knowing
     9. Vehicles, ropes and other rides
    10. Bars, counters and the game's own screens
    11. The ring inventory
    12. Fog, distance, weather, light and water
    13. Music and sound
    14. Lara, enemies and levels
    15. If something looks wrong - and what is not a bug
    16. Notes on tested games

New here? Section 1 is enough to start playing.

Much of what was rebuilt since November 2026 has been checked in test runs
only, not by playing. If something looks or feels wrong, a report is very
welcome: section 15 says what to send.

A few words this guide uses:

    the original     the Windows program a game was made for, including the
                     changes its author built into it
    TRNG game        a game made with TRNG
    a square         one floor tile
    a click          a quarter of a square, the smallest step in height


--------------------------------------------------------------------------------
1. QUICKSTART
--------------------------------------------------------------------------------

  1. GET A GAME
  -------------

Custom levels are free to download from https://www.trle.net. Pick one that says
"Engine: TR4"; the search page there can show only those. "Download" on the page
of a level gives you an archive, usually a .zip file.

  2. ADD IT
  ---------

Drag the archive onto the list of games in Tomb4Ever and click "Add." You do not
have to unpack it. If your browser has unpacked it already, drag the folder
instead and choose "Move into the games folder."

  3. PLAY
  -------

Select the game and click "Play." The next time, "Continue" takes you back to
your newest savegame.

  THE MOST IMPORTANT KEYS
  -----------------------

    Arrow keys   move and turn           Ctrl         action
    Shift        walk                    Alt          jump
    Space        draw weapon             End          roll
    Esc          inventory, back         F5 / F6      save / load

Save often, and in more than one slot. All the keys are in section 2. If
something goes wrong, see section 15.


--------------------------------------------------------------------------------
2. KEYS AND MOVES
--------------------------------------------------------------------------------

  THE KEYS
  --------

The classic Tomb Raider IV layout:

    Arrow keys   move and turn           Ctrl                Action
    Shift        walk                    Alt                 jump
    . (period)   duck                    Space               draw weapon
    / (slash)    sprint                  , (comma)           flare
    End          roll                    Numpad 0            look
    Delete       step left               Page Down           step right
    Esc          inventory, back         Return              select
    P            pause                   F5 / F6             save / load
    F12          take a picture          F4                  ask Claude

    1 to 6       pistols, shotgun, uzis, revolver, grenade gun, crossbow
    0 / 9        use a small / a large medipack

F12 keeps the picture on screen as a file, without a sound: "<level> - <date>
<time>.png" in the game's screenshots folder (section 6). The app shows them
under "Pictures" and in its slideshow (section 3). F4 works only with "Ask
Claude" turned on (section 5). On a Mac keyboard F4 and F12 may need the fn key.

Change the other keys in Options, "Control Configuration." The Cmd key can be
used as well, handy on a keyboard without a numpad - but Cmd+Q still quits the
game. New keys are kept when you leave the game through its menu, not when it is
killed.

The weapon keys also work while Lara crouches, crawls, or swims. Under water
they only select the weapon (a harpoon gun is drawn there), and crouching Lara
cannot draw the big guns.

In most games the keys 1 to 0 do nothing during a camera flight, in the
inventory, and in the menus, and the weapon keys do nothing on a vehicle. Esc or
P with the binoculars up puts them away; press the key again for the inventory
or the pause menu. Through the laser sight both keys do nothing.

A LEVEL'S OWN KEYS. Some levels give keys of their own a meaning, for a diary or
for answers, for instance; the game or its readme tells you which. Just tap
them. While such a key is held, what it does can repeat. The original does the
same.

  MOVES THAT CUSTOM LEVELS ADD
  ----------------------------

Custom levels can define moves that no Tomb Raider IV manual lists. If a level
seems to have a dead end at one of these spots, this is what to press. All of
them come from the games themselves and work this way in the original; not every
game has every move. A game's own readme often describes more of them (swing
poles, for instance).

Monkey bars: turning around onto a ledge
    While hanging from a monkey ceiling, with a step or ledge ahead of you at
    about head height, press JUMP + ACTION together. Lara lets go, turns around
    in the air, and catches the ledge behind her - facing back the way she came.
    The ledge has to be genuinely climbable; where it is not, the move refuses.

Monkey bars: turning around
    Press ROLL while hanging.

Crawling: dropping through a hole
    Crawl up to the edge of an opening in the floor and press JUMP. Lara drops
    forward through it. From a standing position the same hole does nothing -
    you have to be crawling, and close to the lip.

Crouch roll
    While crouched and standing still, press SPRINT. Lara rolls forward about a
    square. In the TRNG games she puts away what she holds for the move and
    takes it back afterward.

Picking things up while crawling
    Press ACTION; Lara does not have to stand up first.

From a ladder straight into a crawlspace
    Just keep climbing.

Looking away from a fly-by (every game)
    During a fly-by the level lets you interrupt, LOOK brings back Lara's own
    camera. A short tap is enough, also with a torch or a weapon in her hands;
    in the original those need LOOK held a moment. A level made for TRNG can
    also give you a key that ends the fly-by, or one that holds it while you
    keep it down (Escape and P, unless its author chose others).

  MOVES THAT DIFFER FROM GAME TO GAME
  -----------------------------------

Which of these a game has depends on how its author patched it.

  * Pulling up from a ledge: in some games Lara hangs a moment before she can
    climb. The option "Fix Climb Up Delay" (section 8) removes the wait
    everywhere.

  * Pulling up into a crawlspace needs the DUCK key held in some games; in
    others UP is enough. A few let Lara into openings up to about a third taller
    than a crawlspace.

  * Jumping out of a crawlspace over a drop (JUMP) does not exist in every game.
    In some the drop has to begin right in front of Lara.

  * Shimmying around a corner: keep ACTION held. In most games letting go drops
    Lara.

  * Crouching with a two-handed weapon in hand is possible in some games only.

  * Looking through a weapon's laser sight while Lara crouches: only where the
    ceiling is too low for her to stand, with the crouch key let go. The
    original does the same.

More keys are described where they belong: vehicles and ropes in section 9, the
ring inventory in section 11. What each game we tested has of all this stands in
section 16.


--------------------------------------------------------------------------------
3. THE LIBRARY
--------------------------------------------------------------------------------

Tomb4Ever starts with a picture; a click or any key opens the library.

  ADDING A GAME
  -------------

Drop the game's folder, or the archive you downloaded (.zip, .7z, .rar), on the
list - or use the + under it. A sheet shows what was found and what will happen:

  * An archive is unpacked into the games folder, which is
    ~/Library/Application Support/Tomb4Ever/games/ unless you choose another
    one in the sheet. The archive itself stays where it is.
  * For a folder you choose: leave it in place (the app only remembers where
    it is), copy it into the games folder, or move it there. A folder with
    several games in it adds them all.
  * A game needs a manifest (game_mod_config.json) to start. If it has none,
    the app makes one from the game's tomb4.exe - or, for a release it knows,
    uses its own tested one. No file of a game says who built it and when, so
    the sheet asks for title, authors, and release date and fills in what it
    can guess. Authors and date may stay empty; "Edit Info" changes all three
    later.
  * A game for another engine (TombEngine, TR1X, Tomb Raider 2, 3, or 5) is
    not added, and the app says which it is.

When a game has been added, the app asks the engine whether it can read it. If
level files are missing, or the game needs something the engine does not have
yet, you are told then and not only when you press Play.

  REMOVING A GAME
  ---------------

The - under the list (or Backspace) asks first. Unless you check a box, it only
takes the game off the list. Two boxes are offered where they apply: move the
game's folder to the Trash - only for a game the app itself copied, moved, or
unpacked, never for one you added in place - and move its savegames to the
Trash. Nothing is deleted; the Trash gives it back.

  THE LIST OF GAMES
  -----------------

The library shows your games on the left and, for the game you select, its
savegames (slot, level, time played, when saved). Play starts the game at its
title screen; so does a double-click or Return. Continue starts it from your
newest savegame. A right-click offers the game's folder and its savegames in the
Finder, "Edit Info," and "Mark as Completed."

The field above the list finds a game by its title or author (Command-F
puts the cursor there). The arrows beside it choose the order of the list:
by title, by author, by when a game was last played, by its newest savegame,
by its rating on trle.net (for the games linked to their page there, see
below; the others follow), or by when it was added. Sorted by newest savegame
or by rating, each row also shows that date or rating.

The sign at the end of each game's row says how far you are: an empty circle
for a game not started, a green check for a completed one, and in between a
green circle that fills with the share of the game's levels that lie behind
you. A level you have begun counts half. It counts what you ever reached, so
playing an earlier level again takes nothing away, and a game marked as
completed keeps its check until you take it off yourself.

  WHAT THE APP TELLS ABOUT A GAME
  -------------------------------

To the right of the savegames the app tells about the game, in five parts:

  * Progress. Whether you have completed the game, how many of its levels,
    when you last played, and every level with its sign: a green check for a
    level that lies behind you, a half circle for one you have begun, an empty
    circle for one you have not reached. The list has the order of the game's
    script; some games are played in another order. What lies behind you, the
    app takes from what the game noted while you played, and from which level
    leads to which. A level you were free to leave out counts as behind you
    once no way leads back to it. Should the app be unable to read the ways, a
    gray check marks an estimate by the order of the list, and the count says
    "About." A level with a warning sign has no level file and is not counted.
    The time beside a level is the time you have spent in it. "over" means
    that you had played it before the game began to note your progress (with
    savegames imported from Windows, for example): that time is not known.
    The game gets its green check by itself when the level it ends in, the one
    that leads to no other, brings you back to the title screen, or when the
    credits roll. A few games end in another way: check "Completed" yourself.
    You can uncheck it again at any time.
  * Hints. For when you are stuck; see section 5.
  * About. "Find on trle.net" looks the game up on trle.net and shows what it
    finds; you confirm the right one (or paste the address of the game's page
    there, or its level number). From then on the app shows the cover, the
    rating, difficulty, duration, and release date, with links to the reviews
    and the walkthrough. The site is asked only when you click, and only for
    the game's title and the page you chose. Below that: the game's own
    readme files (do read them), whether the game has been tried on this
    engine, the font for narration in this game only (section 7), and "Save
    Problem Report," which packs the logs of the last two runs, the game's
    manifest, and a list of its files into one zip file for whoever is to look
    into a fault. The report is sent nowhere.
  * Pictures. What you took in this game with F12 (section 2), the newest
    first, each with its level and date. A double-click starts the slideshow
    at that picture; a right-click opens it, shows it in the Finder, copies
    it, or moves it to the Trash.
  * Notes. What section 16 of this guide says about the game, if it is one of
    those we tested.

  THE SLIDESHOW
  -------------

The slideshow shows your pictures on the whole screen, one fading into the
next, over and over: "Slideshow" in the Pictures part for one game (in the
order you took them), or "Slideshow of All Pictures" in the Game menu for
every game's (mixed anew each time, if you leave that on). A click or Esc ends
it, the arrow keys step, the space bar holds a picture. Settings > Slideshow
has how long a picture stays, a folder of music to play with it (MP3, M4A,
WAV, AIFF, FLAC), and "Start by itself": after so many minutes without a
touch, while the app is in front and no game runs, the slideshow starts like a
screen saver and ends at any key or move of the mouse.

  WHILE A GAME RUNS, AND WHEN ONE DOES NOT START
  ----------------------------------------------

A running game has its own place in the Dock, "Tomb4Ever Game," beside the
app's; the app shows which game runs and offers to stop it.

A game without a manifest is listed with a warning sign and a "Make Manifest"
button. The app keeps its list in
~/Library/Application Support/Tomb4Ever/library.json, and the log of a game's
last run in ~/Library/Logs/Tomb4Ever/. If a game stops unexpectedly, the app
says so and offers the log.

  HELP, ABOUT AND LICENSE
  -----------------------

The Help menu (Command-?) holds this guide, a section at a time, with a
search over all of it. "License" in the app menu, under "About," shows the
license, the people whose work the app builds on, and every notice.

Larger or smaller text: click + or - at the top right of the window, or press
Command-plus or Command-minus. A click on the number between them, or
Command-0, goes back to the normal size. This works in the Help, License, and
Walkthrough windows and in a game's readme files. The app remembers the size.


--------------------------------------------------------------------------------
4. SAVEGAMES
--------------------------------------------------------------------------------

  IN THE APP
  ----------

A double-click on a savegame starts the game from it. Select one or several and
use the buttons under the table, or a right-click:

  * Play from the selected savegame.
  * Duplicate: a copy in the lowest free slot.
  * Edit Supplies: see below.
  * Move to Trash: asked first; the Trash gives them back.
  * Export (in the "..." menu): copies the selected savegames - all, if none
    is selected - into a folder you choose. For the Windows original, a
    savegame belongs either directly in the game's folder (the one with
    tomb4.exe) or, if there is a dedicated "save" folder in it, in there.
    Choose the game's folder, and the app finds the right place.
  * Import (in the same menu): copies the savegames of a folder you choose (a
    game's folder on Windows, a backup) into free slots. A savegame of another
    game is left out.
  * Backups (in the same menu): see below.

None of these ever replaces a savegame. A copy takes its own number where
that is free and the lowest free number otherwise, and a savegame that is
there already is not copied again. While a game runs, its savegames can only
be exported.

  SUPPLIES
  --------

"Edit Supplies" can be reached via a right-click or the small icon of a case
with a cross at the bottom of the savegame list. It shows what Lara carries in
the selected savegame: small and large medipacks, flares, and the ammunition of
each weapon - under a plain name and, in quotation marks, the name the game
itself gives it. Set other counts, or check "Unlimited," and "Save as Slot N"
writes a copy of the savegame with these supplies into a free slot. The savegame
you started from stays as it is, and nothing else in the copy differs: Lara
stands where she stood, with the same play time.

  * Health is not among the supplies. Give Lara a medipack and use it in
    the game.
  * Ammunition can be set for a weapon Lara does not carry yet (the row says
    so); it waits for the weapon.
  * A few games protect their savegames against changes made outside the game,
    by their author's choice. The sheet shows the supplies there and changes
    nothing.

  BACKUPS
  -------

Each time you start a game from the app, its savegames are backed up first -
unless nothing has changed since the last backup. Backups can be managed by
clicking the small circular "..." icon in the lower right of the savegame table
and choosing "Backups." The newest ten backups of a game are kept. Choose one
and you see its savegames, each marked "the same," "another save" (the slot
holds something else now), or "slot is empty." "Put Back" returns the selected
ones to their slots. What is in those slots now goes into a backup and then to
the Trash, and no other savegame is touched - so a slot you saved over by
mistake comes back without losing the rest of that session. "Back Up Now" makes
a backup that is never cleared away.

  SLOTS
  -----

Savegames are per game, so different games never overwrite each other's slots. A
game has 32 slots, 0 to 31; slot N is the file savegame.N. To copy a save to
another slot, use Duplicate - or end the game and copy the file under a number
you are not using. Some games keep a second file per slot, trepsave.N: copy
both. Where the files are: section 6.

  * A save is put in its slot only once it is complete, so a crash or a full
    disk while saving leaves the old one untouched. A leftover savegame.N.tmp
    can be deleted.

  * A save file that cannot be read (empty or cut short) shows as an empty slot.
    The file stays as it is until you save over it.

  * A save is small, about 37 KB. If a game shows pictures on its own save
    screen (section 10), each save carries its picture and is about 1 MB.

  * A game can protect its savegames against changes made outside the game. A
    save changed with an editor is then refused: "This savegame was changed
    outside the game. The game protects its saves, so it cannot be loaded." Your
    own saves are never affected. (The original crashes on such a save.)

  SAVES AND THE WINDOWS ORIGINAL
  ------------------------------

Saves go both ways: the original Windows engine loads saves made here, and this
port loads saves made there. Export and Import carry them. On Windows most games
keep their savegames (savegame.N) directly in the game's folder. Some keep them
in a folder named "save" in it, together with the trepsave.N files of a game
that has those. Choose the game's folder, and Export and Import find the right
place. The original's save list has 15 slots, 0 to 14, unless the game brings
its own save screen: a savegame with a higher number may not show there until
you rename it. What to watch:

  * A save made while Lara is on a pulley, a cog switch, or a parallel bar
    crosses in both directions (tried on Windows with the parallel bars).

  * What a game's plugins keep for themselves crosses in both directions too,
    for these plugins:
      - the ring inventory: the items the game itself put into the ring, the
        ring and item it opens on;
      - AkyVMix02: its switches and counters, the lines it shows on the screen,
        its fading pictures, and the drops on the lens;
      - AkyVMix03: the sound effects a level made quieter or louder, and the
        health bars it shows over enemies;
      - AkyVMix01: a running earthquake, a sun moving across the sky, objects
        pulsing in a color, walls made climbable, and the enemies it holds (one
        that cannot be killed, one that never runs out of ammunition, a mutant
        held in his rage);
      - TokyoSU: whether its monks have turned on Lara, and how far its lizard's
        gas has poisoned her;
      - FLEP: an earthquake it is running;
      - ParticleSystem: the bolts in mid-flight;
      - Cranes: an object a driven crane has let fall;
      - footprints: the footprints on the floor that have not faded yet;
      - Camera: the settings of its own camera, and whether it is on;
      - Blade: where its spinning blade stands in its turn;
      - BASS: the tracks its own six music channels play, and where;
      - ChocolateFanFlareSFX: the sounds of a burning flare;
      - Kitten: the paws and golden heads counted;
      - Freeclimbing_Krystian: which leg Lara has forward when she climbs a
        sloped ceiling;
      - DesertEagle: whether a pistol or an uzi rides in Lara's left holster
        while the Desert Eagle is in use;
      - ObjectHelper, Video, AODfanChocolateFanChronicles,
        AODfanChocolateFanTR1, AutomaticFov, Rollingball, Fog, and
        FlexiblePatcher: nothing you can see, but their part of the save too
        (Rollingball's boulders themselves are saved with the level's other
        objects).
    That is every plugin of the games this port was tested with that keeps
    anything. The Windows engine finds them by the dates of the game's plugin
    files, so give it the same game folder (a copy keeps the dates).

  * An earthquake made by FLEP goes on after loading a save made during it, here
    even when the save was made on Windows. The Windows engine itself always
    loads such a save with the ground still: its FLEP plugin never reads the
    earthquake back.

  * A far view a level changes during play, and a screen flash without end, are
    kept in saves made here. The Windows engine keeps neither in any save: it
    loads with the level's own far view, and with no flash unless one was
    already running before the load.

  * A torch or flare dropped in another level (section 14) does not survive the
    trip to Windows.

  * An enemy that a TRNG level's script has moved, or whose place it keeps, and
    that was dead when the game was saved: here its body is still there after
    the save is loaded. The Windows engine loads that save (and its own saves
    too) with the body gone.


--------------------------------------------------------------------------------
5. HINTS AND CLAUDE
--------------------------------------------------------------------------------

Stuck? The app can help in three ways, one step at a time: hints from the level
itself, the walkthrough from trle.net, and, if you like, Claude, an artificial
intelligence.

  HINTS
  -----

The Hints part, to the right of the savegames, answers questions about the level
you are in, and tells
nothing you did not ask for. It reads your newest savegame, or the one you
select in the table; "Level" at its top right chooses another level. The
answers come from the level's own data. No artificial intelligence is
involved, and nothing is sent anywhere - unless you turn on "Ask Claude"
(below).

  * Walkthrough. For a game linked to its page on trle.net (under About),
    "Get It from trle.net" fetches the walkthrough once and keeps it on this
    Mac. It opens in a window of its own at your level, as far as the last
    thing you picked up that the text tells of, and goes on a paragraph at a
    time. The list on its left has the other levels. The names of its
    authors lead to the page on trle.net.
  * Secrets. How many the level has and how many you have found. "Where are
    the others?" tells where.
  * Still to pick up. What lies about in the level, or is carried by an
    enemy: "Show" names it and tells where it is.
  * Shut doors, the nearest first. "What opens it?" tells the kind of thing -
    a lever, something to shoot, a lock and what fits it, a spot Lara has to
    walk over. "Where?" tells the place, and a third question where the key
    lies.

Places are given as "9 squares northeast, 2 higher," counted from where you
saved and straight through walls: they say where a thing is, not how to get
there. The direction is that of the game's own compass, in the inventory:
the letter under the red end of the needle is the way Lara faces. Save
beside the door you wonder about, and it is the first in the list. A door
nothing is said about is scenery, or opens in a way the level's data does
not tell - an event in a cutscene, for example. Some walkthroughs do not
name the levels; then the whole text opens.

  ASKING CLAUDE
  -------------

This is an experiment, and it is off until you turn it on in Settings >
Claude. The Hints then have a field for a question of your own: "What do I do
next?", "Where is the Church Key?", "Have I missed a secret?", "Just a small
nudge, please." Claude, an artificial intelligence by Anthropic, answers from
two things: the level's part of the walkthrough and what your savegame tells -
what you carry, what is open, what you have picked up. You can ask further; it
remembers what was said about the same savegame until you quit the app.

You need Claude Code, a program from Anthropic (not part of Tomb4Ever),
installed and signed in with your own Claude account. The questions count toward
what that account allows. With each question the app sends the two things above
to Anthropic, and nothing before you ask.

  * Fetch the walkthrough first ("Get It from trle.net"). Without it Claude
    knows where things are, but not how the level is meant to be played.
  * Save where you are stuck, then ask: every answer starts from there.
  * A number in brackets opens the walkthrough at the paragraph the answer
    comes from.
  * It can be wrong. "Probably" marks a conclusion of its own. It knows no
    routes and cannot judge a jump.
  * The model: Opus is the more careful one, Sonnet uses less of your
    allowance.

  ASKING IN THE GAME
  ------------------

With "Ask Claude" turned on, F4 pauses a game that you started from the app and
opens a window over it, also in full screen. Type a question and press Return,
or click "What do I do next?" or "What am I looking at?". Nothing has to be
saved first: Claude is told how the level stands at that very moment, and a
picture of what you see goes along with the question. Esc, F4, or "Back to the
Game" closes the window and the game goes on; it never goes on by itself.

  * You can go back to the game while Claude is still thinking. The answer is
    there when you press F4 again.
  * Click a number in brackets to read that paragraph of the walkthrough.
  * If the walkthrough is not on this Mac yet, the window offers to get it.
  * What was asked in the game also stands in the app's Hints for that level.
  * F4 does nothing in a menu, in the inventory, on the title screen, and once
    Lara is dead.
  * If you turn "Ask Claude" on while a game runs, restart that game to enable
    this feature.
  * The app has to stay open while you play.


--------------------------------------------------------------------------------
6. WHERE YOUR FILES LIVE
--------------------------------------------------------------------------------

    Settings   ~/Library/Application Support/Tomb4Ever/config.ini
    Savegames  ~/Library/Application Support/Tomb4Ever/game_data/<Game>/saves/
    The app's  ~/Library/Application Support/Tomb4Ever/library.json   its list
               ~/Library/Application Support/Tomb4Ever/games/   games it
                                    unpacked, copied, or moved (section 3)
               ~/Library/Logs/Tomb4Ever/<Game>.log   the log of a game's last
                                    run; the run before it: <Game>.prev.log
               ~/Library/Logs/Tomb4Ever/manager.log   the app's own log: its
                                    starts, the web pages it opened, mouse
                                    presses in its window. It stays on your Mac
               ~/Library/Application Support/Tomb4Ever/levels.json   each
                                    game's list of levels, kept for the signs
                                    in the game list; made again if deleted
               ~/Library/Application Support/Tomb4Ever/covers/   covers from
                                    trle.net (section 3)
               ~/Library/Application Support/Tomb4Ever/backups/<Game>/
                                    backups of the savegames, one zip file
                                    per backup (section 4). They stay here
                                    when you move the savegame folder
    Pictures   .../game_data/<Game>/screenshots/     what you took with F12
                                    (section 2); they move with the savegame
                                    folder
    Progress   .../game_data/<Game>/progress.jsonl   what the game notes while
                                    you play: levels begun and finished. The
                                    app reads it; deleting it loses only the
                                    green checks

The savegame folder can be another one: Settings > Folders in the app. When you
choose a folder, the app offers to move your savegames there. It copies them,
compares every copy with its original, and only then puts the old folders in the
Trash; it mixes nothing into a folder that already holds savegames of the same
game. The choice is the line "game_data = <folder>" under [paths] in config.ini.
A folder you chose is never made anew: if it is missing (a disk that is not
connected), the game says so and does not start, rather than start with an empty
save list.


--------------------------------------------------------------------------------
7. THE NARRATION FONT, AND OTHER TEXT ON SCREEN
--------------------------------------------------------------------------------

  THE NARRATION FONT
  ------------------

Narration and subtitles - the lines that appear during flybys and cutscenes -
can be drawn two ways:

  * with the LEVEL'S OWN lettering, the bitmap font the game's author drew and
    shipped inside the game. This is what the original always does, so it is the
    faithful look. On some games it is visibly coarser, because it is a bitmap
    scaled up to a modern screen.

  * with a smooth TrueType font, which this port substitutes. Easier to read,
    but it is not the lettering the author chose, and some texts come out
    smaller than the author meant.

The counters and messages a level keeps on the screen use the same letters.

By default the engine picks for each game: a game that brings lettering of its
own shows it, and every other game gets the smooth font. In a few tested games,
the letters were thin and hard to read; those get the smooth font too.

To choose for yourself, open the app's settings: "Narration and notes" holds for
every game. For one game only, choose "Narration font" in its About part
(section 3). Each offers "Automatic" (the choice described above, the default),
"The game's own font," and "Smooth TrueType." The choice for one game outranks
the one for every game, so you can have, say, the smooth font everywhere and one
game in its own. "As in Settings" there takes the game's own choice away again;
"Automatic" gives the game the answer described above, whatever holds for the
others.

Both are kept in config.ini, which you can also edit by hand:

    [tomb4]
    narration_font = 1      automatic, per game (default)
    narration_font = 2      always the level's own font
    narration_font = 3      always the smooth TrueType font

    [game:<Game>]
    narration_font = 3      this game only - the same three values

A game's section is named after its folder under game_data (where its saves
live) and is there only once you have made a choice for that game. The [tomb4]
key appears in config.ini after the first launch.

A game can also set its own default in its game_mod_config.json, inside its
"font_info" block - "narration_classic_font": 1 for the level's own font, 0 for
the smooth one. Your choices outrank it.

Which font a level uses, and which of these settings decided it, is written to
the game's log ("Narration font, level N: ...") when the level first shows
narration.

  OTHER TEXT ON SCREEN
  --------------------

  * Text in a Windows font (title cards, diaries, a game's own load screen)
    looks wide on a widescreen monitor. The original stretches it sideways too,
    and this port does the same. Narration and subtitles are not stretched.

  * A level's message in such a font waits, hidden, while a flyby, a fixed
    camera, the binoculars, or the laser sight hold the screen, and while the
    pause menu or the load and save lists are open, unless the level asks to
    keep it. Its time runs on afterward.

  * Two messages set to the same place are printed over each other for as long
    as both last. That is the original's rule.

  * A game can speak another language in its own letters - Russian, Greek,
    Hebrew, Arabic, Thai, Chinese, Japanese, and more - when its author uses a
    Windows font for it. Where a font of the original's is not on your Mac, one
    that comes with macOS stands in.

  * Scrolling notes and credits: the level picks the speed. Some speeds are a
    fixed number of pixels each frame, so in a taller window such a text takes
    longer to cross the screen.

  * A message, scrolling note, or pop-up picture on screen when you save comes
    back when you load, with the time it had left. (A line in a Windows font
    does not.)

  * White text in the smooth font is white, except in a few games whose own
    letters are gold or brown: there it takes their color.

  DIARIES
  -------

  * Left and Right turn the pages, Escape closes the diary. The game stands
    still while you read, a countdown too.

  * A diary may play sounds when you turn a page or run out of pages, and may
    pause or change the music while it is open. Each game decides.

  * A spoken line or a short piece of music that is playing when you open a
    diary waits, and goes on where it stopped when you close it. (In the
    original it is lost.)

  * A diary that came along from another level keeps the first page it already
    had.

  * A diary opens from the inventory only while Lara stands still, weapons drawn
    or not. Choose it while she swims, hangs, crawls, or moves, and she says
    "No," as in the original.

  WHERE THIS DIFFERS FROM THE ORIGINAL
  ------------------------------------

  * Curly quotes, long dashes, and no-break spaces are drawn (as straight
    quotes, hyphens, and spaces) in games that bring their own lettering. The
    original leaves them out.

  * Where the smooth letters are larger than the original's small ones, a long
    text is moved up until all of it can be read.

  * A diary text too long for its box runs on below the box; the original cuts
    it off there. This happens above all when a game built for a 4:3 screen runs
    in a wide window.

  * Under a fixed camera the original hides every pop-up picture; here a picture
    its level marks to stay does stay.


--------------------------------------------------------------------------------
8. SETTINGS WORTH KNOWING
--------------------------------------------------------------------------------

There are three places: the app's settings, the Options screens inside the game,
and the file config.ini, which holds what you chose.

  THE APP'S SETTINGS
  ------------------

The cog at the top right of the library (or Command-comma) opens them:
resolution, window or full screen, bilinear texture filtering, bump mapping,
Volumetric FX, the font for narration and notes (section 7), and the FFmpeg that
plays videos (below). They apply to every game, from its next start; a change is
saved at once.

"Folders" has two of them: the one for games the app copies, moves, or unpacks,
and the one for savegames (section 6). "Slideshow" and "Claude" have pages of
their own (section 3, section 5).

The picture at the start appears on the display the library window was last on.
"Show the start-up picture" switches it off.

If you hold Ctrl while a game starts, a small window with the same settings
opens first, like the original's setup dialog. "Play" saves the choices and
starts the game; "Quit" changes nothing and ends.

  VIDEOS NEED FFMPEG
  ------------------

Some custom levels show videos. This port plays them with FFmpeg, a free
program that is not part of it. You need FFmpeg only for a game that uses
videos. In-game cutscenes use the engine and do not need FFmpeg.

The easiest way to install it is Homebrew. If you do not have Homebrew yet,
https://brew.sh shows the one line to paste into the Terminal. Then enter:

    brew install ffmpeg

The game finds it by itself the next time a video is due. MacPorts is fine
too. To use another FFmpeg, click "Choose..." in the app's settings and pick the
program. It is tried out, and you are told its version, or that it is not
FFmpeg. If your program is gone one day, the game looks for one by itself again.

  * WITHOUT FFMPEG the game runs as usual and leaves its videos out; what a
    level does when a video has ended still happens. A game that has videos
    says so in a window before it starts. Check "Do not show this message
    again" there, and it stays away for every game.

  * ESCAPE ends a video if the level's author allowed it, and so does the
    gamepad button for "back." Otherwise the video plays to its end.

  * A video that a level starts is shown once, and your savegames remember
    that. If you load an older savegame, the videos that came after it are
    shown again.

  * Like on Windows, the volume settings of the game do not change a video's
    sound.

  THE OPTIONS SCREENS
  -------------------

Sound and controls are where the original has them. At the bottom of the Options
screen, "tomb4 options" opens two pages of extras headed "New Tomb4 Options".
The ones worth knowing, with their default:

    Shadow mode          as the game    Lara's shadow (see below)
    Crawl Tilting        on             Lara leans with the slope while she
                                        crawls *
    Flexible Crawling    on             she can crawl on a moment sooner after
                                        stopping *
    Fix Climb Up Delay   off            on = Lara never waits before she pulls
                                        herself up from a ledge (section 2)
    Bar Mode             Custom         bars as each game's own engine draws
    Bar Positions        Custom         and places them (section 10)
    Enemy Bars           off            a health bar for enemies *
    Cheats               off            this port's own cheats (see below) *
    Mono Screen Style    original       the scene behind the inventory in
                                        games that show it gray; "clear"
                                        keeps the colors (section 10)
    Ammotype Hotkeys     on             with a shotgun, grenade gun or
                                        crossbow in hand, press its number
                                        key again to change ammunition *
    Light Static Objects off            on = flares, gun flashes and fires also
                                        light furniture and plants, in every
                                        game (section 12)
    Reverb               as the game    room echo (section 13)
    Bars Scale           1.0            size of the on-screen bars and text

The ones marked * are extras the original does not have.

SHADOW MODE. "As the game" gives Lara the shadow the game itself draws: a soft
round one in most newer games, the original's flat eight-sided one in others,
and none where the author made it invisible. "Original," "circle," "faded
circle," and "PSX" force one style on every game.

  CONFIG.INI
  ----------

  [tomb4]
    narration_font              see section 7 - also in the app's settings;
                                one game's own choice is in its section
                                [game:<folder>]
    UIScale                     size of the on-screen bars and text ("Bars
                                Scale")
    reverb_mode                 room echo: 2 = as the game (default), 1 = off
                                ("Reverb")
    light_static_objects        "Light Static Objects", off by default
    ffmpeg_path                 the FFmpeg you chose in the settings;
                                no such line = automatic
    ffmpeg_message              false = no window about a missing FFmpeg
                                (above)

  [paths]
    game_data                   the folder for every game's savegames, if you
                                chose one (section 6); no such line = the
                                folder game_data beside config.ini

  [System]
    VideoWidth / VideoHeight    window size
    Window                      true = windowed, false = fullscreen
    BumpMapping                 true (default) = draw the relief of bump-mapped
                                textures, false = flat. It matters only in
                                games that have such textures (section 12).
    BumpLow / TextLow           true = relief / all textures at half their
                                resolution, the "Low Resolution" boxes of the
                                original setup. Coarser, nothing else (no such
                                lines at first)
    NoFMV                       true = skip every video (no such line at
                                first)

Edit config.ini while the game is NOT running. The game saves its settings
when you change something on an Options screen and when it ends, so an edit
made while it is open can be lost.

  VOLUMETRIC FX
  -------------

Some readmes tell you to switch "Volumetric FX" off in the original setup
program, so that distant scenery fades into fog instead of popping in and out as
black shapes. Here the switch is in the app's settings. A game that needs it off
can also carry the choice in its own game_mod_config.json, and the engine
applies it for you:

    "global_level_info": { "misc_info": { "override_fog_mode": 2 } }

2 = distance fog (Volumetric FX off), 1 = volumetric (on), 0 = no override.

Some games decide for themselves, as their original programs do, and your
setting does not reach them. A game's own "override_fog_mode" still wins over
this.

  CHEATS
  ------

The classic inventory's cheats are always there, as in the original. With Lara
facing north, open the inventory and hold these letters:

    GUNS  on the small medipack    every weapon, unlimited ammunition
    BITS  on the large medipack    the level's items
    HELP  on Load                  next level

Some games switch them off or have them cut from their programs. The ring
inventory has its own set (section 11).

The "Cheats" switch on the extras pages does not touch these. It covers what the
original does not have: HEAL on Save in the inventory (full health), the DOZY
(fly) and STUF (all gear) cheats during play, and choosing a level on the title
screen.


--------------------------------------------------------------------------------
9. VEHICLES, ROPES AND OTHER RIDES
--------------------------------------------------------------------------------

  THE KAYAK
  ---------

The kayak comes with TRNG; Tomb Raider IV itself has none.

Getting IN is not "press Action anywhere near it". Swim ON THE SURFACE to the
SIDE of the kayak, facing across it - roughly at right angles to the hull, as if
you were about to climb over the gunwale - and hold Action. Approaching from
behind, facing the way the kayak points, from under water, or from the shore
does nothing. This is the original's rule.

Once in:

    Forward                 paddle forward (alternating strokes)
    Back                    paddle backward
    Left / Right            a single stroke on that side - turns you
    Step Right              pivot on the spot
    Walk + Step Left/Right  GET OUT, to that side

Getting out needs the Walk key HELD together with a sidestep key. The kayak must
lie still and level, and the water on the side you step out to must be deep
enough to swim in (about half a square). Beside a bank, a shallow, or a wall
nothing happens - turn the kayak or paddle on a little. In a current you cannot
climb out at all. While Walk is held, the paddle keys do nothing.

A current carries the kayak on its own; steering is mostly a matter of
correcting it. A save made in the middle of a rapid reloads at the speed you
had.

Two deliberate differences from the original: the nose does not push into a wall
corner, and no fish bites Lara while she sits in the kayak (or rides any other
vehicle).

  BOATS, JEEPS AND MOTORBIKES
  ---------------------------

THE MOTOR BOAT

    Action                  accelerate
    Action + Sprint         faster still;  Action + Walk  slow
    Jump                    brake / reverse
    Walk + Left or Right    GET OFF to that side, where there is room (the
                            motor boat also while it moves). Against a wall
                            or under a low ceiling nothing happens; where the
                            ceiling is only just high enough, Lara bumps it
                            and lands back in the boat - so does the original.

THE MOTORBIKE: Action accelerates, Jump brakes, Back reverses, and Jump + RIGHT
gets you off. THE JEEP is left with Jump + LEFT. Custom levels like to dress
them up as something else - a snowmobile, a horse. The keys are those of the
vehicle underneath: if one way of getting off does nothing, try the other.

THE MINECART

    Action + Forward        get in
    Action                  use the wrench, to hit switches
    Jump                    brake
    Duck                    duck under traps
    Look + Left or Right    look around
    Jump + Left or Right    get out

Hitting an obstacle on the track is a crash, or for one kind of obstacle per
level instant death. A bend taken too fast tips the cart over: brake before it.
Switches that stand close together cannot all be hit at full speed: brake before
the first.

OBJECTS IN THE WAY: a jeep, motorbike, or kayak does not drive through crates,
rocks, lamps, parked cars, statues, doors, and the like. A low one is driven
over, a tall one stops the vehicle like a wall, a pickup lying on the ground is
a small bump, and Lara cannot get off on a side where one stands. In games made
without TRNG the vehicles still run every enemy over, as in those games' own
engine. If a vehicle cannot get past something it must pass, please tell
(section 15 says which file to keep).

THE MOTORBIKE AGAINST OBJECTS: it bounces back from what it hits and swerves a
little; at speed Lara is jolted and loses some health. A low object hit fast
makes the bike hop, a smaller bump makes it wobble. Something at the height of
Lara's head can hurt her, and hit fast it kills her - the bike may blow up. In
the TRNG games the motorbike pushes some enemies aside instead of running them
over - mummies, skeletons, Setha, Ahmet, the guide, Von Croy, Jean-Yves, the
mutants, and the demigods (Ahmet and the demigods are hurt too) - and does not
get past the sphinx, horsemen, big scorpions, and knights templar.

WATER IS FATAL ON A MOTORBIKE, QUAD BIKE, OR JEEP, as in the original: the
vehicle blows up, and Lara with it. A few games allow shallow water, a puddle or
a ford.

THE GAUGE of the jeep and the motorbike stays round at any window shape, at the
right edge of the screen; the original's stretches with the window (at 16:9 a
third wider than tall). The motorbike's headlight beam moves smoothly with the
bike; in the original it trails its lamp a little while the bike moves.

THE NEXT LEVEL: finish a level on a motorbike or in a jeep and Lara starts the
next one seated on that level's first bike or jeep. A level that resets the hub
starts on foot.

  ROPES AND TIGHTROPES
  --------------------

THE TIGHTROPE: when Lara loses her balance, hold the opposite key (and only that
one) early. Standing still, she loses it more often. Some ropes are "hard":
there, do not touch Left or Right while she is in balance - she starts to lean,
and that lean cannot be corrected.

HIDDEN ROPES: in some games a rope is not there at first and comes down from the
ceiling when the level triggers it.

SAVING ON A ROPE: the save loads with Lara where she was, still swinging. (In
the original she is thrown up to the ceiling and slides back down.)

  THE CRANE AND THE WHIRLPOOL
  ---------------------------

THE CRANE (Plugin_Cranes) that Lara drives from a control panel: press Action at
the panel. Then the direction keys move the crane along the ceiling a square at
a time, Action with Up or Down raises or lowers it, Jump lets it drop, Draw
Weapon opens its jaws, Walk closes them where a level asks for that, and Roll
steps Lara back. Lowered onto a box it picks it up; dropped, it crushes what is
under it.

THE WHIRLPOOL draws a swimmer, boat, or kayak to its center and pulls it under.
Lara cannot get off while she is inside it. (In the original a swimmer on the
surface is held there forever without harm; here she is pulled under.)


--------------------------------------------------------------------------------
10. BARS, COUNTERS AND THE GAME'S OWN SCREENS
--------------------------------------------------------------------------------

  THE BARS
  --------

With "Bar Mode" and "Bar Positions" left at "Custom" (section 8), the health,
air, sprint, and loading bars look the way each game's own engine draws them and
sit where the game puts them:

  * Some games have their own design, with the color running from left to right.
    Every other game has the plain bar of the original, or the colors its script
    or its program sets. Its white frame is one pixel wide at any window size.

  * The sprint and the air bar are at the top right unless a level places them
    elsewhere.

  * The loading bar belongs to the level that is being loaded, so its color can
    change on the way.

The bar that runs down in a damage room or in icy water is explained in section
14.

  COUNTERS AND TIMERS
  -------------------

Some games show the ammunition left while a weapon is drawn ("Pistol Ammo
Unlimited"), in their own text color. A timer a level puts on screen is hidden
while the black bars of a camera scene are on. When two countdowns run at once,
the one started later is shown and the other comes back when it ends; a save
keeps only the one on screen.

  A GAME'S OWN LOAD AND SAVE SCREENS
  ----------------------------------

In a game made with TRNG the plain load and save list shows each save's number
and name together on the left and its playing time at the right edge of the
window, as TRNG lays it out; other games keep three columns in the middle.

A TRNG game can also bring a screen of its own, with a picture of the selected
save and its details. The arrow keys work as usual. The pictures come with the
saves, which makes each about 1 MB. That is what the level asks for, and there
is nothing to switch off; if disk space matters, keep fewer saves.

  BEHIND THE INVENTORY
  --------------------

  * In games without TRNG, and in some with it, the frozen scene behind the
    inventory, the pause screen, and the load and save lists is gray, as in the
    original. The option "Mono Screen Style" set to "clear" keeps it in color. A
    few games show it in color by themselves.

  * A document examined in the inventory is shown at the original's size, so a
    small note is small. What the ring inventory shows behind its items is in
    section 11.


--------------------------------------------------------------------------------
11. THE RING INVENTORY
--------------------------------------------------------------------------------

Many TRNG games replace the standard inventory with rings of items, as the first
Tomb Raider games had (the ClassicInventory plugin). It works like the original
plugin:

    Left / Right        turn the ring
    Up / Down           go to the ring above or below (Items, Inventory,
                        Options)
    Action              bring the selected item forward. If there is one thing
                        to do with it, that happens (a medipack is used, the
                        pistols are drawn) and the inventory closes. If there
                        are several, a menu appears: Up / Down, then Action.
    Inventory key       go back ONE step: from a menu or an item to the ring,
    or Deselect         from the ring out of the inventory.

  * An item with nothing to do - the compass, ammunition - stays in front of you
    until you send it back. That is how the compass is read: it comes forward
    with its dial facing you.

  * The compass needle swings in and takes about ten seconds to come to rest. In
    most games it shows the way Lara faces, as in Tomb Raider 4. In a few it is
    a real compass: it keeps pointing the same way while Lara turns.

  * In these games one press of 0 or 9 uses one medipack, however long you hold
    the key. The keys do nothing while you look through the binoculars. A
    medipack ends poison at once.

  * A weapon can be chosen when Lara's hands are free. While she climbs, hangs,
    or crawls, she says "no." While she swims, the weapon you choose becomes the
    one she draws on land; only a harpoon is drawn in the water. The binoculars
    can be used while she stands or crouches; while she runs, climbs, or crawls,
    she says "no."

  * EXAMINE moves the item into a close-up. The arrow keys turn it, Duck and
    Sprint enlarge and shrink it.

  * CHOOSE AMMO and COMBINE show a second ring: the ammunition you carry, or the
    things that can be combined. Left / Right turn it, Action picks. A partner
    that does not fit is refused with Lara's "no." Only ammunition you actually
    have is offered, and a weapon with a single kind of ammunition usually has
    no CHOOSE AMMO at all.

  * SEPARATE takes a combined item apart.

  * COMBINE pours water between the two waterskins. It does not matter which of
    them you choose first: the water goes where there is room. With both full or
    both empty there is nothing to pour, and COMBINE is not shown.

  * A small arrow in the lower corners means another ring lies below (Down goes
    there); one in the upper corners, that one lies above.

  * While the ring opens, turns, or changes, it takes no key. A key counts once
    the ring has stopped, if you are still holding it. Up or Down still held
    from moving Lara does not change the ring - let go and press again.

  * The ring opens on the item you had selected last, also after loading a save.

  WHAT DIFFERS FROM GAME TO GAME
  ------------------------------

  * What an item offers comes from the game's script, and so do some names,
    sounds, and one-line descriptions.

  * How much a pickup gives. In most ring games a grenade launcher and a box of
    its first kind of ammunition bring 10 grenades each (the standard box holds
    4).

  * A game can have a passport in the Options ring instead of the Load and Save
    items. Action opens it; Left / Right turn its three pages (Load, Save, Exit
    to title); Action does what the page says; the inventory key closes it.

  * An item whose model a level does not contain is not in the ring. A level can
    also take Save Game, Load Game, or the compass away for good.

  * The background is the game's choice: its own picture, the frozen scene, or a
    darkened scene. The pause screen and the load and save lists get the same
    one.

  * The light on the items follows the level, so their color changes, and in a
    dark level they are dark.

  CHEATS IN THE RING
  ------------------

Like the classic ones, they are always there. Face Lara exactly north (the
compass needle turns half see-through when she does), open the inventory, select
the item, and hold all the letters at once. Each works once per visit to the
inventory.

    B I T S  on the large medipack   every key, puzzle item and pickup of the
                                     level
    G U N    on the small medipack   every weapon and unlimited ammunition,
                                     medipacks and flares
    H E L P  on Load                 next level

  THE AUTHORS' DEBUG VIEW
  -----------------------

In some games the ROLL key in the inventory opens a tool for level builders that
was left switched on: a yellow "Debug Mode" heading and fourteen lines of
numbers. While it is up, the other inventory keys do nothing. Escape or Tab
leaves it. If you want to play with it, its keys are fixed:

  * the NUMPAD moves the inventory's camera (4 / 6, 7 / 9, 8 / 2; with the left
    Ctrl key, 4 / 6 and 7 / 9 turn it), numpad 0 and . change its field of view,
    numpad 1 and 3 shrink and grow the ring. The labels on the screen name other
    keys, but only the numpad works.

  * Z / X change the size of all items; A / D, Q / E, and W / S move the item
    shown, and with the left Ctrl key turn it; R / F tilt it, T / G scale it.

Nothing it changes is saved.


--------------------------------------------------------------------------------
12. FOG, DISTANCE, WEATHER, LIGHT AND WATER
--------------------------------------------------------------------------------

  FOG AND HOW FAR YOU SEE
  -----------------------

A level is drawn in one of two ways, and how far you see is up to its author:

  * With Volumetric FX ON (the default, and most games), far scenery fades
    gradually to black. Fog clouds and fog lights have colors, the distance has
    none.

  * With DISTANCE FOG, far scenery fades into a colored haze. The sky, fire,
    smoke, and Lara's shadow stay clear of it.

Section 8 has the Volumetric FX setting. A game or a level's script can also
decide it, whatever you set.

In games made with TRNG, anything very close to the camera (up to about an
eighth of a square) is not drawn, as in the original.

  RAIN AND SNOW
  -------------

  * In the TRNG games, how much rain or snow falls depends on the room, as its
    author set it. In some levels Lara gets wet in the rain, and drips for a
    while once she is under a roof.

  * In some games the weather goes on into the NEXT level until a level switches
    it off. New drops and flakes appear only while the sky is in view.

  * A rain splash always appears on the ground. The originals put it under the
    ground wherever the floor is uneven.

  LIGHT, SHADE AND SURFACES
  -------------------------

  * Furniture, plants, and other scenery keep their painted light: flares, gun
    flashes, and fires do not light them, as in the original. Some games are
    made the other way. The option "Light Static Objects" (section 8) lights
    them in every game.

  * The lamp of the binoculars (hold Action while looking through them) and of
    the motorbike is a yellow spotlight that leaves the surroundings dark. With
    the motorbike close to a wall you see no light at all: the lamp is a good
    way in front of it.

  * A surface that faces away from a light stays dark - the stones around a camp
    fire show you their dark side.

  * BUMP MAPPING. Walls and floors whose textures were given a "bump" show a
    fine relief of light and dark edges on bricks, rock, and tiles. Only some
    games have such textures. In a few the relief is of another kind: plain
    where light falls, gone in the dark. To switch it off, use the app's
    settings (section 8). If it looks stronger or weaker than in the Windows
    game, that is worth reporting.

  * A game can switch the smoothing of its textures off; they look a little
    blocky then. That is its author's choice.

  WATER, WATERFALLS AND LAVA
  --------------------------

  * Water, waterfalls, and lava flow at the speed the level gives them. In a few
    levels water runs upward, slowly, or the GROUND itself flows. The level
    files say so.

  * Seen from under water, the dry rooms above keep their own colors in some
    games; in the others they are tinted blue-green.

  * Seen from above, the water and what is in it ripples in some games, in
    others only what is in it.

  SMOKE
  -----

  * Explosion smoke is dark in most of the newer games. In the older ones it is
    the original's pale, glowing smoke.

  * Beware of flame-colored smoke: in some levels it sets Lara on fire.


--------------------------------------------------------------------------------
13. MUSIC AND SOUND
--------------------------------------------------------------------------------

In every game the music stops while the inventory is open and goes on from where
it was when you close it (the original plays it on). Sound effects are not held.

  MUSIC IN THE TRNG GAMES
  -----------------------

The music fades, as TRNG makes it:

  * a new track fades in over 0.3 seconds while the one it replaces fades out;

  * a track a level stops fades out over a second, and so does the music at a
    level change (into the loading screen) and when Lara dies;

  * a level that turns a music channel down or up does so over a second.

A game can ask for slower or faster fades.

The music volume in the options is a share of full loudness, as TRNG plays it:
50 is half as loud (in the games without TRNG it is much quieter - 50 there is a
tenth). A level that sets a track's loudness itself sets it as a share of full
loudness too, whatever the options say, until the next track on that channel
starts or you select the music volume in the options. A music volume of 0 keeps
every game silent.

Which track plays as a level's ambience, and why a cue plays only once:
"Background music" in section 15.

  ROOM ECHO
  ---------

Some games have room echo, as in the original: none outdoors, more in halls,
caves, and pipes. Menu sounds stay dry. An echo is cut off one second after its
sound ends, and some sounds repeat a little less eagerly; both belong to the
original's echo.

"Reverb" on the extras pages of the Options turns it off (section 8). Nobody has
compared it by ear with the original yet. If it sounds too strong or too weak
next to the Windows game, that is worth reporting.


--------------------------------------------------------------------------------
14. LARA, ENEMIES AND LEVELS
--------------------------------------------------------------------------------

Most authors of custom levels also changed the engine itself, with a tool called
FLEP or by hand. This port reads those changes from each game's own files and
follows them. So the same move, weapon, or enemy can behave differently from one
game to the next. If something looks WRONG rather than just different, that is
worth reporting.

  LARA: WALLS, FLOORS AND WATER
  -----------------------------

  * OBJECTS THAT STOP LARA LIKE A WALL. Some games ask for this with their
    scenery and doors. Running straight at such an object, Lara bumps into it
    and stops; meeting it at an angle, she slides along it. Low objects never
    stop her.

  * INVISIBLE WALLS. Some levels block a passage with invisible panels. They are
    meant to be there.

  * QUICKSAND. Lara sinks slowly while she wades and suffocates once she is in
    deep. Hold Forward to wade. She cannot jump up to a ledge from it.

  * SWIMMING. In the TRNG games crocodiles, barracudas, and the like push Lara
    aside. At the surface, objects block her in some games only.

  DANGERS
  -------

  * DAMAGE ROOMS AND COLD WATER in the TRNG games - gas, heat, or icy water with
    an extra bar that runs down. How long the bar lasts is set by the level: 17
    seconds if it says nothing, minutes in some. A nearly empty bar blinks. Once
    it is EMPTY, LARA DIES IN ABOUT THREE SECONDS. When she leaves the room, it
    fills up again.

  * MINES do not stop Lara: she walks into them and they go off.

  * POISON from scorpions, harpies, and darts takes a few seconds to show.

  * WHILE A LEVEL MAKES LARA INVULNERABLE, a deadly fall ends in a crouch and
    fire cannot set her alight. Flames already on her keep burning, and hurt her
    again once the protection ends.

  * PIRANHAS come for Lara when she swims, or wades in water deeper than a
    click, within twelve squares of them, and a shoal bites many times a second.
    On land and in shallow water she is safe.

  ENEMIES
  -------

  * BODIES. In some games dead enemies stay where they fell, also after loading
    a save. Skeletons, mummies, and other undead do not.

  * HOW HARD THEY HIT is each game's own setting. Some are much more dangerous
    than in the standard game.

  WEAPONS, PICKUPS AND ITEMS
  --------------------------

  * WHAT A PICKUP GIVES is each game's own setting. In the standard game the
    grenade launcher comes with 10 grenades.

  * HARD OBJECTS. A breakable object that pistols, revolver, and uzis do not
    break may need the shotgun, a grenade, or an explosive bolt.

  * COMBINE works with more than the standard items in some games. If you carry
    two odd things, try it.

  * BURNING PLANTS with a thrown torch: the torch has to come to rest IN the
    plants. They are gone about 20 seconds later.

  * EMPTY HANDS. At some places a level empties Lara's hands for a moment. If
    she does not draw again by herself, do it for her.

  * ELEVATORS are dangerous as in the Windows original. Standing under a car
    that comes down kills Lara, also where it stops just above her head; hanging
    or jumping under it, she is pushed off and falls. Riding on its roof up into
    a low top room squashes her against the ceiling; hanging just above a roof
    that rises toward her, she is made to let go. An elevator makes the sounds
    its level holds for it; without any it moves silently.

  PUSHABLE BLOCKS
  ---------------

  * A block pushed onto an elevator or a rising platform rides up with it, and
    can be grabbed and moved again on the upper floor. A block a floor below is
    never in the way.

  * Lara cannot climb onto most blocks, nor stand on them: a block in Tomb
    Raider 4 is only there to be pushed and pulled. A few levels have blocks
    their author made to be climbed.

  CAMERAS AND THE BLACK BARS
  --------------------------

  * A fixed or scripted camera usually ends when you press LOOK or draw a
    weapon, unless the author marked it "cannot be broken." Then LOOK does
    nothing until it ends.

  * While a scripted camera shot runs, LOOK is locked and any other key held
    together with it is ignored.

  * While the black bars or a black screen are up, the inventory does not open,
    nor for a moment after they go.

  WHERE THIS PORT DIFFERS FROM THE ORIGINAL ON PURPOSE
  ----------------------------------------------------

In every game:

  * A walk down a sloped bridge or platform over lava or a death pit works. In
    the original Lara refuses each step and creeps along. A step onto the lava
    itself is still refused.

  * A torch or flare Lara drops is still there when she comes back to the level.
    The original loses it, and a level that needs the torch can then no longer
    be finished. A torch she HOLDS goes with her and looks like a torch; if the
    next level has no torches at all, it stays behind where she left. Where a
    game cuts the way back for good, nothing of the old level is kept.

  * A torch on the ground can be seen whole: it rests on the ground and leans
    with a slope. In the original it is partly sunk in, on a slope sometimes
    almost completely. A thrown torch that hits something drops down there; in
    the original it can jump through the air to where Lara stands.

  * A medipack used while Lara is invulnerable keeps its effect.

  * Lara's holsters are filled again after she used the revolver or the uzis.
    Her arm comes down when a flare she carried into the next level is gone.

  * A level exit to a level the game does not have leads to the title screen.
    (The original goes on in an empty level.)

  * Loaded on a rope, Lara hangs where she was (section 9). A fixed camera that
    stands in the ground holds still. Crossing a dart trap, a further dart never
    weakens the poison.

  * Walking up to a floor with a round or cut-out edge, Lara stops only where
    the edge really is.

  * Looking around while in quicksand keeps the camera near Lara.

  * A swan dive or jump into an object that stops Lara like a wall ends on the
    floor, not in it.

  * The time of a scripted camera move stands still while a menu is open.

  * Esc or P puts the binoculars away and does nothing else. In most TRNG games
    the original then opens the inventory or the pause menu as well, unless the
    key was only touched.

  * The laser sight's red dot grows with the window, so it stays visible on a
    large screen; the original's is 4 pixels across at any size.

  * When a level frees Lara's hands in a scripted scene (or a vault does) while
    she has her guns out, they go back into the holsters (or onto her back) at
    once. The original leaves them in her hands, where they cannot fire until
    she draws and puts them away again.

  * Pulling a small switch always plays to its end. In the original ROLL could
    break off the pull halfway.

  * Every secret counts. In some games the original never forgets a secret's
    number, so a later secret with the same number is lost.

  * The text, weather, and vehicle differences are in sections 7, 12, and 9.

Repaired in every game, because these are plain mistakes of the original program
(some authors had repaired them in their games already):

  * A medipack key always makes its sound and is always counted.

  * No flicker between wading and walking in water exactly one click deep;
    stepping down into deeper water backward or sideways is not one jump.

  * The right-foot step down when walking backward plays.

  * Lara stands at the right distance from a door she opens with the crowbar.

  * Cupboards and sarcophagi that hold items open one at a time, not every one
    in range together.

  * A rope does not swing wildly after some jumps; the far edge of a tilted
    bridge is at the right height.

  * Looks: a darkening light does not flash objects bright; objects in a room
    that changes take its new lighting; an inventory item made of several parts
    fades evenly; pieces of a shattered object tumble; Lara's hair stays out of
    the floor and is wet or dry part by part; in a mirror, a grenade, a bolt, or
    a thrown flare points the way a reflection does (TRNG games did so already);
    in a floor mirror, Lara's reflection leans and her braid hangs the way a
    reflection does (TRNG games turn both wrongly when she swims or her braid
    swings).


--------------------------------------------------------------------------------
15. IF SOMETHING LOOKS WRONG - AND WHAT IS NOT A BUG
--------------------------------------------------------------------------------

  HOW TO REPORT A FAULT
  ---------------------

Not every TRNG feature is implemented, and each game exercises a different
corner of it. If something looks broken:

  * "Save Problem Report" in the game's About part (section 3) packs the logs of
    the last two runs and what else is needed into one zip file. Do that before
    you start the game again: the log is replaced at every start, and only the
    run before it is kept beside it.

  * Say which game, which level and where, and what you expected to see. A
    savegame from just before the fault helps a lot.

  * A screenshot of the same moment from the original engine is the single most
    useful thing to send. Almost every fix in this port started as one.

The log itself is ~/Library/Logs/Tomb4Ever/<Game>.log (the run before:
<Game>.prev.log). Lines that mention "unimplemented" name a feature the game
asked for that this engine does not have yet.

  NOT BUGS
  --------

  * Pouring water onto something usually has to be done from CLOSE UP. Lara
    plays the pouring animation wherever she is standing, and empties the
    container doing it, but the puzzle only registers if she is within about
    half a square of it. If nothing happens, refill and try again standing right
    up against the target. The original does exactly the same.

  * A game can name levels it never shipped. They are reported once at startup
    and are simply unused.

  * Background music: a level's ambience is the track its script names, and a CD
    trigger replaces it only for tracks 105-111 (the original engine's rule).
    Any other track a trigger starts is a one-off cue that plays once over the
    ambience and stops.

  * A walkthrough video can show the WRONG TYPEFACE. Levels ask for fonts by
    name, and several ask for Microsoft Office faces (Maiandra GD, Viner Hand
    ITC) that a Windows machine need not have. When one is missing, Windows
    silently takes another. So if a title reads in a different face here than in
    a video, the video may show the substitute. Installing the named font on
    your Mac makes sure; the log names the face each line got.

More things that look like faults and are not: the kayak and vehicles in
disguise (section 9), water running upward (section 12), silent background music
(section 13), a camera that will not let go (section 14), and, if yours is among
the games we tested, its entry in section 16.


--------------------------------------------------------------------------------
16. NOTES ON TESTED GAMES
--------------------------------------------------------------------------------

These are the games this port was tested with, and what was learned about them:
traps, oddities that are not faults, and what each game does in its own way. If
your game is not here, nothing is wrong with it; it just has no notes. The app
shows the same notes beside a game, under "Notes."

Do read the game's own readme as well: several warn of things that no port can
mend. The games are in alphabetical order; the sixteen of the "Beyond the Basics
2024" competition come last. Section numbers say where the general part of this
guide explains more.

  ANOTHER BLOODY CHRISTMAS
  ------------------------

  * From its readme: Lucille (the grenade launcher) has no ammunition at the
    start until you choose the right kind in the inventory. The grapple gun
    gives you one shot; if you miss, load. Do not run ahead of the guide - he
    can get stuck, so keep several saves.

  * The gunmen take 50 hit points and cost Lara 50 of her 1000 health points
    with every hit. They shoot standing, kneeling, and walking.

  * Different from the standard game: sentry guns fire even when you carry the
    item that makes them harmless; Von Croy cannot be hurt; teeth spikes always
    impale; a ceiling trapdoor cannot be opened from the room above; the screen
    does not wobble while Lara is poisoned; after her death GAME OVER blinks.

  * "Violent Night": when the boss grabs a weakened Lara, the level's own death
    scene plays. The sleigh at the end starts the flight over the clouds and
    then the epilogue.

  * Scenery and doors stop Lara like a wall, and objects block her at the
    surface of the water. One object in the fifth level breaks only with the
    shotgun, a grenade, or an explosive bolt. At a few passages the level
    empties Lara's hands (section 14).

  * The minecart: section 9. A motorbike or jeep survives water up to one click
    deep. Most ropes are not there at first and come down when the level
    triggers them.

  * Moves (section 2): the crouch roll; from a ladder straight into a
    crawlspace.

  * The ring inventory (section 11): a box of uzi clips holds 60. Every secret
    counts, also a second one with the same number.

  * Its looks: the game's own letters for narration, and gold or brown instead
    of white in the smooth font (section 7); bars of its own design; distance
    fog; a relief on the walls (bump mapping) in the title, the first, and the
    last level; textures left unsmoothed; water that ripples, seen from above;
    dry rooms that keep their colors, seen from under water. It has room echo.

  * An earthquake in "Jingle Hell Rock" goes on after loading a save made during
    it; the Windows game always loads such a save with the ground still.

  COYOTE CREEK 2
  --------------

  * Lara arrives in the fourth level with the health she left the third with.
    Every other level change refills it.

  * The Volcanic Pistol from the Tool Box comes without bullets. A box of
    crossbow bolts holds 4; in the eighth level a box for the uzis holds 150
    rounds.

  * The kayak (section 9): "Apache River Rapids" cannot be finished without it.
    Going over the edge into the rapids from the LEFT half of the pool, the
    kayak can land beside the channel and stay pinned against the rock, as in
    the original - keep to the middle. If it happens, keep the forward key held:
    the kayak edges along the rock and drops into the channel after about
    fifteen seconds. Paddling backward does not help, and in the current Lara
    cannot climb out.

  * The two tightropes in Coyotetown are "hard" ropes: do not touch Left or
    Right while Lara is in balance (section 9).

  * Quicksand lies in the first canyon, in Coyotetown, and in Eldorado. Piranhas
    live in "Apache River Rapids" (from the start) and in "Master Control
    Facility" (section 14).

  * Hard objects, for the shotgun, a grenade, or an explosive bolt: 23 exploding
    crates in the boss level and three objects in Coyotetown.

  * The soldiers' grenades in the last fight hurt badly, as the game sets them.

  * Moves (section 2): turning around onto a ledge from monkey bars; dropping
    through a hole while crawling; the crouch roll. Lara hangs a moment before
    she can pull herself up from a ledge, needs DUCK to pull up into a
    crawlspace, and cannot jump out of one unless the level has a move of its
    own for it.

  * It has elevators (section 14).

  * Its looks: narration in the smooth font, because the game's own letters are
    thin and hard to read (section 7 says how to change that); the original's
    flat shadow; some bars in places of their own; a gray scene behind the
    inventory; distance fog in many levels; a relief on the walls (bump
    mapping); pale smoke. The music changes its loudness in places.

  EASTER GARDENS
  --------------

  * E and Tab are its diary keys. At a low fence, ACTION hops Lara over, from
    either side.

  * Leave Lara alone for ten seconds and the camera slowly circles her, until
    you press a key.

  * The Outfit Swap Card changes her outfit at once; use it again to change
    back.

  * Footprints appear only on the kinds of ground the game lists (mud, snow,
    sand, gravel).

  * It has two endings: all eggs found, or not.

  * A spoken line plays on while you read the diary. At 4:3 the egg list runs on
    below its box.

  * Moves (section 2): the crouch roll; from a ladder straight into a
    crawlspace. Lara hangs a moment before she can pull herself up from a ledge.

  * Its looks: the game's own letters for narration; the original's flat shadow.

  HENSCHEL MYSTERIES
  ------------------

  * The notebook in the inventory is also the way to load and save; there is no
    separate "Save Game". TAB opens it at its notes: up and down choose "Next"
    or "Previous", Action turns the page. "Update" on the screen means that it
    has a new note.

  * Keypads: stand in front of the panel and press Action. Arrow keys move,
    Action types, "c" clears, ">" enters, Escape leaves. A panel can have a
    cover that has to be opened first.

  * Lara starts without her pistols, and their ammunition is counted: 40 rounds
    with the gun, 40 a box. When another weapon is empty, she takes the pistols
    only if they are loaded.

  * From its readme: if the sewers in Clara's Home do not flood within 30
    seconds after the alarm, load an earlier savegame.

  * The dialogue is spoken in English. For German, copy the files of the game's
    folder "audio/deutsch" into "audio", replacing those there; the English ones
    are kept in "audio/english".

  * Its savegames cannot be exchanged with the Windows game. Each has a second
    file, trepsave.N (section 4).

  HIMALAYAN MYSTERIES
  -------------------

  * The revolver does 14 damage and fires faster in eight of the thirteen
    levels; in the other five it is the standard one.

  * A grenade blast that catches Lara kills her outright. The grenades are the
    soldiers' (Icy Waters, Denboche). The blast of an explosive crossbow bolt
    does not hurt her.

  * Scorpions and hammerheads cannot be hurt, and harpies do not bleed. The game
    sets it so, and no level needs one of them dead.

  * Its mirrors show a flare Lara has thrown; the original's do not. Seen from
    above, water ripples.

  * Lara does not turn see-through while you hold LOOK. The game's own program
    has it so (the "Look Transparency" extra of "tomb4 options", section 8,
    still overrides it).

  * It has the crouch roll (section 2).

  * More under "Tomb Raider Redux and Himalayan Mysteries".

  THE JERUSALEM PROJECT
  ---------------------

  * Lara's diary in the inventory is also the way to load and save; there is no
    separate "Save Game". TAB opens it at its entries: up and down choose "Next"
    or "Previous", Action turns the page.

  * Lara keeps her health from one level to the next, but never starts with less
    than about a third.

  * Keypads: stand in front of the panel and press Action. Arrow keys move,
    Action types, "c" clears, ">" enters, Escape leaves.

  * From its readme: a burning torch cannot be taken into another level, and one
    that was thrown away is gone when you come back.

  * The dialogue is spoken in English. For German, copy the files of the game's
    folder "audio/deutsch" into "audio", replacing those there; the English ones
    are kept in "audio/english".

  * Its savegames cannot be exchanged with the Windows game. Each has a second
    file, trepsave.N (section 4).

  THE JERUSALEM PROJECT - PROLOGUE
  --------------------------------

  * "Wessely's Last Will", a short and peaceful Christmas level. Its authors
    recommend playing it before The Jerusalem Project.

  * To talk to somebody, stand in front of them and press Action.

  * The keypad works as in The Jerusalem Project: stand in front of the panel
    and press Action. Arrow keys move, Action types, "c" clears, ">" enters,
    Escape leaves.

  * The dialogue is spoken in German. For English, copy the files of the game's
    folder "audio/audio english" into "audio", replacing those there; the German
    ones are kept in "audio/audio deutsch".

  * Each savegame has a second file, trepsave.N (section 4).

  KITTEN ADVENTURE
  ----------------

  * The bear in the first level hurts Lara on every moment it runs into her. The
    barracudas follow her up and down in the water, and objects block her at its
    surface.

  * In the last level, shooting Lara's double hurts Lara.

  * A rocket that hits her (level 4) makes her flinch for a moment.

  * Sentry guns fire even when you carry the item that makes them harmless
    elsewhere.

  * An item the level hands to Lara shows its name.

  * The paws and golden heads you collect in levels 1 to 5 decide whether the
    bonus level opens. Every secret counts, so the secrets statistic runs higher
    here than on Windows.

  * Moves (section 2): pulling up into a crawlspace needs DUCK, and Lara cannot
    jump out of one unless the level has a move of its own for it. She may let
    go of ACTION while shimmying around a corner.

  * The ring inventory (section 11): uzi clips 40, three shotgun shells per
    pickup, revolver ammunition 4, the uzis come with 80 rounds. The crossbow
    does not take the lasersight. The compass opens its lid. In level 6, at
    dusk, the items are dark. The title menu stands left of the center, beside
    Lara, as in the original.

  * Its looks: the game's own letters for narration, and gold or brown instead
    of white in the smooth font (section 7); bars of its own design, some in
    places of their own, with the health and the air bar on screen all the time
    in levels 1 to 5 and 8, as its author asks; furniture and plants lit by
    flares and gun flashes; textures left unsmoothed; dry rooms that keep their
    colors, seen from under water. It has room echo.

  * Savegames cross to Windows and back, the paw coins with them. On Windows the
    game needs Microsoft's Visual C++ 2015-2022 runtime, the x86 one
    (vc_redist.x86.exe) even on 64-bit Windows: without it the game stops at
    "ERROR trying to load plugin: Plugin_Kitten.dll".

  LAIR OF THE MONKEY KING
  -----------------------

  * One level. Its lions, lionesses, apes, and "monkey kings" move and fight.
    Teeth spikes always impale. Dead enemies stay where they fell.

  * Moves (section 2): pulling up into a crawlspace needs DUCK, and Lara cannot
    jump out of one unless the level has a move of its own for it.

  * The ring inventory: section 11.

  * Its looks: the game's own letters for narration; the original's flat shadow;
    bars of its own design, some in places of their own; pale smoke.

  LOUVRE GALLERIES
  ----------------

  * Falling hurts four times as much as usual. In icy water or a damage room the
    bar lasts 111 seconds.

  * Moves (section 2): pulling up into a crawlspace needs DUCK, and Lara cannot
    jump out of one unless the level has a move of its own for it.

  * The ring inventory (section 11) has no binoculars. Action on the compass
    shows the statistics; the inventory key takes them away again.

  * Its looks: narration in the smooth font, because the game's own letters are
    thin and hard to read (section 7 says how to change that); bars of its own
    design; gun shots and flames that cast almost no light; dry rooms that keep
    their colors, seen from under water; seen from above, what is in the water
    ripples.

  MISTS OF AVALON
  ---------------

  * Lara's moves are explained in the PDA's "Notes", in the inventory.

  * The PLS (the personal light) lights Lara for half a minute: use it from the
    inventory while she stands still (weapons drawn or not), or press the flare
    key. If it says "No", it is already on - wait for it to go out.

  * Croft Manor's treasure door needs the same key in two locks. The key stays
    in your inventory after the first.

  * The fire-spitting serpent in the Dig Site shrugs off shots from a distance.
    That is how it works in the original too: it can only be hurt while it
    lunges at you (stand within about one and a half squares of it), or
    occasionally while it is charging a fireball. Get in close, let it strike,
    and shoot; from across the hall it is meant to be nearly immune.

  * The Croft Manor fireplace: to pour water onto it, stand against the burning
    logs, not in front of the hearth (section 15, "Pouring water").

  * The invisible panels around the spiked bars in the Dig Site are meant to be
    there.

  * The carved pieces of wood go with the broken golden cross (COMBINE).

  * Scenery, furniture, pillars, and railings stop Lara like a wall, and objects
    block her at the surface of the water (section 14). If she stops dead where
    nothing stands, please report it.

  * Moves (section 2): from monkey bars, turning around and turning around onto
    a ledge; dropping through a hole while crawling; the crouch roll; picking
    things up while crawling. Lara may let go of ACTION while shimmying around a
    corner, and can crouch with a two-handed weapon in hand.

  * The save screen is one of the game's own, drawn as pages of Lara's PDA: the
    save list on the right, a picture of the selected save on the left, and its
    details (date, secrets, medipacks, weapons, distance) underneath. So each
    save is about 1 MB.

  * The game refuses a save that was changed with an editor (section 4), and the
    app's "Edit Supplies" shows its supplies but changes nothing.

  * Different from the standard game: no black bars during camera flights,
    drowning is a little faster, magic shockwaves hurt twice as much. In most
    levels dead enemies stay where they fell. A door sound marks each stop of an
    elevator.

  * Different from its original, on purpose: in "The Dig", the crypt with the
    four rows of pillars is symmetric (a typing slip in the script put one row
    1/16 of a square too near the middle); in "X Marks the Spot" the five big
    scorpions stay where they were when you saved, instead of going back to
    their first places; both secrets of the one pair with the same number count.

  * Its looks: the game's own letters for narration; bars of its own design,
    some in places of their own; footprints only on the kinds of ground the game
    lists; Lara gets wet in the rain in the courtyard. The music changes its
    loudness in places.

  MOVEMENT AT THE MONASTERY
  -------------------------

  * The motor boat: section 9. A motorbike or jeep survives water up to four
    clicks deep.

  * THE SNOWMOBILE (the side quest after the bell) is the classic motorbike in
    another skin. Its keys are the MOTORBIKE's, not the jeep's that the level's
    own on-screen guide describes: Action accelerates, Jump brakes, Back
    reverses, and Jump + RIGHT gets you off. The winged horse is the jeep and
    dismounts with Jump + LEFT, as the guide says.

  * About ten seconds into the race a storm breaks; if you are already at the
    far end of the hall by then, the lightning throws Lara off the snowmobile.
    That is the level's own script - remount and carry on. Bobby collapses at
    the finish line by design.

  * Four invisible ramps in the monastery are steep, and Lara slides down them.
    One sends her through an opening in the floor into the water below.

  * The figure in the room with the burning torches appears once Lara steps on
    the trigger that brings it in. She can shoot it.

  * If the leap of faith misses the wind, Lara lands in a crouch, alive.

  * A pushable block can be moved through a hanging chain. Most ropes are not
    there at first and come down when the level triggers them.

  * Leave the keys alone for a while and a camera flight starts. The game has
    many scripted camera shots (section 14), and often makes Lara invulnerable
    for a while.

  * Beside the zip lines the level empties Lara's hands for a moment. If she
    does not draw again by herself, do it for her.

  * Teeth spikes always impale; shockwaves hurt twice as much.

  * Moves (section 2): turning around on monkey bars. Lara can crouch with a
    two-handed weapon in hand.

  * The ring inventory (section 11): its compass is a real one that keeps
    pointing the same way while Lara turns. A grenade launcher and its
    ammunition give what the standard game gives.

  * Its looks: narration, the "Bells 1/9" counter, and the current objective in
    the smooth font, because the game's own letters are thin and hard to read
    (section 7 says how to change that); bars of its own design; distance fog;
    water drops on the picture near water, which fade one by one; Lara gets wet
    in the rain; seen from above, what is in the water ripples. It has room
    echo.

  * A far view changed during play and the endless screen flash are kept in
    saves made here. The Windows game keeps neither.

  PLAIN OF JARS
  -------------

  * It runs with distance fog, as its readme asks ("so that you get the distance
    fog effect and avoid clipping"); nothing to set. Without it, distant scenery
    shows as black shapes that pop in and out (section 8).

  * From its readme: the all-weapons cheat can make inventory items disappear,
    and the fly cheat can break triggers. The three levels with the medals
    cannot be entered again once you have left them. Past the Totem Skulls in
    the desert you end up back in the middle; a portal near the signpost leads
    on.

  * The plants that bar the way burn only if the torch lies IN them, and are
    gone about 20 seconds later.

  * Moves (section 2): Lara hangs a moment before she can pull herself up from a
    ledge, needs DUCK to pull up into a crawlspace, and cannot jump out of one
    unless the level has a move of its own for it.

  * Lara has the original's flat shadow.

  THE QUEST OF GOLD
  -----------------

  * Up to twenty enemies can be active around Lara at once, where the standard
    game allows five. Expect busy fights.

  * In Esprit and Nuclear 1, falling off the walkways into a pit ends the game
    and returns you to the title screen. That is the game's own design, so save
    often there.

  * Moves (section 2): the crouch roll - the floor ahead has to be level; near
    an edge Lara refuses. The tightrope built from the zip-line: hold ACTION the
    whole time. Tap UP to step; a mistimed tap makes her wobble - release UP and
    press LEFT or RIGHT to catch her balance. Letting go of ACTION drops her.

  * When the motorbike blows up, Lara is blown apart with it. The vehicles run
    every enemy over.

  * The revolver and the crossbow aim at enemies twelve squares away instead of
    eight.

  * The compass needle turns the other way, and the statistics show how many
    shots hit and a "Kills (level)" row. The program has it so.

  * Lara does not turn see-through while you hold LOOK; the program has it so
    (the "Look Transparency" extra of "tomb4 options", section 8, still
    overrides it). The mirror in the fifth level shows her reflection.

  * The game has no cheats. The medipack keys do nothing during a camera flight
    that takes the controls away; in the original the medipack was used up for
    nothing.

  * Its looks: always distance fog, whatever you set; the original's flat
    shadow; gold or brown instead of white in the smooth font (section 7); pale
    smoke. The weather goes on into the next level until a level switches it
    off.

  SANCTUARY OF WATER, ICE AND FIRE
  --------------------------------

  * The statistics screen says 14 of 15 secrets when you have found them all.
    The original counts the same: one secret is set in two places.

  * A torch you drop is not lost when you change levels (section 14). In the
    original that could end the game.

  * Moves (section 2): Lara hangs a moment before she can pull herself up from a
    ledge, needs DUCK to pull up into a crawlspace, and cannot jump out of one
    unless the level has a move of its own for it.

  * The vehicles run every enemy over.

  * Its looks: the original's flat shadow; a relief on the walls (bump mapping)
    in all levels.

  SECRETS OF CLEOPATRA'S TOMB
  ---------------------------

  * The crossbow is a rifle here. Its three kinds of ammunition are fire modes:
    rapid fire, bursts of five, single aimed shots. All three use the same
    supply.

  * Aiming: while you hold Action, Lara keeps the enemy she is aiming at. Let go
    to let her pick another.

  * The sloped ceiling in the second level can be climbed. From the ladder below
    it, Up takes Lara onto the slope; there Up and Down climb, Left and Right
    let her hang and shimmy, and letting go of Action drops her. At the top she
    moves on to the ladder above.

  * In levels 2 and 3 mummies, centaurs, and harpies fire homing orange bolts; a
    hit costs a tenth of Lara's health. The centaur's blow costs half of it. If
    these enemies never shoot, please report it.

  * The man with two pistols runs away when he is badly hurt and is gone once
    you lose sight of him, unless it is a meeting the level lets you finish.

  * The final boss has a health bar at the bottom of the screen. It heals behind
    its shield.

  * Mummies never give up the chase. The moving blades of the third level hurt
    far more than usual. Dead enemies stay where they fell.

  * Moves (section 2): picking things up while crawling. Lara does not jump up
    to catch a tall ladder; she climbs on from the floor. She hangs a moment
    before she can pull herself up from a ledge, and may let go of ACTION while
    shimmying around a corner.

  * Most ropes are not there at first and come down when the level triggers
    them. At the surface of the water, objects block Lara.

  * The ring inventory: section 11.

  * Its looks: the game's own letters for narration; no shadow - its author made
    it invisible; bars of its own design; a relief on the walls (bump mapping)
    in the title; footprints only on the kinds of ground the game lists; water
    that ripples, seen from above; dry rooms that keep their colors, seen from
    under water. It has room echo.

  SHADOW OF DARKNESS
  ------------------

  * The crossbow is a harpoon gun. It also works under water, and Lara reloads
    after every fourth shot.

  * First level: two divers wait out of sight in the flooded room until a short
    scene wakes them. They swim at Lara and fire harpoons, each hit costing
    about an eighth of her health; when she stands on land, they come up to the
    surface to shoot. A harpoon is slower under water.

  * Second level: the crane under the ceiling follows Lara once it is switched
    on and drops on her when she stands under it. Touching it is deadly within a
    third of a second.

  * The bonus level needs all ten secrets and the Map (its readme).

  * The ring inventory (section 11): a passport in the Options ring takes the
    place of the Load and Save items. Uzi clips 40, revolver ammunition 10,
    grenades 2. The crossbow does not take the lasersight. The compass is a real
    one that keeps pointing the same way while Lara turns.

  * Moves (section 2): picking things up while crawling; from a ladder straight
    into a crawlspace. Lara gets into openings up to about a third taller than a
    crawlspace. Jumping out of a crawlspace works only where the drop begins
    right in front of her. She can crouch with a two-handed weapon in hand.

  * Its looks: the game's own letters for narration; the original's flat shadow;
    water that runs upward, slowly, in two levels.

  THE CURSED CONUNDRUM
  --------------------

  * The game is built for a 4:3 screen. In a wide window the last line of a long
    diary page runs below its box. To play it at 4:3, choose a window size of
    1440 x 1080 in the app's settings. The size holds for every game - set your
    usual one again when you start another.

  * Once you meet Von Croy, save in several slots (its readme): if he loses his
    way, the game cannot go on without him.

  * The author ships a savegame from the end of level 1, for players who get
    stuck there or whose Von Croy does not go on: savegame.0 in the folder
    "savegame" of the game. To use it, choose "Import Savegames" in the "..."
    menu under the savegames and pick that folder.

  * In the jeep level six objects cannot be run over. They break only with the
    weapons the author chose for them.

  * It has the crouch roll (section 2). Lara does not jump up to catch a tall
    ladder; she climbs on from the floor. Most ropes are not there at first and
    come down when the level triggers them. At the surface of the water, objects
    block Lara.

  * The game switches the cheats off.

  * Its looks: bars of its own design, all three stacked on the right;
    footprints only on the kinds of ground the game lists; furniture and plants
    lit by flares and gun flashes; pale smoke; dry rooms that keep their colors,
    seen from under water. It has room echo.

  TOMB RAIDER REDUX AND HIMALAYAN MYSTERIES
  -----------------------------------------

Both games:

  * A block Lara can stand on: she takes hold from where she stands and turns to
    it, so she has to stand within the block's width, not beside its edge. It
    does not move while another block stands on it, nor when Lara is not on the
    block's own level.

  * A thrown flare rests on the floor. In the original it lies half sunk in it.

  * Moves (section 2): turning around on monkey bars; picking things up while
    crawling; from a ladder straight into a crawlspace. The vehicles run every
    enemy over.

  * The medipack keys do nothing during a camera flight that takes the controls
    away. In the original the medipack was used up for nothing.

  * THE MUSIC comes from a player of the games' own. The music volume in the
    options is a share of full loudness: 50 is half as loud. A new background
    track fades in while the old one fades out. While a one-shot piece (a sting,
    a voice, an ambience) plays, the background track is turned down. AT A MUSIC
    VOLUME OF 50 (REDUX) OR 40 (HIMALAYAN MYSTERIES) OR LESS THE BACKGROUND
    TRACK IS SILENT FOR THAT TIME - raise the music volume in the options to
    hear both together. Selecting the music volume in the options brings a
    turned-down track back to full volume at once, until the next one-shot piece
    starts. The music fades out when a loading screen appears. When Lara dies,
    it slows down and sinks like a record player that is switched off.

  * Their looks: the games' own letters for narration; Volumetric FX switched by
    the level, whatever you set (section 8); a relief on the walls (bump
    mapping); the scene behind the inventory in color. The weather goes on into
    the next level until a level switches it off. You see objects indoors
    farther away than in the original, on purpose: there they vanish inside a
    room that is still in view and pop in as Lara walks closer.

  * Each savegame has a second file, trepsave.N (section 4).

Tomb Raider Redux alone:

  * The fifth entry of the title menu, "Lara's Home", is the only way into the
    two mansion levels.

  * A second bar under the health bar, in the mines, in Atlantis, and in the
    pyramid: it runs down while Lara is inside a marked zone and refills
    outside. When it is empty, she loses health quickly.

  * Hanging from a ledge (not a ladder), BACK drops Lara and JUMP makes her jump
    off. On a ladder that ends under a monkey-swing ceiling she takes hold of
    it.

  * Harder: burning kills about three times as fast, dogs bite for 110 in seven
    levels, harpies sting for 60, soldiers' guns do up to 50, drowning is
    faster, a small medipack heals 333.

  * Floor spikes hurt only when she runs or falls into them, not at walking
    pace.

  * In seven levels grenades and explosive bolts do not hurt enemies.

  * Pickups: uzi clips 90, revolver ammunition 12, flares 6, the grenade gun
    comes with 4 grenades, super and flash grenades 2.

  * Firing an empty weapon puts it away instead of drawing the pistols.

  * Up to twenty enemies can be active at once. Harpies, the two demigods, and
    the Ahmet burst when a shot kills them.

  * The game has no cheats. In the smooth font its text is gold or brown instead
    of white.

  TR REQUIEM
  ----------

  * The motorbike of the Inferno level has no headlight. Its author set it so.

  * The Inferno also has quicksand, and its heat bar lasts five and a half
    minutes (section 14).

  * Moves (section 2): Lara hangs a moment before she can pull herself up from a
    ledge, and needs DUCK to pull up into a crawlspace. Jumping out of a
    crawlspace works only where the drop begins right in front of her.

  * Its looks: the game's own letters for narration; the original's flat shadow;
    pale smoke.

  TRBIOHAZARD
  -----------

  * The typewriter save points are invisible in the installed mode. The game
    ships a second "Nightmare Mode" those belong to; that mode takes "Save Game"
    out of the inventory.

  * From its readme: Lara can climb a ladder from the water - face it and hold
    Action.

  * In the seventh level grenades fly more than twice as fast and start level,
    wherever Lara aims.

  * The final boss also arrives when you walk into his room.

  * Scenery and doors stop Lara like a wall. At a few passages the level empties
    Lara's hands. The third level has two elevators whose roof carries Lara up
    into a low top room (section 14). Dead enemies stay where they fell.

  * A motorbike or jeep survives water up to one click deep, a puddle or a ford.

  * Moves (section 2): Lara gets into openings up to about a third taller than a
    crawlspace, and can crouch with a two-handed weapon in hand. She cannot jump
    out of a crawlspace unless the level has a move of its own for it.

  * The ring inventory (section 11): uzi clips 60 and explosive bolts 3 in most
    levels. The compass is a real one that keeps pointing the same way while
    Lara turns. Every secret counts, also a second one with the same number.

  * Its looks: the game's own letters for narration; bars of its own design;
    distance fog; a relief on the walls (bump mapping) in most levels; dry rooms
    that keep their colors, seen from under water; seen from above, what is in
    the water ripples.

  BEYOND THE BASICS 2024  (THE SIXTEEN GAMES)
  -------------------------------------------

Each keeps its saves in a folder of its own, BtB2024_<name>. All their levels
start, but none of these games has been played through on this port yet.

All or most of them:

  * The ring inventory (section 11). The ROLL key opens the authors' debug view
    (all but Legend of the Lion Prince and Goddess of Time).

  * Two items of the competition's kit have an EXAMINE entry in the inventory
    (13 of the games). In Ashes Beyond Time and A Legacy from the Past they have
    none, as in the original.

  * While Lara lifts or pulls open a trapdoor, the game shows her from a fixed
    camera (all but Temple of Amon Rat).

  * Small scorpions poison Lara, from the first level on. Some flame-colored
    smoke sets her on fire.

  * Lara can crouch with a two-handed weapon in hand.

  * Locusts are still there after loading a save.

  * The helicopter (Ashes Beyond Time, Challenge of the Highpriest, Mystery of
    the Dark Pyramid, Protecting Isis, The Secret of the Sphinx) no longer pulls
    what stands near it out of its place, a fault of its model in the original.

  * Their looks: the games' own letters for narration; furniture and plants lit
    by flares and gun flashes; dry rooms that keep their colors, seen from under
    water.

  * What is special about one of them stands under its own name below. Temple of
    Amon Rat and Beyond the Falls of Wadi El Rayan have no notes beyond these.

  A LEGACY FROM THE PAST
  ----------------------

  * From its readme: a pushable block sometimes does not set off what it should
    - load and try again. Enemies can get stuck.

  ASHES BEYOND TIME
  -----------------

  * In "Underneath the Horus" and "Underneath the Anubis" the GROUND itself
    flows. The level files say so.

  CHALLENGE OF THE HIGHPRIEST
  ---------------------------

  * From its readme: pick up the Mechanical Scarab (Golden Scarab) after EVERY
    use, also the third, or triggers may go wrong. Pick up the Shovel after
    every use to save walking. Ammunition is short; one poison arrow kills any
    mortal enemy, in time.

  * The elevator hums while it moves and clicks when it stops. In the room at
    the top of a shaft in the fourth level the rising roof hurts Lara's feet:
    she drops onto it and both feet bleed for a few seconds.

  * The levels often make Lara invulnerable for a while (section 14).

  * A few textures have a relief (bump mapping), plain where light falls, gone
    in the dark.

  DARK SECRETS OF ABYDOS
  ----------------------

  * Do not save or load on the tightrope (its readme).

  * The number of secrets decides between three endings. The game announces one
    scene that may offend and lets you skip it.

  * The mutant of the fourth level rages and never attacks.

  * The walls have a relief (bump mapping) in all levels, plain where light
    falls, gone in the dark.

  GARDENS OF ASH
  --------------

  * The wild boars bite off about an eighth of Lara's health.

  GODDESS OF TIME
  ---------------

  * Using or equipping most items closes the inventory at once. An item that
    says "USE (Must be idle to use)" works only while Lara stands still.

  * Five of the nine armed guards never run out of bullets.

  * It has the crouch roll (section 2).

  * The music fades more slowly than usual: 1.5 seconds in and between tracks, 4
    seconds when it stops.

  LEGEND OF THE LION PRINCE
  -------------------------

  * Two endings: the true one needs all five secrets.

  MAGIC AMULET OF BASTET
  ----------------------

  * From its readme: plates on a pedestal give hints: step up to one. The torch
    and the water bags are taken from Lara once their puzzles are done. One
    place needs a keyboard, not a gamepad. Secrets are counted in the statistics
    only.

  * It has the crouch roll (section 2).

  MOONLIGHT TEMPLE
  ----------------

  * From its readme: if Lara will not move on after shimmying around a corner,
    let go of Action and press it again at once. Some objects do not show in the
    mirror room.

  * After a wrong amount of water the scales come level again for another try by
    bringing the last Ahmet Lara killed back to life where he first stood; if
    she has killed none yet, they wait for the next one.

  * It holds its background music at a volume of 80 all the time, whatever the
    options say.

  * A far view changed during play is kept in saves made here. The Windows game
    does not keep it.

  MYSTERY OF THE DARK PYRAMID
  ---------------------------

  * In the second level the diary's menu has an entry WITHOUT A NAME below
    "Examine". LEAVE IT ALONE: it plays the end-of-level tune and starts the
    level again. It is in the original too.

  * In the second level's damage room Lara catches fire when the bar is full.

  PEAK PYRAMID
  ------------

  * The opening lasts about 50 seconds and ends on a black screen, which then
    parts like a curtain. Just wait.

  * When Lara burns and the level says "ROLL twice", do it quickly, within about
    a second. A single roll leaves the level confused, and no roll will put out
    a fire any more. (A slip of the level itself.)

  * There is a torch that makes Lara move the wrong way around: LEFT and RIGHT
    are exchanged while you hold the key.

  * The keys 1 to 7 have a meaning of their own in this game: just tap them. Yes
    / No questions: LEFT and RIGHT. In some scenes Lara can only walk.

  * It has many scripted camera shots, during which LOOK is locked, and often
    makes Lara invulnerable for a while (section 14).

  * A full waterskin is used at once when you select it. There are no
    binoculars; its author removed them.

  * After the closing scene and the statistics the game returns to the title.

  PROTECTING ISIS
  ---------------

  * An underwater zone refills Lara's air while she is in it.

  THE SECRET OF THE SPHINX
  ------------------------

  * At one point everything that moves by itself stands still for fifty seconds;
    Lara moves on.

  * Piranhas live in the second level (section 14).

  * In the opening cutscene the camera passes through Lara, and her arm is cut
    off: what is very close to the camera is not drawn, as in the original.

  THE TALE OF HATSHEPSUT
  ----------------------

  * Both levels share one map. The second starts in a cave beside the place
    where the first ends.

  * A far view changed during play is kept in saves made here. The Windows game
    does not keep it.
