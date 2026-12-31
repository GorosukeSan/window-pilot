#pragma once
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include <windows.h>

// A JSON value that is only ever written, never parsed. Object keys keep the order they were set in.
class Json {
public:
    Json(std::nullptr_t = nullptr) {}
    Json(bool value) : value_(value) {}
    template <class Number>
        requires(std::integral<Number> || std::floating_point<Number>) && (!std::same_as<Number, bool>)
    Json(Number value) : value_(static_cast<double>(value)) {}
    Json(const char* text) : value_(std::string(text)) {}
    Json(std::string text) : value_(std::move(text)) {}
    Json(std::string_view text) : value_(std::string(text)) {}
    Json(const wchar_t* text);
    Json(const std::wstring& text);

    static Json array();
    static Json object();

    Json& set(std::string_view key, Json value);
    Json& push(Json value);
    Json& merge(Json object); // adds all members of another object

    bool isNull() const { return std::holds_alternative<std::nullptr_t>(value_); }
    size_t size() const; // elements of an array or object, 0 for anything else
    bool empty() const { return size() == 0; }

    std::string dump() const;

private:
    using Array = std::vector<Json>;
    using Object = std::vector<std::pair<std::string, Json>>;

    void write(std::string& out) const;

    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> value_{nullptr};
};

Json pointJson(POINT point);     // {"x":..,"y":..}
Json rectJson(const RECT& rect); // {"x":..,"y":..,"w":..,"h":..}
Json sizeJson(int width, int height);
Json handleJson(HWND window); // "0x1A2B"

// Seconds with millisecond precision, so that JSON does not show binary rounding noise.
double roundSeconds(double seconds);
