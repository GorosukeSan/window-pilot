#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

#include <windows.h>

#include "core/handles.h"

struct Image {
    int width = 0, height = 0;
    std::vector<uint32_t> pixels; // opaque BGRA, top row first

    Image() = default;
    Image(int width, int height, uint32_t fill = 0xFF000000);
    uint32_t* row(int y) { return pixels.data() + static_cast<size_t>(y) * width; }
    const uint32_t* row(int y) const { return pixels.data() + static_cast<size_t>(y) * width; }
};

// A bitmap that GDI can draw on.
class Canvas {
public:
    Canvas(int width, int height);
    explicit Canvas(const Image& image);
    HDC dc() const { return dc_.get(); }
    Image toImage() const;

private:
    int width_, height_;
    uint32_t* bits_ = nullptr;
    UniqueMemoryDc dc_;
    UniqueBitmap bitmap_;
    std::optional<SelectScope> selected_; // declared last: deselects the bitmap before it is deleted
};

Image crop(const Image& image, const RECT& area); // the part of `area` that lies inside the image
void paste(Image& target, const Image& source, int x, int y); // source has to fit
Image resize(const Image& image, double scale);
Image resize(const Image& image, int width, int height);
double limitedScale(const Image& image, double scale, int maxSide); // maxSide 0 = no limit
bool isAllBlack(const Image& image);

// True when more pixels differ than a blinking text caret can account for.
bool looksDifferent(const Image& a, const Image& b);

void savePng(const Image& image, const std::filesystem::path& file);
