// A small program window for trying out the other commands. It writes every input message it gets to a JSON Lines
// file, so a test can check what really arrived.

#include <map>
#include <optional>

#include "commands/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/handles.h"
#include "core/output.h"
#include "core/text.h"
#include "windows/window_info.h"

namespace {

constexpr const wchar_t* kMainClass = L"WindowPilotCliTest";
constexpr const wchar_t* kDialogClass = L"WindowPilotCliTestDialog";
constexpr const wchar_t* kMenuClass = L"WindowPilotCliTestMenu";
constexpr UINT_PTR kExitTimer = 1;

enum ControlId { kOk = 1, kCancel, kEdit, kLabel, kOpenDialog, kOpenMenu, kPassword };

class TestWindow {
public:
    explicit TestWindow(const Args& args)
        : logPath_(args.has("log") ? absolutePath(args.text("log")) : dataFolder() / L"testwindow.jsonl"),
          log_(openLog(logPath_, false)), logMoves_(args.has("log-moves")) {
        for (const wchar_t* name : {kMainClass, kDialogClass, kMenuClass}) {
            WNDCLASSW definition{};
            definition.style = CS_DBLCLKS;
            definition.lpfnWndProc = &TestWindow::dispatch;
            definition.hInstance = GetModuleHandleW(nullptr);
            definition.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            definition.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
            definition.lpszClassName = name;
            if (!RegisterClassW(&definition)) fail("cannot register the test window class");
        }
        const std::wstring title = args.has("title") ? args.text("title") : L"Window Pilot Test";
        main_ = create(kMainClass, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, args.integer("x", 100), args.integer("y", 100), 640, 420, nullptr);
        addControl(main_, L"BUTTON", L"OK", kOk, 20, 20, 100, 32);
        addControl(main_, L"BUTTON", L"Cancel", kCancel, 130, 20, 100, 32);
        addControl(main_, L"EDIT", L"", kEdit, 250, 22, 300, 28, WS_BORDER | ES_AUTOHSCROLL);
        addControl(main_, L"STATIC", L"Every click and key is logged.", kLabel, 20, 64, 520, 20);
        addControl(main_, L"BUTTON", L"Open dialog", kOpenDialog, 20, 100, 150, 32);
        addControl(main_, L"BUTTON", L"Open menu", kOpenMenu, 180, 100, 150, 32);
        addControl(main_, L"EDIT", L"", kPassword, 340, 102, 210, 28, WS_BORDER | ES_AUTOHSCROLL | ES_PASSWORD);
        show(main_, args.has("behind") ? HWND_BOTTOM : HWND_TOP);
        SetTimer(main_, kExitTimer, static_cast<UINT>(args.real("seconds", 300) * 1000), nullptr);
        printLine(Json::object()
                      .set("ok", true)
                      .set("hwnd", handleJson(main_))
                      .set("pid", GetCurrentProcessId())
                      .set("log", logPath_.native()));
    }

    int run() {
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) {
            logMessage(message);
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        return 0;
    }

private:
    HWND create(const wchar_t* className, const wchar_t* title, DWORD style, int x, int y, int width, int height, HWND owner) {
        const HWND window = CreateWindowExW(0, className, title, style, x, y, width, height, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!window) fail("cannot create the test window");
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        return window;
    }

    static void addControl(HWND parent, const wchar_t* className, const wchar_t* text, ControlId id, int x, int y, int width, int height,
                           DWORD style = 0) {
        CreateWindowW(className, text, WS_CHILD | WS_VISIBLE | style, x, y, width, height, parent,
                      reinterpret_cast<HMENU>(static_cast<UINT_PTR>(id)), nullptr, nullptr);
    }

    // SetWindowPos never takes the focus. The first ShowWindow of a process would follow the wishes of its launcher.
    static void show(HWND window, HWND insertAfter) {
        SetWindowPos(window, insertAfter, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    // Directly above the main window, which may itself be behind other programs.
    void showAboveMain(HWND window) const {
        HWND above = GetWindow(main_, GW_HWNDPREV);
        if (above == window) above = GetWindow(window, GW_HWNDPREV);
        show(window, above ? above : HWND_TOP);
        if (!IsWindowVisible(window)) show(window, HWND_TOP); // Windows does not insert below some system windows
    }

    void openDialog() {
        const POINT position = toScreen(main_, {60, 150});
        const HWND dialog = create(kDialogClass, L"Window Pilot Test Dialog", WS_POPUP | WS_CAPTION | WS_SYSMENU, position.x, position.y, 300, 150, main_);
        addControl(dialog, L"STATIC", L"Save the changes?", kLabel, 20, 16, 240, 20);
        addControl(dialog, L"BUTTON", L"OK", kOk, 20, 50, 100, 32);
        EnableWindow(main_, FALSE); // this is what makes a dialog modal
        showAboveMain(dialog);
    }

    // Like a real dropdown: a separate window without a title that sticks out of the main window.
    void openMenu() {
        const POINT position = toScreen(main_, {560, 140});
        showAboveMain(create(kMenuClass, L"", WS_POPUP | WS_BORDER, position.x, position.y, 200, 90, main_));
    }

    void log(const Json& event) { log_ << event.dump() << '\n' << std::flush; }

    void logMessage(const MSG& message) {
        static const std::map<UINT, const char*> kNames = {
            {WM_MOUSEMOVE, "mousemove"},   {WM_LBUTTONDOWN, "ldown"}, {WM_LBUTTONUP, "lup"},     {WM_LBUTTONDBLCLK, "ldbl"},
            {WM_RBUTTONDOWN, "rdown"},     {WM_RBUTTONUP, "rup"},     {WM_RBUTTONDBLCLK, "rdbl"}, {WM_MBUTTONDOWN, "mdown"},
            {WM_MBUTTONUP, "mup"},         {WM_MBUTTONDBLCLK, "mdbl"}, {WM_MOUSEWHEEL, "wheel"}, {WM_MOUSEHWHEEL, "hwheel"},
            {WM_KEYDOWN, "keydown"},       {WM_KEYUP, "keyup"},       {WM_SYSKEYDOWN, "syskeydown"}, {WM_SYSKEYUP, "syskeyup"},
            {WM_CHAR, "char"},
        };
        const auto name = kNames.find(message.message);
        if (name == kNames.end() || (message.message == WM_MOUSEMOVE && !logMoves_)) return;
        Json event = Json::object().set("event", name->second).set("class", windowClass(message.hwnd));
        const int x = static_cast<short>(LOWORD(message.lParam)), y = static_cast<short>(HIWORD(message.lParam));
        if (message.message == WM_MOUSEWHEEL || message.message == WM_MOUSEHWHEEL) event.set("delta", GET_WHEEL_DELTA_WPARAM(message.wParam));
        else if (message.message == WM_CHAR) event.set("code", message.wParam);
        else if (message.message >= WM_MOUSEFIRST && message.message <= WM_MOUSELAST) event.set("x", x).set("y", y).set("held", message.wParam);
        else event.set("key", message.wParam);
        log(event);
    }

    void onCommand(HWND window, int id, int code) {
        if (code == EN_CHANGE && id == kEdit) {
            log(Json::object().set("event", "edit").set("text", windowTitle(GetDlgItem(window, id))));
        } else if (code == BN_CLICKED) {
            log(Json::object().set("event", "button").set("id", id).set("class", windowClass(window)));
            if (id == kOpenDialog) openDialog();
            if (id == kOpenMenu) openMenu();
            if (id == kOk && window != main_) DestroyWindow(window);
        }
    }

    void paint(HWND window) {
        PAINTSTRUCT paint;
        const HDC dc = BeginPaint(window, &paint);
        if (window == main_ && lastClick_) {
            const UniqueBrush red(CreateSolidBrush(RGB(230, 30, 30)));
            const RECT spot{lastClick_->x - 8, lastClick_->y - 8, lastClick_->x + 8, lastClick_->y + 8};
            FillRect(dc, &spot, red.get());
        }
        if (windowClass(window) == kMenuClass) {
            const UniqueBrush blue(CreateSolidBrush(RGB(0, 90, 200)));
            const RECT entry{10, 10, 180, 40};
            FillRect(dc, &entry, blue.get());
        }
        EndPaint(window, &paint);
    }

    LRESULT handle(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        switch (message) {
        case WM_COMMAND: onCommand(window, LOWORD(wParam), HIWORD(wParam)); return 0;
        case WM_LBUTTONDOWN:
            if (window == main_) {
                lastClick_ = POINT{static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam))};
                InvalidateRect(window, nullptr, TRUE);
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && window != main_) DestroyWindow(window);
            return 0;
        case WM_TIMER: DestroyWindow(main_); return 0;
        case WM_PAINT: paint(window); return 0;
        case WM_DESTROY:
            if (window == main_) PostQuitMessage(0);
            else EnableWindow(main_, TRUE);
            return 0;
        default: return DefWindowProcW(window, message, wParam, lParam);
        }
    }

    static LRESULT CALLBACK dispatch(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<TestWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->handle(window, message, wParam, lParam) : DefWindowProcW(window, message, wParam, lParam);
    }

    std::filesystem::path logPath_;
    std::ofstream log_;
    bool logMoves_;
    HWND main_ = nullptr;
    std::optional<POINT> lastClick_;
};

} // namespace

int runTestWindow(const Args& args) { return TestWindow(args).run(); }
