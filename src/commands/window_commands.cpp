#include <format>
#include <map>

#include "commands/commands.h"
#include "core/error.h"
#include "core/handles.h"
#include "core/json.h"
#include "core/output.h"
#include "core/process.h"
#include "core/text.h"
#include "input/virtual_cursor.h"
#include "windows/foreground.h"
#include "windows/responsiveness.h"
#include "windows/selector.h"
#include "windows/window_info.h"

namespace {

Json actionResult(const Args& args, HWND window, bool ok) {
    Sleep(100); // lets the change reach the window before it is described
    return Json::object().set("ok", ok).set("action", args.command()).set("window", windowJson(window));
}

int finish(const Json& result, bool ok) {
    printLine(result);
    return ok ? 0 : 1;
}

} // namespace

int runList(const Args& args) {
    Json windows = Json::array();
    for (const HWND window : findWindows(Selector::fromArgs(args)))
        windows.push(args.has("detail") ? windowDetailsJson(window) : windowJson(window));
    const size_t count = windows.size();
    printLine(Json::object().set("ok", true).set("count", count).set("windows", std::move(windows)));
    return 0;
}

int runInfo(const Args& args) {
    const HWND window = requireWindow(args);
    Json details = windowDetailsJson(window);
    details.set("modal_blocked", isModalBlocked(window)).set("dialogs", dialogsJson(window));
    if (const auto cursor = loadVirtualCursor(window)) details.set("virtual_cursor", pointJson(*cursor));
    printLine(Json::object().set("ok", true).set("window", std::move(details)));
    return 0;
}

int runDialogs(const Args& args) {
    const HWND window = requireWindow(args);
    printLine(Json::object()
                  .set("ok", true)
                  .set("main", windowJson(window))
                  .set("modal_blocked", isModalBlocked(window))
                  .set("dialogs", dialogsJson(window)));
    return 0;
}

int runChildren(const Args& args) {
    struct Search {
        HWND window;
        size_t max;
        Json children = Json::array();
        bool truncated = false;
    } search{requireWindow(args), static_cast<size_t>(args.integer("max", 300))};
    EnumChildWindows(
        search.window,
        [](HWND child, LPARAM data) -> BOOL {
            auto& state = *reinterpret_cast<Search*>(data);
            if (state.children.size() >= state.max) {
                state.truncated = true;
                return FALSE;
            }
            RECT rect{};
            GetWindowRect(child, &rect);
            const POINT origin = toScreen(state.window, {0, 0});
            OffsetRect(&rect, -origin.x, -origin.y);
            state.children.push(Json::object()
                                    .set("hwnd", handleJson(child))
                                    .set("class", windowClass(child))
                                    .set("text", windowTitle(child))
                                    .set("rect_client", rectJson(rect))
                                    .set("visible", IsWindowVisible(child) != 0)
                                    .set("enabled", IsWindowEnabled(child) != 0)
                                    .set("id", GetDlgCtrlID(child)));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&search));
    Json result = Json::object().set("ok", true).set("hwnd", handleJson(search.window)).set("children", std::move(search.children));
    if (search.truncated) result.set("truncated", true);
    printLine(result);
    return 0;
}

int runClose(const Args& args) {
    const HWND window = requireWindow(args);
    Json before = windowJson(window);
    if (!PostMessageW(window, WM_CLOSE, 0, 0)) fail("Windows did not deliver the close request (administrator window?)");
    const auto isClosed = [&] { return !IsWindow(window) || !IsWindowVisible(window); };
    const ULONGLONG deadline = GetTickCount64() + args.integer("wait-ms", 1500);
    while (!isClosed() && GetTickCount64() < deadline) Sleep(50);

    Json result = Json::object().set("ok", true).set("action", "close").set("window", std::move(before)).set("closed", isClosed());
    if (!isClosed()) result.set("note", "the window is still open: the app may be asking something, such as saving changes. Take a shot and look");
    printLine(result);
    return 0;
}

int runWindowState(const Args& args) {
    const HWND window = requireWindow(args);
    requireResponding(window);
    if (args.command() == "activate") {
        const bool ok = bringToFront(window);
        Json result = actionResult(args, window, ok);
        if (!ok) result.set("error", "Windows did not let the window come to the front");
        return finish(result, ok);
    }
    // Only activate is supposed to take the focus, so the variants that leave it alone are used where they exist.
    static const std::map<std::string_view, int> kShowCommands = {
        {"show", SW_SHOWNA}, {"hide", SW_HIDE}, {"minimize", SW_MINIMIZE}, {"maximize", SW_MAXIMIZE}, {"restore", SW_SHOWNOACTIVATE}};
    int command = kShowCommands.at(args.command());
    if (command == SW_MINIMIZE && !isForeground(window)) command = SW_SHOWMINNOACTIVE;
    const bool wasMinimized = IsIconic(window);
    ShowWindow(window, command);
    const auto isDone = [&] {
        switch (command) {
        case SW_SHOWNA: return IsWindowVisible(window) != 0;
        case SW_HIDE: return !IsWindowVisible(window);
        case SW_MAXIMIZE: return IsZoomed(window) != 0;
        case SW_SHOWNOACTIVATE: return !IsIconic(window) && (wasMinimized || !IsZoomed(window)); // minimize remembers maximize
        default: return IsIconic(window) != 0;
        }
    };
    // ShowWindow does not report that Windows or the program itself refused the change.
    for (int attempt = 0; attempt < 20 && !isDone(); ++attempt) Sleep(50);
    if (!isDone()) fail(std::format("the window did not {} (administrator window, or the app does not allow it)", args.command()));
    return finish(actionResult(args, window, true), true);
}

int runMove(const Args& args) {
    if ((args.has("w") && args.has("client-w")) || (args.has("h") && args.has("client-h")))
        fail("give the size either as --w/--h or as --client-w/--client-h");
    if (!args.has("x") && !args.has("y") && !args.has("w") && !args.has("h") && !args.has("client-w") && !args.has("client-h"))
        fail("move needs at least one of --x, --y, --w, --h, --client-w, --client-h");
    const HWND window = requireWindow(args);
    requireResponding(window);
    requireNotMinimized(window);
    if (IsZoomed(window)) ShowWindow(window, SW_SHOWNOACTIVATE); // first, so that the unchanged values are those of the normal size

    RECT rect{};
    GetWindowRect(window, &rect);
    const SIZE client = clientSize(window);
    const int borderWidth = rect.right - rect.left - client.cx, borderHeight = rect.bottom - rect.top - client.cy;
    // --x, --y, --w and --h mean the visible frame, as "rect" does in every result. Windows itself counts the invisible
    // resize borders as well.
    const RECT frame = frameRect(window);
    const int hiddenWidth = (rect.right - rect.left) - (frame.right - frame.left);
    const int hiddenHeight = (rect.bottom - rect.top) - (frame.bottom - frame.top);
    const int width = args.has("client-w") ? *args.integer("client-w") + borderWidth : args.integer("w", frame.right - frame.left) + hiddenWidth;
    const int height = args.has("client-h") ? *args.integer("client-h") + borderHeight : args.integer("h", frame.bottom - frame.top) + hiddenHeight;
    POINT position{args.integer("x", frame.left) + rect.left - frame.left, args.integer("y", frame.top) + rect.top - frame.top};
    if (GetWindowLongPtrW(window, GWL_STYLE) & WS_CHILD) { // child positions are relative to the parent
        if (!args.has("x") && !args.has("y")) position = toClient(GetParent(window), position);
        else if (!args.has("x") || !args.has("y")) fail("give both --x and --y to move a child control");
    }
    if (!SetWindowPos(window, nullptr, position.x, position.y, width, height, SWP_NOZORDER | SWP_NOACTIVATE))
        fail("Windows did not let the window move (administrator window?)");
    return finish(actionResult(args, window, true), true);
}

int runTopmost(const Args& args) {
    const HWND window = requireWindow(args);
    requireResponding(window);
    if (!SetWindowPos(window, args.action() == "on" ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
        fail("Windows did not let the window change its order (administrator window?)");
    return finish(actionResult(args, window, true), true);
}

int runKill(const Args& args) {
    const HWND window = requireWindow(args);
    const DWORD pid = windowProcess(window);
    const std::wstring name = processName(pid);
    if (!args.has("force"))
        fail(std::format("kill ends the whole process {} ({}) and unsaved work is lost; run it again with --force once the user has agreed",
                         toUtf8(name), pid));
    const UniqueHandle process(OpenProcess(PROCESS_TERMINATE, FALSE, pid));
    if (!process || !TerminateProcess(process.get(), 1)) fail("Windows did not allow ending the process (administrator or protected process)");
    printLine(Json::object().set("ok", true).set("pid", pid).set("process", name));
    return 0;
}
