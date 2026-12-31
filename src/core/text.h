#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <windows.h>

std::string toUtf8(std::wstring_view text);
std::wstring toWide(std::string_view utf8);

std::wstring toLower(std::wstring text);
bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b);
bool containsIgnoreCase(std::wstring_view text, std::wstring_view part);

std::vector<std::wstring> split(std::wstring_view text, wchar_t separator);

// The whole text has to be a number: "12px", "nan" and "" are all rejected.
std::optional<int> parseInteger(std::wstring_view text);
std::optional<double> parseReal(std::wstring_view text);
std::optional<unsigned long long> parseUnsigned(std::wstring_view text); // decimal or 0x...

struct RealPair {
    double x, y;
};
std::optional<RealPair> parsePair(std::wstring_view text); // "x,y"
std::optional<RECT> parseRect(std::wstring_view text);     // "x,y,w,h" with w and h above zero

// Local time as 20260131_235959_123, usable in file names.
std::wstring timestamp();
