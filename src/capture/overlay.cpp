#include "capture/overlay.h"

#include <cmath>
#include <format>
#include <string>

namespace {

constexpr COLORREF kGridColor = RGB(255, 0, 255);
constexpr COLORREF kGridLabelColor = RGB(255, 255, 0);
constexpr COLORREF kMarkColor = RGB(0, 255, 255);
constexpr COLORREF kCursorColor = RGB(255, 64, 64);

class OverlayPainter {
public:
    OverlayPainter(const Image& image, const Overlay& overlay)
        : overlay_(overlay), width_(image.width), height_(image.height), canvas_(image),
          font_(CreateFontW(13, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, NONANTIALIASED_QUALITY, 0, L"Consolas")),
          fontScope_(canvas_.dc(), font_.get()) {}

    void drawGrid() const {
        const UniquePen pen(CreatePen(PS_DOT, 1, kGridColor));
        SetBkMode(canvas_.dc(), TRANSPARENT);
        {
            const SelectScope penScope(canvas_.dc(), pen.get());
            forEachGridLine(overlay_.origin.x, width_, [&](int, int x) { line(x, 0, x, height_); });
            forEachGridLine(overlay_.origin.y, height_, [&](int, int y) { line(0, y, width_, y); });
        }
        // Labels come last so that no line runs through them.
        forEachGridLine(overlay_.origin.x, width_, [&](int value, int x) { label(x + 2, 1, std::to_wstring(value), kGridLabelColor); });
        forEachGridLine(overlay_.origin.y, height_, [&](int value, int y) { label(1, y + 1, std::to_wstring(value), kGridLabelColor); });
    }

    void drawTarget(POINT client, COLORREF color, const std::wstring& name) const {
        const int x = toImage(client.x - overlay_.origin.x), y = toImage(client.y - overlay_.origin.y);
        const UniquePen pen(CreatePen(PS_SOLID, 2, color));
        {
            const SelectScope penScope(canvas_.dc(), pen.get());
            const SelectScope brushScope(canvas_.dc(), GetStockObject(NULL_BRUSH));
            // The centre stays free so that the pixel under the target remains visible.
            line(x - 12, y, x - 3, y);
            line(x + 3, y, x + 12, y);
            line(x, y - 12, x, y - 3);
            line(x, y + 3, x, y + 12);
            Ellipse(canvas_.dc(), x - 7, y - 7, x + 8, y + 8);
        }
        label(x + 10, y + 8, std::format(L"{}{},{}", name, client.x, client.y), color);
    }

    Image result() const { return canvas_.toImage(); }

private:
    int toImage(int clientDistance) const { return static_cast<int>(std::lround(clientDistance * overlay_.scale)); }

    template <class Draw>
    void forEachGridLine(int origin, int length, Draw draw) const {
        const int step = overlay_.gridStep;
        int value = origin / step * step; // rounds towards zero, so a positive origin may start one line early
        if (value < origin) value += step;
        for (; toImage(value - origin) < length; value += step) draw(value, toImage(value - origin));
    }

    void line(int x1, int y1, int x2, int y2) const {
        MoveToEx(canvas_.dc(), x1, y1, nullptr);
        LineTo(canvas_.dc(), x2, y2);
    }

    void label(int x, int y, const std::wstring& text, COLORREF color) const {
        SetBkMode(canvas_.dc(), OPAQUE);
        SetBkColor(canvas_.dc(), RGB(0, 0, 0));
        SetTextColor(canvas_.dc(), color);
        TextOutW(canvas_.dc(), x, y, text.c_str(), static_cast<int>(text.size()));
    }

    const Overlay& overlay_;
    int width_, height_;
    Canvas canvas_;
    UniqueFont font_;
    SelectScope fontScope_;
};

} // namespace

void drawOverlay(Image& image, const Overlay& overlay) {
    if (overlay.isEmpty()) return;
    const OverlayPainter painter(image, overlay);
    if (overlay.gridStep) painter.drawGrid();
    for (size_t i = 0; i < overlay.marks.size(); ++i) painter.drawTarget(overlay.marks[i], kMarkColor, std::format(L"{}:", i + 1));
    if (overlay.cursor) painter.drawTarget(*overlay.cursor, kCursorColor, L"M ");
    image = painter.result();
}
