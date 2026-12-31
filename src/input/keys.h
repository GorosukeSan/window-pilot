#pragma once
#include <string_view>
#include <vector>

#include <windows.h>

struct KeyStroke {
    std::vector<WORD> modifiers;
    WORD key = 0;
};

// "ctrl+s", "ctrl+a delete", "alt+f4", "shift+tab", "ctrl++". Fails on unknown names.
std::vector<KeyStroke> parseKeys(std::wstring_view text);

bool isExtendedKey(WORD key);
