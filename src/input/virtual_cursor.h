#pragma once
#include <optional>

#include <windows.h>

// The last point that was used in a window, in client pixels. It is kept between runs of the program.
std::optional<POINT> loadVirtualCursor(HWND window);
void saveVirtualCursor(HWND window, POINT client);
void forgetVirtualCursor(HWND window);
