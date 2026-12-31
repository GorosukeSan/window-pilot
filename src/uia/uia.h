#pragma once
#include <optional>
#include <string>

#include <windows.h>
#include <objbase.h>
#include <uiautomation.h>
#include <wrl/client.h>

#include "core/json.h"

struct ElementQuery {
    std::wstring name;    // part of the name, or the whole automation id
    std::wstring type;    // "button", "checkbox", ...; empty = any
    bool exactName = false;
};

struct UiElement {
    Microsoft::WRL::ComPtr<IUIAutomationElement> element;
    std::wstring name, type;
    RECT rect{}; // on screen
    bool enabled = true;

    POINT center() const { return {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2}; }
};

// All of these throw NotResponding instead of waiting for a program that hangs. `maxMs` also limits slow answers.

// The best visible match: a full name beats a partial one, then buttons, then enabled elements.
std::optional<UiElement> findElement(HWND window, const ElementQuery& query, DWORD maxMs = 60'000);

enum class PressResult {
    Pressed,
    NoAction,   // the element offers nothing to press, toggle or select
    Unfinished, // pressed, but the app is still busy with it: it may have opened a dialog
};
PressResult pressElement(HWND window, const UiElement& target); // without the mouse

// {"nodes":..,"tree":..} for the control view of the window.
Json elementTreeJson(HWND window, int maxDepth, int maxNodes);

// Everything readable: window title, Win32 control texts and UI Automation names and values.
Json readableTextJson(HWND window, DWORD maxMs = 60'000);
