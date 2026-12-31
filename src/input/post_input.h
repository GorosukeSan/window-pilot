#pragma once
#include <optional>
#include <string_view>
#include <vector>

#include "input/keys.h"
#include "input/pointer.h"

// Background input: window messages only. The real cursor, the keyboard state and the focus stay untouched.

class PostPointer : public Pointer {
public:
    PostPointer(HWND window, POINT client) : window_(window), receiver_(window), position_(client) {}
    void moveTo(POINT client) override;
    void press(MouseButton button, bool secondOfDoubleClick) override;
    void release(MouseButton button) override;
    void wheel(int delta, bool horizontal) override;

    HWND receiver() const { return receiver_; } // the control that got the last message

private:
    void post(UINT message, WPARAM wParam);

    HWND window_;
    HWND receiver_;
    POINT position_;
    std::optional<MouseButton> held_;
};

// The control that has the keyboard focus inside the window. A child control given as `window` is used as it is.
struct KeyboardReceiver {
    HWND window;
    bool hasFocus; // false: nothing in this window has the focus, so the window itself is used
};
KeyboardReceiver keyboardReceiver(HWND window);

void postKeys(HWND receiver, const std::vector<KeyStroke>& strokes, int gapMs);
void postText(HWND receiver, std::wstring_view text, int gapMs);
