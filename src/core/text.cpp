#include "core/text.h"

#include <charconv>
#include <cmath>
#include <format>

std::string toUtf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = static_cast<int>(text.size());
    std::string result(WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), static_cast<int>(result.size()), nullptr, nullptr);
    return result;
}

std::wstring toWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int length = static_cast<int>(utf8.size());
    std::wstring result(MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), length, result.data(), static_cast<int>(result.size()));
    return result;
}

std::wstring toLower(std::wstring text) {
    CharLowerBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

bool equalsIgnoreCase(std::wstring_view a, std::wstring_view b) {
    return a.size() == b.size() && toLower(std::wstring(a)) == toLower(std::wstring(b));
}

bool containsIgnoreCase(std::wstring_view text, std::wstring_view part) {
    return toLower(std::wstring(text)).find(toLower(std::wstring(part))) != std::wstring::npos;
}

std::vector<std::wstring> split(std::wstring_view text, wchar_t separator) {
    std::vector<std::wstring> parts;
    for (;;) {
        const size_t end = text.find(separator);
        parts.emplace_back(text.substr(0, end));
        if (end == std::wstring_view::npos) return parts;
        text.remove_prefix(end + 1);
    }
}

namespace {

template <class Number, class... Format>
std::optional<Number> parseWhole(std::string_view text, Format... format) {
    Number value{};
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value, format...);
    if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
    return value;
}

} // namespace

std::optional<int> parseInteger(std::wstring_view text) { return parseWhole<int>(toUtf8(text)); }

std::optional<double> parseReal(std::wstring_view text) {
    const auto value = parseWhole<double>(toUtf8(text));
    if (!value || !std::isfinite(*value)) return std::nullopt;
    return value;
}

std::optional<unsigned long long> parseUnsigned(std::wstring_view text) {
    const std::string digits = toUtf8(text);
    if (digits.starts_with("0x") || digits.starts_with("0X"))
        return parseWhole<unsigned long long>(std::string_view(digits).substr(2), 16);
    return parseWhole<unsigned long long>(digits, 10);
}

std::optional<RealPair> parsePair(std::wstring_view text) {
    const auto parts = split(text, L',');
    if (parts.size() != 2) return std::nullopt;
    const auto x = parseReal(parts[0]), y = parseReal(parts[1]);
    if (!x || !y) return std::nullopt;
    return RealPair{*x, *y};
}

std::optional<RECT> parseRect(std::wstring_view text) {
    const auto parts = split(text, L',');
    if (parts.size() != 4) return std::nullopt;
    LONG values[4];
    for (size_t i = 0; i < 4; ++i) {
        const auto value = parseInteger(parts[i]);
        // The limit keeps left + width inside a LONG.
        if (!value || std::abs(static_cast<double>(*value)) > 1'000'000) return std::nullopt;
        values[i] = *value;
    }
    if (values[2] <= 0 || values[3] <= 0) return std::nullopt;
    return RECT{values[0], values[1], values[0] + values[2], values[1] + values[3]};
}

std::wstring timestamp() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    return std::format(L"{:04}{:02}{:02}_{:02}{:02}{:02}_{:03}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                       t.wMilliseconds);
}
