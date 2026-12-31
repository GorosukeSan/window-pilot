"""Runs window-pilot.exe for the tests, with its data in a temporary folder."""

import json
import os
import subprocess
import tempfile
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
EXE = Path(os.environ.get("WINDOW_PILOT_EXE") or ROOT / "bin" / "window-pilot.exe")

_home = tempfile.TemporaryDirectory(prefix="window-pilot-test-", ignore_cleanup_errors=True)
HOME = Path(_home.name)
ENVIRONMENT = {**os.environ, "WINDOW_PILOT_HOME": str(HOME)}


@dataclass
class Result:
    code: int
    text: str

    @property
    def lines(self):
        return [json.loads(line) for line in self.text.splitlines()]

    @property
    def json(self):
        (only,) = self.lines  # the contract: one result, one line
        return only


def start(*words, **options):
    return subprocess.Popen(
        [str(EXE), *map(str, words)], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, env=ENVIRONMENT, **options
    )


def run(*words, timeout=60):
    process = start(*words)
    try:
        output, _ = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        process.kill()
        raise
    return Result(process.returncode, output.decode("utf-8"))


def ok(*words, timeout=60):
    """Runs a command that has to succeed and returns its JSON."""
    result = run(*words, timeout=timeout)
    assert result.code == 0 and result.json["ok"] is True, f"{words}: {result.code} {result.text}"
    return result.json


def error(*words):
    """Runs a command that has to fail and returns its message."""
    result = run(*words)
    assert result.code == 1 and result.json["ok"] is False, f"{words}: {result.code} {result.text}"
    return result.json["error"]
