#include "cli/command_table.h"

#include <format>
#include <vector>

#include "commands/commands.h"

namespace {

using enum OptionKind;

constexpr double kDayMs = 86'400'000;
constexpr double kMaxInt = 2'000'000'000;

const OptionGroup kSelect = {
    {"hwnd", Text, "0x1A2B", "window handle from list, info or children"},
    {"pid", Integer, "N", "process id", 1, kMaxInt},
    {"process", Text, "NAME", "part of the program name; .exe may be left out"},
    {"title", Text, "TEXT", "part of the window title, upper and lower case are the same"},
    {"class", Text, "NAME", "window class name"},
    {"exact", Flag, "", "the title (and the element name, where one is given) has to match in full"},
    {"include-hidden", Flag, "", "also find windows that are not visible"},
};
const OptionGroup kIndex = {{"index", Integer, "N", "which match to use, 0 = the one in front (default); not for list, watch and status", 0, 9999}};
const OptionGroup kElementType = {{"type", Text, "TYPE", "only elements of this type, such as button, checkbox or menuitem"}};
const OptionGroup kList = {{"detail", Flag, "", "add path, dpi, elevation and topmost to every window"}};
const OptionGroup kChildren = {{"max", Integer, "N", "stop after this many controls (default 300)", 1, 100'000}};
const OptionGroup kUia = {
    {"depth", Integer, "N", "how many levels to go down (default 8)", 0, 100},
    {"max", Integer, "N", "stop after this many elements (default 400)", 1, 100'000},
};
const OptionGroup kInvoke = {{"name", Text, "NAME", "text of the element, or its automation id"}};
const OptionGroup kClose = {{"wait-ms", Integer, "MS", "how long to wait for the window to go away (default 1500)", 0, kDayMs}};
const OptionGroup kMove = {
    {"x", Integer, "X", "left edge on the screen", -100'000, 100'000},
    {"y", Integer, "Y", "top edge on the screen", -100'000, 100'000},
    {"w", Integer, "W", "width of the whole window", 1, 100'000},
    {"h", Integer, "H", "height of the whole window", 1, 100'000},
    {"client-w", Integer, "W", "width of the client area", 1, 100'000},
    {"client-h", Integer, "H", "height of the client area", 1, 100'000},
};
const OptionGroup kKill = {{"force", Flag, "", "required: confirms that unsaved work may be lost"}};
const OptionGroup kPoint = {
    {"x", Real, "X", "client pixels, together with --y", -1'000'000, 1'000'000},
    {"y", Real, "Y", "client pixels, together with --x", -1'000'000, 1'000'000},
    {"at", Text, "X,Y", "the same in one value"},
    {"rel", Text, "FX,FY", "fractions of the client area, 0.5,0.5 is the centre"},
    {"element", Text, "NAME", "centre of a UI Automation element"},
    {"scale", Real, "S", "the pixels were read off a shot with this \"scale\"", 0.001, 1000},
    {"dx", Integer, "N", "move the point sideways", -100'000, 100'000},
    {"dy", Integer, "N", "move the point up or down", -100'000, 100'000},
    {"force", Flag, "", "allow points outside the window or, with --send, covered by another window"},
};
const OptionGroup kMouse = {
    {"button", Choice, "left|right|middle", "for click, dclick, down, up and drag (default left)"},
    {"to", Text, "X,Y", "drag: end point"},
    {"to-rel", Text, "FX,FY", "drag: end point as fractions"},
    {"to-element", Text, "NAME", "drag: end point is the centre of an element"},
    {"steps", Integer, "N", "drag: number of moves on the way (default 12)", 1, 1000},
    {"step-ms", Integer, "MS", "drag: pause after each move (default 15)", 0, 10'000},
    {"lines", Integer, "N", "scroll: wheel notches down, or right with --horizontal; negative = back (default 3)", -200, 200},
    {"delta", Integer, "N", "scroll: raw wheel value instead of --lines, 120 = one notch up or right", -24'000, 24'000},
    {"horizontal", Flag, "", "scroll: sideways"},
};
const OptionGroup kSend = {
    {"send", Flag, "", "use the real mouse or keyboard and bring the window to the front"},
    {"no-activate", Flag, "", "with --send: do not bring the window to the front"},
};
const OptionGroup kSendMouse = {
    {"no-restore", Flag, "", "with --send: leave the cursor at the target"},
    {"settle-ms", Integer, "MS", "with --send: wait before the cursor goes back (default 80)", 0, 60'000},
};
const OptionGroup kKey = {
    {"keys", Text, "KEYS", "\"ctrl+s\", \"ctrl+a delete\", \"alt+f4\", \"f5\"; spaces separate key presses"},
    {"repeat", Integer, "N", "press everything this many times (default 1)", 1, 1000},
    {"gap-ms", Integer, "MS", "pause after each key press (default 30)", 0, 60'000},
};
const OptionGroup kType = {
    {"text", Text, "TEXT", "the text"},
    {"text-file", Text, "FILE", "read the text from a UTF-8 file"},
    {"gap-ms", Integer, "MS", "pause after each character (default 2)", 0, 60'000},
};
const OptionGroup kOutput = {
    {"out", Text, "FILE", "PNG file to write (default: a new file in the data folder)"},
    {"max", Integer, "N", "scale the picture down to this many pixels on its longer side, 0 = never (default 1600)", 0, 32'767},
};
const OptionGroup kShot = {
    {"grid", Integer, "N", "draw a line every N client pixels, labelled with client coordinates", 5, 10'000},
    {"mark", Text, "X,Y;X,Y", "draw numbered targets at these client pixels"},
    {"crop", Text, "X,Y,W,H", "only this part, in client pixels"},
    {"zoom", Real, "F", "enlarge, as far as --max allows", 0.05, 16},
    {"frame", Flag, "", "with title bar and borders"},
    {"popups", Flag, "", "add open menus, dropdowns and tooltips of the same app"},
    {"composite", Flag, "", "add every window of the same app that lies in front"},
    {"screen", Flag, "", "copy from the screen instead of asking the window to paint itself"},
    {"no-cursor", Flag, "", "do not draw the virtual cursor"},
};
const OptionGroup kScreen = {{"monitor", Integer, "N", "only this monitor, counted from 0", 0, 99}};
const OptionGroup kWait = {
    {"for", Choice, "appear|disappear|change|stable|responsive", "what to wait for"},
    {"timeout", Real, "SECONDS", "give up after this time (default 30)", 0, kDayMs / 1000},
    {"stable-ms", Integer, "MS", "stable: how long the picture has to stay the same (default 1500)", 0, kDayMs},
    {"interval-ms", Integer, "MS", "how often to look (default 250)", 10, 60'000},
    {"screen", Flag, "", "change and stable: copy from the screen"},
};
const OptionGroup kWatch = {
    {"duration", Real, "SECONDS", "stop after this time, 0 = never (default)", 0, kMaxInt},
    {"max-events", Integer, "N", "stop after this many windows, 0 = never (default)", 0, kMaxInt},
    {"include-existing", Flag, "", "also report the windows that are already open"},
    {"shots", Text, "FOLDER", "save a picture of every new window"},
    {"max", Integer, "N", "longer side of these pictures in pixels (default 1280)", 0, 32'767},
    {"log", Text, "FILE", "also append the events to this file"},
    {"action", Text, "none|close|invoke:NAME|key:KEYS", "what to do with a new window"},
    {"action-title", Text, "TEXT", "required with --action: only windows with this text in the title"},
    {"settle-ms", Integer, "MS", "wait before a new window is read (default 300)", 0, 60'000},
    {"interval-ms", Integer, "MS", "how often to look (default 500)", 10, 60'000},
};
const OptionGroup kAwake = {
    {"minutes", Real, "N", "how long (default 60)", 0, 10'080},
    {"display", Flag, "", "keep the display on as well"},
};
const OptionGroup kClip = {
    {"text", TextOrEmpty, "TEXT", "set: the new text"},
    {"max", Integer, "N", "get: cut the text after this many characters (default 20000)", 1, kMaxInt},
};
const OptionGroup kLaunch = {
    {"path", Text, "FILE", "program or document"},
    {"args", Text, "ARGS", "arguments as one text; write --args=--x when they start with an option"},
    {"cwd", Text, "FOLDER", "working folder"},
    {"window-timeout", Real, "SECONDS", "how long to wait for its first window (default 15)", 0, 3600},
};
const OptionGroup kTestWindow = {
    {"seconds", Real, "N", "close after this time (default 300)", 0.1, 86'400},
    {"log", Text, "FILE", "event log (default: testwindow.jsonl in the data folder)"},
    {"log-moves", Flag, "", "log mouse moves too"},
    {"title", Text, "TEXT", "window title"},
    {"x", Integer, "X", "left edge (default 100)", -100'000, 100'000},
    {"y", Integer, "Y", "top edge (default 100)", -100'000, 100'000},
    {"behind", Flag, "", "open behind all other windows"},
};

constexpr std::string_view kFind = "Find and read", kChange = "Change a window", kInput = "Virtual mouse and keyboard",
                           kLook = "Pictures", kUnattended = "Unattended and system";

const std::vector<CommandSpec> kCommands = {
    {"list", kFind, "", {&kSelect, &kList}, "visible top-level windows, front to back", "", runList},
    {"info", kFind, "", {&kSelect, &kIndex}, "everything about one window, its dialogs and its virtual cursor", "", runInfo},
    {"dialogs", kFind, "", {&kSelect, &kIndex}, "the other windows of the same process: dialogs, popups", "", runDialogs},
    {"children", kFind, "", {&kSelect, &kIndex, &kChildren}, "Win32 child controls with their positions", "", runChildren},
    {"text", kFind, "", {&kSelect, &kIndex}, "all readable text: Win32 controls and UI Automation", "", runText},
    {"uia", kFind, "", {&kSelect, &kIndex, &kUia}, "UI Automation tree: names, types, positions", "", runUia},
    {"invoke", kFind, "", {&kSelect, &kIndex, &kInvoke, &kElementType}, "press a button or another element by name, without the mouse",
     "A full match of the name wins over a partial one. Use --exact to rule partial matches out.", runInvoke},

    {"close", kChange, "", {&kSelect, &kIndex, &kClose}, "ask the window to close, like its close button",
     "\"closed\": false means that it is still open, often because the app asks whether to save.", runClose},
    {"activate", kChange, "", {&kSelect, &kIndex}, "bring to the front and give it the focus", "", runWindowState},
    {"show", kChange, "", {&kSelect, &kIndex}, "make a hidden window visible", "", runWindowState},
    {"hide", kChange, "", {&kSelect, &kIndex}, "hide without closing", "Keep the hwnd: a hidden window is only found by --hwnd or --include-hidden.", runWindowState},
    {"minimize", kChange, "", {&kSelect, &kIndex}, "minimize", "", runWindowState},
    {"maximize", kChange, "", {&kSelect, &kIndex}, "maximize; Windows also brings the window to the front", "", runWindowState},
    {"restore", kChange, "", {&kSelect, &kIndex}, "undo minimize or maximize without taking the focus", "", runWindowState},
    {"move", kChange, "", {&kSelect, &kIndex, &kMove}, "change position and size in physical pixels", "", runMove},
    {"topmost", kChange, "on|off", {&kSelect, &kIndex}, "keep above all other windows, or stop doing so", "", runTopmost},
    {"kill", kChange, "", {&kSelect, &kIndex, &kKill}, "end the process at once; unsaved work is lost", "", runKill},

    {"mouse", kInput, "move|click|dclick|rclick|mclick|down|up|drag|scroll|where|reset", {&kSelect, &kIndex, &kPoint, &kElementType, &kMouse, &kSend, &kSendMouse},
     "virtual mouse inside one window",
     "Positions are physical pixels of the client area; (0,0) is its top left corner. Without a point the last one is\n"
     "used again. \"where\" shows that point and \"reset\" forgets it.\n"
     "The default posts window messages: the real cursor and the focus stay where they are. --send moves the real\n"
     "cursor, checks that nothing covers the point, and puts the cursor back afterwards.\n"
     "To drag, use \"drag\": posted \"down\", \"move\" and \"up\" are separate commands, and a move between them does not\n"
     "say that the button is held.",
     runMouse},
    {"key", kInput, "", {&kSelect, &kIndex, &kKey, &kSend}, "press keys and shortcuts",
     "Posted messages cannot hold Ctrl, Shift or Alt down, so most shortcuts need --send.\n"
     "Names: enter esc tab space backspace delete insert home end pageup pagedown up down left right f1-f24 num0-num9\n"
     "ctrl shift alt win menu pause printscreen capslock plus minus comma period tilde, any character, or vk0x41.",
     runKey},
    {"type", kInput, "", {&kSelect, &kIndex, &kType, &kSend}, "type text into the focused control", "To type into a certain control, pass its hwnd from children. With --send that control needs the focus already.", runType},

    {"shot", kLook, "", {&kSelect, &kIndex, &kOutput, &kShot}, "picture of one window, even while others cover it",
     "\"scale\" and \"origin_client\" in the result turn image pixels into client pixels. For a shot without --crop,\n"
     "--frame or --popups, pass image pixels to mouse with --at X,Y --scale S.",
     runShot},
    {"screen", kLook, "", {&kOutput, &kScreen}, "picture of the whole desktop, including other apps", "", runScreen},

    {"wait", kUnattended, "", {&kSelect, &kIndex, &kWait}, "wait for a window to appear, close, change or settle",
     "The exit code is 2 when the time runs out. Differences of up to 128 pixels, such as a blinking caret, do not count as a change.", runWait},
    {"watch", kUnattended, "", {&kSelect, &kWatch}, "report every new window of an app, and optionally answer it",
     "Prints one line per event and runs until --duration, --max-events or the end of the process.\n"
     "invoke:NAME presses only an element with exactly this name.\n"
     "A new window that does not respond is tried again for 30 seconds.\n"
     "With --log it keeps running and acting after the program that reads its output has ended, so give --duration too.",
     runWatch},
    {"status", kUnattended, "", {&kSelect}, "locked, idle time, foreground, hung and blocked windows, monitors, power", "", runStatus},
    {"awake", kUnattended, "", {&kAwake}, "keep the PC from sleeping while this runs", "", runAwake},
    {"clip", kUnattended, "get|set", {&kClip}, "read or replace the clipboard text", "", runClip},
    {"launch", kUnattended, "", {&kLaunch}, "start a program or open a document and wait for its window", "", runLaunch},
    {"testwindow", kUnattended, "", {&kTestWindow}, "open a window that logs every click and key it gets", "", runTestWindow},
};

std::string optionLine(const OptionSpec& option) {
    std::string left = std::format("--{}", option.name);
    if (!option.value.empty()) left += std::format(" {}", option.value);
    constexpr size_t kColumn = 26;
    if (left.size() > kColumn) return std::format("  {}\n  {:<{}}  {}\n", left, "", kColumn, option.help);
    return std::format("  {:<{}}  {}\n", left, kColumn, option.help);
}

} // namespace

const CommandSpec* findCommand(std::string_view name) {
    for (const CommandSpec& command : kCommands)
        if (command.name == name) return &command;
    return nullptr;
}

std::string overviewHelp() {
    std::string help = "window-pilot " WINDOW_PILOT_VERSION " - operate one window from the command line\n\n"
                       "Usage: window-pilot COMMAND [ACTION] [OPTIONS]\n"
                       "       window-pilot help COMMAND       all options of a command\n"
                       "       window-pilot --version\n";
    std::string_view section;
    for (const CommandSpec& command : kCommands) {
        if (command.section != section) help += std::format("\n{}\n", section = command.section);
        help += std::format("  {:<12}{}\n", command.name, command.summary);
    }
    help += "\nChoosing the window (all given conditions have to match)\n";
    for (const OptionGroup* group : {&kSelect, &kIndex})
        for (const OptionSpec& option : *group) help += optionLine(option);
    help += "\nEvery result is one line of JSON.\n"
            "Exit code: 0 = done, 1 = failed ({\"ok\":false,\"error\":...}), 2 = wait ran out of time.\n";
    return help;
}

std::string commandHelp(const CommandSpec& command) {
    std::string help = std::format("window-pilot {}", command.name);
    if (!command.action.empty()) help += std::format(" {}", command.action);
    help += std::format(" [OPTIONS]\n\n{}\n", command.summary);
    if (!command.details.empty()) help += std::format("\n{}\n", command.details);
    help += "\nOptions\n";
    for (const OptionGroup* group : command.options)
        if (group != &kSelect && group != &kIndex)
            for (const OptionSpec& option : *group) help += optionLine(option);
    if (command.findOption("hwnd")) help += "\nChoosing the window\n";
    for (const OptionGroup* group : command.options)
        if (group == &kSelect || group == &kIndex)
            for (const OptionSpec& option : *group) help += optionLine(option);
    return help;
}
