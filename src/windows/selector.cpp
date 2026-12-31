#include "windows/selector.h"

#include <format>

#include <windows.h>
#include <dwmapi.h>

#include "core/error.h"
#include "core/process.h"
#include "core/text.h"
#include "windows/window_info.h"

namespace {

std::wstring withoutExe(std::wstring name) {
    if (name.size() > 4 && equalsIgnoreCase(name.substr(name.size() - 4), L".exe")) name.resize(name.size() - 4);
    return name;
}

// Hidden helper windows, zero-size message windows and cloaked windows (suspended store apps,
// other virtual desktops) all exist without anybody seeing them.
bool isOnScreen(HWND window) {
    if (!IsWindowVisible(window)) return false;
    RECT rect{};
    GetWindowRect(window, &rect);
    if (rect.right - rect.left <= 1 || rect.bottom - rect.top <= 1) return false;
    BOOL cloaked = FALSE;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
    return !cloaked;
}

bool matches(HWND window, const Selector& selector) {
    const DWORD pid = windowProcess(window);
    if (selector.pid && pid != selector.pid) return false;
    if (!selector.className.empty() && !equalsIgnoreCase(windowClass(window), selector.className)) return false;
    if (!selector.title.empty()) {
        const std::wstring title = windowTitle(window);
        if (selector.exactTitle ? !equalsIgnoreCase(title, selector.title) : !containsIgnoreCase(title, selector.title)) return false;
    }
    return selector.process.empty() || containsIgnoreCase(withoutExe(processName(pid)), withoutExe(selector.process));
}

std::vector<HWND> topLevelWindows() {
    std::vector<HWND> windows;
    EnumWindows(
        [](HWND window, LPARAM list) -> BOOL {
            reinterpret_cast<std::vector<HWND>*>(list)->push_back(window);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&windows));
    return windows; // EnumWindows goes from front to back
}

} // namespace

Selector Selector::fromArgs(const Args& args) {
    Selector selector;
    if (args.has("hwnd")) {
        const auto value = parseUnsigned(args.text("hwnd"));
        if (!value || !*value) fail("--hwnd expects a window handle such as 0x1A2B, got \"" + toUtf8(args.text("hwnd")) + "\"");
        selector.window = reinterpret_cast<HWND>(static_cast<uintptr_t>(*value));
    }
    selector.pid = static_cast<DWORD>(args.integer("pid", 0));
    selector.process = args.text("process");
    selector.title = args.text("title");
    selector.className = args.text("class");
    selector.exactTitle = args.has("exact");
    selector.includeHidden = args.has("include-hidden");
    if (args.isDeclared("index")) selector.index = args.integer("index", 0); // not for commands that take every match
    return selector;
}

std::vector<HWND> findWindows(const Selector& selector) {
    std::vector<HWND> found;
    if (selector.window) {
        // A handle names a window outright, so hidden windows and child controls are fine here.
        if (IsWindow(selector.window) && matches(selector.window, selector)) found.push_back(selector.window);
        return found;
    }
    for (const HWND window : topLevelWindows())
        if ((selector.includeHidden || isOnScreen(window)) && matches(window, selector)) found.push_back(window);
    return found;
}

HWND requireWindow(const Selector& selector) {
    if (selector.isEmpty()) fail("no target window: give --hwnd, --pid, --process, --title or --class");
    const auto found = findWindows(selector);
    if (found.empty()) fail("no window matches the selector");
    if (selector.index >= static_cast<int>(found.size())) fail(std::format("--index {} is out of range ({} matches)", selector.index, found.size()));
    return found[selector.index];
}

HWND requireWindow(const Args& args) { return requireWindow(Selector::fromArgs(args)); }

std::vector<HWND> visibleWindowsOf(DWORD pid) {
    Selector selector;
    selector.pid = pid;
    return findWindows(selector);
}

std::vector<HWND> windowsInFrontOf(HWND window, bool titledToo) {
    const HWND root = GetAncestor(window, GA_ROOT);
    std::vector<HWND> inFront;
    for (const HWND other : visibleWindowsOf(windowProcess(window))) {
        if (other == root) break;
        if (titledToo || windowTitle(other).empty()) inFront.push_back(other);
    }
    return inFront;
}

Json dialogsJson(HWND mainWindow) {
    const auto area = [](HWND window) {
        const RECT rect = frameRect(window);
        return static_cast<long long>(rect.right - rect.left) * (rect.bottom - rect.top);
    };
    const HWND root = GetAncestor(mainWindow, GA_ROOT);
    Json dialogs = Json::array();
    for (const HWND window : visibleWindowsOf(windowProcess(root))) {
        if (window == root) continue;
        std::string kind = GetWindow(window, GW_OWNER) ? "owned" : area(window) < area(root) / 3 ? "popup" : "window";
        if (GetForegroundWindow() == window) kind += "+foreground";
        dialogs.push(windowJson(window).set("kind", kind));
    }
    return dialogs;
}
