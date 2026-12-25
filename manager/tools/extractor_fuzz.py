#!/usr/bin/env python3
# extractor_fuzz.py <out dir> <count> <game folder>[:<exe name>]...
#
# Makes <count> damaged copies of games' engine files (the exe, patches.bin, script2.dat, Tomb_NextGeneration.dll, effects.bin
# - nothing else is copied, and the games themselves are only read) for the comparison of the Swift manifest generator with
# the Python one: values changed at the offsets the generator reads, patches switched on and off, files cut short, FURR
# tables scrambled, odd floats in the font table, the DLL's version text altered. Each copy is its own folder <out>/<n>/,
# the same for the same <n> (the damage is seeded). Then:
#   manager/tools/extractor_reference.py <reference dir> <out dir>
#   T4P_EXTRACTOR_REFERENCE=<reference dir> swift test --filter ExtractorReferenceTests
import os, re, sys, random, shutil, struct
here = os.path.dirname(os.path.abspath(__file__))
src = os.path.normpath(os.path.join(here, "..", "..", "resources", "tomb4_feature_extractor"))
out, count, games = sys.argv[1], int(sys.argv[2]), sys.argv[3:]
text = "".join(open(os.path.join(src, f), encoding="utf-8").read() for f in
               ("trle_patch_binary.py", "data_tables.py", "leikkuri.py", "tomb4_feature_extractor.py", "furr_syntax.py"))
sites = sorted({int(x, 16) for x in re.findall(r"0x[0-9A-Fa-f]{5,8}", text) if 0x100 < int(x, 16) < 0x160000})
ranges = [(int(a, 16), int(b, 16)) for a, b in re.findall(r"is_nop_at_range\(f, (0x[0-9A-Fa-f]+), (0x[0-9A-Fa-f]+)\)", text)]
KEPT = ("patches.bin", "script2.dat", "tomb_nextgeneration.dll", "effects.bin")
SPECIAL = [0x90, 0x00, 0xEB, 0xC3, 0x74, 0x6C, 0xB4, 0x83, 0xE9, 0xC6, 0xF2, 0x7F, 0x76, 0x35, 0xFF]

def patch(data, at, block):
    if at < 0 or at >= len(data): return
    block = block[:len(data) - at]
    data[at:at + len(block)] = block

for n in range(count):
    rng = random.Random(1290_000 + n)
    spec = games[n % len(games)]
    folder, _, exe_name = spec.partition(":")
    exe_name = exe_name or next(f for f in os.listdir(folder) if f.lower() == "tomb4.exe")
    target = os.path.join(out, "%04d" % n)
    if os.path.isdir(target): shutil.rmtree(target)
    os.makedirs(target)
    files = {exe_name: bytearray(open(os.path.join(folder, exe_name), "rb").read())}
    for f in os.listdir(folder):
        if f.lower() in KEPT: files[f] = bytearray(open(os.path.join(folder, f), "rb").read())
    def named(lower): return next((f for f in files if f.lower() == lower), None)
    exe, pbin, s2, dll = files[exe_name], named("patches.bin"), named("script2.dat"), named("tomb_nextgeneration.dll")
    notes = []
    kinds = rng.sample(["sites", "sites", "nops", "nops", "script2", "furr", "size", "font", "dll", "files", "cut"], rng.randint(1, 3))
    for kind in kinds:
        victim = files[pbin] if pbin and rng.random() < 0.7 else exe
        if kind == "sites":
            for _ in range(rng.randint(5, 60)):
                at = rng.choice(sites) + rng.randint(-1, 6)
                how = rng.random()
                if how < 0.4: block = bytes(rng.randrange(256) for _ in range(rng.randint(1, 4)))
                elif how < 0.7: block = bytes([rng.choice(SPECIAL)]) * rng.randint(1, 8)
                else: block = struct.pack("<h", rng.choice([0, 1, -1, 24, 256, 1023, 150, 12, 490, 32767, -32768]))
                patch(victim, at, block)
        elif kind == "nops":
            for a, b in rng.sample(ranges, rng.randint(1, len(ranges))):
                if rng.random() < 0.5: patch(victim, a, bytes([0x90]) * (b - a + 1))
                else: patch(victim, rng.randint(a, b), bytes([rng.choice([0x00, 0xE8, 0x55, 0x8B])]))
        elif kind == "script2":
            if not s2:
                if rng.random() < 0.5: files["script2.dat"] = bytearray(rng.randrange(256) for _ in range(rng.randint(0, 9000))); s2 = "script2.dat"
            else:
                how = rng.random()
                if how < 0.35: del files[s2][rng.randint(0, len(files[s2])):]
                elif how < 0.55: patch(files[s2], 0, bytes([rng.randint(0, 40)]))
                elif how < 0.8: patch(files[s2], 1, struct.pack("<I", rng.choice([0, 3, 27, 28, 29, 32, 60, 100, 760, 2384, 2484, 2790, 2791, 5000, 2 ** 31])))
                else:
                    for _ in range(rng.randint(1, 200)): patch(files[s2], rng.randrange(max(1, len(files[s2]))), bytes([rng.randrange(256)]))
        elif kind == "furr":
            base = 12669184 if exe[0x122] == 0x76 else 8474880
            for _ in range(rng.randint(1, 30)):
                how = rng.random()
                entry = 0xC1000 + 4 * rng.randrange(465)
                if how < 0.3: patch(exe, entry, struct.pack("<I", base + rng.randrange(0, 0x40000)))
                elif how < 0.4: patch(exe, entry, struct.pack("<I", rng.choice([0, 1, base - 1, base - 500, 0xFFFFFFFF, base + 0x200000])))
                elif how < 0.8: patch(exe, 0xC3100 + rng.randrange(0x20000), bytes(rng.randrange(256) for _ in range(rng.randint(1, 12))))
                else: patch(exe, 0x101000 + rng.randrange(0x400), bytes(rng.randrange(256) for _ in range(rng.randint(1, 6))))
            if rng.random() < 0.3: patch(exe, 0x101000, bytes.fromhex("FF0546777F00813D46777F00"))
        elif kind == "size":
            how = rng.random()
            if how < 0.3: del exe[790528:]
            elif how < 0.5: del exe[rng.choice([790527, 790529, 794624, 1000000, 1314815]):]
            elif how < 0.8: exe.extend(bytes([rng.choice([0x90, 0x00])]) * max(0, 1314816 - len(exe))); del exe[1314816:]
            else: exe.extend(bytes(rng.randrange(256) for _ in range(rng.randint(1, 5000))))
            if rng.random() < 0.3: patch(exe, 0x122, bytes([rng.choice([0x76, 0x00])]))
        elif kind == "font":
            odd = [float("nan"), float("inf"), float("-inf"), 0.0, -0.0, 512.0, 240.0, 0.075, 0.75, 1e-7, 1e-5, 1e-4, 0.5000005, 3.4e38, 1e16, 1e15, 123456.789, -1.5]
            for at in (0xA728C, 0xA7290, 0xA7278, 0xA7294):
                if rng.random() < 0.5: patch(exe, at, struct.pack("<f", rng.choice(odd)))
            for _ in range(rng.randint(0, 12)):
                patch(exe, 0xACD98 + 16 * rng.randrange(106) + rng.choice([0, 4]), struct.pack("<f", rng.choice(odd + [rng.random()])))
            for _ in range(rng.randint(0, 6)):
                patch(exe, 0xACD98 + 16 * rng.randrange(106) + 8 + rng.randrange(8), bytes([rng.randrange(256)]))
        elif kind == "dll" and dll:
            d = files[dll]
            key = "FileVersion".encode("utf-16-le")
            at = d.find(key)
            if at >= 0:
                value = at + len(key) + 2
                value += (4 - value % 4) % 4 if rng.random() < 2 else 0
                new = rng.choice(["1, 3, 0, 7", "1, 2, 2, 7+", "1.3.0.7", "1, 3, 0", "9, 9, 9, x", "1, 3, 0, 7 beta 2", "a, b, c, d", " 1, 03, 0, 1_0", ""])
                # the value sits after the key, padded to four bytes from the resource's start - near enough: find the first digit
                start = next((i for i in range(at + len(key), at + len(key) + 12, 2) if 0x30 <= d[i] <= 0x39), None)
                if start is not None:
                    old_len = 0
                    while d[start + old_len:start + old_len + 2] != b"\0\0": old_len += 2
                    patch(d, start, (new.encode("utf-16-le") + b"\0" * old_len)[:old_len])
            if rng.random() < 0.15: del d[rng.randint(0, len(d)):]
        elif kind == "files":
            how = rng.random()
            if how < 0.3 and pbin: del files[pbin]; pbin = None
            elif how < 0.5 and dll: del files[dll]; dll = None
            elif how < 0.7: files["effects.bin"] = bytearray(b"x")
            elif how < 0.85:
                files[rng.choice(["sub/level.ten", "TombEngine.exe", "deep/er/TR1X.exe", "Tomb1Main.exe"])] = bytearray(b"x")
            else: files["Engine/tomb4.exe"] = bytearray(b"MZ")
        elif kind == "cut" and pbin:
            del files[pbin][rng.randint(0, len(files[pbin])):]
        notes.append(kind)
    for name, data in files.items():
        path = os.path.join(target, name)
        os.makedirs(os.path.dirname(path), exist_ok=True)
        open(path, "wb").write(data)
    open(os.path.join(target, "fuzz.txt"), "w").write(spec + "\n" + " ".join(notes) + "\n")
print("made", count, "damaged copies in", out, "from", len(games), "games;", len(sites), "sites,", len(ranges), "nop ranges")
