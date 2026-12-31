#include <algorithm>
#include <format>
#include <initializer_list>
#include <utility>

#include "commands/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/output.h"
#include "core/text.h"
#include "input/post_input.h"
#include "input/real_input.h"
#include "input/target_point.h"
#include "input/virtual_cursor.h"
#include "windows/foreground.h"
#include "windows/selector.h"
#include "windows/window_info.h"

namespace {

constexpr const char* kModalNote = "this window is disabled by a dialog of its app; look at dialogs before sending it input";

struct MouseAction {
    std::string name; // move, click, dclick, down, up, drag, scroll
    MouseButton button = MouseButton::Left;
    POINT from{}, to{}; // `to` is only used by drag
    int wheelDelta = 0;
    bool horizontal = false;
};

// Options that only make sense for some actions. Ignoring them would hide a mistake in the command.
void requireMatchingOptions(const Args& args) {
    static const std::vector<std::pair<std::string_view, std::vector<std::string_view>>> kActionsOf = {
        {"to", {"drag"}},          {"to-rel", {"drag"}},  {"to-element", {"drag"}}, {"steps", {"drag"}},
        {"step-ms", {"drag"}},     {"lines", {"scroll"}}, {"delta", {"scroll"}},    {"horizontal", {"scroll"}},
        {"button", {"click", "dclick", "down", "up", "drag"}},
    };
    for (const auto& [option, actions] : kActionsOf)
        if (args.has(option) && std::ranges::find(actions, args.action()) == actions.end())
            fail(std::format("--{} does not apply to mouse {}", option, args.action()));
    if (args.has("type") && !args.has("element") && !args.has("to-element")) fail("--type needs --element or --to-element");
    if (args.has("scale") && !args.has("x") && !args.has("at") && !args.has("to")) fail("--scale needs --x and --y, --at or --to");
}

void requireSendFor(const Args& args, std::initializer_list<std::string_view> options) {
    for (const std::string_view option : options)
        if (args.has(option) && !args.has("send")) fail(std::format("--{} only applies together with --send", option));
}

MouseButton buttonOf(const Args& args) {
    const std::string button = args.choice("button", "left");
    if (args.action() == "rclick" || button == "right") return MouseButton::Right;
    if (args.action() == "mclick" || button == "middle") return MouseButton::Middle;
    return MouseButton::Left;
}

int wheelDeltaOf(const Args& args, bool horizontal) {
    if (args.has("lines") && args.has("delta")) fail("give either --lines or --delta");
    if (const auto delta = args.integer("delta")) return *delta;
    // Positive --lines means down or right. Windows counts up and right as positive.
    const int towards = args.integer("lines", 3) * WHEEL_DELTA;
    return horizontal ? towards : -towards;
}

void perform(Pointer& pointer, const MouseAction& action, const Args& args) {
    if (action.name == "scroll") {
        pointer.wheel(action.wheelDelta, action.horizontal);
    } else if (action.name == "click" || action.name == "dclick") {
        pointer.press(action.button);
        pointer.release(action.button);
        if (action.name == "dclick") {
            pointer.press(action.button, true);
            pointer.release(action.button);
        }
    } else if (action.name == "down") {
        pointer.press(action.button);
    } else if (action.name == "up") {
        pointer.release(action.button);
    } else if (action.name == "drag") {
        const int steps = args.integer("steps", 12), pause = args.integer("step-ms", 15);
        const LONG dx = action.to.x - action.from.x, dy = action.to.y - action.from.y;
        pointer.press(action.button);
        for (int i = 1; i <= steps; ++i) {
            pointer.moveTo({action.from.x + MulDiv(dx, i, steps), action.from.y + MulDiv(dy, i, steps)});
            Sleep(pause);
        }
        pointer.release(action.button);
    }
}

void performInBackground(HWND window, const MouseAction& action, const Args& args, Json& result) {
    PostPointer pointer(window, action.from);
    // A move message says that no button is down. Before "up" it would end a drag that "down" has started.
    if (action.name != "up") pointer.moveTo(action.from);
    perform(pointer, action, args);
    result.set("delivered_to", handleJson(pointer.receiver()));
    if (pointer.receiver() != window) result.set("delivered_class", windowClass(pointer.receiver()));
}

void performForReal(HWND window, const MouseAction& action, const Args& args, Json& result) {
    prepareRealInput(window, !args.has("no-activate"));
    const bool staysThere = action.name == "move" || action.name == "down";
    const bool restore = !staysThere && !args.has("no-restore");
    {
        RealPointer pointer(window, {.allowCovered = args.has("force"), .restoreCursor = !args.has("no-restore"), .settleMs = args.integer("settle-ms", 80)});
        pointer.requireUncovered(action.from);
        if (action.name == "drag") pointer.requireUncovered(action.to);
        pointer.moveTo(action.from);
        perform(pointer, action, args);
        result.set("foreground", isForeground(window));
        if (staysThere) pointer.leaveAsIs();
    }
    result.set("cursor_restored", restore);
}

int reportCursor(HWND window, Json result) {
    const auto cursor = loadVirtualCursor(window);
    POINT real{};
    GetCursorPos(&real);
    result.set("virtual_cursor", cursor ? pointJson(*cursor) : Json()).set("real_cursor_client", pointJson(toClient(window, real)));
    printLine(result);
    return 0;
}

Json inputResult(const Args& args, HWND window) {
    return Json::object().set("ok", true).set("method", args.has("send") ? "send" : "post").set("hwnd", handleJson(window));
}

void prepareRealKeys(HWND window, const Args& args) {
    prepareRealInput(window, !args.has("no-activate"));
    if (GetAncestor(window, GA_ROOT) != window) requireKeyboardFocus(window);
}

void reportReceiver(const KeyboardReceiver& receiver, Json& result) {
    result.set("delivered_to", handleJson(receiver.window)).set("focused", receiver.hasFocus);
    if (!receiver.hasFocus)
        result.set("note", "no control has the keyboard focus, so this went to the window itself, which often ignores it; "
                           "click the field first or pass its hwnd from children");
}

std::vector<KeyStroke> repeated(const std::vector<KeyStroke>& strokes, int times) {
    std::vector<KeyStroke> all;
    for (int i = 0; i < times; ++i) all.insert(all.end(), strokes.begin(), strokes.end());
    return all;
}

} // namespace

int runMouse(const Args& args) {
    requireMatchingOptions(args);
    requireSendFor(args, {"no-activate", "no-restore", "settle-ms"});
    const HWND window = requireWindow(args);
    const SIZE size = clientSize(window);
    const bool isAnyClick = args.action() == "rclick" || args.action() == "mclick";
    MouseAction action{.name = isAnyClick ? "click" : args.action(), .button = buttonOf(args)};
    Json result = inputResult(args, window).set("action", args.action()).set("client_size", sizeJson(size.cx, size.cy));

    if (action.name == "where") return reportCursor(window, std::move(result));
    if (action.name == "reset") {
        forgetVirtualCursor(window);
        printLine(result);
        return 0;
    }

    requireNotMinimized(window);
    auto start = startPoint(window, args);
    if (!start) {
        const bool pointMatters = action.name != "scroll" && action.name != "up" && action.name != "down";
        if (pointMatters) fail("no point: give --x and --y, --at X,Y, --rel FX,FY or --element NAME");
        start = TargetPoint{{size.cx / 2, size.cy / 2}, "center"};
    }
    requireInside(window, start->client, args);
    action.from = start->client;
    result.set("point", pointJson(start->client)).set("source", start->source).set("screen", pointJson(toScreen(window, start->client)));

    // Everything is worked out before the first event, so that a mistake cannot stop a drag half way.
    if (action.name == "drag") {
        action.to = dragEndPoint(window, args).client;
        requireInside(window, action.to, args);
        result.set("to", pointJson(action.to));
    }
    if (action.name == "scroll") {
        action.horizontal = args.has("horizontal");
        action.wheelDelta = wheelDeltaOf(args, action.horizontal);
        result.set("delta", action.wheelDelta);
    }

    if (isModalBlocked(window)) result.set("note", kModalNote);
    if (args.has("send")) performForReal(window, action, args, result);
    else performInBackground(window, action, args, result);
    saveVirtualCursor(window, action.name == "drag" ? action.to : action.from);
    printLine(result);
    return 0;
}

int runKey(const Args& args) {
    requireSendFor(args, {"no-activate"});
    if (!args.has("keys")) fail("key needs --keys, such as \"ctrl+s\" or \"down down enter\"");
    const auto strokes = parseKeys(args.text("keys"));
    const HWND window = requireWindow(args);
    const auto all = repeated(strokes, args.integer("repeat", 1));
    const int gap = args.integer("gap-ms", 30);
    const bool isBlocked = isModalBlocked(window); // before the keys: they may open a dialog themselves
    Json result = inputResult(args, window).set("keys", args.text("keys"));
    if (args.has("send")) {
        prepareRealKeys(window, args);
        sendKeys(window, all, gap);
    } else {
        const KeyboardReceiver receiver = keyboardReceiver(window);
        postKeys(receiver.window, all, gap);
        reportReceiver(receiver, result);
        if (receiver.hasFocus && std::ranges::any_of(strokes, [](const KeyStroke& stroke) { return !stroke.modifiers.empty(); }))
            result.set("note", "posted messages cannot hold Ctrl, Shift or Alt down; if the shortcut did nothing, repeat it with --send");
    }
    if (isBlocked) result.set("note", kModalNote);
    printLine(result);
    return 0;
}

int runType(const Args& args) {
    requireSendFor(args, {"no-activate"});
    if (args.has("text") == args.has("text-file")) fail("type needs either --text or --text-file");
    std::wstring text = args.has("text") ? args.text("text") : readTextFile(absolutePath(args.text("text-file")));
    std::erase(text, L'\r'); // the line feed of CR LF already stands for the Enter key
    if (text.empty()) fail("there is nothing to type");

    const HWND window = requireWindow(args);
    const int gap = args.integer("gap-ms", 2);
    Json result = inputResult(args, window).set("chars", text.size());
    const bool isBlocked = isModalBlocked(window);
    if (args.has("send")) {
        prepareRealKeys(window, args);
        sendText(window, text, gap);
    } else {
        const KeyboardReceiver receiver = keyboardReceiver(window);
        postText(receiver.window, text, gap);
        reportReceiver(receiver, result);
    }
    if (isBlocked) result.set("note", kModalNote);
    printLine(result);
    return 0;
}
