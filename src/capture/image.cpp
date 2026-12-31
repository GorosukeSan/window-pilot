#include "capture/image.h"

#include <algorithm>
#include <cmath>

#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>

#include "core/error.h"
#include "core/files.h"
#include "core/text.h"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t kColorMask = 0x00FFFFFF;
constexpr uint32_t kOpaque = 0xFF000000;
constexpr int kMaxSide = 32767; // GDI and PNG viewers get unreliable beyond this

} // namespace

Image::Image(int width, int height, uint32_t fill)
    : width(width), height(height), pixels(static_cast<size_t>(width) * height, fill) {}

Canvas::Canvas(int width, int height) : width_(width), height_(height) {
    if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide)
        fail("cannot make an image of " + std::to_string(width) + "x" + std::to_string(height) + " pixels");
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height; // top row first
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    dc_ = UniqueMemoryDc(CreateCompatibleDC(nullptr));
    bitmap_ = UniqueBitmap(CreateDIBSection(dc_.get(), &info, DIB_RGB_COLORS, reinterpret_cast<void**>(&bits_), nullptr, 0));
    if (!dc_ || !bitmap_) fail("not enough memory for the image");
    selected_.emplace(dc_.get(), bitmap_.get());
}

Canvas::Canvas(const Image& image) : Canvas(image.width, image.height) {
    std::copy(image.pixels.begin(), image.pixels.end(), bits_);
}

Image Canvas::toImage() const {
    GdiFlush();
    Image image(width_, height_);
    // GDI leaves the alpha byte at zero.
    std::transform(bits_, bits_ + image.pixels.size(), image.pixels.begin(), [](uint32_t pixel) { return pixel | kOpaque; });
    return image;
}

Image crop(const Image& image, const RECT& area) {
    const int left = std::clamp<int>(area.left, 0, image.width), right = std::clamp<int>(area.right, left, image.width);
    const int top = std::clamp<int>(area.top, 0, image.height), bottom = std::clamp<int>(area.bottom, top, image.height);
    Image result(right - left, bottom - top);
    for (int y = 0; y < result.height; ++y) std::copy_n(image.row(top + y) + left, result.width, result.row(y));
    return result;
}

void paste(Image& target, const Image& source, int x, int y) {
    for (int row = 0; row < source.height; ++row) std::copy_n(source.row(row), source.width, target.row(y + row) + x);
}

Image resize(const Image& image, double scale) {
    const int width = std::max(1, static_cast<int>(std::lround(image.width * scale)));
    const int height = std::max(1, static_cast<int>(std::lround(image.height * scale)));
    return resize(image, width, height);
}

Image resize(const Image& image, int width, int height) {
    if (width == image.width && height == image.height) return image;
    const Canvas source(image), target(width, height);
    SetStretchBltMode(target.dc(), width < image.width ? HALFTONE : COLORONCOLOR); // smooth when smaller, crisp when larger
    SetBrushOrgEx(target.dc(), 0, 0, nullptr);
    StretchBlt(target.dc(), 0, 0, width, height, source.dc(), 0, 0, image.width, image.height, SRCCOPY);
    return target.toImage();
}

double limitedScale(const Image& image, double scale, int maxSide) {
    return maxSide > 0 ? std::min(scale, static_cast<double>(maxSide) / std::max(image.width, image.height)) : scale;
}

bool isAllBlack(const Image& image) {
    return std::ranges::none_of(image.pixels, [](uint32_t pixel) { return (pixel & kColorMask) != 0; });
}

bool looksDifferent(const Image& a, const Image& b) {
    if (a.width != b.width || a.height != b.height) return true;
    constexpr int kCaretPixels = 128;
    int different = 0;
    for (size_t i = 0; i < a.pixels.size(); ++i)
        if (a.pixels[i] != b.pixels[i] && ++different > kCaretPixels) return true;
    return false;
}

void savePng(const Image& image, const std::filesystem::path& file) {
    createParentFolders(file);
    const auto check = [&](HRESULT result) {
        if (FAILED(result)) fail("cannot write the PNG file: " + toUtf8(file.native()));
    };
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    check(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)));
    check(factory->CreateStream(&stream));
    check(stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE));
    check(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder));
    check(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache));
    check(encoder->CreateNewFrame(&frame, nullptr));
    check(frame->Initialize(nullptr));
    check(frame->SetSize(image.width, image.height));
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    check(frame->SetPixelFormat(&format));
    check(frame->WritePixels(image.height, image.width * 4, static_cast<UINT>(image.pixels.size() * 4),
                             reinterpret_cast<BYTE*>(const_cast<uint32_t*>(image.pixels.data()))));
    check(frame->Commit());
    check(encoder->Commit());
}
