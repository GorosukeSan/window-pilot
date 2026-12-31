#pragma once
#include <windows.h>

bool isForeground(HWND window); // the window or its top-level parent
bool bringToFront(HWND window); // false when Windows keeps another window in front
