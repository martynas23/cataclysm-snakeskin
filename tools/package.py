#!/usr/bin/env python3
"""Pack a built game for the launcher, then unpack it and play a few turns.

  python tools/package.py <windows|linux> <exe> <build number> <out folder>

Used by .github/workflows/build.yml.  The zip holds one folder, Snakeskin/, with
the game and build.json (which build this is; launcher/snakeskin_launcher.py
reads it).
"""
import hashlib
import json
import os
import re
import subprocess
import sys
import tempfile
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FOLDERS = ["data", "gfx", "cuss"]
FILES = ["README.md", "LICENSE"]


def git(*args):
    return subprocess.check_output(("git",) + args, cwd=ROOT).decode().strip()


def main():
    platform, exe, number, out = sys.argv[1:5]
    exe_name = "snakeskin.exe" if platform == "windows" else "snakeskin"
    keys = os.path.join(ROOT, "data", "keybindings.txt")
    with open(keys, "rb") as f:
        keys_sum = hashlib.sha256(f.read()).hexdigest()
    with open(os.path.join(ROOT, "src", "main.cpp"), encoding="latin-1") as f:
        version = re.search(r'VERSION = "([^"]*)"', f.read()).group(1)
    info = {"version": version, "number": int(number), "commit": git("rev-parse", "--short", "HEAD"),
            "date": git("log", "-1", "--format=%cI"), "platform": platform,
            "items": sorted(FOLDERS + FILES + [exe_name, "build.json"]),
            "files": {"data/keybindings.txt": keys_sum}}
    os.makedirs(out, exist_ok=True)
    path = os.path.join(out, "snakeskin-%s.zip" % platform)
    tracked = [n for n in git("ls-files", "-z", *(FOLDERS + FILES)).split("\0") if n]
    with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for name in tracked:
            z.write(os.path.join(ROOT, name), "Snakeskin/" + name)
        z.writestr("Snakeskin/build.json", json.dumps(info, indent=1))
        entry = zipfile.ZipInfo("Snakeskin/" + exe_name)
        entry.external_attr = 0o100755 << 16           # may be run, once unzipped on Linux
        entry.create_system = 3
        entry.compress_type = zipfile.ZIP_DEFLATED
        with open(exe, "rb") as f:
            z.writestr(entry, f.read())
    print("%s: %.1f MB, %d files" % (path, os.path.getsize(path) / 1048576.0, len(tracked) + 2))
    play(path, exe_name)


def play(path, exe_name):
    """What was packed has to start, make a world and take turns (no window)."""
    with tempfile.TemporaryDirectory() as temp:
        with zipfile.ZipFile(path) as z:
            z.extractall(temp)
        game = os.path.join(temp, "Snakeskin")
        exe = os.path.join(game, exe_name)
        os.chmod(exe, 0o755)
        env = dict(os.environ, SDL_VIDEODRIVER="dummy")
        code = subprocess.run([exe, "--test", "--new", "--seed", "5", "--keys",
                               "{esc}{esc}{esc}.....{turn:end}{shot:end}", "--out", "out"],
                              cwd=game, env=env, timeout=300).returncode
        log = os.path.join(game, "out", "log.txt")
        text = open(log, encoding="latin-1").read() if os.path.exists(log) else ""
        shot = os.path.exists(os.path.join(game, "out", "end.png"))
        if code or "end: turn" not in text or "DEBUGMSG" in text or not shot:
            sys.exit("The packed game didn't run: exit %s\n%s" % (code, text[-3000:]))
        print("It runs:", re.search(r"end: turn.*", text).group(0))


if __name__ == "__main__":
    main()
