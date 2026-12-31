# Window Pilot

A Windows command line tool that reads and operates **one window at a time**, and a [Claude Code](https://code.claude.com) plugin that teaches Claude to use it.

- Takes a picture of a single window, even while others cover it, with a labelled coordinate grid.
- Reads its text and its UI Automation tree.
- Clicks, drags, scrolls and types inside it in the background: the real cursor does not move.
- Waits for windows, watches an app for new dialogs, and answers them by title.

One program file, no installer, no service. Every result is one line of JSON.

## Requirements

- 64-bit Windows 11, or Windows 10 version 1703 or later
- For building: Visual Studio 2022 or later (or its Build Tools) with the C++ workload, which includes CMake and Ninja
- For the tests: Python 3.10 or later, standard library only

## Install

### As a Claude Code plugin

```
/plugin marketplace add GorosukeSan/window-pilot
/plugin install window-pilot@window-pilot
```

The program itself is not part of the repository. The skill asks before it runs `scripts/setup.ps1`, which downloads the matching release, checks its SHA-256 and unpacks it.

### The program alone

```powershell
git clone https://github.com/GorosukeSan/window-pilot
cd window-pilot
powershell -ExecutionPolicy Bypass -File scripts\setup.ps1     # download into bin\
```

or build it, also into `bin\`:

```bat
build.bat
```

Set `WINDOW_PILOT_EXE` to its full path to make the skill use a certain copy.

## Examples

```bat
window-pilot list --process notepad
window-pilot shot --process notepad --grid 100 --out notepad.png
window-pilot mouse click --process notepad --x 120 --y 80
window-pilot type --process notepad --text "Hello"
window-pilot key --process notepad --keys "ctrl+s" --send
window-pilot dialogs --process notepad
window-pilot invoke --process notepad --title "Save as" --name "Cancel" --exact
window-pilot wait --process notepad --for disappear --timeout 60
```

## Commands

`window-pilot help COMMAND` prints all options of a command.

| Command | What it does |
|---|---|
| `list` | visible top-level windows, front to back |
| `info` | everything about one window, its dialogs and its virtual cursor |
| `dialogs` | the other windows of the same process |
| `children` | Win32 child controls with their positions |
| `text` | all readable text: Win32 controls and UI Automation |
| `uia` | UI Automation tree |
| `invoke` | press a button or another element by name, without the mouse |
| `close` | ask the window to close, like its close button |
| `activate` | bring to the front |
| `show`, `hide`, `minimize`, `maximize`, `restore` | change its state |
| `move` | position and size, of the whole window or of its client area |
| `topmost on`, `topmost off` | keep above all other windows |
| `kill --force` | end the process |
| `mouse ACTION` | `move` `click` `dclick` `rclick` `mclick` `down` `up` `drag` `scroll` `where` `reset` |
| `key` | keys and shortcuts |
| `type` | text, also from a UTF-8 file |
| `shot` | picture of one window: grid, marks, crop, zoom, open menus |
| `screen` | picture of the whole desktop or one monitor |
| `wait` | until a window appears, disappears, changes, is stable or responds |
| `watch` | report every new window of an app, and optionally answer it |
| `status` | locked, idle time, foreground, hung and blocked windows, monitors, power |
| `awake` | keep the PC from sleeping while it runs |
| `clip get`, `clip set` | clipboard text |
| `launch` | start a program or open a document and wait for its window |
| `testwindow` | a window that logs every click and key it gets, for trying things out |

### Choosing the window

`--hwnd`, `--pid`, `--process`, `--title` and `--class` can be combined; all of them have to match. Process names and titles match in part, `--exact` asks for the full title. When several windows match, the one in front is used, or the one that `--index` names; `list`, `watch` and `status` take all of them.

### Output

One line of JSON per result; `watch` and `awake` print one line per event. Only the help is plain text.

| Exit code | Meaning |
|---|---|
| 0 | done |
| 1 | failed: `{"ok":false,"error":"..."}` |
| 2 | `wait` ran out of time |

The whole command line is checked before anything happens. Unknown options, missing values and numbers out of range are errors.

### Coordinates

Mouse positions are physical pixels of the client area, the part below the title bar; its top left corner is 0,0. Grid labels and marks in a shot use the same numbers. The last point used in a window is remembered as its virtual cursor and drawn into shots as `M x,y`.

## Posted and real input

| | default (posted) | `--send` |
|---|---|---|
| How | window messages to the control at that point | real mouse and keyboard events |
| Real cursor | does not move | moves, then goes back |
| Focus | not requested | the window comes to the front |
| Covered window | works | refused when the point is covered |
| Shortcuts with Ctrl, Shift, Alt | mostly ignored by apps, because the keys are not really down | work |
| Apps that read the mouse directly, such as many games | do not react | react |

Start with the default and use `--send` when a shot shows that nothing happened.

## Limits

- An app that has only just started may bring itself to the front when it gets a posted click. Windows stops most others from doing so.
- Posted text goes to the control that has the focus inside the window. When there is none, the result says `"focused":false`: click the field first, or pass the `--hwnd` of the control from `children`.
- With `--send`, keys always go to the focus. `type` and `key` refuse a control that does not have it.
- Posted `mouse down`, `move` and `up` do not add up to a drag. Use `mouse drag`.
- Commands that need an answer from a window that hangs fail after a few seconds. `shot --screen` still copies what is visible.
- Apps that draw their own UI, such as games, show little or nothing to `uia`, `text` and `invoke`. Use `shot` and `mouse` there.
- Windows blocks input to programs that run as administrator, unless Window Pilot does as well.
- `--send` does not work while the screen is locked or a UAC prompt is open.
- A minimized window has no picture and takes no clicks. `restore` brings it back without the focus.
- Windows that paint only black when asked for a picture are copied from the screen instead, together with anything in front of them. The result then says `"method":"screen"`. When that fails as well, a `note` says that the picture is black.
- With `--log`, `watch` keeps running and acting after the program that reads its output has ended, so always give `--duration` too.
- `watch` tries a new window that does not respond again for 30 seconds before it reports it without an answer.
- `wait --for change` ignores differences of up to 128 pixels, so that a blinking caret does not count.

## Security

Window Pilot can click and type in every app that you can, and take pictures of what they show. Whoever may run it, a person or an AI agent, has that power.

- It listens on no network port and sends nothing anywhere. Only `scripts/setup.ps1` goes online, to download the release.
- Guards against accidents: a target window is always required, points outside it are refused, `--send` checks what lies under the cursor, typing with `--send` stops when another window comes to the front, `kill` needs `--force`, and `watch --action` needs a title.
- These guards do not make it a sandbox. Keep the permission prompts of your agent on for `--send`, `kill` and `watch --action`.
- Screenshots without `--out`, virtual cursor positions and the log of the test window are stored in `%LOCALAPPDATA%\WindowPilotCli`, or in the folder that `WINDOW_PILOT_HOME` names. Screenshots stay there until you delete them.
- Values of password fields are left out of `text` and `uia`.

## Development

```
src/core       JSON, text, files, processes, resource wrappers
src/cli        option parser and the table of all commands and options, which also produces the help
src/windows    finding, describing and activating windows
src/capture    pictures and overlays
src/input      points, virtual cursor, posted and real input
src/uia        UI Automation
src/commands   one function per command, and the test window
```

```bat
python tests\test_cli.py                  rem no desktop needed
python tests\run_hidden.py                rem on a desktop that is never shown
python tests\run_hidden.py --clipboard    rem with a clipboard of its own
python tests\test_desktop.py RealInput    rem moves the cursor; only after three idle minutes
python tests\test_desktop.py Screen OddWindows    rem copying from the screen; needs the visible desktop
```

`scripts\package.ps1` makes the zip and the hash file for a release.

## License

[MIT](LICENSE)
