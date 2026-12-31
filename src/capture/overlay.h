#pragma once
#include <optional>
#include <vector>

#include "capture/image.h"

// Help lines for reading positions off a screenshot. All coordinates are client pixels of the window.
struct Overlay {
    double scale = 1; // image pixels per client pixel
    POINT origin{};   // client coordinates of the top left image pixel
    int gridStep = 0; // 0 = no grid
    std::vector<POINT> marks;
    std::optional<POINT> cursor;

    bool isEmpty() const { return !gridStep && marks.empty() && !cursor; }
};

void drawOverlay(Image& image, const Overlay& overlay);
