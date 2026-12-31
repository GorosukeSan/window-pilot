#include "capture/capture.h"

#include <algorithm>
#include <ranges>

#include "windows/responsiveness.h"
#include "windows/selector.h"
#include "windows/window_info.h"

// Missing from the SDK headers, although it is the only flag that captures DirectX content.
#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

namespace {

RECT offset(RECT rect, LONG x, LONG y) {
    OffsetRect(&rect, x, y);
    return rect;
}

// The size that the program of the window believes it has. Windows enlarges programs that do not support the
// scaling of the monitor, and they paint at their own smaller size.
SIZE ownSize(HWND window) {
    const DPI_AWARENESS_CONTEXT previous = SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(window));
    RECT rect{};
    GetWindowRect(window, &rect);
    SetThreadDpiAwarenessContext(previous);
    return {rect.right - rect.left, rect.bottom - rect.top};
}

// The picture that the window paints of itself in screen pixels, including the invisible resize borders.
std::optional<Image> printWindow(HWND window, const RECT& rect, DWORD maxMs) {
    if (IsRectEmpty(&rect)) return std::nullopt;
    requireResponding(window, std::min<DWORD>(maxMs, 2000));
    const auto picture = callWindow(window, maxMs, [window, size = ownSize(window)]() -> std::optional<Image> {
        if (size.cx <= 0 || size.cy <= 0) return std::nullopt;
        const Canvas canvas(size.cx, size.cy);
        if (!PrintWindow(window, canvas.dc(), PW_RENDERFULLCONTENT)) return std::nullopt;
        return canvas.toImage();
    });
    if (!picture) throw NotResponding();
    if (!*picture) return std::nullopt;
    return resize(**picture, rect.right - rect.left, rect.bottom - rect.top);
}

} // namespace

std::optional<Image> captureScreen(const RECT& area) {
    if (IsRectEmpty(&area)) return std::nullopt;
    const int width = area.right - area.left, height = area.bottom - area.top;
    const Canvas canvas(width, height);
    const UniqueScreenDc screen(GetDC(nullptr));
    if (!BitBlt(canvas.dc(), 0, 0, width, height, screen.get(), area.left, area.top, SRCCOPY | CAPTUREBLT)) return std::nullopt;
    return canvas.toImage();
}

std::optional<WindowShot> captureWindow(HWND window, CaptureArea area, CaptureMethod method, DWORD maxMs) {
    if (IsIconic(window)) return std::nullopt;
    const RECT client = clientRectOnScreen(window);
    const RECT wanted = area == CaptureArea::Client ? client : frameRect(window);
    if (IsRectEmpty(&wanted)) return std::nullopt;

    WindowShot shot{.origin = {wanted.left - client.left, wanted.top - client.top}};
    if (method != CaptureMethod::Screen) {
        RECT whole{};
        GetWindowRect(window, &whole);
        if (const auto printed = printWindow(window, whole, maxMs)) {
            shot.image = crop(*printed, offset(wanted, -whole.left, -whole.top));
            // Only the client area counts: the title bar has colours even when the content is missing.
            const Image content = crop(*printed, offset(client, -whole.left, -whole.top));
            const bool isBlank = isAllBlack(content.pixels.empty() ? shot.image : content);
            if (!shot.image.pixels.empty() && (method == CaptureMethod::Window || !isBlank)) return shot;
        }
        if (method == CaptureMethod::Window) return std::nullopt;
    }
    if (auto copied = captureScreen(wanted)) {
        shot.image = std::move(*copied);
        shot.fromScreen = true;
    }
    if (shot.image.pixels.empty()) return std::nullopt;
    shot.isUnreadable = !shot.fromScreen;
    return shot;
}

Json addWindowsInFront(WindowShot& shot, HWND window, bool titledToo) {
    struct Layer {
        Image image;
        RECT area; // in client coordinates of `window`
    };
    const RECT client = clientRectOnScreen(window);
    const RECT base{shot.origin.x, shot.origin.y, shot.origin.x + shot.image.width, shot.origin.y + shot.image.height};
    RECT all = base;
    std::vector<Layer> layers;
    Json report = Json::array();
    for (const HWND other : windowsInFrontOf(window, titledToo) | std::views::reverse) { // paint from back to front
        auto picture = captureWindow(other, CaptureArea::Frame);
        if (!picture) continue;
        const RECT frame = frameRect(other);
        const LONG x = frame.left - client.left, y = frame.top - client.top;
        const RECT area{x, y, x + picture->image.width, y + picture->image.height};
        UnionRect(&all, &all, &area);
        report.push(Json::object().set("hwnd", handleJson(other)).set("title", windowTitle(other)).set("rect_client", rectJson(area)));
        layers.push_back({std::move(picture->image), area});
    }
    if (layers.empty()) return report;

    Image combined(all.right - all.left, all.bottom - all.top);
    paste(combined, shot.image, base.left - all.left, base.top - all.top);
    for (const Layer& layer : layers) paste(combined, layer.image, layer.area.left - all.left, layer.area.top - all.top);
    shot.image = std::move(combined);
    shot.origin = {all.left, all.top};
    return report;
}
