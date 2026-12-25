#!/usr/bin/env python3
# extractor_reference.py <out dir> <root>... [--python <python with pefile>] [--variants <game folder>] [--timeout <s>] [--syntax0]
#
# The Python tomb4_feature_extractor's answer - the manifest (or none), the exit status, the last line of standard error -
# for every .exe in every folder under the roots (TombEngine's TEN_levels left out; FURR exes once per syntax file), as the
# game manager calls it (--user_dir ... --out ...: the folders are only read). `swift test` compares the Swift generator with
# it byte for byte:   T4P_EXTRACTOR_REFERENCE=<out dir> swift test --filter ExtractorReferenceTests
# --variants adds runs on one folder with odd names, dates, exe names and user directories.
# The default Python is manager/build/extractor-venv (python -m venv; pip install pefile), else the one running this.
import os, sys, json, subprocess, hashlib
here = os.path.dirname(os.path.abspath(__file__))
extractor = os.path.normpath(os.path.join(here, "..", "..", "resources", "tomb4_feature_extractor", "tomb4_feature_extractor.py"))
args = sys.argv[1:]
def option(name):
    if name in args:
        i = args.index(name); value = args[i + 1]; del args[i:i + 2]; return value
    return None
py = option("--python") or next((p for p in [os.path.join(here, "..", "build", "extractor-venv", "bin", "python")] if os.path.exists(p)), sys.executable)
variants_folder = option("--variants")
timeout = float(option("--timeout") or 60)          # a run the Python never ends (it can loop on damaged FURR data)
all_syntaxes = "--syntax0" not in args             # --syntax0: FURR exes with the automatic choice only
if not all_syntaxes: args.remove("--syntax0")
out, roots = args[0], args[1:]
os.makedirs(out, exist_ok=True)
work = os.path.join(out, "_work"); os.makedirs(work, exist_ok=True)
NAME, AUTHORS, DATE, USER = 'Test "N\u00e4me" \\ one', "A. Author, B", "2020-03-04", "dir_x"
cases = []

def run(folder, exe, syntax, name=NAME, authors=AUTHORS, date=DATE, user=USER, tag=""):
    ident = hashlib.md5("|".join([folder, str(exe), str(syntax), name, authors, date, str(user), tag]).encode()).hexdigest()[:12]
    target = os.path.join(out, ident + ".json")
    if os.path.exists(target): os.remove(target)
    command = [py, extractor, "--path", folder, "--name", name, "--authors", authors, "--date", date,
               "--furr_syntax", str(syntax), "--out", target]
    if exe is not None: command += ["--exe_file", exe]
    if user is not None: command += ["--user_dir", user]
    try:
        p = subprocess.run(command, cwd=work, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=timeout)
        status, err = p.returncode, [l.strip() for l in p.stderr.decode("utf-8", "replace").split("\n") if l.strip()]
    except subprocess.TimeoutExpired:
        status, err = -9, ["timeout"]
    exe_path = os.path.join(folder, exe) if exe else ""
    cases.append({"id": ident, "folder": folder, "exe": exe, "syntax": syntax, "name": name, "authors": authors, "date": date,
                  "user": user, "size": os.path.getsize(exe_path) if exe and os.path.isfile(exe_path) else 0, "status": status,
                  "error": err[-1] if err else "", "made": status == 0 and os.path.exists(target)})
    if status != 0 and os.path.exists(target): os.remove(target)
    print(ident, status, syntax, folder[-46:], exe, (err[-1][:80] if err else ""), flush=True)

for root in roots:
    for d, dirs, files in os.walk(root):
        dirs.sort()
        if "/TEN_levels" in d: continue
        for f in sorted(files):
            if not f.lower().endswith(".exe"): continue
            extended = os.path.getsize(os.path.join(d, f)) == 1314816
            for syntax in ((0, 1, 2, 3) if extended and all_syntaxes else (0,)):
                run(d, f, syntax)

if variants_folder:
    v = variants_folder
    for date in ["", "4/3/2020", "04-03-2020", "12/25/2020", "31/02/2020", "29/02/2020", "29/02/2021", " 4/3/2020", "2020-3-4",
                 "0999-01-02", "1/1/20201", "yesterday", "0000-01-01", "4.3.2020", "2020/03/04"]:
        run(v, "tomb4.exe", 0, date=date, tag="date")
    for name in ["", "tab\there", "line\nbreak", "\u00dcml\u00e4ut \u00e9\u00e8 \u2013 dash", "emoji \U0001F3DB end", "quote ' \" back\\slash /", "\x7f del \x01 ctl"]:
        run(v, "tomb4.exe", 0, name=name, authors=name, tag="name")
    for exe in ["tomb4", "TOMB4.EXE", "missing.exe", "", None, "tomb4.exe.exe"]:
        run(v, exe, 0, tag="exe")
    run(v, "tomb4.exe", 0, user="", tag="user")
    run(os.path.join(v, "no such folder"), "tomb4.exe", 0, tag="folder")

json.dump(cases, open(os.path.join(out, "cases.json"), "w"), indent=1)
print(len(cases), "cases;", sum(1 for c in cases if c["made"]), "manifests;", sum(1 for c in cases if c["status"] == -9), "timeouts")
