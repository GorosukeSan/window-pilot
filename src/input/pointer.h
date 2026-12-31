#pragma once
#include <windows.h>

enum class MouseButton { Left, Right, Middle };

// A mouse for one window. Positions are client pixels of that window.
class Pointer {
public:
    virtual ~Pointer() = default;
    virtual void moveTo(POINT client) = 0;
    virtual void press(MouseButton button, bool secondOfDoubleClick = false) = 0;
    virtual void release(MouseButton button) = 0;
    virtual void wheel(int delta, bool horizontal) = 0; // positive = up or right, as Windows defines it
};
