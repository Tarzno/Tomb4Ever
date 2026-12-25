#!/bin/zsh
# Generic launcher for TRLE custom levels on Tomb4Ever (macOS).
#
# Usage:
#   ./run_trle.sh <level_folder>              launch a custom level
#   ./run_trle.sh <level_folder> 2560 1440    set windowed resolution and launch
#   ./run_trle.sh <level_folder> fullscreen   fullscreen at native resolution
#   ./run_trle.sh                             list candidate level folders
#   ./run_trle.sh --setup <level_folder> ...  open the settings window first (as holding Ctrl at launch)
#
# The exit status is the ENGINE's (non-zero after a crash). T4P_DRY_RUN=1 stops
# before launching and prints what would run; T4P_ENGINE=<path> substitutes
# another binary.
#
# Requirements for a level folder:
#   - SCRIPT.DAT + language .DAT + data/*.tr4 as shipped by the level
#   - game_mod_config.json manifest. The app writes it when it adds a game; without the app:
#       swift run -c release --package-path manager tomb4ever-manifest <level_folder>

setopt extendedglob

# --setup: the engine opens its settings window before the game (log 907).
if [[ "$1" == "--setup" ]]; then
    export T4P_SETUP=1
    shift
fi

SCRIPT_DIR="${0:A:h}"
ENGINE="${T4P_ENGINE:-$SCRIPT_DIR/Tomb4Plus/build/TOMB4/tomb4ever-cli}"

# True when the folder holds a script.dat, however its name is capitalised.
has_script() {
    local -a f
    f=("$1"/(#i)script.dat(N))
    (( ${#f} > 0 ))
}
CONFIG="$HOME/Library/Application Support/Tomb4Ever/config.ini"

if [[ ! -x "$ENGINE" ]]; then
    echo "Engine not found at $ENGINE — build it first (cmake --build Tomb4Plus/build)." >&2
    exit 1
fi

if [[ -z "$1" ]]; then
    echo "Usage: $0 <level_folder> [width height]"
    echo
    # Every game lives under TR_levels/, some one folder deeper (played/), many
    # with their data in an Engine/ subfolder and one five folders down - so
    # walk the whole tree. (This used to glob the project root only and listed
    # nothing.)
    echo "Folders with a SCRIPT.DAT under $SCRIPT_DIR/TR_levels:"
    found=0
    for d in "$SCRIPT_DIR"/TR_levels/**/(N/); do
        if has_script "$d"; then
            found=$((found + 1))
            if [[ -f "$d/game_mod_config.json" ]]; then
                echo "  ${d#$SCRIPT_DIR/}  [manifest OK]"
            else
                echo "  ${d#$SCRIPT_DIR/}  [MISSING game_mod_config.json]"
            fi
        fi
    done
    (( found == 0 )) && echo "  (none found)"
    exit 0
fi

GAME_DIR="${1:A}/"

if [[ ! -d "$GAME_DIR" ]]; then
    echo "No such directory: $GAME_DIR" >&2
    exit 1
fi

# The folder must hold the SCRIPT, not just a manifest: Movement At The
# Monastery's root had one (until log 1050) and passed this check while its
# game is in Engine/. Use Engine/ when that is where the script is, and say so.
if ! has_script "$GAME_DIR"; then
    engine_sub=("$GAME_DIR"(#i)engine(N/))
    if (( ${#engine_sub} > 0 )) && has_script "${engine_sub[1]}"; then
        echo "No SCRIPT.DAT in $GAME_DIR - using ${engine_sub[1]}/ instead." >&2
        GAME_DIR="${engine_sub[1]}/"
    else
        echo "No SCRIPT.DAT in $GAME_DIR (nor in an Engine/ subfolder) - not a level folder." >&2
        echo "Run $0 without arguments to list the candidates." >&2
        exit 1
    fi
fi

if [[ ! -f "$GAME_DIR/game_mod_config.json" ]]; then
    echo "Missing game_mod_config.json in $GAME_DIR" >&2
    echo "The Tomb4Ever app writes it when you add the game there. Or make it here:" >&2
    echo "  swift run -c release --package-path ${(q+)SCRIPT_DIR}/manager tomb4ever-manifest ${(q+)GAME_DIR}" >&2
    exit 1
fi

# The resolution arguments go into a sed expression on the player's config.ini,
# so they must be plain numbers before they get there.
if [[ -n "$2" && "$2" != "fullscreen" ]]; then
    if [[ "$2" != <320-16384> || "$3" != <200-16384> ]]; then
        echo "Resolution must be two numbers, e.g. '$0 <level_folder> 2560 1440' (got '$2' '$3')." >&2
        echo "config.ini was not changed." >&2
        exit 2
    fi
fi

if [[ -f "$CONFIG" ]]; then
    if [[ "$2" == "fullscreen" ]]; then
        sed -i '' -e "s/^Window = .*/Window = false/" "$CONFIG"
    elif [[ -n "$2" && -n "$3" ]]; then
        # A windowed resolution only takes effect with Window = true; in
        # fullscreen the engine uses the display's native mode instead.
        sed -i '' \
            -e "s/^VideoWidth = .*/VideoWidth = $2/" \
            -e "s/^VideoHeight = .*/VideoHeight = $3/" \
            -e "s/^Window = .*/Window = true/" \
            "$CONFIG"
    fi
fi

# The session log. One fixed path is what every note and habit refers to - but
# a second launch while a game is RUNNING used to rotate the live log away from
# under it. In that case this run gets its own file and the running one is
# left alone.
LOG=/tmp/hm.log
PREV_NOTE="(previous run: /tmp/hm.prev.log)"
if pgrep -x tomb4ever-cli >/dev/null 2>&1; then
    LOG=/tmp/hm.$$.log
    PREV_NOTE="(another Tomb4Ever is running and keeps /tmp/hm.log)"
fi

# A short orientation banner, printed before the window opens. It is the only
# place a player reliably looks, and the narration-font setting in particular
# has no in-game menu entry, so it would otherwise be undiscoverable.
#
# Silence it with T4P_QUIET=1 (and it stays out of the log either way - the tee
# below only starts at the exec).
if [[ -z "$T4P_QUIET" ]]; then
    NARRATION=$(sed -n 's/^narration_font *= *//p' "$CONFIG" 2>/dev/null)
    case "$NARRATION" in
        2) NARRATION_DESC="the level's own font (forced)" ;;
        3) NARRATION_DESC="smooth TrueType (forced)" ;;
        *) NARRATION_DESC="automatic - the level's own font when the game ships one" ;;
    esac
    print -r -- ""
    print -r -- "  Tomb4Ever - $(basename "${1:A}")"
    print -r -- "  ------------------------------------------------------------------"
    print -r -- "  Saves     ~/Library/Application Support/Tomb4Ever/game_data/<game>/saves/"
    print -r -- "  Settings  ~/Library/Application Support/Tomb4Ever/config.ini"
    print -r -- "  This run  $LOG        $PREV_NOTE"
    print -r -- ""
    print -r -- "  Narration font: $NARRATION_DESC."
    print -r -- "                  Change it with narration_font = 1|2|3 in config.ini,"
    print -r -- "                  section [tomb4]. See README.txt section 7."
    print -r -- ""
    print -r -- "  Full player guide: $SCRIPT_DIR/README.txt      (T4P_QUIET=1 hides this)"
    print -r -- ""
fi

cd "${ENGINE:h}"
# Mirror output to the session log so engine traces are inspectable.
#
# Rotate rather than append: a cumulative log grows into the gigabytes and,
# worse, mixes traces from earlier runs with different debug flags set, so a
# stale line can easily be mistaken for the current run's behaviour. Keep just
# the previous run alongside the current one.
if [[ -n "$T4P_DRY_RUN" ]]; then
    print -r -- "T4P_DRY_RUN: would run  $ENGINE PATH=$GAME_DIR   (log: $LOG)"
    exit 0
fi
[[ "$LOG" == /tmp/hm.log && -f "$LOG" ]] && mv -f "$LOG" /tmp/hm.prev.log
"$ENGINE" "PATH=$GAME_DIR" 2>&1 | tee "$LOG"
# The ENGINE's status, not tee's: a crash used to return 0.
rc=${pipestatus[1]}
if (( rc != 0 )); then
    print -r -- "" >&2
    print -r -- "  Tomb4Ever ended with status $rc$( (( rc > 128 )) && print -n " (signal $((rc - 128)))" ) - the log is $LOG" >&2
fi
exit $rc
