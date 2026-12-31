#include "input/real_input.h"

#include <format>
#include <mutex>

#include "core/error.h"
#include "core/handles.h"
#include "core/process.h"
#include "core/text.h"
#include "windows/foreground.h"
#include "windows/window_info.h"

namespace {

bool trySend(INPUT input) { return SendInput(1, &input, sizeof(input)) == 1; }

void send(INPUT input) {
    if (!trySend(input)) fail("Windows did not accept the input (the screen may have been locked, or an administrator window is in front)");
}

INPUT mouseInput(DWORD flags, int data = 0) {
    INPUT input{.type = INPUT_MOUSE};
    input.mi.dwFlags = flags;
    input.mi.mouseData = static_cast<DWORD>(data);
    return input;
}

INPUT buttonInput(MouseButton button, bool down) {
    // Windows swaps the buttons of these events for left-handed users, just as it does for a real mouse.
    if (GetSystemMetrics(SM_SWAPBUTTON)) {
        if (button == MouseButton::Left) button = MouseButton::Right;
        else if (button == MouseButton::Right) button = MouseButton::Left;
    }
    switch (button) {
    case MouseButton::Right: return mouseInput(down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP);
    case MouseButton::Middle: return mouseInput(down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP);
    default: return mouseInput(down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP);
    }
}

INPUT keyInput(WORD key, bool down) {
    INPUT input{.type = INPUT_KEYBOARD};
    input.ki.wVk = key;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (down ? 0 : KEYEVENTF_KEYUP) | (isExtendedKey(key) ? KEYEVENTF_EXTENDEDKEY : 0);
    return input;
}

INPUT characterInput(wchar_t character, bool down) {
    INPUT input{.type = INPUT_KEYBOARD};
    input.ki.wScan = character;
    input.ki.dwFlags = KEYEVENTF_UNICODE | (down ? 0 : KEYEVENTF_KEYUP);
    return input;
}

// Everything that has to be undone when this program stops half way: buttons and keys that are down, and the place
// of the cursor. Ctrl+C is handled on another thread, hence the lock.
class PendingInput {
public:
    static PendingInput& instance() {
        static auto* pending = new PendingInput; // never destroyed: the handler may run while the program is ending
        return *pending;
    }

    void press(const INPUT& down, const INPUT& up) {
        const std::lock_guard lock(mutex_);
        send(down);
        releases_.push_back(up);
    }
    void releaseAll() {
        const std::lock_guard lock(mutex_);
        undoPresses();
    }
    void keepPressed() {
        const std::lock_guard lock(mutex_);
        releases_.clear();
    }
    void setCursorHome(std::optional<POINT> home) {
        const std::lock_guard lock(mutex_);
        cursorHome_ = home;
    }
    void moveCursorHome() {
        const std::lock_guard lock(mutex_);
        undoMove();
    }

private:
    PendingInput() { SetConsoleCtrlHandler(&PendingInput::onStop, TRUE); }

    static BOOL WINAPI onStop(DWORD) {
        PendingInput& pending = instance();
        pending.mutex_.lock(); // stays locked, so that the main thread presses nothing more before the process ends
        pending.undoPresses();
        pending.undoMove();
        return FALSE; // Windows then ends the process as usual
    }

    void undoPresses() {
        for (; !releases_.empty(); releases_.pop_back()) trySend(releases_.back());
    }
    void undoMove() {
        if (cursorHome_) SetCursorPos(cursorHome_->x, cursorHome_->y);
        cursorHome_.reset();
    }

    std::mutex mutex_;
    std::vector<INPUT> releases_;
    std::optional<POINT> cursorHome_;
};

// Keeps keys down for one shortcut. A Ctrl key that stays down would affect everything the user does next.
class HeldKeys {
public:
    ~HeldKeys() { PendingInput::instance().releaseAll(); }
    void press(WORD key) { PendingInput::instance().press(keyInput(key, true), keyInput(key, false)); }
};

void requireForeground(HWND window) {
    if (!isForeground(window)) fail("the target is no longer in front; the remaining keys were not typed because another app would get them");
}

} // namespace

void prepareRealInput(HWND window, bool activate) {
    if (isElevated(windowProcess(window)).value_or(false) && !isSelfElevated())
        fail("the target runs as administrator: Windows blocks input from this tool, so the user has to do it");
    const UniqueDesktop desktop(OpenInputDesktop(0, FALSE, GENERIC_READ));
    if (!desktop) fail("real input is not possible while the screen is locked or a UAC prompt is open; try without --send");
    if (activate && !bringToFront(window)) fail("Windows did not let the window come to the front; nothing was sent");
}

void requireKeyboardFocus(HWND window) {
    GUITHREADINFO info{.cbSize = sizeof(info)};
    const bool known = GetGUIThreadInfo(GetWindowThreadProcessId(window, nullptr), &info) != 0;
    if (known && info.hwndFocus && (info.hwndFocus == window || IsChild(window, info.hwndFocus))) return;
    fail("this control does not have the keyboard focus, so real keys would go somewhere else; click it first with mouse click --send, or leave out --send");
}

RealPointer::RealPointer(HWND window, RealPointerOptions options) : window_(window), options_(options) {
    POINT original{};
    if (options_.restoreCursor && GetCursorPos(&original)) PendingInput::instance().setCursorHome(original);
}

RealPointer::~RealPointer() {
    PendingInput::instance().releaseAll();
    if (options_.restoreCursor) {
        Sleep(options_.settleMs);
        PendingInput::instance().moveCursorHome();
    }
}

void RealPointer::requireUncovered(POINT client) const {
    if (options_.allowCovered) return;
    const HWND hit = GetAncestor(WindowFromPoint(toScreen(window_, client)), GA_ROOT);
    if (hit == GetAncestor(window_, GA_ROOT)) return;
    // An open menu or dropdown is a window of its own, and clicking its entries is the point of opening it.
    const bool ownMenu = hit && windowProcess(hit) == windowProcess(window_) && windowTitle(hit).empty();
    if (ownMenu) return;
    const std::string cover = hit ? std::format("{} \"{}\"", toUtf8(processName(windowProcess(hit))), toUtf8(windowTitle(hit))) : "nothing visible";
    fail(std::format("point ({},{}) is covered by another window ({}), which would get the click; move it away or leave out --send",
                     client.x, client.y, cover));
}

void RealPointer::moveTo(POINT client) {
    const POINT screen = toScreen(window_, client);
    if (!SetCursorPos(screen.x, screen.y)) fail("Windows did not let the cursor move");
    send(mouseInput(MOUSEEVENTF_MOVE)); // SetCursorPos alone does not always produce a mouse move message
}

void RealPointer::press(MouseButton button, bool secondOfDoubleClick) {
    Sleep(secondOfDoubleClick ? 40 : 30); // lets the app notice the hover, or the first click, before the button goes down
    PendingInput::instance().press(buttonInput(button, true), buttonInput(button, false));
    held_ = button;
    Sleep(20); // some apps poll the button state and miss a shorter click
}

void RealPointer::release(MouseButton button) {
    if (held_ == button) PendingInput::instance().releaseAll();
    else send(buttonInput(button, false)); // pressed by an earlier "mouse down"
    held_.reset();
}

void RealPointer::wheel(int delta, bool horizontal) { send(mouseInput(horizontal ? MOUSEEVENTF_HWHEEL : MOUSEEVENTF_WHEEL, delta)); }

void RealPointer::leaveAsIs() {
    PendingInput::instance().keepPressed();
    PendingInput::instance().setCursorHome(std::nullopt);
    options_.restoreCursor = false;
}

void sendKeys(HWND window, const std::vector<KeyStroke>& strokes, int gapMs) {
    for (const KeyStroke& stroke : strokes) {
        requireForeground(window);
        {
            HeldKeys held;
            for (const WORD modifier : stroke.modifiers) held.press(modifier);
            held.press(stroke.key);
        }
        Sleep(gapMs);
    }
}

void sendText(HWND window, std::wstring_view text, int gapMs) {
    for (const wchar_t c : text) {
        requireForeground(window);
        for (const bool down : {true, false}) send(c == L'\n' ? keyInput(VK_RETURN, down) : characterInput(c, down));
        if (gapMs) Sleep(gapMs);
    }
}
