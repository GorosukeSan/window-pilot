#include "input/post_input.h"

#include <algorithm>

#include "core/error.h"
#include "windows/window_info.h"

namespace {

void postOrFail(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (PostMessageW(window, message, wParam, lParam)) return;
    switch (GetLastError()) {
    case ERROR_ACCESS_DENIED: fail("Windows blocked the input: the target runs as administrator and this tool does not");
    case ERROR_NOT_ENOUGH_QUOTA: fail("the message queue of the target is full: it is not keeping up, so use a larger --gap-ms");
    default: fail("the window closed before all input was delivered");
    }
}

HWND deepestChildAt(HWND window, POINT client) {
    for (;;) {
        const HWND child = ChildWindowFromPointEx(window, client, CWP_SKIPINVISIBLE | CWP_SKIPTRANSPARENT | CWP_SKIPDISABLED);
        if (!child || child == window) return window;
        MapWindowPoints(window, child, &client, 1);
        window = child;
    }
}

struct ButtonMessages {
    UINT down, up, doubleClick;
    WPARAM heldFlag;
};

ButtonMessages messagesFor(MouseButton button) {
    switch (button) {
    case MouseButton::Right: return {WM_RBUTTONDOWN, WM_RBUTTONUP, WM_RBUTTONDBLCLK, MK_RBUTTON};
    case MouseButton::Middle: return {WM_MBUTTONDOWN, WM_MBUTTONUP, WM_MBUTTONDBLCLK, MK_MBUTTON};
    default: return {WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, MK_LBUTTON};
    }
}

void postKey(HWND window, WORD key, bool down, bool withAlt) {
    LPARAM lParam = 1 | (static_cast<LPARAM>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC)) << 16);
    if (isExtendedKey(key)) lParam |= 1 << 24;
    if (withAlt) lParam |= 1 << 29;
    if (!down) lParam |= 0xC0000000; // was down before, is being released
    const UINT message = withAlt ? (down ? WM_SYSKEYDOWN : WM_SYSKEYUP) : (down ? WM_KEYDOWN : WM_KEYUP);
    postOrFail(window, message, key, lParam);
}

} // namespace

void PostPointer::post(UINT message, WPARAM wParam) {
    // While a button is down, a real mouse keeps talking to the control it was pressed on. Without this,
    // dragging a slider thumb out of its track would end on the wrong control.
    if (!held_) receiver_ = deepestChildAt(window_, position_);
    POINT local = position_;
    MapWindowPoints(window_, receiver_, &local, 1);
    postOrFail(receiver_, message, wParam, MAKELPARAM(local.x, local.y));
}

void PostPointer::moveTo(POINT client) {
    position_ = client;
    post(WM_MOUSEMOVE, held_ ? messagesFor(*held_).heldFlag : 0);
}

void PostPointer::press(MouseButton button, bool secondOfDoubleClick) {
    const ButtonMessages messages = messagesFor(button);
    post(secondOfDoubleClick ? messages.doubleClick : messages.down, messages.heldFlag);
    held_ = button;
}

void PostPointer::release(MouseButton button) {
    post(messagesFor(button).up, 0);
    held_.reset();
}

void PostPointer::wheel(int delta, bool horizontal) {
    receiver_ = deepestChildAt(window_, position_);
    const POINT screen = toScreen(window_, position_); // wheel messages are the only ones that carry screen coordinates
    postOrFail(receiver_, horizontal ? WM_MOUSEHWHEEL : WM_MOUSEWHEEL, MAKEWPARAM(0, static_cast<short>(delta)),
               MAKELPARAM(screen.x, screen.y));
}

KeyboardReceiver keyboardReceiver(HWND window) {
    if (GetAncestor(window, GA_ROOT) != window) return {window, true};
    GUITHREADINFO info{.cbSize = sizeof(info)};
    const DWORD thread = GetWindowThreadProcessId(window, nullptr);
    if (GetGUIThreadInfo(thread, &info) && info.hwndFocus && GetAncestor(info.hwndFocus, GA_ROOT) == window) return {info.hwndFocus, true};
    return {window, false};
}

void postKeys(HWND receiver, const std::vector<KeyStroke>& strokes, int gapMs) {
    for (const KeyStroke& stroke : strokes) {
        const bool withAlt = stroke.key == VK_MENU || std::ranges::find(stroke.modifiers, VK_MENU) != stroke.modifiers.end();
        for (const WORD modifier : stroke.modifiers) postKey(receiver, modifier, true, withAlt);
        postKey(receiver, stroke.key, true, withAlt);
        postKey(receiver, stroke.key, false, withAlt);
        for (auto it = stroke.modifiers.rbegin(); it != stroke.modifiers.rend(); ++it) postKey(receiver, *it, false, withAlt);
        Sleep(gapMs);
    }
}

void postText(HWND receiver, std::wstring_view text, int gapMs) {
    for (const wchar_t c : text) {
        postOrFail(receiver, WM_CHAR, c == L'\n' ? L'\r' : c, 1); // the Enter key produces a carriage return
        if (gapMs) Sleep(gapMs);
    }
}
