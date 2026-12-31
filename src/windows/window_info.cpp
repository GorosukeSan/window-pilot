#include "windows/window_info.h"

#include <algorithm>

#include <windows.h>
#include <dwmapi.h>

#include "core/error.h"
#include "core/process.h"

std::wstring windowTitle(HWND window) {
    std::wstring title(GetWindowTextLengthW(window) + 1, L'\0');
    title.resize(std::max(GetWindowTextW(window, title.data(), static_cast<int>(title.size())), 0));
    return title;
}

std::wstring windowClass(HWND window) {
    wchar_t name[257]; // class names have at most 256 characters
    return std::wstring(name, std::max(GetClassNameW(window, name, static_cast<int>(std::size(name))), 0));
}

DWORD windowProcess(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    return pid;
}

SIZE clientSize(HWND window) {
    RECT client{};
    GetClientRect(window, &client);
    return {client.right, client.bottom};
}

POINT toClient(HWND window, POINT screen) {
    ScreenToClient(window, &screen);
    return screen;
}

POINT toScreen(HWND window, POINT client) {
    ClientToScreen(window, &client);
    return client;
}

RECT clientRectOnScreen(HWND window) {
    const SIZE size = clientSize(window);
    const POINT origin = toScreen(window, {0, 0});
    return {origin.x, origin.y, origin.x + size.cx, origin.y + size.cy};
}

RECT frameRect(HWND window) {
    RECT rect{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &rect, sizeof(rect)))) GetWindowRect(window, &rect);
    return rect;
}

bool isModalBlocked(HWND window) { return IsWindowVisible(window) && !IsWindowEnabled(window); }

Json windowJson(HWND window) {
    const DWORD pid = windowProcess(window);
    Json json = Json::object()
                    .set("hwnd", handleJson(window))
                    .set("pid", pid)
                    .set("process", processName(pid))
                    .set("title", windowTitle(window))
                    .set("class", windowClass(window))
                    .set("rect", rectJson(frameRect(window)))
                    .set("client", rectJson(clientRectOnScreen(window)))
                    .set("visible", IsWindowVisible(window) != 0)
                    .set("enabled", IsWindowEnabled(window) != 0)
                    .set("minimized", IsIconic(window) != 0)
                    .set("maximized", IsZoomed(window) != 0)
                    .set("foreground", GetForegroundWindow() == window);
    if (const HWND owner = GetWindow(window, GW_OWNER)) json.set("owner", handleJson(owner));
    if (IsHungAppWindow(window)) json.set("hung", true);
    return json;
}

Json windowDetailsJson(HWND window) {
    const DWORD pid = windowProcess(window);
    const auto elevated = isElevated(pid);
    Json json = windowJson(window);
    json.set("topmost", (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0)
        .set("dpi", GetDpiForWindow(window))
        .set("path", processPath(pid))
        .set("elevated", elevated ? Json(*elevated) : Json());
    if (elevated.value_or(false) && !isSelfElevated())
        json.set("input_blocked", "the target runs as administrator: Windows blocks mouse and key input from this tool");
    if (const HWND root = GetAncestor(window, GA_ROOT); root != window) json.set("root", handleJson(root));
    if (const HWND rootOwner = GetAncestor(window, GA_ROOTOWNER); rootOwner != window) json.set("root_owner", handleJson(rootOwner));
    return json;
}

void requireNotMinimized(HWND window) {
    if (IsIconic(GetAncestor(window, GA_ROOT))) fail("the window is minimized; use restore first");
}
