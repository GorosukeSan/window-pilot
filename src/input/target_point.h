#pragma once
#include <optional>
#include <string>

#include <windows.h>

#include "cli/options.h"

struct TargetPoint {
    POINT client;
    std::string source; // which option it came from
};

// From --x/--y, --at, --rel or --element, otherwise the virtual cursor; then moved by --dx/--dy.
std::optional<TargetPoint> startPoint(HWND window, const Args& args);

// From --to, --to-rel or --to-element.
TargetPoint dragEndPoint(HWND window, const Args& args);

// The virtual mouse stays inside the client area unless --force is given.
void requireInside(HWND window, POINT client, const Args& args);
