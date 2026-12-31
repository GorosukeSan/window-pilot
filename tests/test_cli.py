"""Command line and JSON tests. They open no window and send no input."""

import re
import unittest

from pilot import HOME, ROOT, error, run

VERSION = (ROOT / "VERSION").read_text(encoding="utf-8").strip()
NO_WINDOW = ("--title", "no window has this title 7f3a", "--exact")


def command_names():
    names = re.findall(r"^  ([a-z]+) {2,}", run("help").text, re.MULTILINE)
    assert len(names) > 20
    return names


class Help(unittest.TestCase):
    def test_overview_is_shown_in_every_spelling(self):
        overview = run()
        self.assertEqual(overview.code, 0)
        self.assertIn("window-pilot " + VERSION, overview.text)
        for spelling in ("help", "--help"):
            self.assertEqual(run(spelling).text, overview.text)

    def test_every_command_has_help_and_declares_each_option_once(self):
        for name in command_names():
            with self.subTest(command=name):
                result = run("help", name)
                self.assertEqual(result.code, 0)
                self.assertEqual(run(name, "--help").text, result.text)
                options = re.findall(r"^  --([a-z-]+)", result.text, re.MULTILINE)
                self.assertEqual(len(options), len(set(options)))

    def test_version(self):
        self.assertEqual(run("--version").json, {"ok": True, "name": "window-pilot", "version": VERSION})

    def test_readme_names_every_command(self):
        readme = (ROOT / "README.md").read_text(encoding="utf-8")
        for name in command_names():
            self.assertRegex(readme, rf"`[^`]*\b{name}\b[^`]*`")


class Arguments(unittest.TestCase):
    def test_every_command_rejects_unknown_options(self):
        for name in command_names():
            with self.subTest(command=name):
                self.assertIn("unknown option --no-such-option", error(name, "--no-such-option"))

    def test_unknown_command(self):
        self.assertIn("unknown command", error("clsoe"))

    def test_missing_value(self):
        self.assertIn("--title needs a value", error("close", "--process", "x", "--title"))
        self.assertIn("--title needs a value", error("close", "--title", "--exact"))

    def test_value_that_looks_like_an_option(self):
        self.assertIn("no window matches", error("info", "--title=--exact 7f3a"))

    def test_empty_value(self):
        self.assertIn("--title is empty", error("close", "--process", "x", "--title", ""))

    def test_repeated_option(self):
        self.assertIn("given twice", error("info", "--pid", "1", "--pid", "2"))

    def test_flag_with_value(self):
        self.assertIn("takes no value", error("kill", "--force=no"))

    def test_stray_word(self):
        self.assertIn('unexpected word "world"', error("type", *NO_WINDOW, "--text", "hello", "world"))

    def test_actions(self):
        self.assertIn("one of on|off", error("topmost", "onn", *NO_WINDOW))
        self.assertIn("one of on|off", error("topmost", *NO_WINDOW))
        self.assertIn("one of move|click", error("mouse", "press", *NO_WINDOW))

    def test_numbers(self):
        for value in ("12px", "nan", "inf", "1e999", "", "0x10", "1.5", "99999999999"):
            with self.subTest(value=value):
                self.assertIn("--index", error("info", *NO_WINDOW, "--index", value))
        for value in ("nan", "inf", "5s", "-1"):
            with self.subTest(value=value):
                self.assertIn("--timeout", error("wait", *NO_WINDOW, "--for", "appear", "--timeout", value))
        self.assertIn("between 1 and", error("mouse", "drag", *NO_WINDOW, "--steps", "0"))

    def test_index_belongs_to_commands_with_one_target(self):
        for name in ("list", "watch", "status"):
            self.assertIn("unknown option --index", error(name, *NO_WINDOW, "--index", "1"))

    def test_window_handles(self):
        for value in ("0", "-1", "0x", "0x12zz", "window"):
            with self.subTest(value=value):
                self.assertIn("--hwnd expects", error("info", "--hwnd", value))

    def test_choices(self):
        self.assertIn("left|right|middle", error("mouse", "click", *NO_WINDOW, "--button", "lefft"))
        self.assertIn("appear|disappear", error("wait", *NO_WINDOW, "--for", "gone"))

    def test_options_of_other_actions(self):
        self.assertIn("does not apply", error("mouse", "click", *NO_WINDOW, "--lines", "3"))
        self.assertIn("does not apply", error("mouse", "scroll", *NO_WINDOW, "--to", "1,1"))
        self.assertIn("--scale needs", error("mouse", "click", *NO_WINDOW, "--scale", "0.5"))
        self.assertIn("together with --send", error("mouse", "click", *NO_WINDOW, "--no-restore"))
        self.assertIn("together with --send", error("key", *NO_WINDOW, "--keys", "a", "--no-activate"))

    def test_key_names(self):
        for keys in ("ctrl+nokey", "a+b", "f25", "num12", "vkfoo", "vk0x1FF", "ctrl++a", " "):
            with self.subTest(keys=keys):
                message = error("key", *NO_WINDOW, "--keys", keys)
                self.assertNotIn("no window matches", message)
        for keys in ("ctrl+s", "Ctrl+Shift+F5", "ctrl++", "+", "alt", "a+ctrl", "ctrl+a delete", "?", "vk0x41", "num7"):
            with self.subTest(keys=keys):
                self.assertIn("no window matches", error("key", *NO_WINDOW, "--keys", keys))

    def test_picture_options(self):
        self.assertIn("--mark expects", error("shot", *NO_WINDOW, "--mark", "1,2;3"))
        self.assertIn("--crop expects", error("shot", *NO_WINDOW, "--crop", "0,0,0,10"))


class Safety(unittest.TestCase):
    def test_a_target_is_required(self):
        for words in (("close",), ("kill", "--force"), ("mouse", "click", "--at", "1,1"), ("key", "--keys", "a"), ("shot",)):
            with self.subTest(command=words):
                self.assertIn("no target window", error(*words))

    def test_watch_action_needs_a_title(self):
        self.assertIn("--action-title", error("watch", *NO_WINDOW, "--action", "close"))

    def test_watch_action_is_checked_before_watching(self):
        for action in ("clsoe", "invoke:", "key:nokey"):
            with self.subTest(action=action):
                error("watch", *NO_WINDOW, "--action", action, "--action-title", "x")


class Json(unittest.TestCase):
    def test_special_characters_survive(self):
        word = 'a"b\\c\td\u0001\u65e5\u672c\U0001f600'
        self.assertIn(word, error(word))

    def test_wait_reports_a_timeout(self):
        result = run("wait", *NO_WINDOW, "--for", "appear", "--timeout", "0")
        self.assertEqual(result.code, 2)
        self.assertEqual((result.json["ok"], result.json["timeout"]), (False, True))

    def test_wait_checks_once_even_without_time(self):
        self.assertEqual(run("wait", *NO_WINDOW, "--for", "disappear", "--timeout", "0").code, 0)

    def test_watch_prints_one_event_per_line_and_logs_it(self):
        log = HOME / "logs" / "watch.jsonl"
        result = run("watch", *NO_WINDOW, "--duration", "0.1", "--interval-ms", "10", "--log", log)
        self.assertEqual([line["event"] for line in result.lines], ["start", "end"])
        self.assertEqual(log.read_text(encoding="utf-8").splitlines(), result.text.splitlines())

    def test_awake_ends(self):
        self.assertEqual([line["state"] for line in run("awake", "--minutes", "0.001").lines], ["awake", "released"])

    def test_launch_failure(self):
        self.assertIn("could not start", error("launch", "--path", HOME / "missing.exe"))


if __name__ == "__main__":
    unittest.main()
