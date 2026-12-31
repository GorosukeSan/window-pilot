#include <algorithm>
#include <format>
#include <thread>

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include "commands/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/handles.h"
#include "core/output.h"
#include "core/process.h"
#include "core/text.h"
#include "windows/selector.h"
#include "windows/window_info.h"

namespace {

// ---- status ----------------------------------------------------------------------------------------------

Json isLockedJson() {
    WTSINFOEXW* info = nullptr;
    DWORD size = 0;
    if (!WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, WTSSessionInfoEx, reinterpret_cast<LPWSTR*>(&info), &size))
        return nullptr;
    const LONG flags = info->Level == 1 ? info->Data.WTSInfoExLevel1.SessionFlags : WTS_SESSIONSTATE_UNKNOWN;
    WTSFreeMemory(info);
    if (flags == WTS_SESSIONSTATE_LOCK) return true;
    if (flags == WTS_SESSIONSTATE_UNLOCK) return false;
    return nullptr;
}

Json sessionJson() {
    Json session = Json::object().set("locked", isLockedJson());
    const UniqueDesktop desktop(OpenInputDesktop(0, FALSE, GENERIC_READ));
    if (!desktop)
        return session.set("input_desktop", nullptr).set("note", "the screen is locked or a UAC prompt is open: --send does not work now");
    wchar_t name[128] = L"";
    GetUserObjectInformationW(desktop.get(), UOI_NAME, name, sizeof(name), nullptr);
    return session.set("input_desktop", name);
}

double idleSeconds() {
    LASTINPUTINFO info{.cbSize = sizeof(info)};
    GetLastInputInfo(&info);
    const DWORD idle = GetTickCount() - info.dwTime; // both are 32-bit counters, so the difference survives their overflow
    return static_cast<double>(idle) / 1000;
}

Json monitorsJson() {
    Json monitors = Json::array();
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, LPRECT rect, LPARAM list) -> BOOL {
            MONITORINFO info{.cbSize = sizeof(info)};
            GetMonitorInfoW(monitor, &info);
            reinterpret_cast<Json*>(list)->push(
                Json::object().set("rect", rectJson(*rect)).set("primary", (info.dwFlags & MONITORINFOF_PRIMARY) != 0));
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&monitors));
    return monitors;
}

Json powerJson() {
    SYSTEM_POWER_STATUS status{};
    if (!GetSystemPowerStatus(&status)) return nullptr;
    constexpr BYTE kUnknown = 255; // also reported by PCs without a battery
    return Json::object()
        .set("ac", status.ACLineStatus == 1)
        .set("battery_percent", status.BatteryLifePercent == kUnknown ? Json() : Json(status.BatteryLifePercent));
}

// ---- clipboard -------------------------------------------------------------------------------------------

class ClipboardScope {
public:
    ClipboardScope() {
        // Another program may hold the clipboard for a moment.
        for (int attempt = 0; attempt < 10; ++attempt) {
            if (OpenClipboard(nullptr)) return;
            Sleep(50);
        }
        fail("the clipboard is in use by another program");
    }
    ~ClipboardScope() { CloseClipboard(); }
    ClipboardScope(const ClipboardScope&) = delete;
    ClipboardScope& operator=(const ClipboardScope&) = delete;
};

Json readClipboard(size_t maxLength) {
    const ClipboardScope clipboard;
    const HANDLE data = GetClipboardData(CF_UNICODETEXT);
    const auto* text = data ? static_cast<const wchar_t*>(GlobalLock(data)) : nullptr;
    if (!text) return Json::object().set("text", nullptr).set("note", "there is no text on the clipboard");
    const std::wstring all = text;
    GlobalUnlock(data);
    Json result = Json::object().set("text", all.substr(0, maxLength)).set("length", all.size());
    if (all.size() > maxLength) result.set("truncated", true);
    return result;
}

void writeClipboard(const std::wstring& text) {
    using UniqueGlobal = Unique<HGLOBAL, [](HGLOBAL memory) { GlobalFree(memory); }>;
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    UniqueGlobal memory(GlobalAlloc(GMEM_MOVEABLE, bytes));
    if (!memory) fail("not enough memory for the clipboard text");
    memcpy(GlobalLock(memory.get()), text.c_str(), bytes);
    GlobalUnlock(memory.get());

    const ClipboardScope clipboard;
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, memory.get())) fail("Windows did not accept the clipboard text");
    memory.release(); // the clipboard owns it now
}

} // namespace

int runStatus(const Args& args) {
    SYSTEMTIME now;
    GetLocalTime(&now);
    POINT cursor{};
    GetCursorPos(&cursor);
    const HWND foreground = GetForegroundWindow();
    Json result = Json::object()
                      .set("ok", true)
                      .set("time", std::format("{:04}-{:02}-{:02} {:02}:{:02}:{:02}", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond))
                      .set("session", sessionJson())
                      .set("idle_seconds", idleSeconds())
                      .set("foreground", foreground ? windowJson(foreground) : Json())
                      .set("cursor", pointJson(cursor))
                      .set("monitors", monitorsJson())
                      .set("power", powerJson())
                      .set("self_elevated", isSelfElevated());

    Json hung = Json::array(), blocked = Json::array();
    for (const HWND window : findWindows({})) {
        if (IsHungAppWindow(window)) hung.push(windowJson(window));
        else if (isModalBlocked(window) && !GetWindow(window, GW_OWNER)) blocked.push(windowJson(window));
    }
    result.set("hung_windows", std::move(hung)).set("modal_blocked_windows", std::move(blocked));

    if (const Selector selector = Selector::fromArgs(args); !selector.isEmpty()) {
        Json windows = Json::array();
        for (const HWND window : findWindows(selector)) windows.push(windowJson(window).set("modal_blocked", isModalBlocked(window)));
        result.set("windows", std::move(windows));
    }
    printLine(result);
    return 0;
}

int runAwake(const Args& args) {
    const double minutes = args.real("minutes", 60);
    const bool display = args.has("display");
    if (!SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | (display ? ES_DISPLAY_REQUIRED : 0)))
        fail("Windows did not accept the request to stay awake");
    printLine(Json::object().set("ok", true).set("state", "awake").set("minutes", minutes).set("display", display));
    Sleep(static_cast<DWORD>(minutes * 60'000));
    SetThreadExecutionState(ES_CONTINUOUS);
    printLine(Json::object().set("ok", true).set("state", "released"));
    return 0;
}

int runClip(const Args& args) {
    Json result = Json::object().set("ok", true);
    if (args.action() == "get") {
        if (args.has("text")) fail("clip get takes no --text");
        result.merge(readClipboard(args.integer("max", 20'000)));
    } else {
        if (!args.has("text")) fail("clip set needs --text");
        if (args.has("max")) fail("clip set takes no --max");
        writeClipboard(args.text("text"));
        result.set("length", args.text("text").size());
    }
    printLine(result);
    return 0;
}

int runLaunch(const Args& args) {
    if (!args.has("path")) fail("launch needs --path: a program or a document");
    const std::wstring path = args.text("path"), arguments = args.text("args"), folder = args.text("cwd");
    SHELLEXECUTEINFOW info{.cbSize = sizeof(info)};
    // Without NO_UI a wrong path opens an error box that nobody is there to close.
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_FLAG_NO_UI | SEE_MASK_NOASYNC;
    info.lpFile = path.c_str();
    info.lpParameters = arguments.empty() ? nullptr : arguments.c_str();
    info.lpDirectory = folder.empty() ? nullptr : folder.c_str();
    info.nShow = SW_SHOWNORMAL;
    DWORD error = ERROR_SUCCESS;
    std::thread([&] { // shell extensions may insist on an apartment of their own
        const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (!ShellExecuteExW(&info)) error = GetLastError();
        if (SUCCEEDED(com)) CoUninitialize();
    }).join();
    if (error) fail(std::format("could not start {} (Windows error {})", toUtf8(path), error));

    const UniqueHandle process(info.hProcess);
    const double timeout = args.real("window-timeout", 15);
    Json result = Json::object().set("ok", true).set("pid", process ? Json(GetProcessId(process.get())) : Json());
    if (!process) {
        result.set("note", "the document was handed to a program that was already running; find its window with list");
    } else if (timeout > 0) {
        const ULONGLONG deadline = GetTickCount64() + static_cast<ULONGLONG>(timeout * 1000);
        std::vector<HWND> windows;
        while ((windows = visibleWindowsOf(GetProcessId(process.get()))).empty() && GetTickCount64() < deadline) Sleep(200);
        if (!windows.empty()) result.set("window", windowJson(windows.front()));
        else result.set("note", "no window from this process yet; it may have handed over to another process, so look with list --process");
    }
    printLine(result);
    return 0;
}
