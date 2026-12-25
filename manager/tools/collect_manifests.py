#!/usr/bin/env python3
"""Builds the app's manifest library, manager/Resources/manifests/, from this machine's games.

    python3 manager/tools/collect_manifests.py            (from the project root; plain python3)

  tuned/<user dir>.json   the manifest of every installed game, byte for byte. A generated manifest is
                          only the start: these carry what was added by hand since (the narration font,
                          flep_exe_file, fog and caption switches). When a player imports the same
                          release - same SCRIPT.DAT, same exe - the app gives it this manifest instead
                          of a freshly generated one.
  index.json              "tuned": each of them with the SHA-1 of its SCRIPT.DAT and of its engine exe;
                          "known": name, authors, release date and user folder of the 153 games in
                          upstream's tomb4_manifest_directory (in resources/). Those manifests are of format 0, which
                          the engine refuses, so only what they say ABOUT the game is taken - to fill
                          in the form when a game of that name is imported.

Run it again after a manifest in TR_levels was changed. It reads the game folders and writes only
below manager/Resources/manifests/.
"""
import glob, hashlib, json, os, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GAMES = os.path.join(ROOT, "TR_levels")
UPSTREAM = os.path.join(ROOT, "resources", "tomb4_manifest_directory", "games")
OUT = os.path.join(ROOT, "manager", "Resources", "manifests")
MIN_EXE = 790528    # no tomb4 engine is smaller

def sha1(path):
    with open(path, "rb") as f:
        return hashlib.sha1(f.read()).hexdigest()

def entry(folder, name):
    wanted = name.lower()
    return next((os.path.join(folder, n) for n in os.listdir(folder) if n.lower() == wanted), None)

def info(manifest):
    with open(manifest, encoding="utf-8-sig") as f:
        g = json.load(f)["global_info"]
    return {"name": g.get("game_name", ""), "authors": g.get("authors", ""), "date": g.get("release_date", ""),
            "userDirectory": g.get("game_user_dir_name", "")}

tuned = []
for manifest in sorted(glob.glob(os.path.join(GAMES, "**", "game_mod_config.json"), recursive=True)):
    folder = os.path.dirname(manifest)
    script = entry(folder, "script.dat")
    if script is None:
        continue
    exes = sorted(n for n in os.listdir(folder) if n.lower().endswith(".exe") and os.path.getsize(os.path.join(folder, n)) >= MIN_EXE)
    exe = next((n for n in exes if n.lower() == "tomb4.exe"), exes[0] if exes else None)
    if exe is None:
        print("skipped (no engine exe):", folder, file=sys.stderr)
        continue
    row = info(manifest)
    if not row["userDirectory"]:
        continue
    row.update({"file": row["userDirectory"] + ".json", "scriptSHA1": sha1(script), "exe": exe, "exeSHA1": sha1(os.path.join(folder, exe))})
    with open(manifest, "rb") as f:
        data = f.read()
    os.makedirs(os.path.join(OUT, "tuned"), exist_ok=True)
    with open(os.path.join(OUT, "tuned", row["file"]), "wb") as f:
        f.write(data)
    tuned.append(row)

known = []
for manifest in sorted(glob.glob(os.path.join(UPSTREAM, "*", "game_mod_config.json"))):
    row = info(manifest)
    row["dir"] = os.path.basename(os.path.dirname(manifest))
    known.append(row)

names = [t["file"] for t in tuned]
assert len(names) == len(set(n.lower() for n in names)), "two games share a user folder name"
with open(os.path.join(OUT, "index.json"), "w", encoding="utf-8") as f:
    json.dump({"version": 1, "tuned": tuned, "known": known}, f, indent=1, ensure_ascii=False, sort_keys=True)
    f.write("\n")
print(f"{len(tuned)} tuned manifests, {len(known)} known games -> {OUT}")
