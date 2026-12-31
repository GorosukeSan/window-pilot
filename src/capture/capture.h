#pragma once
#include <optional>

#include <windows.h>

#include "capture/image.h"
#include "core/json.h"

enum class CaptureArea {
    Client, // the same area that mouse coordinates refer to
    Frame,  // with title bar and borders
};

struct WindowShot {
    Image image;
    POINT origin{};          // client coordinates of the top left pixel
    bool fromScreen = false; // copied from the screen, so windows in front of it are in the picture
    bool isUnreadable = false; // black, and copying from the screen failed as well
};

inline constexpr const char* kUnreadableNote = "the picture is black: the window painted nothing else, and it could not be read from the screen";

enum class CaptureMethod {
    Auto,   // Window, or Screen when the window paints only black
    Window, // the window paints itself, which works while other windows cover it
    Screen, // a copy of what is visible there
};

// Nullopt when there is nothing to capture. Throws NotResponding when the window does not paint itself in time.
std::optional<WindowShot> captureWindow(HWND window, CaptureArea area, CaptureMethod method = CaptureMethod::Auto, DWORD maxMs = 10'000);

std::optional<Image> captureScreen(const RECT& area);

// Paints other windows of the same process that lie in front of `window` onto the shot, which grows when
// they stick out. Returns what was added.
Json addWindowsInFront(WindowShot& shot, HWND window, bool titledToo);
