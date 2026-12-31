#pragma once
#include <string>

#include <windows.h>

#include "core/json.h"

std::wstring windowTitle(HWND window);
std::wstring windowClass(HWND window);
DWORD windowProcess(HWND window);

RECT clientRectOnScreen(HWND window);
RECT frameRect(HWND window); // what the user sees as the window, without the invisible resize borders
SIZE clientSize(HWND window);
POINT toClient(HWND window, POINT screen);
POINT toScreen(HWND window, POINT client);

// A main window is disabled while one of its modal dialogs is open.
bool isModalBlocked(HWND window);

Json windowJson(HWND window);
Json windowDetailsJson(HWND window); // the same plus path, dpi, elevation and so on

// Fails for a minimized window: it has no client area, so there is nothing to see or click.
void requireNotMinimized(HWND window);
