#!/usr/bin/env python3
"""Snakeskin launcher (Windows and Linux).

Downloads the builds that .github/workflows/build.yml puts on the GitHub
releases page, installs and updates them, keeps the version before, backs up
saves and starts the game.  Only the Python standard library.

  python launcher/snakeskin_launcher.py            run it from source
  ... --check                                      open the window and close it (build test)

SNAKESKIN_API and SNAKESKIN_LAUNCHER_CONFIG point it at another server or
settings folder (tests).
"""
import datetime
import hashlib
import json
import os
import queue
import shutil
import ssl
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.request
import webbrowser
import zipfile

REPO = "martynas23/cataclysm-snakeskin"
PAGE = "https://github.com/" + REPO
API = os.environ.get("SNAKESKIN_API", "https://api.github.com/repos/" + REPO)
WINDOWS = sys.platform == "win32"
PLATFORM = "windows" if WINDOWS else "linux"
EXE = "snakeskin.exe" if WINDOWS else "snakeskin"
ASSET = "snakeskin-%s.zip" % PLATFORM
STATE = ".launcher"                       # in the game's folder: downloads, the version before
YOURS = {"save", "backups", "crashlogs", "window.cfg", "tiles.cache", STATE}    # no build may touch these
KEYS = "data/keybindings.txt"


class Problem(Exception):
    """Something to tell the player, in words."""


class Cancelled(Exception):
    pass


# ---------------------------------------------------------------- odds and ends

def ago(when):
    """An aware datetime, or seconds since 1970, as '3 days ago'."""
    if isinstance(when, datetime.datetime):
        when = when.timestamp()
    s = max(0, time.time() - when)
    for size, name in ((86400 * 365, "year"), (86400 * 30, "month"), (86400, "day"),
                       (3600, "hour"), (60, "minute")):
        if s >= size:
            n = int(s // size)
            return "%d %s%s ago" % (n, name, "" if n == 1 else "s")
    return "just now"


def when(text):
    try:
        return datetime.datetime.fromisoformat(text.replace("Z", "+00:00"))
    except (AttributeError, ValueError):
        return None


def size_text(n):
    for unit in ("bytes", "KB", "MB"):
        if n < 1024:
            return "%d %s" % (n, unit) if unit == "bytes" else "%.1f %s" % (n, unit)
        n /= 1024.0
    return "%.1f GB" % n


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for part in iter(lambda: f.read(1 << 20), b""):
            h.update(part)
    return h.hexdigest()


def read_json(path, default):
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return default


def patiently(fn, *args):
    """Virus scanners hold on to new files for a moment on Windows."""
    for tries in range(8):
        try:
            return fn(*args)
        except PermissionError:
            if tries == 7:
                raise
            time.sleep(0.25)


def remove_tree(path):
    if os.path.isdir(path) and not os.path.islink(path):
        patiently(shutil.rmtree, path)
    elif os.path.lexists(path):
        patiently(os.remove, path)


def unpack(zip_path, to):
    """Unpack, refusing anything that would land outside the folder."""
    root = os.path.realpath(to)
    with zipfile.ZipFile(zip_path) as z:
        for info in z.infolist():
            target = os.path.realpath(os.path.join(root, info.filename))
            if target != root and not target.startswith(root + os.sep):
                raise Problem("That file has a bad path in it: %s" % info.filename)
        z.extractall(root)


# ---------------------------------------------------------------- GitHub

def ssl_context():
    ctx = ssl.create_default_context()
    if not WINDOWS and not ctx.get_ca_certs():      # packed on another distribution
        for path in ("/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt",
                     "/etc/ssl/ca-bundle.pem", "/etc/ssl/cert.pem"):
            if os.path.exists(path):
                ctx.load_verify_locations(path)
                break
    return ctx


def fetch(url):
    req = urllib.request.Request(url, headers={"User-Agent": "SnakeskinLauncher"})
    try:
        return urllib.request.urlopen(req, timeout=30, context=ssl_context())
    except urllib.error.HTTPError as e:
        if e.code in (403, 429):
            raise Problem("GitHub is refusing more requests for now. Try again in an hour.")
        raise Problem("GitHub answered with error %d." % e.code)
    except (OSError, ValueError):
        raise Problem("Couldn't reach GitHub. Are you online?")


def list_builds():
    """The published builds for this system, newest first."""
    with fetch(API + "/releases?per_page=30") as r:
        try:
            releases = json.loads(r.read().decode("utf-8"))
        except (OSError, ValueError):
            raise Problem("GitHub's answer made no sense. Try again.")
    ret = []
    for rel in releases:
        if rel.get("draft") or not rel.get("tag_name", "").startswith("build-"):
            continue
        try:
            number = int(rel["tag_name"][len("build-"):])
        except ValueError:
            continue
        for a in rel.get("assets", []):
            if a.get("name") == ASSET:
                ret.append({"number": number, "date": rel.get("published_at"),
                            "notes": (rel.get("body") or "").strip(),
                            "url": a["browser_download_url"], "size": a.get("size", 0),
                            "digest": a.get("digest") or ""})
    ret.sort(key=lambda b: -b["number"])
    return ret


def download(build, path, progress, cancelled):
    done = 0
    try:
        with fetch(build["url"]) as r, open(path, "wb") as out:
            while True:
                part = r.read(1 << 16)
                if not part:
                    break
                if cancelled():
                    raise Cancelled()
                out.write(part)
                done += len(part)
                progress(done, build["size"])
    except OSError:
        raise Problem("The download was cut off. Nothing was changed.")
    if build["size"] and done != build["size"]:
        raise Problem("The download was cut off. Nothing was changed.")
    if build["digest"].startswith("sha256:") and sha256(path) != build["digest"][7:]:
        raise Problem("The download arrived damaged. Nothing was changed. Try again.")


# ---------------------------------------------------------------- the game's folder

class Game:
    def __init__(self, folder):
        self.dir = os.path.abspath(folder)

    def path(self, *parts):
        return os.path.join(self.dir, *parts)

    def installed(self):
        return os.path.isfile(self.path(EXE)) and os.path.isdir(self.path("data"))

    def ours(self):
        """A folder the game was in, even if a file or two has gone missing since."""
        return (self.installed() or bool(self.items()) or
                any(os.path.isdir(self.path(STATE, d)) for d in ("previous", "replaced")))

    def items(self):
        return set(read_json(self.path("build.json"), {}).get("items", [])) - YOURS

    def is_source(self):
        return os.path.exists(self.path(".git")) or os.path.exists(self.path("src", "main.cpp"))

    def info(self):
        return read_json(self.path("build.json"), {}) if self.installed() else {}

    def previous(self):
        old = self.path(STATE, "previous")
        if not os.path.isfile(os.path.join(old, EXE)):
            return None
        return read_json(os.path.join(old, "build.json"), {})

    def running(self):
        exe = self.path(EXE)
        if not os.path.exists(exe):
            return False
        if WINDOWS:                                  # a running exe can't be written to
            try:
                with open(exe, "r+b"):
                    return False
            except PermissionError:
                return True
            except OSError:
                return False
        for pid in os.listdir("/proc") if os.path.isdir("/proc") else []:
            if pid.isdigit():
                try:
                    if os.path.samefile("/proc/%s/exe" % pid, exe):
                        return True
                except OSError:
                    pass
        return False

    def check_free(self):
        if self.running():
            raise Problem("Snakeskin is running. Save and close it first.")

    # -- saves

    def saves(self):
        """(saved games, bytes)"""
        total = 0
        for base, _, files in os.walk(self.path("save")):
            for f in files:
                try:
                    total += os.path.getsize(os.path.join(base, f))
                except OSError:
                    pass
        try:
            games = len([f for f in os.listdir(self.path("save", "saves")) if f.endswith(".sav")])
        except OSError:
            games = 0
        return games, total

    def backups(self):
        try:
            names = [n for n in os.listdir(self.path("backups")) if n.endswith(".zip")]
        except OSError:
            return []
        ret = [(n, os.path.getmtime(self.path("backups", n)), os.path.getsize(self.path("backups", n)))
               for n in names]
        return sorted(ret, key=lambda b: -b[1])

    def back_up(self, why="backup", keep=0):
        """Pack the saves into backups/.  None if there are none to pack."""
        if not self.saves()[1]:
            return None
        os.makedirs(self.path("backups"), exist_ok=True)
        stem = time.strftime("%Y-%m-%d %H.%M.%S ") + why
        name = stem + ".zip"
        n = 2
        while os.path.exists(self.path("backups", name)):
            name = "%s %d.zip" % (stem, n)
            n += 1
        part = self.path("backups", name + ".part")
        with zipfile.ZipFile(part, "w", zipfile.ZIP_DEFLATED) as z:
            for base, dirs, files in os.walk(self.path("save")):
                rel = os.path.relpath(base, self.dir)
                z.write(base, rel)
                for f in files:
                    z.write(os.path.join(base, f), os.path.join(rel, f))
        patiently(os.replace, part, self.path("backups", name))
        if keep:                                     # only ever drops the automatic ones
            auto = [b[0] for b in self.backups() if b[0][20:].startswith("before ")]
            for old in auto[keep:]:
                os.remove(self.path("backups", old))
        return name

    def restore_backup(self, name):
        self.check_free()
        temp, old = self.path(STATE, "restore"), self.path(STATE, "save-before")
        remove_tree(temp)
        remove_tree(old)
        os.makedirs(temp)
        try:
            unpack(self.path("backups", name), temp)
        except zipfile.BadZipFile:
            raise Problem("That backup is damaged. Your saves weren't touched.")
        if not os.path.isdir(os.path.join(temp, "save")):
            raise Problem("There are no saves in that backup. Your saves weren't touched.")
        self.back_up("before restoring", 5)
        if os.path.exists(self.path("save")):
            patiently(os.rename, self.path("save"), old)
        try:
            patiently(os.rename, os.path.join(temp, "save"), self.path("save"))
        except OSError:
            if os.path.exists(old):
                patiently(os.rename, old, self.path("save"))
            raise
        remove_tree(old)
        remove_tree(temp)

    # -- versions

    def install(self, zip_path):
        """Put a downloaded build in place; what was there becomes 'previous'."""
        if self.is_source():
            raise Problem("This folder holds the game's source code. Choose another folder to "
                          "install the game in.")
        if not self.ours() and os.path.isdir(self.dir) and set(os.listdir(self.dir)) - YOURS:
            raise Problem("That folder has other things in it. Choose an empty one.")
        self.check_free()
        new = self.path(STATE, "new")
        remove_tree(new)
        os.makedirs(new)
        try:
            unpack(zip_path, new)
        except zipfile.BadZipFile:
            raise Problem("The download arrived damaged. Nothing was changed. Try again.")
        root = os.path.join(new, "Snakeskin")
        if not os.path.isfile(os.path.join(root, EXE)) or not os.path.isdir(os.path.join(root, "data")):
            raise Problem("There's no game in that download. Nothing was changed.")
        if not WINDOWS:
            os.chmod(os.path.join(root, EXE), 0o755)
        self.keep_keys(root)
        self.swap(root)
        remove_tree(new)

    def keep_keys(self, root):
        """Keys the player changed stay changed; actions new to the game are added."""
        mine, theirs = self.path(*KEYS.split("/")), os.path.join(root, *KEYS.split("/"))
        packed = self.info().get("files", {}).get(KEYS)
        if not packed or not os.path.exists(mine) or not os.path.exists(theirs) or sha256(mine) == packed:
            return
        with open(mine, encoding="latin-1") as f:
            text = f.read()
        with open(theirs, encoding="latin-1") as f:
            offered = f.read().splitlines()

        def split(line):
            keys, eq, action = line.rpartition("=")
            return (keys.strip(), action.strip()) if eq and keys.strip() else (None, None)
        bound = [split(l) for l in text.splitlines()]
        actions, used = {a for _, a in bound}, {k for k, _ in bound}
        add = [l for l in offered if split(l)[1] and split(l)[1] not in actions and split(l)[0] not in used]
        with open(theirs, "w", encoding="latin-1") as f:
            f.write("".join(l + "\n" for l in add) + text)

    def swap(self, source):
        """Move a version in and the current one out, or change nothing at all."""
        coming = os.listdir(source)
        if YOURS & set(coming):
            raise Problem("That build would overwrite your saves. Nothing was changed.")
        out = self.path(STATE, "replaced")
        remove_tree(out)
        os.makedirs(out)
        going = set(coming) | self.items()
        gone, placed = [], []
        try:
            for name in sorted(going):
                if os.path.basename(name) == name and os.path.lexists(self.path(name)):
                    patiently(os.rename, self.path(name), os.path.join(out, name))
                    gone.append(name)
            for name in coming:
                patiently(os.rename, os.path.join(source, name), self.path(name))
                placed.append(name)
        except OSError as e:
            for name in placed:
                patiently(os.rename, self.path(name), os.path.join(source, name))
            for name in gone:
                patiently(os.rename, os.path.join(out, name), self.path(name))
            raise Problem("Couldn't replace the game's files, so nothing was changed.\n\n%s" % e)
        if gone:
            remove_tree(self.path(STATE, "previous"))
            patiently(os.rename, out, self.path(STATE, "previous"))

    def restore_previous(self):
        if self.is_source():
            raise Problem("This folder holds the game's source code.")
        if self.previous() is None:
            raise Problem("There's no earlier version to go back to.")
        self.check_free()
        source = self.path(STATE, "going-back")
        remove_tree(source)
        patiently(os.rename, self.path(STATE, "previous"), source)
        try:
            self.swap(source)
        except Problem:
            patiently(os.rename, source, self.path(STATE, "previous"))
            raise
        remove_tree(source)

    # -- playing

    def missing_libraries(self):
        """Linux: what the game needs that this system hasn't got, as a command."""
        if WINDOWS:
            return None
        try:
            text = subprocess.run(["ldd", self.path(EXE)], stdout=subprocess.PIPE,
                                  stderr=subprocess.STDOUT, env=clean_env()).stdout.decode()
        except OSError:
            return None
        if "not found" not in text:
            return None
        for tool, command in (("apt-get", "sudo apt-get install libsdl2-2.0-0 libsdl2-image-2.0-0"),
                              ("dnf", "sudo dnf install SDL2 SDL2_image"),
                              ("pacman", "sudo pacman -S sdl2 sdl2_image"),
                              ("zypper", "sudo zypper install libSDL2-2_0-0 libSDL2_image-2_0-0")):
            if shutil.which(tool):
                return command
        return "(install SDL2 and SDL2_image)"

    def start(self):
        return subprocess.Popen([self.path(EXE)], cwd=self.dir, env=clean_env(),
                                stdin=subprocess.DEVNULL, start_new_session=not WINDOWS)

    def newest_crash(self, since):
        try:
            logs = [self.path("crashlogs", n) for n in os.listdir(self.path("crashlogs"))]
        except OSError:
            return None
        logs = [p for p in logs if os.path.getmtime(p) >= since]
        return max(logs, key=os.path.getmtime) if logs else None


def clean_env():
    """The packed launcher's own libraries mustn't reach the programs it starts."""
    env = dict(os.environ)
    if getattr(sys, "frozen", False) and not WINDOWS:
        old = env.pop("LD_LIBRARY_PATH_ORIG", None)
        env.pop("LD_LIBRARY_PATH", None)
        if old:
            env["LD_LIBRARY_PATH"] = old
    return env


def open_folder(path):
    if WINDOWS:
        os.startfile(path)
    else:
        subprocess.Popen(["xdg-open", path], env=clean_env())


# ---------------------------------------------------------------- settings

class Settings:
    DEFAULTS = {"folder": "", "folders": [], "check": True, "backup": True, "keep": 5,
                "stay_open": True}

    def __init__(self):
        base = os.environ.get("SNAKESKIN_LAUNCHER_CONFIG")
        if not base:
            root = os.environ.get("APPDATA") if WINDOWS else os.environ.get("XDG_CONFIG_HOME")
            base = os.path.join(root or os.path.expanduser("~/.config"), "SnakeskinLauncher")
        self.file = os.path.join(base, "settings.json")
        saved = read_json(self.file, {})
        self.values = dict(self.DEFAULTS)
        if isinstance(saved, dict):
            self.values.update({k: v for k, v in saved.items()
                                if k in self.DEFAULTS and type(v) is type(self.DEFAULTS[k])})
        if not self.values["folder"]:
            self.values["folder"] = self.first_folder()

    @staticmethod
    def first_folder():
        here = os.path.dirname(os.path.abspath(sys.executable if getattr(sys, "frozen", False)
                                               else __file__))
        for folder in (here, os.path.dirname(here)):
            if Game(folder).installed():
                return folder
        return os.path.join(os.path.expanduser("~"), "Games", "Snakeskin")

    def save(self):
        try:
            os.makedirs(os.path.dirname(self.file), exist_ok=True)
            with open(self.file + ".part", "w", encoding="utf-8") as f:
                json.dump(self.values, f, indent=1)
            os.replace(self.file + ".part", self.file)
        except OSError:
            pass                                     # not worth stopping for


# ---------------------------------------------------------------- the window

def run_window(check=False):
    import tkinter as tk
    from tkinter import filedialog, font, messagebox, ttk

    if WINDOWS:
        import ctypes
        try:
            ctypes.windll.shcore.SetProcessDpiAwareness(1)
        except (AttributeError, OSError):
            pass

    class Launcher(tk.Tk):
        def __init__(self):
            super().__init__(className="Snakeskin")
            self.title("Snakeskin Launcher")
            self.settings = Settings()
            self.game = Game(self.settings.values["folder"])
            self.builds = []
            self.busy = False
            self.cancel = False
            self.playing = None
            self.inbox = queue.Queue()
            self.icon()
            if not WINDOWS:
                ttk.Style(self).theme_use("clam")
                self.configure(background=ttk.Style(self).lookup("TFrame", "background"))
            big = font.nametofont("TkDefaultFont").copy()
            big.configure(size=15)
            self.big = big
            ttk.Style(self).configure("Big.TButton", font=big, padding=4)
            self.menu()
            self.status = tk.StringVar()
            ttk.Label(self, textvariable=self.status, relief="sunken", anchor="w",
                      padding=(6, 3)).pack(side="bottom", fill="x")
            tabs = ttk.Notebook(self)
            tabs.pack(fill="both", expand=True, padx=8, pady=8)
            for title, make in (("Main", self.main_tab), ("Backups", self.backups_tab),
                                ("Settings", self.settings_tab)):
                frame = ttk.Frame(tabs, padding=10)
                tabs.add(frame, text=title)
                make(frame)
            self.protocol("WM_DELETE_WINDOW", self.close)
            self.show()
            self.update_idletasks()
            self.minsize(self.winfo_reqwidth(), self.winfo_reqheight())
            self.after(100, self.read_inbox)
            self.after(1000, self.watch_game)
            if check:
                self.after(1500, self.destroy)
            elif self.settings.values["check"]:
                self.refresh()
            else:
                self.say("Ready")

        def icon(self):
            here = getattr(sys, "_MEIPASS", None) or os.path.join(
                os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "gfx", "icon")
            try:
                self.image = tk.PhotoImage(file=os.path.join(here, "snakeskin.png"))
                self.iconphoto(True, self.image)
            except tk.TclError:
                pass

        def menu(self):
            bar = tk.Menu(self)
            m = tk.Menu(bar, tearoff=False)
            m.add_command(label="Open game folder", command=lambda: self.open(""))
            m.add_command(label="Open crash logs", command=lambda: self.open("crashlogs"))
            m.add_separator()
            m.add_command(label="Exit", command=self.close)
            bar.add_cascade(label="File", menu=m)
            m = tk.Menu(bar, tearoff=False)
            m.add_command(label="Game page on GitHub", command=lambda: webbrowser.open(PAGE))
            m.add_command(label="Report a problem",
                          command=lambda: webbrowser.open(PAGE + "/issues"))
            bar.add_cascade(label="Help", menu=m)
            self.configure(menu=bar)

        # -- tabs

        def main_tab(self, tab):
            box = ttk.LabelFrame(tab, text="Game", padding=10)
            box.pack(fill="x")
            box.columnconfigure(1, weight=1)
            self.folder, self.version, self.build, self.saves = (tk.StringVar() for _ in range(4))
            ttk.Label(box, text="Directory:").grid(row=0, column=0, sticky="e", padx=(0, 6), pady=3)
            self.folder_box = ttk.Combobox(box, textvariable=self.folder, state="readonly", width=48)
            self.folder_box.grid(row=0, column=1, sticky="ew")
            self.folder_box.bind("<<ComboboxSelected>>", lambda e: self.choose(self.folder.get()))
            self.browse_button = ttk.Button(box, text="...", width=3, command=self.browse)
            self.browse_button.grid(row=0, column=2, padx=(6, 0))
            for i, (name, var) in enumerate((("Version:", self.version), ("Build:", self.build),
                                             ("Saves:", self.saves))):
                ttk.Label(box, text=name).grid(row=i + 1, column=0, sticky="e", padx=(0, 6), pady=3)
                ttk.Entry(box, textvariable=var, state="readonly").grid(row=i + 1, column=1, sticky="ew")
            self.launch_button = ttk.Button(box, text="Launch game", style="Big.TButton",
                                            command=self.launch)
            self.launch_button.grid(row=4, column=0, columnspan=3, sticky="ew", pady=(10, 4))
            self.back_button = ttk.Button(box, text="Restore previous version", command=self.go_back)
            self.back_button.grid(row=5, column=0, columnspan=3, sticky="ew")

            box = ttk.LabelFrame(tab, text="Update/Installation", padding=10)
            box.pack(fill="both", expand=True, pady=(10, 0))
            box.columnconfigure(1, weight=1)
            box.rowconfigure(1, weight=1)
            ttk.Label(box, text="Available builds:").grid(row=0, column=0, sticky="e", padx=(0, 6))
            self.pick = ttk.Combobox(box, state="readonly")
            self.pick.grid(row=0, column=1, sticky="ew")
            self.pick.bind("<<ComboboxSelected>>", lambda e: self.show_build())
            self.refresh_button = ttk.Button(box, text="Refresh", command=self.refresh)
            self.refresh_button.grid(row=0, column=2, padx=(6, 0))
            ttk.Label(box, text="What's new:").grid(row=1, column=0, sticky="ne", padx=(0, 6), pady=8)
            holder = ttk.Frame(box)
            holder.grid(row=1, column=1, columnspan=2, sticky="nsew", pady=8)
            self.notes = tk.Text(holder, height=7, width=40, wrap="word", state="disabled",
                                 relief="solid", borderwidth=1, padx=6, pady=4,
                                 font=font.nametofont("TkDefaultFont"))
            bar = ttk.Scrollbar(holder, command=self.notes.yview)
            self.notes.configure(yscrollcommand=bar.set)
            bar.pack(side="right", fill="y")
            self.notes.pack(fill="both", expand=True)
            self.progress = ttk.Progressbar(box)
            self.progress.grid(row=2, column=0, columnspan=3, sticky="ew", pady=(0, 8))
            self.update_button = ttk.Button(box, text="Update game", style="Big.TButton",
                                            command=self.update_game)
            self.update_button.grid(row=3, column=0, columnspan=3, sticky="ew")

        def backups_tab(self, tab):
            self.list = ttk.Treeview(tab, columns=("when", "size"), height=10, selectmode="browse")
            for col, title, width in (("#0", "Backup", 270), ("when", "Made", 110), ("size", "Size", 80)):
                self.list.heading(col, text=title, anchor="w")
                self.list.column(col, width=width, anchor="w")
            self.list.pack(fill="both", expand=True)
            self.list.bind("<<TreeviewSelect>>", lambda e: self.buttons())
            row = ttk.Frame(tab)
            row.pack(fill="x", pady=(8, 0))
            self.backup_button = ttk.Button(row, text="Back up saves now", command=self.back_up)
            self.backup_button.pack(side="left")
            self.delete_button = ttk.Button(row, text="Delete", command=self.delete_backup)
            self.delete_button.pack(side="right")
            self.restore_button = ttk.Button(row, text="Restore", command=self.restore_backup)
            self.restore_button.pack(side="right", padx=6)

        def settings_tab(self, tab):
            def option(key, text):
                var = tk.BooleanVar(value=self.settings.values[key])

                def changed():
                    self.settings.values[key] = var.get()
                    self.settings.save()
                b = ttk.Checkbutton(tab, text=text, variable=var, command=changed)
                b.var = var
                b.pack(anchor="w", pady=4)
            option("check", "Check for new builds when the launcher starts")
            option("stay_open", "Keep the launcher open while playing")
            option("backup", "Back up saves before changing version")
            row = ttk.Frame(tab)
            row.pack(anchor="w", pady=4)
            ttk.Label(row, text="Automatic backups to keep:").pack(side="left", padx=(0, 6))
            keep = tk.StringVar(value=str(self.settings.values["keep"]))

            def changed(*_):
                if keep.get().isdigit() and 1 <= int(keep.get()) <= 50:
                    self.settings.values["keep"] = int(keep.get())
                    self.settings.save()
            keep.trace_add("write", changed)
            ttk.Spinbox(row, from_=1, to=50, width=4, textvariable=keep).pack(side="left")
            self.keep = keep

        # -- showing how things stand

        def say(self, text):
            self.status.set(text)

        def show(self):
            g, info = self.game, self.game.info()
            self.folder.set(g.dir)
            self.folder_box["values"] = [g.dir] + [f for f in self.settings.values["folders"] if f != g.dir]
            if not g.installed():
                self.version.set("Not installed")
                self.build.set("")
            elif info.get("number"):
                self.version.set("%s (%s)" % (info.get("version", "Snakeskin"), info.get("commit", "?")))
                date = when(info.get("date"))
                self.build.set("%s%s" % (info["number"], " (%s)" % ago(date) if date else ""))
            else:
                self.version.set("Built from source" if g.is_source() else "Unknown")
                self.build.set("Your own, made %s" % ago(os.path.getmtime(g.path(EXE))))
            games, size = g.saves()
            self.saves.set("%d saved game%s (%s)" % (games, "" if games == 1 else "s", size_text(size))
                           if size else "None yet")
            chosen = self.list.selection()
            self.list.delete(*self.list.get_children())
            for name, made, size in g.backups():
                self.list.insert("", "end", iid=name, text=name[:-4], values=(ago(made), size_text(size)))
            if chosen and self.list.exists(chosen[0]):
                self.list.selection_set(chosen[0])
            self.buttons()

        def buttons(self):
            def on(button, yes):
                button.state(["!disabled" if yes else "disabled"])
            g, free = self.game, not self.busy
            on(self.launch_button, free and g.installed() and self.playing is None)
            on(self.back_button, free and not g.is_source() and g.previous() is not None)
            on(self.refresh_button, free)
            on(self.browse_button, free)
            self.folder_box.configure(state="readonly" if free else "disabled")
            self.pick.configure(state="readonly" if free and self.builds else "disabled")
            chosen = bool(self.list.selection())
            on(self.backup_button, free and g.saves()[1] > 0)
            on(self.restore_button, free and chosen)
            on(self.delete_button, free and chosen)
            b, have = self.selected(), g.info().get("number", 0)
            if self.busy == "download":
                self.update_button.configure(text="Cancel")
                on(self.update_button, not self.cancel)
                return
            text = "Install game" if not g.installed() else "Update game"
            if b and have and b["number"] < have:
                text = "Install older build"
            elif b and have and b["number"] == have:
                text = "Reinstall this build"
            self.update_button.configure(text=text)
            on(self.update_button, free and b is not None and not g.is_source())

        def selected(self):
            i = self.pick.current()
            return self.builds[i] if 0 <= i < len(self.builds) else None

        def show_build(self):
            b = self.selected()
            self.notes.configure(state="normal")
            self.notes.delete("1.0", "end")
            self.notes.insert("1.0", b["notes"] if b else "")
            self.notes.configure(state="disabled")
            self.buttons()

        def stand(self):
            """The status line when nothing's going on."""
            have = self.game.info().get("number", 0)
            if self.game.is_source():
                self.say("This is the source code folder - choose another to install builds")
            elif not self.builds:
                self.say("No builds have been published for %s yet" % PLATFORM.capitalize())
            elif not self.game.installed():
                self.say("Ready to install")
            elif have >= self.builds[0]["number"]:
                self.say("Ready - Your game is up to date")
            else:
                self.say("Build %d is available" % self.builds[0]["number"])

        # -- work that takes a while goes in a thread; its answers come back here

        def work(self, job, done, kind="work"):
            self.busy, self.cancel = kind, False
            self.buttons()

            def run():
                try:
                    result = job()
                    self.inbox.put(lambda: self.finish(done, result))
                except Cancelled:
                    self.inbox.put(lambda: self.finish(lambda r: self.say("Cancelled"), None))
                except Problem as e:
                    text = str(e)
                    self.inbox.put(lambda: self.failed(text, kind))
                except Exception as e:               # disk full, folder not writable...
                    text = "That didn't work.\n\n%s" % e
                    self.inbox.put(lambda: self.failed(text, kind))
            threading.Thread(target=run, daemon=True).start()

        def finish(self, done, result):
            self.busy = False
            self.progress.configure(value=0)
            self.show()
            done(result)

        def failed(self, text, kind):
            self.busy = False
            self.progress.configure(value=0)
            self.show()
            self.say(text.split("\n")[0])
            if kind != "refresh":                    # being offline is no reason for a pop-up
                messagebox.showerror("Snakeskin", text, parent=self)

        def read_inbox(self):
            try:
                while True:
                    self.inbox.get_nowait()()
            except queue.Empty:
                pass
            self.after(100, self.read_inbox)

        # -- what the buttons do

        def refresh(self):
            self.say("Looking for builds...")

            def done(builds):
                self.builds = builds
                self.pick["values"] = ["%d (%s)%s" % (b["number"], ago(when(b["date"])) if when(b["date"])
                                                      else "?", " - latest" if i == 0 else "")
                                       for i, b in enumerate(builds)]
                if builds:
                    self.pick.current(0)
                else:
                    self.pick.set("")
                self.show_build()
                self.stand()
            self.work(list_builds, done, "refresh")

        def choose(self, folder):
            v = self.settings.values
            v["folders"] = ([folder] + [f for f in v["folders"] if f != folder])[:8]
            v["folder"] = folder
            self.settings.save()
            self.game = Game(folder)
            self.folder_box.selection_clear()
            self.show()
            self.stand()

        def browse(self):
            start = self.game.dir
            while start and not os.path.isdir(start) and os.path.dirname(start) != start:
                start = os.path.dirname(start)
            folder = filedialog.askdirectory(parent=self, title="Where is the game, or where should it go?",
                                             initialdir=start, mustexist=False)
            if not folder:
                return
            folder = os.path.abspath(folder)
            g = Game(folder)
            if os.path.isdir(folder) and not g.ours() and not g.is_source() and set(os.listdir(folder)) - YOURS:
                folder = os.path.join(folder, "Snakeskin")     # not loose among other things
            self.choose(folder)

        def update_game(self):
            if self.busy == "download":
                self.cancel = True
                self.say("Cancelling...")
                self.buttons()
                return
            b, g, v = self.selected(), self.game, dict(self.settings.values)
            have = g.info().get("number", 0)
            if b["number"] < have and not messagebox.askokcancel(
                    "Snakeskin", "Install the older build %d? Games saved with a newer build may "
                    "not load in it." % b["number"], parent=self):
                return

            def progress(done, total):
                self.inbox.put(lambda: (self.progress.configure(maximum=max(total, 1), value=done),
                                        self.say("Downloading build %d: %s of %s" % (
                                            b["number"], size_text(done), size_text(total)))
                                        if not self.cancel else None))
            last = [0.0]

            def seldom(done, total):
                if time.time() - last[0] > 0.1 or done == total:
                    last[0] = time.time()
                    progress(done, total)

            def job():
                g.check_free()
                os.makedirs(g.path(STATE), exist_ok=True)
                path = g.path(STATE, "download.zip")
                try:
                    download(b, path, seldom, lambda: self.cancel)
                    self.inbox.put(lambda: self.installing(b))
                    if v["backup"]:
                        g.back_up("before build %d" % b["number"], v["keep"])
                    g.install(path)
                finally:
                    remove_tree(path)
                return g.missing_libraries()

            def done(missing):
                self.say("Build %d is installed" % b["number"])
                if missing:
                    self.need(missing)
            self.say("Downloading build %d..." % b["number"])
            self.work(job, done, "download")

        def installing(self, b):
            self.busy = "work"
            self.say("Installing build %d..." % b["number"])
            self.buttons()

        def need(self, command):
            self.clipboard_clear()
            self.clipboard_append(command)
            messagebox.showinfo("Snakeskin", "The game needs the SDL2 libraries. Install them from a "
                                "terminal with:\n\n%s\n\nThe command has been copied." % command, parent=self)

        def go_back(self):
            g, v = self.game, dict(self.settings.values)
            number = g.previous().get("number")
            name = "build %d" % number if number else "the version you had before"
            if not messagebox.askokcancel("Snakeskin", "Go back to %s? Games saved with a newer build "
                                          "may not load in it.\n\nYou can come forward again with the "
                                          "same button." % name, parent=self):
                return

            def job():
                g.check_free()
                if v["backup"]:
                    g.back_up("before going back", v["keep"])
                g.restore_previous()
            self.work(job, lambda r: self.say("You're back on %s" % name))

        def launch(self):
            if self.game.running():
                messagebox.showinfo("Snakeskin", "Snakeskin is already running.", parent=self)
                return
            missing = self.game.missing_libraries()
            if missing:
                self.need(missing)
                return
            try:
                self.playing = (self.game.start(), time.time(), self.game)
            except OSError as e:
                messagebox.showerror("Snakeskin", "The game didn't start.\n\n%s" % e, parent=self)
                return
            if not self.settings.values["stay_open"]:
                self.destroy()
                return
            self.say("Playing")
            self.buttons()

        def watch_game(self):
            if self.playing and self.playing[0].poll() is not None:
                _, began, game = self.playing
                self.playing = None
                if not self.busy:
                    self.show()
                    self.stand()
                    log = game.newest_crash(began)
                    if log:
                        self.say("A crash log was saved: %s" % os.path.basename(log))
            self.after(1000, self.watch_game)

        def back_up(self):
            g = self.game
            self.say("Backing up...")
            self.work(g.back_up, lambda name: self.say("Saves backed up"))

        def restore_backup(self):
            g, name = self.game, self.list.selection()[0]
            if messagebox.askokcancel("Snakeskin", "Replace your saves with this backup?\n\n%s\n\nYour "
                                      "saves as they are now are backed up first." % name[:-4], parent=self):
                self.work(lambda: g.restore_backup(name), lambda r: self.say("Backup restored"))

        def delete_backup(self):
            name = self.list.selection()[0]
            if messagebox.askokcancel("Snakeskin", "Delete this backup for good?\n\n%s" % name[:-4],
                                      icon="warning", parent=self):
                try:
                    os.remove(self.game.path("backups", name))
                except OSError as e:
                    messagebox.showerror("Snakeskin", str(e), parent=self)
                self.show()

        def open(self, what):
            path = self.game.path(what) if what else self.game.dir
            if os.path.isdir(path):
                open_folder(path)
            else:
                self.say("No crash logs - good" if what else "The game isn't installed yet")

        def close(self):
            if self.busy == "work":                  # files are being swapped
                self.say("Just a moment...")
                self.after(300, self.close)
                return
            self.destroy()

    return Launcher()


def main():
    run_window("--check" in sys.argv).mainloop()


if __name__ == "__main__":
    main()
