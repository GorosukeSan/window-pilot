#include "input/target_point.h"

#include <cmath>
#include <format>

#include "core/error.h"
#include "core/text.h"
#include "input/virtual_cursor.h"
#include "uia/uia.h"
#include "windows/window_info.h"

namespace {

POINT rounded(double x, double y) {
    // Far outside every window, but still safe to calculate with.
    constexpr double kLimit = 1'000'000;
    if (std::fabs(x) > kLimit || std::fabs(y) > kLimit) fail("the point is far outside the window");
    return {std::lround(x), std::lround(y)};
}

RealPair requirePair(const Args& args, std::string_view option, std::string_view form) {
    const auto pair = parsePair(args.text(option));
    if (!pair) fail(std::format("--{} expects {}, got \"{}\"", option, form, toUtf8(args.text(option))));
    return *pair;
}

struct PointOptions {
    std::string_view pixels, fraction, element;
};

std::optional<TargetPoint> pointFromOptions(HWND window, const Args& args, const PointOptions& options) {
    if (args.has(options.pixels)) {
        const RealPair pair = requirePair(args, options.pixels, "X,Y");
        const double scale = args.real("scale", 1);
        return TargetPoint{rounded(pair.x / scale, pair.y / scale), std::string(options.pixels)};
    }
    if (args.has(options.fraction)) {
        const RealPair pair = requirePair(args, options.fraction, "two fractions such as 0.5,0.5");
        const SIZE size = clientSize(window);
        return TargetPoint{rounded(pair.x * size.cx, pair.y * size.cy), std::string(options.fraction)};
    }
    if (args.has(options.element)) {
        const auto element = findElement(window, {args.text(options.element), args.text("type"), args.has("exact")});
        if (!element)
            fail(std::format("no UI element is named \"{}\"; the app may not support UI Automation, so use a shot and coordinates",
                             toUtf8(args.text(options.element))));
        return TargetPoint{toClient(window, element->center()), "element:" + toUtf8(element->name)};
    }
    return std::nullopt;
}

} // namespace

std::optional<TargetPoint> startPoint(HWND window, const Args& args) {
    if (args.has("x") != args.has("y")) fail("--x and --y belong together");
    if (args.has("x") + args.has("at") + args.has("rel") + args.has("element") > 1)
        fail("give the point only once: --x and --y, --at, --rel or --element");

    std::optional<TargetPoint> point;
    if (args.has("x")) {
        const double scale = args.real("scale", 1);
        point = TargetPoint{rounded(*args.real("x") / scale, *args.real("y") / scale), "xy"};
    } else {
        point = pointFromOptions(window, args, {"at", "rel", "element"});
    }
    if (!point) {
        const auto cursor = loadVirtualCursor(window);
        if (!cursor) return std::nullopt;
        point = TargetPoint{*cursor, "virtual_cursor"};
    }
    point->client.x += args.integer("dx", 0);
    point->client.y += args.integer("dy", 0);
    return point;
}

TargetPoint dragEndPoint(HWND window, const Args& args) {
    if (args.has("to") + args.has("to-rel") + args.has("to-element") != 1)
        fail("drag needs its end once: --to X,Y, --to-rel FX,FY or --to-element NAME");
    return *pointFromOptions(window, args, {"to", "to-rel", "to-element"});
}

void requireInside(HWND window, POINT client, const Args& args) {
    const SIZE size = clientSize(window);
    const bool inside = client.x >= 0 && client.y >= 0 && client.x < size.cx && client.y < size.cy;
    if (!inside && !args.has("force"))
        fail(std::format("point ({},{}) is outside the {}x{} client area; the virtual mouse stays inside the window (--force overrides)",
                         client.x, client.y, size.cx, size.cy));
}
