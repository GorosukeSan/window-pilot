#include "input/keys.h"

#include <algorithm>
#include <map>
#include <optional>
#include <string>

#include "core/error.h"
#include "core/text.h"

namespace {

const std::map<std::wstring, int, std::less<>> kNamedKeys = {
    {L"ctrl", VK_CONTROL},       {L"control", VK_CONTROL},   {L"shift", VK_SHIFT},     {L"alt", VK_MENU},
    {L"win", VK_LWIN},           {L"enter", VK_RETURN},      {L"return", VK_RETURN},   {L"esc", VK_ESCAPE},
    {L"escape", VK_ESCAPE},      {L"tab", VK_TAB},           {L"space", VK_SPACE},     {L"backspace", VK_BACK},
    {L"bs", VK_BACK},            {L"delete", VK_DELETE},     {L"del", VK_DELETE},      {L"insert", VK_INSERT},
    {L"ins", VK_INSERT},         {L"home", VK_HOME},         {L"end", VK_END},         {L"pageup", VK_PRIOR},
    {L"pgup", VK_PRIOR},         {L"pagedown", VK_NEXT},     {L"pgdn", VK_NEXT},       {L"up", VK_UP},
    {L"down", VK_DOWN},          {L"left", VK_LEFT},         {L"right", VK_RIGHT},     {L"menu", VK_APPS},
    {L"apps", VK_APPS},          {L"pause", VK_PAUSE},       {L"printscreen", VK_SNAPSHOT}, {L"capslock", VK_CAPITAL},
    {L"plus", VK_OEM_PLUS},      {L"minus", VK_OEM_MINUS},   {L"comma", VK_OEM_COMMA}, {L"period", VK_OEM_PERIOD},
    {L"tilde", VK_OEM_3},        {L"backquote", VK_OEM_3},
};

bool isModifier(WORD key) { return key == VK_CONTROL || key == VK_SHIFT || key == VK_MENU || key == VK_LWIN; }

// "f5", "num7", "vk0x5B": a prefix followed by a number.
WORD numberedKey(std::wstring_view name) {
    const auto numberAfter = [&](std::wstring_view prefix, unsigned long long min, unsigned long long max) -> std::optional<WORD> {
        if (!name.starts_with(prefix)) return std::nullopt;
        const auto number = parseUnsigned(name.substr(prefix.size()));
        if (!number || *number < min || *number > max) return std::nullopt;
        return static_cast<WORD>(*number);
    };
    if (const auto number = numberAfter(L"f", 1, 24)) return static_cast<WORD>(VK_F1 + *number - 1);
    if (const auto number = numberAfter(L"num", 0, 9)) return static_cast<WORD>(VK_NUMPAD0 + *number);
    return numberAfter(L"vk", 1, 254).value_or(static_cast<WORD>(0));
}

void addKey(KeyStroke& stroke, const std::wstring& name) {
    const std::wstring lower = toLower(name);
    WORD key = 0;
    if (const auto named = kNamedKeys.find(lower); named != kNamedKeys.end()) key = static_cast<WORD>(named->second);
    else if (lower.size() > 1) key = numberedKey(lower);
    else if (lower.size() == 1) {
        // Some characters need modifiers of their own: "?" is Shift and another key on most layouts.
        const SHORT mapped = VkKeyScanW(lower[0]);
        if (mapped != -1) {
            key = LOBYTE(mapped);
            if (HIBYTE(mapped) & 1) stroke.modifiers.push_back(VK_SHIFT);
            if (HIBYTE(mapped) & 2) stroke.modifiers.push_back(VK_CONTROL);
            if (HIBYTE(mapped) & 4) stroke.modifiers.push_back(VK_MENU);
        }
    }
    if (!key) fail("unknown key name: \"" + toUtf8(name) + "\"");
    if (isModifier(key)) {
        stroke.modifiers.push_back(key);
        return;
    }
    if (stroke.key) fail("only one key can be combined with modifiers; separate keys with spaces to press them one after another");
    stroke.key = key;
}

KeyStroke parseStroke(std::wstring_view text) {
    KeyStroke stroke;
    // A plus sign at the end is the key itself: "+" and "ctrl++".
    const bool plusKey = text == L"+" || text.ends_with(L"++");
    if (plusKey) text.remove_suffix(std::min<size_t>(text.size(), 2));
    if (!text.empty())
        for (const std::wstring& name : split(text, L'+')) addKey(stroke, name);
    if (plusKey) addKey(stroke, L"plus");

    std::vector<WORD> unique; // "shift+?" would otherwise hold Shift twice
    for (const WORD modifier : stroke.modifiers)
        if (std::ranges::find(unique, modifier) == unique.end()) unique.push_back(modifier);
    stroke.modifiers = std::move(unique);

    if (!stroke.key) { // a modifier pressed on its own, such as "alt"
        stroke.key = stroke.modifiers.back();
        stroke.modifiers.pop_back();
    }
    return stroke;
}

} // namespace

std::vector<KeyStroke> parseKeys(std::wstring_view text) {
    std::vector<KeyStroke> strokes;
    for (const std::wstring& word : split(text, L' '))
        if (!word.empty()) strokes.push_back(parseStroke(word));
    if (strokes.empty()) fail("no keys given");
    return strokes;
}

bool isExtendedKey(WORD key) {
    switch (key) {
    case VK_INSERT: case VK_DELETE: case VK_HOME: case VK_END: case VK_PRIOR: case VK_NEXT:
    case VK_LEFT: case VK_RIGHT: case VK_UP: case VK_DOWN: case VK_APPS: case VK_LWIN: case VK_RWIN:
    case VK_DIVIDE: case VK_NUMLOCK: case VK_SNAPSHOT:
        return true;
    default: return false;
    }
}
