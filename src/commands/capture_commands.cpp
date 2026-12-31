#include <algorithm>
#include <cwctype>
#include <format>

#include "capture/capture.h"
#include "capture/overlay.h"
#include "commands/commands.h"
#include "core/error.h"
#include "core/files.h"
#include "core/output.h"
#include "core/process.h"
#include "core/text.h"
#include "input/virtual_cursor.h"
#include "windows/selector.h"
#include "windows/window_info.h"

namespace {

constexpr int kDefaultMaxSide = 1600;

std::filesystem::path outputPath(const Args& args, std::wstring name) {
    if (args.has("out")) return absolutePath(args.text("out"));
    name = name.substr(0, std::min<size_t>(name.rfind(L'.'), 40)); // drops ".exe"
    for (wchar_t& c : name)
        if (!std::iswalnum(c) && c != L'-') c = L'_';
    return dataFolder() / L"shots" / std::format(L"{}_{}.png", name.empty() ? L"window" : name, timestamp());
}

std::vector<POINT> marksOf(const Args& args) {
    std::vector<POINT> marks;
    if (!args.has("mark")) return marks;
    for (const std::wstring& text : split(args.text("mark"), L';')) {
        const auto parts = split(text, L',');
        const auto x = parts.size() == 2 ? parseInteger(parts[0]) : std::nullopt;
        const auto y = parts.size() == 2 ? parseInteger(parts[1]) : std::nullopt;
        if (!x || !y) fail(std::format("--mark expects X,Y;X,Y in client pixels, got \"{}\"", toUtf8(text)));
        marks.push_back({*x, *y});
    }
    return marks;
}

void cropToClientArea(WindowShot& shot, RECT area) {
    OffsetRect(&area, -shot.origin.x, -shot.origin.y);
    shot.image = crop(shot.image, area);
    if (shot.image.pixels.empty()) fail("--crop lies outside the picture");
    shot.origin.x += std::max(area.left, 0L);
    shot.origin.y += std::max(area.top, 0L);
}

RECT screenArea(const Args& args) {
    const auto wanted = args.integer("monitor");
    if (!wanted) {
        const int left = GetSystemMetrics(SM_XVIRTUALSCREEN), top = GetSystemMetrics(SM_YVIRTUALSCREEN);
        return {left, top, left + GetSystemMetrics(SM_CXVIRTUALSCREEN), top + GetSystemMetrics(SM_CYVIRTUALSCREEN)};
    }
    std::vector<RECT> monitors;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR, HDC, LPRECT rect, LPARAM list) -> BOOL {
            reinterpret_cast<std::vector<RECT>*>(list)->push_back(*rect);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&monitors));
    if (*wanted >= static_cast<int>(monitors.size())) fail(std::format("--monitor {} does not exist ({} monitors, counted from 0)", *wanted, monitors.size()));
    return monitors[*wanted];
}

} // namespace

int runShot(const Args& args) {
    Overlay overlay{.gridStep = args.integer("grid", 0), .marks = marksOf(args)};
    const auto cropArea = args.has("crop") ? parseRect(args.text("crop")) : std::nullopt;
    if (args.has("crop") && !cropArea) fail("--crop expects X,Y,W,H in client pixels");

    const HWND window = requireWindow(args);
    requireNotMinimized(window);
    auto shot = captureWindow(window, args.has("frame") ? CaptureArea::Frame : CaptureArea::Client, args.has("screen") ? CaptureMethod::Screen : CaptureMethod::Auto);
    if (!shot) fail("the window could not be captured (it may have no visible area)");

    const bool withPopups = args.has("popups") || args.has("composite");
    Json layers;
    if (withPopups) layers = addWindowsInFront(*shot, window, args.has("composite"));
    if (cropArea) cropToClientArea(*shot, *cropArea);

    const int sourceWidth = shot->image.width, sourceHeight = shot->image.height;
    const double scale = limitedScale(shot->image, args.real("zoom", 1), args.integer("max", kDefaultMaxSide));
    shot->image = resize(shot->image, scale);

    overlay.scale = scale;
    overlay.origin = shot->origin;
    if (!args.has("no-cursor")) overlay.cursor = loadVirtualCursor(window);
    drawOverlay(shot->image, overlay);

    const auto path = outputPath(args, processName(windowProcess(window)));
    savePng(shot->image, path);

    Json result = Json::object()
                      .set("ok", true)
                      .set("path", path.native())
                      .set("hwnd", handleJson(window))
                      .set("method", shot->fromScreen ? "screen" : "printwindow")
                      .set("image", sizeJson(shot->image.width, shot->image.height))
                      .set("scale", scale)
                      .set("origin_client", pointJson(shot->origin))
                      .set("source_size", sizeJson(sourceWidth, sourceHeight))
                      .set("to_client", "client = origin_client + image / scale");
    if (withPopups) {
        result.set("layers", std::move(layers));
    } else if (const size_t popups = windowsInFrontOf(window, false).size()) {
        result.set("popups_not_included", popups).set("hint", "a menu, dropdown or tooltip of this app is open: --popups includes it");
    }
    if (shot->fromScreen) result.set("note", "copied from the screen: anything in front of the window is in the picture");
    if (shot->isUnreadable) result.set("note", kUnreadableNote);
    printLine(result);
    return 0;
}

int runScreen(const Args& args) {
    const RECT area = screenArea(args);
    auto image = captureScreen(area);
    if (!image) fail("the screen could not be captured (is it locked?)");
    const double scale = limitedScale(*image, 1, args.integer("max", kDefaultMaxSide));
    *image = resize(*image, scale);
    const auto path = outputPath(args, L"screen");
    savePng(*image, path);
    printLine(Json::object()
                  .set("ok", true)
                  .set("path", path.native())
                  .set("area", args.has("monitor") ? std::format("monitor {}", *args.integer("monitor")) : "virtual_desktop")
                  .set("rect", rectJson(area))
                  .set("image", sizeJson(image->width, image->height))
                  .set("scale", scale)
                  .set("note", "the whole screen: other apps are in the picture, so look at it before sharing it"));
    return 0;
}
