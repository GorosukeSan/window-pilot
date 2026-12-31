"""End-to-end tests against the tool's own test window. They need a signed-in desktop.

Start them with run_hidden.py to keep the windows off the screen. Real input needs the visible desktop: start
"test_desktop.py RealInput" for that. "test_desktop.py Screen OddWindows" covers copying from the screen. It moves the cursor and takes the focus for a moment, so it is skipped unless
the PC has been idle for three minutes.
"""

import json
import os
import shutil
import signal
import struct
import subprocess
import sys
import time
import unittest
import zlib
from pathlib import Path

from pilot import ENVIRONMENT, EXE, HOME, error, ok, run, start

IS_HIDDEN = bool(os.environ.get("WINDOW_PILOT_TEST_HIDDEN"))
IDLE_SECONDS_FOR_REAL_INPUT = 180


def read_png(path):
    """Returns (width, height, pixel) for the 8-bit RGBA files that the tool writes; pixel(x, y) is (r, g, b)."""
    data = Path(path).read_bytes()
    position, compressed, header = 8, b"", None
    while position < len(data):
        length, kind = struct.unpack_from(">I4s", data, position)
        body = data[position + 8 : position + 8 + length]
        if kind == b"IHDR":
            header = struct.unpack(">IIBBBBB", body)
        elif kind == b"IDAT":
            compressed += body
        position += 12 + length
    width, height, depth, color, *_ = header
    assert (depth, color) == (8, 6), header
    raw, stride = zlib.decompress(compressed), width * 4
    rows, previous = [], bytearray(stride)
    for y in range(height):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1 : (y + 1) * (stride + 1)])
        for i in range(stride):
            left = row[i - 4] if i >= 4 else 0
            up, corner = previous[i], previous[i - 4] if i >= 4 else 0
            if kind == 1:
                row[i] = (row[i] + left) & 255
            elif kind == 2:
                row[i] = (row[i] + up) & 255
            elif kind == 3:
                row[i] = (row[i] + (left + up) // 2) & 255
            elif kind == 4:
                guess = left + up - corner
                nearest = min((abs(guess - left), 0, left), (abs(guess - up), 1, up), (abs(guess - corner), 2, corner))
                row[i] = (row[i] + nearest[2]) & 255
        rows.append(row)
        previous = row
    return width, height, lambda x, y: tuple(rows[y][x * 4 : x * 4 + 3])


class TestWindow:
    count = 0

    def __init__(self, *options):
        TestWindow.count += 1
        self.title = f"Window Pilot Test {TestWindow.count} {time.time_ns()}"
        self.log = HOME / f"events-{TestWindow.count}.jsonl"
        self.process = start("testwindow", "--behind", "--seconds", "120", "--title", self.title, "--log", self.log, *options)
        opened = json.loads(self.process.stdout.readline())
        self.hwnd, self.pid = opened["hwnd"], opened["pid"]
        self.select = ("--hwnd", self.hwnd)
        ok("wait", *self.select, "--for", "stable", "--stable-ms", "200")

    def events(self, *kinds):
        """Waits until the window has handled everything, then returns its events."""
        ok("wait", *self.select, "--for", "responsive")
        time.sleep(0.1)
        events = [json.loads(line) for line in self.log.read_text(encoding="utf-8").splitlines()]
        return [event for event in events if not kinds or event["event"] in kinds]

    def client(self):
        return ok("info", *self.select)["window"]["client"]

    def end(self):
        self.process.kill()
        self.process.wait()
        self.process.stdout.close()


class DesktopTest(unittest.TestCase):
    options = ()

    def setUp(self):
        self.window = TestWindow(*self.options)
        self.addCleanup(self.window.end)
        self.select = self.window.select


class Windows(DesktopTest):
    def test_selection(self):
        for select in (("--pid", self.window.pid), ("--title", self.window.title.upper(), "--exact"), ("--class", "WindowPilotCliTest", "--title", self.window.title[5:])):
            with self.subTest(select=select):
                self.assertEqual(ok("info", *select)["window"]["hwnd"], self.window.hwnd)
        self.assertEqual(ok("list", "--process", "WINDOW-PILOT.exe", "--title", self.window.title)["count"], 1)
        self.assertEqual(ok("list", *self.select, "--title", "something else")["count"], 0)
        self.assertIn("out of range", error("info", *self.select, "--index", "1"))

    def test_opening_does_not_take_the_focus(self):
        self.assertFalse(ok("info", *self.select)["window"]["foreground"])

    def test_move(self):
        moved = ok("move", *self.select, "--x", "150", "--y", "160", "--client-w", "500", "--client-h", "300")["window"]
        self.assertEqual((moved["client"]["w"], moved["client"]["h"]), (500, 300))
        self.assertIn("either as", error("move", *self.select, "--w", "500", "--client-w", "500"))
        self.assertIn("at least one", error("move", *self.select))

    def test_minimize_and_restore_leave_the_focus_alone(self):
        self.assertTrue(ok("minimize", *self.select)["window"]["minimized"])
        for words in (("shot",), ("mouse", "click", "--at", "10,10"), ("move", "--x", "1")):
            self.assertIn("minimized", error(*words, *self.select))
        restored = ok("restore", *self.select)["window"]
        self.assertFalse(restored["minimized"] or restored["foreground"])

    def test_hide_and_show(self):
        ok("hide", *self.select)
        self.assertEqual(ok("list", "--pid", self.window.pid)["count"], 0)
        self.assertGreaterEqual(ok("list", "--pid", self.window.pid, "--include-hidden")["count"], 1)
        ok("wait", *self.select, "--for", "disappear", "--timeout", "0")
        self.assertTrue(ok("show", *self.select)["window"]["visible"])

    @unittest.skipUnless(IS_HIDDEN, "would cover the screen: run_hidden.py")
    def test_maximize_and_topmost(self):
        normal = ok("info", *self.select)["window"]["rect"]
        self.assertTrue(ok("maximize", *self.select)["window"]["maximized"])
        ok("minimize", *self.select)
        self.assertTrue(ok("restore", *self.select)["window"]["maximized"])
        self.assertEqual(ok("restore", *self.select)["window"]["rect"], normal)
        ok("maximize", *self.select)
        moved = ok("move", *self.select, "--x", "120")["window"]["rect"]
        self.assertEqual((moved["w"], moved["h"]), (normal["w"], normal["h"]))
        for state in ("on", "off"):
            ok("topmost", state, *self.select)
            self.assertEqual(ok("info", *self.select)["window"]["topmost"], state == "on")

    def test_close(self):
        self.assertTrue(ok("close", *self.select)["closed"])
        self.assertEqual(self.window.process.wait(10), 0)
        self.assertIn("no window matches", error("info", *self.select))

    def test_kill_needs_force(self):
        self.assertIn("--force", error("kill", *self.select))
        self.assertIsNone(self.window.process.poll())
        self.assertEqual(ok("kill", *self.select, "--force")["pid"], self.window.pid)
        self.assertEqual(self.window.process.wait(10), 1)

    def test_dialogs(self):
        ok("invoke", *self.select, "--name", "Open dialog")
        found = ok("dialogs", *self.select)
        self.assertTrue(found["modal_blocked"])
        (dialog,) = found["dialogs"]
        self.assertEqual((dialog["title"], dialog["kind"]), ("Window Pilot Test Dialog", "owned"))
        self.assertIn("disabled by a dialog", ok("mouse", "move", *self.select, "--at", "5,5")["note"])
        self.assertIn("disabled by a dialog", error("invoke", *self.select, "--name", "Cancel"))
        ok("invoke", "--hwnd", dialog["hwnd"], "--name", "OK", "--exact")
        ok("wait", "--hwnd", dialog["hwnd"], "--for", "disappear", "--timeout", "5")
        self.assertFalse(ok("info", *self.select)["window"]["modal_blocked"])


    def test_the_reported_rectangle_can_be_set_again(self):
        rect = ok("info", *self.select)["window"]["rect"]
        for x in (rect["x"], rect["x"] + 30):
            wanted = {**rect, "x": x}
            moved = ok("move", *self.select, *(word for key in "xywh" for word in ("--" + key, wanted[key])))
            self.assertEqual(moved["window"]["rect"], wanted)

    def test_changes_that_windows_blocks_are_failures(self):
        # A program with fewer rights is blocked here just as this tool is blocked by an administrator window.
        folder = HOME / "low"
        folder.mkdir()
        exe = shutil.copy(EXE, folder)
        for path, label in ((folder, "(OI)(CI)Low"), (exe, "Low")):
            subprocess.run(["icacls", str(path), "/setintegritylevel", label], check=True, capture_output=True)
        environment = {**ENVIRONMENT, "WINDOW_PILOT_HOME": str(folder)}

        def run_low(*words):
            return subprocess.run([exe, *map(str, words)], capture_output=True, env=environment, timeout=60)

        for command in ("minimize", "maximize", "hide", "close", "move --x 9", "key --keys a"):
            with self.subTest(command=command):
                result = run_low(*command.split(), *self.select)
                self.assertEqual(result.returncode, 1, result.stdout)
                self.assertIn("administrator", json.loads(result.stdout)["error"])
        watched = run_low("watch", *self.select, "--include-existing", "--max-events", "1", "--action", "close", "--action-title", "test")
        event = json.loads(watched.stdout.splitlines()[1])
        self.assertIn("administrator", event["error"])
        self.assertNotIn("done", event)


class Elements(DesktopTest):
    def test_text(self):
        texts = ok("text", *self.select)
        self.assertEqual(texts["title"], self.window.title)
        self.assertIn({"class": "Static", "text": "Every click and key is logged."}, texts["controls"])
        self.assertIn({"type": "button", "text": "Cancel"}, texts["uia"])

    def test_tree(self):
        tree = ok("uia", *self.select)
        self.assertEqual(tree["tree"]["name"], self.window.title)
        cancel = next(child for child in tree["tree"]["children"] if child.get("name") == "Cancel")
        self.assertEqual(cancel["rect_client"], {"x": 130, "y": 20, "w": 100, "h": 32})
        self.assertIn("invoke", cancel["patterns"])
        self.assertTrue(ok("uia", *self.select, "--max", "2")["truncated"])

    def test_invoke(self):
        self.assertEqual(ok("invoke", *self.select, "--name", "cancel")["type"], "button")
        self.assertEqual([event["id"] for event in self.window.events("button")], [2])
        self.assertIn("no UI element", error("invoke", *self.select, "--name", "Canc", "--exact"))
        self.assertIn("unknown element type", error("invoke", *self.select, "--name", "OK", "--type", "buton"))


class BackgroundInput(DesktopTest):
    options = ("--log-moves",)

    def test_click_reaches_the_control(self):
        clicked = ok("mouse", "click", *self.select, "--at", "60,36")
        self.assertEqual((clicked["method"], clicked["delivered_class"]), ("post", "Button"))
        self.assertEqual([event["id"] for event in self.window.events("button")], [1])
        ok("mouse", "click", *self.select, "--element", "Cancel")
        self.assertEqual([event["id"] for event in self.window.events("button")], [1, 2])

    def test_points(self):
        client = self.window.client()
        for options, expected in (
            (("--x", "300", "--y", "200"), (300, 200)),
            (("--at", "150,100", "--scale", "0.5"), (300, 200)),
            (("--rel", "0.5,0.5"), ((client["w"] + 1) // 2, (client["h"] + 1) // 2)),
            (("--at", "300,200", "--dx", "5", "--dy", "-5"), (305, 195)),
            ((), (305, 195)),
        ):
            with self.subTest(options=options):
                point = ok("mouse", "click", *self.select, *options)["point"]
                self.assertEqual((point["x"], point["y"]), expected)
                event = self.window.events("ldown")[-1]
                self.assertEqual((event["x"], event["y"]), expected)

    def test_bad_points_send_nothing(self):
        size = self.window.client()
        outside = ("--at", f"{size['w']},10")
        self.assertIn("outside", error("mouse", "click", *self.select, *outside))
        self.assertIn("outside", error("mouse", "drag", *self.select, "--at", "300,200", "--to", "-1,10"))
        self.assertIn("belong together", error("mouse", "click", *self.select, "--x", "10"))
        self.assertIn("only once", error("mouse", "click", *self.select, "--at", "1,1", "--rel", "0,0"))
        self.assertIn("--at expects", error("mouse", "click", *self.select, "--at", "10,10px"))
        self.assertIn("no point", error("mouse", "click", *self.select))
        self.assertIn("needs its end", error("mouse", "drag", *self.select, "--at", "300,200"))
        self.assertEqual(self.window.events(), [])
        ok("mouse", "move", *self.select, *outside, "--force")

    def test_buttons(self):
        for action, expected in (
            ("click", ["ldown", "lup"]),
            ("dclick", ["ldown", "lup", "ldbl", "lup"]),
            ("rclick", ["rdown", "rup"]),
            ("mclick", ["mdown", "mup"]),
            ("down", ["ldown"]),
            ("up", ["lup"]),
        ):
            with self.subTest(action=action):
                before = len(self.window.events())
                ok("mouse", action, *self.select, "--at", "300,200")
                names = [event["event"] for event in self.window.events()[before:]]
                self.assertEqual(names, expected if action == "up" else ["mousemove", *expected])

    def test_drag_stays_with_the_control_it_started_on(self):
        ok("mouse", "drag", *self.select, "--at", "60,36", "--to", "300,200", "--steps", "4", "--step-ms", "1")
        events = self.window.events("ldown", "mousemove", "lup")
        self.assertEqual({event["class"] for event in events}, {"Button"})
        self.assertEqual((events[-1]["event"], events[-1]["x"], events[-1]["y"]), ("lup", 280, 180))
        self.assertEqual([event["held"] for event in events[-5:]], [1, 1, 1, 1, 0])

    def test_scroll_directions(self):
        for options, event, delta in (
            ((), "wheel", -360),
            (("--lines", "-2"), "wheel", 240),
            (("--lines", "1", "--horizontal"), "hwheel", 120),
            (("--delta", "60"), "wheel", 60),
        ):
            with self.subTest(options=options):
                self.assertEqual(ok("mouse", "scroll", *self.select, *options)["delta"], delta)
                self.assertEqual(self.window.events("wheel", "hwheel")[-1], {"event": event, "class": "WindowPilotCliTest", "delta": delta})

    def test_virtual_cursor(self):
        self.assertIsNone(ok("mouse", "where", *self.select)["virtual_cursor"])
        ok("mouse", "move", *self.select, "--at", "11,22")
        self.assertEqual(ok("mouse", "where", *self.select)["virtual_cursor"], {"x": 11, "y": 22})
        ok("mouse", "reset", *self.select)
        self.assertIsNone(ok("mouse", "where", *self.select)["virtual_cursor"])

    def test_virtual_cursor_of_an_earlier_window_is_ignored(self):
        ok("mouse", "move", *self.select, "--at", "11,22")
        (file,) = (path for path in (HOME / "cursors").iterdir() if path.stem.lower() == self.window.hwnd.lower())
        x, y, pid, started = file.read_text().split()
        file.write_text(f"{x} {y} {pid} {int(started) - 1}\n")
        self.assertIn("no point", error("mouse", "click", *self.select))

    def test_typing(self):
        text = 'Hello "\u65e5\u672c\u8a9e" \U0001f600 end'
        lost = ok("type", *self.select, "--text", "lost")
        self.assertFalse(lost["focused"])
        self.assertIn("no control has the keyboard focus", lost["note"])
        self.assertEqual(self.window.events("edit"), [])
        ok("mouse", "click", *self.select, "--at", "400,36")
        typed = ok("type", *self.select, "--text", text)
        self.assertEqual((typed["method"], typed["focused"]), ("post", True))
        self.assertNotIn("note", typed)
        self.assertEqual(self.window.events("edit")[-1]["text"], text)

    def test_typing_into_a_given_control(self):
        edit = next(child for child in ok("children", *self.select)["children"] if child["class"] == "Edit")
        self.assertEqual(ok("type", "--hwnd", edit["hwnd"], "--text", "direct")["delivered_to"], edit["hwnd"])
        self.assertEqual(self.window.events("edit")[-1]["text"], "direct")

    def test_password_fields_are_not_read(self):
        fields = [child for child in ok("children", *self.select)["children"] if child["class"] == "Edit"]
        for field, text in zip(fields, ("visible words", "hidden words")):
            ok("type", "--hwnd", field["hwnd"], "--text", text)
        for command in ("text", "uia", "children"):
            with self.subTest(command=command):
                output = run(command, *self.select).text
                self.assertNotIn("hidden words", output)
                if command != "children":
                    self.assertIn("visible words", output)

    def test_text_files(self):
        file = HOME / "text.txt"
        file.write_bytes(b"\xef\xbb\xbfa\r\nb\n")
        self.assertEqual(ok("type", *self.select, "--text-file", file)["chars"], 4)
        self.assertEqual([event["code"] for event in self.window.events("char")], [ord("a"), 13, ord("b"), 13])

    def test_keys(self):
        ok("key", *self.select, "--keys", "f5 down", "--repeat", "2")
        self.assertEqual([event["key"] for event in self.window.events("keydown")], [0x74, 0x28] * 2)
        ok("mouse", "click", *self.select, "--at", "400,36")
        self.assertIn("--send", ok("key", *self.select, "--keys", "ctrl+s")["note"])
        ok("key", *self.select, "--keys", "alt+x")
        self.assertEqual([event["key"] for event in self.window.events("syskeydown")], [0x12, 0x58])


class Pictures(DesktopTest):
    def test_shot_covers_the_client_area(self):
        client = self.window.client()
        shot = ok("shot", *self.select, "--out", HOME / "new folder" / "plain.png")
        self.assertEqual(shot["method"], "printwindow")
        self.assertEqual((shot["scale"], shot["origin_client"]), (1, {"x": 0, "y": 0}))
        width, height, _ = read_png(shot["path"])
        self.assertEqual((width, height), (client["w"], client["h"]))

    def test_marks_land_where_clicks_land(self):
        ok("mouse", "click", *self.select, "--at", "400,250")
        _, _, pixel = read_png(ok("shot", *self.select, "--no-cursor")["path"])
        self.assertEqual(pixel(400, 250), (230, 30, 30))
        options = ("--crop", "350,200,100,100", "--zoom", "2", "--mark", "400,250", "--no-cursor")
        shot = ok("shot", *self.select, *options)
        self.assertEqual((shot["scale"], shot["origin_client"], shot["image"]), (2, {"x": 350, "y": 200}, {"w": 200, "h": 200}))
        _, _, pixel = read_png(shot["path"])
        self.assertEqual(pixel(100, 100), (230, 30, 30))
        self.assertEqual(pixel(108, 100), (0, 255, 255))

    def test_grid_and_cursor(self):
        ok("mouse", "move", *self.select, "--at", "250,250")
        _, _, pixel = read_png(ok("shot", *self.select, "--grid", "100")["path"])
        self.assertIn((255, 0, 255), {pixel(200, y) for y in range(200, 220)})
        self.assertEqual(pixel(258, 250), (255, 64, 64))

    def test_max_and_frame(self):
        self.assertEqual(ok("shot", *self.select, "--max", "300")["image"]["w"], 300)
        framed = ok("shot", *self.select, "--frame")
        self.assertLess(framed["origin_client"]["y"], 0)

    def test_popups(self):
        ok("invoke", *self.select, "--name", "Open menu")
        menu = ok("list", "--pid", self.window.pid, "--class", "WindowPilotCliTestMenu")["windows"][0]
        self.assertGreaterEqual(ok("shot", *self.select)["popups_not_included"], 1)
        shot = ok("shot", *self.select, "--popups")
        layer = next(layer for layer in shot["layers"] if layer["hwnd"] == menu["hwnd"])
        self.assertGreater(shot["source_size"]["w"], self.window.client()["w"])
        area = layer["rect_client"]
        cropped = ok("shot", *self.select, "--popups", "--crop", "{x},{y},{w},{h}".format(**area))
        _, _, pixel = read_png(cropped["path"])
        self.assertEqual(pixel(30, 25), (0, 90, 200))
        ok("key", "--hwnd", layer["hwnd"], "--keys", "escape")
        ok("wait", "--hwnd", layer["hwnd"], "--for", "disappear", "--timeout", "5")

    def test_crop_outside(self):
        self.assertIn("outside", error("shot", *self.select, "--crop", "5000,5000,10,10"))


class Waiting(DesktopTest):
    def test_appear_and_disappear(self):
        waiting = start("wait", "--pid", self.window.pid, "--class", "WindowPilotCliTestDialog", "--for", "appear", "--timeout", "20")
        ok("invoke", *self.select, "--name", "Open dialog")
        self.assertEqual(waiting.wait(20), 0)
        waiting.communicate()
        self.assertEqual(ok("wait", *self.select, "--for", "appear", "--timeout", "0")["window"]["hwnd"], self.window.hwnd)
        waiting = start("wait", "--pid", self.window.pid, "--for", "disappear", "--timeout", "20")
        ok("close", *self.select)
        self.assertEqual(waiting.wait(20), 0)
        waiting.communicate()

    def test_change(self):
        self.assertEqual(run("wait", *self.select, "--for", "change", "--timeout", "1").code, 2)
        waiting = start("wait", *self.select, "--for", "change", "--timeout", "20")
        time.sleep(1)
        ok("mouse", "click", *self.select, "--at", "400,250")
        self.assertEqual(waiting.wait(25), 0)
        waiting.communicate()

    def test_stable(self):
        self.assertGreaterEqual(ok("wait", *self.select, "--for", "stable", "--stable-ms", "500")["seconds"], 0.5)

    def test_closing_is_not_a_timeout(self):
        waiting = start("wait", *self.select, "--for", "change", "--interval-ms", "10", "--timeout", "20")
        time.sleep(0.5)
        self.window.end()
        output, _ = waiting.communicate(timeout=25)
        self.assertEqual(waiting.returncode, 1)
        self.assertIn("closed while waiting", json.loads(output)["error"])


class OddWindows(unittest.TestCase):
    def open(self, mode):
        process = subprocess.Popen([sys.executable, str(Path(__file__).with_name("odd_window.py")), mode], stdout=subprocess.PIPE, text=True)
        self.addCleanup(lambda: (process.kill(), process.communicate()))
        return process, ("--hwnd", process.stdout.readline().strip())

    def test_enlarged_window(self):
        process, select = self.open("unaware")
        ok("wait", *select, "--for", "stable", "--stable-ms", "200")
        shot = ok("shot", *select, "--max", "0")
        client = ok("info", *select)["window"]["client"]
        width, height, pixel = read_png(shot["path"])
        self.assertEqual((width, height), (client["w"], client["h"]))
        red = [(x, y) for y in range(height) for x in range(width) if pixel(x, y) == (255, 0, 0)]
        self.assertTrue(red)
        center = tuple((low + high) // 2 for low, high in zip(map(min, zip(*red)), map(max, zip(*red))))
        ok("mouse", "click", *select, "--at", "{},{}".format(*center))
        x, y = map(int, process.stdout.readline().split())
        self.assertLessEqual(abs(x - 220) + abs(y - 120), 2)

    def test_hanging_window(self):
        _, select = self.open("hang")
        time.sleep(1)
        ok("key", *select, "--keys", "a")  # any message sends it to sleep
        time.sleep(0.5)
        for command in ("shot", "text", "uia", "invoke --name x", "minimize"):
            with self.subTest(command=command):
                started = time.monotonic()
                self.assertIn("not responding", error(*command.split(), *select))
                self.assertLess(time.monotonic() - started, 5)
        for what in ("stable", "change", "responsive"):
            with self.subTest(what=what):
                started = time.monotonic()
                self.assertEqual(run("wait", *select, "--for", what, "--timeout", "1").code, 2)
                self.assertLess(time.monotonic() - started, 5)
        lines = run("watch", *select, "--include-existing", "--duration", "1", "--shots", HOME / "hanging").lines
        self.assertEqual([line["event"] for line in lines], ["start", "window", "end"])
        self.assertIn("not responding", lines[1]["error"])

    def test_watch_answers_a_window_that_hangs_at_first(self):
        watching = start("watch", "--title", "Odd window", "--interval-ms", "50", "--duration", "9", "--action", "close", "--action-title", "odd")
        self.addCleanup(lambda: (watching.kill(), watching.wait(), watching.stdout.close()))
        self.assertEqual(json.loads(watching.stdout.readline())["event"], "start")
        paused, (_, paused_handle) = self.open("pause")
        time.sleep(0.6)
        opened = time.monotonic()
        plain, (_, plain_handle) = self.open("plain")
        first = json.loads(watching.stdout.readline())
        self.assertLess(time.monotonic() - opened, 3)  # not held up by the other window
        second, end = map(json.loads, watching.communicate(timeout=30)[0].splitlines())
        for event, handle, closed in ((first, plain_handle, True), (second, paused_handle, False)):
            self.assertEqual(int(event["window"]["hwnd"], 16), int(handle, 16))
            self.assertEqual((event["done"], event["closed"]), ("close", closed))
            self.assertIn("text", event)
            self.assertNotIn("error", event)
        self.assertEqual((end["reason"], end["events"]), ("duration", 2))
        for process in (plain, paused):  # asked once, although the second one is still open
            process.kill()
            self.assertEqual(process.stdout.read().split(), ["close"])

    def test_watch_acts_although_the_picture_fails(self):
        blocker = HOME / "not a folder"
        blocker.write_text("")
        self.open("plain")
        lines = run("watch", "--title", "Odd window", "--include-existing", "--max-events", "1", "--duration", "20",
                    "--shots", blocker / "shots", "--action", "close", "--action-title", "odd").lines  # fmt: skip
        self.assertIn("shot: ", lines[1]["error"])
        self.assertIn("text", lines[1])
        self.assertTrue(lines[1]["closed"])

    def test_watch_reports_a_hidden_window_once(self):
        _, select = self.open("plain")
        ok("hide", *select)
        lines = run("watch", *select, "--include-existing", "--interval-ms", "50", "--duration", "2").lines
        self.assertEqual([line["event"] for line in lines], ["start", "window", "end"])

    @unittest.skipUnless(IS_HIDDEN, "needs a desktop that cannot be copied")
    def test_black_picture_is_pointed_out(self):
        _, select = self.open("black")
        ok("wait", *select, "--for", "responsive")
        for options in ((), ("--frame",)):
            with self.subTest(options=options):
                self.assertIn("could not be read from the screen", ok("shot", *select, *options)["note"])

    @unittest.skipIf(IS_HIDDEN, "a desktop that is not shown has no screen to copy from")
    def test_black_content_is_copied_from_the_screen(self):
        _, select = self.open("black")
        time.sleep(0.5)
        for options in ((), ("--frame",)):
            with self.subTest(options=options):
                self.assertEqual(ok("shot", *select, *options)["method"], "screen")


@unittest.skipIf(IS_HIDDEN, "a desktop that is not shown has no screen to copy from")
class Screen(unittest.TestCase):
    def test_area(self):
        self.assertEqual(ok("screen", "--max", "64")["area"], "virtual_desktop")
        self.assertEqual(ok("screen", "--max", "64", "--monitor", "0")["area"], "monitor 0")


class Watching(DesktopTest):
    def watch(self, *options):
        watching = start("watch", "--pid", self.window.pid, "--interval-ms", "50", "--duration", "20", *options)
        self.addCleanup(lambda: (watching.kill(), watching.wait(), watching.stdout.close()))
        self.assertEqual(json.loads(watching.stdout.readline())["event"], "start")
        return watching

    def finish(self, watching):
        output, _ = watching.communicate(timeout=30)
        self.assertEqual(watching.returncode, 0)
        event, end = map(json.loads, output.splitlines())
        self.assertEqual((event["event"], end["event"], end["reason"]), ("window", "end", "max-events"))
        return event

    def test_answers_a_dialog(self):
        for action, result in (("close", {"closed": True}), ("invoke:ok", {"invoked": True}), ("key:escape", {})):
            with self.subTest(action=action):
                watching = self.watch("--max-events", "1", "--shots", HOME / "watch shots", "--action", action, "--action-title", "test dialog")
                ok("invoke", *self.select, "--name", "Open dialog")
                event = self.finish(watching)
                self.assertEqual(event["done"], action)
                self.assertLessEqual(result.items(), event.items())
                self.assertIn({"class": "Static", "text": "Save the changes?"}, event["text"]["controls"])
                self.assertGreater(read_png(event["shot"])[0], 200)
                ok("wait", "--hwnd", event["window"]["hwnd"], "--for", "disappear", "--timeout", "5")

    def test_ends_when_nobody_reads_the_output(self):
        for options, code in (((), 1), (("--log", HOME / "kept.jsonl"), None)):
            with self.subTest(options=options):
                watching = self.watch(*options)
                watching.stdout.close()
                try:
                    self.assertEqual(watching.wait(2), code)
                except subprocess.TimeoutExpired:
                    self.assertIsNone(code)
                    watching.kill()
                    watching.wait()

    def test_leaves_other_titles_alone(self):
        watching = self.watch("--max-events", "1", "--action", "close", "--action-title", "another dialog")
        ok("invoke", *self.select, "--name", "Open dialog")
        event = self.finish(watching)
        self.assertNotIn("done", event)
        self.assertTrue(ok("info", "--hwnd", event["window"]["hwnd"])["window"]["visible"])

    def test_only_a_full_name_is_invoked(self):
        watching = self.watch("--max-events", "1", "--action", "invoke:O", "--action-title", "test dialog")
        ok("invoke", *self.select, "--name", "Open dialog")
        self.assertFalse(self.finish(watching)["invoked"])


class System(DesktopTest):
    def test_status(self):
        status = ok("status", *self.select)
        self.assertEqual([window["hwnd"] for window in status["windows"]], [self.window.hwnd])
        self.assertIn("idle_seconds", status)


@unittest.skipUnless(os.environ.get("WINDOW_PILOT_TEST_CLIPBOARD"), "would replace the user's clipboard: run_hidden.py --clipboard")
class Clipboard(unittest.TestCase):
    def test_set_and_get(self):
        for text in ("plain", 'a "quoted"\r\n\u65e5\u672c\u8a9e \U0001f600', ""):
            with self.subTest(text=text):
                self.assertEqual(ok("clip", "set", "--text=" + text)["length"], len(text.encode("utf-16-le")) // 2)
                self.assertEqual(ok("clip", "get")["text"], text)
        ok("clip", "set", "--text", "12345")
        cut = ok("clip", "get", "--max", "2")
        self.assertEqual((cut["text"], cut["length"], cut["truncated"]), ("12", 5, True))
        self.assertIn("needs --text", error("clip", "set"))


class RealInput(DesktopTest):
    options = ("--x", "200", "--y", "200")

    @classmethod
    def setUpClass(cls):
        # Asked only once: the input of the first test would count as a user for the second one.
        status = ok("status")
        if status["session"]["input_desktop"] is None or not status["foreground"]:
            raise unittest.SkipTest("this desktop is not the one that receives input")
        if status["idle_seconds"] < IDLE_SECONDS_FOR_REAL_INPUT or status["session"]["locked"]:
            raise unittest.SkipTest("somebody is using this PC, or it is locked")
        cls.previous, cls.cursor = status["foreground"]["hwnd"], status["cursor"]
        cls.addClassCleanup(lambda: run("activate", "--hwnd", cls.previous))

    def test_click_type_and_restore(self):
        clicked = ok("mouse", "click", *self.select, "--at", "400,36", "--send")
        self.assertTrue(clicked["foreground"] and clicked["cursor_restored"])
        self.assertEqual(ok("status")["cursor"], self.cursor)
        ok("type", *self.select, "--text", "real \u65e5\u672c", "--send")
        self.assertEqual(self.window.events("edit")[-1]["text"], "real \u65e5\u672c")
        ok("key", *self.select, "--keys", "home shift+end delete", "--send")
        self.assertEqual(self.window.events("edit")[-1]["text"], "")

    def test_a_child_control_needs_the_focus(self):
        first, second = (child["hwnd"] for child in ok("children", *self.select)["children"] if child["class"] == "Edit")
        ok("mouse", "click", "--hwnd", first, "--rel", "0.5,0.5", "--send")
        ok("type", "--hwnd", first, "--text", "first", "--send")
        for words in (("type", "--text", "second"), ("key", "--keys", "a")):
            self.assertIn("does not have the keyboard focus", error(*words, "--hwnd", second, "--send"))
        self.assertEqual(self.window.events("edit")[-1]["text"], "first")

    def test_stopping_releases_the_button(self):
        dragging = start("mouse", "drag", *self.select, "--at", "300,200", "--to", "400,300", "--steps", "200", "--step-ms", "20", "--send",
                         creationflags=subprocess.CREATE_NEW_PROCESS_GROUP)  # fmt: skip
        time.sleep(1)
        self.assertEqual([event["event"] for event in self.window.events("ldown", "lup")], ["ldown"])
        dragging.send_signal(signal.CTRL_BREAK_EVENT)
        self.assertNotEqual(dragging.wait(5), 0)
        dragging.communicate()
        self.assertEqual([event["event"] for event in self.window.events("ldown", "lup")], ["ldown", "lup"])
        self.assertEqual(ok("status")["cursor"], self.cursor)

    def test_covered_point_is_refused(self):
        ok("activate", *self.select)
        cover = TestWindow("--x", "200", "--y", "200")
        self.addCleanup(cover.end)
        ok("activate", *cover.select)
        self.assertIn("covered", error("mouse", "click", *self.select, "--at", "300,200", "--send", "--no-activate"))
        self.assertEqual(self.window.events("ldown"), [])
        self.assertEqual(ok("status")["cursor"], self.cursor)


if __name__ == "__main__":
    unittest.main()
