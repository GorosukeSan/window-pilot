#include "core/json.h"

#include <cmath>
#include <format>

#include "core/text.h"

Json::Json(const wchar_t* text) : value_(toUtf8(text)) {}
Json::Json(const std::wstring& text) : value_(toUtf8(text)) {}

Json Json::array() {
    Json json;
    json.value_ = Array{};
    return json;
}

Json Json::object() {
    Json json;
    json.value_ = Object{};
    return json;
}

Json& Json::set(std::string_view key, Json value) {
    auto& members = std::get<Object>(value_);
    for (auto& [name, current] : members) {
        if (name == key) {
            current = std::move(value);
            return *this;
        }
    }
    members.emplace_back(std::string(key), std::move(value));
    return *this;
}

Json& Json::push(Json value) {
    std::get<Array>(value_).push_back(std::move(value));
    return *this;
}

Json& Json::merge(Json object) {
    for (auto& [name, value] : std::get<Object>(object.value_)) set(name, std::move(value));
    return *this;
}

size_t Json::size() const {
    if (const auto* items = std::get_if<Array>(&value_)) return items->size();
    if (const auto* members = std::get_if<Object>(&value_)) return members->size();
    return 0;
}

namespace {

void writeString(std::string& out, std::string_view text) {
    out += '"';
    for (const char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) out += std::format("\\u{:04x}", static_cast<int>(c));
            else out += c;
        }
    }
    out += '"';
}

void writeNumber(std::string& out, double number) {
    if (!std::isfinite(number)) out += "null"; // JSON has no spelling for these
    else if (number == std::floor(number) && std::fabs(number) < 1e15) out += std::format("{:.0f}", number + 0.0);
    else out += std::format("{:.10g}", number);
}

} // namespace

void Json::write(std::string& out) const {
    if (isNull()) {
        out += "null";
    } else if (const auto* flag = std::get_if<bool>(&value_)) {
        out += *flag ? "true" : "false";
    } else if (const auto* number = std::get_if<double>(&value_)) {
        writeNumber(out, *number);
    } else if (const auto* text = std::get_if<std::string>(&value_)) {
        writeString(out, *text);
    } else if (const auto* items = std::get_if<Array>(&value_)) {
        out += '[';
        for (size_t i = 0; i < items->size(); ++i) {
            if (i) out += ',';
            (*items)[i].write(out);
        }
        out += ']';
    } else if (const auto* members = std::get_if<Object>(&value_)) {
        out += '{';
        for (size_t i = 0; i < members->size(); ++i) {
            if (i) out += ',';
            writeString(out, (*members)[i].first);
            out += ':';
            (*members)[i].second.write(out);
        }
        out += '}';
    }
}

std::string Json::dump() const {
    std::string out;
    write(out);
    return out;
}

Json pointJson(POINT point) { return Json::object().set("x", point.x).set("y", point.y); }

Json rectJson(const RECT& rect) {
    return Json::object()
        .set("x", rect.left)
        .set("y", rect.top)
        .set("w", rect.right - rect.left)
        .set("h", rect.bottom - rect.top);
}

Json sizeJson(int width, int height) { return Json::object().set("w", width).set("h", height); }

Json handleJson(HWND window) { return std::format("0x{:X}", reinterpret_cast<uintptr_t>(window)); }

double roundSeconds(double seconds) { return std::round(seconds * 1000) / 1000; }
