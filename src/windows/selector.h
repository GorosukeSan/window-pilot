#pragma once
#include <string>
#include <vector>

#include <windows.h>

#include "cli/options.h"
#include "core/json.h"

// Which window a command is about. All given conditions have to match.
struct Selector {
    HWND window = nullptr;
    DWORD pid = 0;
    std::wstring process, title, className;
    bool exactTitle = false;
    bool includeHidden = false;
    int index = 0;

    static Selector fromArgs(const Args& args);
    bool isEmpty() const { return !window && !pid && process.empty() && title.empty() && className.empty(); }
};

std::vector<HWND> findWindows(const Selector& selector); // front to back
HWND requireWindow(const Selector& selector);            // fails when nothing matches
HWND requireWindow(const Args& args);

std::vector<HWND> visibleWindowsOf(DWORD pid);

// Windows of the same process that lie in front of `window` and have no title: menus, dropdowns, tooltips.
// With titledToo also its tool windows and dialogs.
std::vector<HWND> windowsInFrontOf(HWND window, bool titledToo);

// The other visible windows of the same process, each with its likely role in "kind".
Json dialogsJson(HWND mainWindow);
