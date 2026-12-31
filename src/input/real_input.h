#pragma once
#include <optional>
#include <string_view>
#include <vector>

#include "input/keys.h"
#include "input/pointer.h"

// Real mouse and keyboard input, for apps that ignore posted messages. The window has to be in front.

// Fails when Windows would not deliver the input (locked screen, administrator window), then activates the window.
void prepareRealInput(HWND window, bool activate);

struct RealPointerOptions {
    bool allowCovered = false;
    bool restoreCursor = true;
    int settleMs = 80; // how long the app gets to react before the cursor moves back
};

// No button stays down and the cursor goes back when the pointer is destroyed, and also when the user stops the
// program with Ctrl+C. Only ending the process from outside, as the Task Manager does, leaves things as they are.
class RealPointer : public Pointer {
public:
    RealPointer(HWND window, RealPointerOptions options);
    ~RealPointer() override;
    RealPointer(const RealPointer&) = delete;
    RealPointer& operator=(const RealPointer&) = delete;

    // Fails when a click at this point would hit another window.
    void requireUncovered(POINT client) const;

    void moveTo(POINT client) override;
    void press(MouseButton button, bool secondOfDoubleClick) override;
    void release(MouseButton button) override;
    void wheel(int delta, bool horizontal) override;

    void leaveAsIs(); // keeps the cursor where it is and the button held

private:
    HWND window_;
    RealPointerOptions options_;
    std::optional<MouseButton> held_;
};

// Fails unless the given child control has the focus. Real keys always go to the focus, wherever that is.
void requireKeyboardFocus(HWND window);

// Both stop as soon as another window comes to the front, so that nothing is typed into the wrong app.
void sendKeys(HWND window, const std::vector<KeyStroke>& strokes, int gapMs);
void sendText(HWND window, std::wstring_view text, int gapMs);
