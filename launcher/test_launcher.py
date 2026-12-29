#!/usr/bin/env python3
"""Tests for the launcher's file handling, against a pretend GitHub on this
computer:  python launcher/test_launcher.py"""
import hashlib
import http.server
import json
import os
import shutil
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import zipfile

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import snakeskin_launcher as L

KEYS = "k = move_north\nw = wield\n"


def make_zip(path, number, keys=KEYS, extra=None, exe=b"game"):
    files = {L.EXE: exe, "data/keybindings.txt": keys.encode(), "data/items.dat": b"items %d" % number,
             "README.md": b"readme"}
    files.update(extra or {})
    items = sorted({n.split("/")[0] for n in files} | {"build.json"})
    info = {"version": "Snakeskin 0.1", "number": number, "commit": "abc%d" % number,
            "date": "2026-12-27T20:00:00+02:00", "items": items,
            "files": {L.KEYS: hashlib.sha256(keys.encode()).hexdigest()}}
    with zipfile.ZipFile(path, "w") as z:
        for n, b in files.items():
            z.writestr("Snakeskin/" + n, b)
        z.writestr("Snakeskin/build.json", json.dumps(info))


class Hub(http.server.BaseHTTPRequestHandler):
    pages = {}

    def do_GET(self):
        code, body, claim = self.pages.get(self.path.split("?")[0], (404, b"", None))
        self.send_response(code)
        self.send_header("Content-Length", str(claim or len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *a):
        pass


class Case(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.mkdtemp(prefix="launcher test ")
        self.addCleanup(shutil.rmtree, self.temp, True)
        self.game = L.Game(os.path.join(self.temp, "my game"))

    def zip(self, number, **kw):
        path = os.path.join(self.temp, "%d.zip" % number)
        make_zip(path, number, **kw)
        return path

    def write(self, name, text):
        path = self.game.path(*name.split("/"))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "w") as f:
            f.write(text)

    def read(self, name):
        with open(self.game.path(*name.split("/"))) as f:
            return f.read()

    def snapshot(self):
        ret = {}
        for base, _, files in os.walk(self.game.dir):
            if L.STATE not in base:
                for f in files:
                    with open(os.path.join(base, f), "rb") as h:
                        ret[os.path.relpath(os.path.join(base, f), self.game.dir)] = h.read()
        return ret


class Versions(Case):
    def test_install_update_and_back(self):
        g = self.game
        g.install(self.zip(1, extra={"old/thing.txt": b"x"}))
        self.assertTrue(g.installed())
        self.assertIsNone(g.previous())
        self.write("save/saves/A.sav", "my game")
        self.write("window.cfg", "size")
        self.write("notes.txt", "mine")
        first = self.snapshot()
        g.install(self.zip(2))
        self.assertEqual(g.info()["number"], 2)
        self.assertEqual(g.previous()["number"], 1)
        self.assertFalse(os.path.exists(g.path("old")))         # dropped from the game
        self.assertEqual((self.read("save/saves/A.sav"), self.read("window.cfg"),
                          self.read("notes.txt")), ("my game", "size", "mine"))
        g.restore_previous()
        self.assertEqual(self.snapshot(), first)
        self.assertEqual(g.previous()["number"], 2)
        g.restore_previous()
        self.assertEqual(g.info()["number"], 2)

    def test_changed_keys_are_kept(self):
        g = self.game
        g.install(self.zip(1))
        self.write("data/keybindings.txt", "8 = move_north\nw = wield\n")
        new = KEYS + "Y = yell\nw = whistle\n"
        g.install(self.zip(2, keys=new))
        self.assertEqual(self.read("data/keybindings.txt"), "Y = yell\n8 = move_north\nw = wield\n")
        g.install(self.zip(3, keys=new))                        # and stay kept
        self.assertIn("8 = move_north", self.read("data/keybindings.txt"))

    def test_untouched_keys_are_updated(self):
        self.game.install(self.zip(1))
        self.game.install(self.zip(2, keys="j = move_north\n"))
        self.assertEqual(self.read("data/keybindings.txt"), "j = move_north\n")

    def refused(self, path, words):
        before = self.snapshot()
        with self.assertRaises(L.Problem) as e:
            self.game.install(path)
        self.assertIn(words, str(e.exception))
        self.assertEqual(self.snapshot(), before)

    def test_bad_downloads_change_nothing(self):
        self.game.install(self.zip(1))
        bad = os.path.join(self.temp, "bad.zip")
        with open(bad, "w") as f:
            f.write("nonsense")
        self.refused(bad, "damaged")
        with zipfile.ZipFile(bad, "w") as z:
            z.writestr("hello.txt", "hi")
        self.refused(bad, "no game")
        with zipfile.ZipFile(bad, "w") as z:
            z.writestr("../../out.txt", "hi")
        self.refused(bad, "bad path")
        self.refused(self.zip(2, extra={"save/x": b"x"}), "overwrite your saves")

    def test_failure_halfway_changes_nothing(self):
        self.game.install(self.zip(1))
        real, calls = os.rename, []

        def rename(a, b):
            calls.append(a)
            if len(calls) == 6:
                raise OSError("disk trouble")
            real(a, b)
        path = self.zip(2)
        os.rename = rename
        try:
            self.refused(path, "nothing was changed")
        finally:
            os.rename = real
        self.assertGreater(len(calls), 6)

    def test_other_folders_are_left_alone(self):
        self.write("holiday.jpg", "x")
        self.refused(self.zip(1), "other things")
        self.write("src/main.cpp", "x")
        self.refused(self.zip(1), "source code")

    def test_missing_exe_can_be_repaired(self):
        self.game.install(self.zip(1))
        os.remove(self.game.path(L.EXE))
        self.game.install(self.zip(1))
        self.assertTrue(self.game.installed())

    def test_not_while_running(self):
        tool = r"C:\Windows\System32\PING.EXE" if L.WINDOWS else shutil.which("sleep")
        with open(os.path.realpath(tool), "rb") as f:
            self.game.install(self.zip(1, exe=f.read()))
        self.assertFalse(self.game.running())
        args = ["-n", "30", "127.0.0.1"] if L.WINDOWS else ["30"]
        p = subprocess.Popen([self.game.path(L.EXE)] + args, stdout=subprocess.DEVNULL)
        try:
            time.sleep(0.5)
            self.assertTrue(self.game.running())
            self.refused(self.zip(2), "is running")
        finally:
            p.kill()
            p.wait()


class Saves(Case):
    def test_backup_and_restore(self):
        g = self.game
        self.assertIsNone(g.back_up())
        self.write("save/saves/A.sav", "one")
        os.makedirs(g.path("save", "worlds"))
        self.assertEqual(g.saves(), (1, 3))
        name = g.back_up()
        self.write("save/saves/A.sav", "two")
        self.write("save/saves/B.sav", "new")
        g.restore_backup(name)
        self.assertEqual(self.read("save/saves/A.sav"), "one")
        self.assertFalse(os.path.exists(g.path("save", "saves", "B.sav")))
        self.assertTrue(os.path.isdir(g.path("save", "worlds")))
        safety = [b[0] for b in g.backups() if "before restoring" in b[0]]
        g.restore_backup(safety[0])
        self.assertEqual(self.read("save/saves/B.sav"), "new")

    def test_only_automatic_backups_are_dropped(self):
        self.write("save/saves/A.sav", "one")
        mine = self.game.back_up()
        os.utime(self.game.path("backups", mine), (1, 1))
        for n in range(6):
            name = self.game.back_up("before build %d" % n, 3)
            os.utime(self.game.path("backups", name), (100 + n, 100 + n))
        names = [b[0] for b in self.game.backups()]
        self.assertIn(mine, names)
        self.assertEqual(len(names), 4)
        self.assertIn("before build 5", names[0])

    def test_bad_backup_changes_nothing(self):
        self.write("save/saves/A.sav", "one")
        self.write("backups/bad.zip", "nonsense")
        with self.assertRaises(L.Problem):
            self.game.restore_backup("bad.zip")
        self.assertEqual(self.read("save/saves/A.sav"), "one")


class Downloads(Case):
    def setUp(self):
        super().setUp()
        self.hub = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Hub)
        threading.Thread(target=self.hub.serve_forever, daemon=True).start()
        self.addCleanup(self.hub.server_close)
        self.addCleanup(self.hub.shutdown)
        L.API = "http://127.0.0.1:%d" % self.hub.server_port
        self.body = b"z" * 300000

    def publish(self, body=None, claim=None, digest=None):
        body = self.body if body is None else body
        digest = digest or "sha256:" + hashlib.sha256(self.body).hexdigest()
        asset = {"name": L.ASSET, "browser_download_url": L.API + "/file", "digest": digest,
                 "size": len(self.body)}
        Hub.pages = {"/file": (200, body, claim), "/releases": (200, json.dumps([
            {"tag_name": "build-9", "assets": [asset], "body": "- nine", "published_at": "2026-12-27T10:00:00Z"},
            {"tag_name": "build-10", "assets": [asset], "body": "- ten", "published_at": "2026-12-27T18:00:00Z"},
            {"tag_name": "build-11", "assets": []}, {"tag_name": "v1", "assets": [asset]},
            {"tag_name": "build-12", "draft": True, "assets": [asset]}]).encode(), None)}

    def get(self, cancelled=lambda: False):
        path = os.path.join(self.temp, "dl")
        seen = []
        L.download(L.list_builds()[0], path, lambda d, t: seen.append(d), cancelled)
        return path, seen

    def test_list_and_download(self):
        self.publish()
        self.assertEqual([b["number"] for b in L.list_builds()], [10, 9])
        path, seen = self.get()
        self.assertEqual(os.path.getsize(path), 300000)
        self.assertEqual(seen[-1], 300000)

    def test_trouble(self):
        self.publish(digest="sha256:" + "0" * 64)
        self.assertRaisesRegex(L.Problem, "damaged", self.get)
        self.publish(body=self.body[:1000], claim=300000)
        self.assertRaisesRegex(L.Problem, "cut off", self.get)
        self.publish()
        self.assertRaises(L.Cancelled, self.get, lambda: True)
        Hub.pages = {"/releases": (403, b"", None)}
        self.assertRaisesRegex(L.Problem, "in an hour", L.list_builds)
        Hub.pages = {"/releases": (200, b"<html>", None)}
        self.assertRaisesRegex(L.Problem, "no sense", L.list_builds)
        L.API = "http://127.0.0.1:1"
        self.assertRaisesRegex(L.Problem, "online", L.list_builds)


if __name__ == "__main__":
    unittest.main()
