#pragma once
#include <utility>

#include <windows.h>

// Owns a Win32 resource and releases it with Close.
template <class T, auto Close>
class Unique {
public:
    Unique() = default;
    explicit Unique(T value) : value_(value) {}
    Unique(Unique&& other) noexcept : value_(std::exchange(other.value_, T{})) {}
    Unique& operator=(Unique&& other) noexcept {
        std::swap(value_, other.value_);
        return *this;
    }
    ~Unique() {
        if (value_) Close(value_);
    }

    T get() const { return value_; }
    T release() { return std::exchange(value_, T{}); }
    explicit operator bool() const { return value_ != T{}; }

private:
    T value_{};
};

using UniqueHandle = Unique<HANDLE, [](HANDLE handle) { CloseHandle(handle); }>;
using UniqueDesktop = Unique<HDESK, [](HDESK desktop) { CloseDesktop(desktop); }>;
using UniqueScreenDc = Unique<HDC, [](HDC dc) { ReleaseDC(nullptr, dc); }>;
using UniqueMemoryDc = Unique<HDC, [](HDC dc) { DeleteDC(dc); }>;
using UniqueBitmap = Unique<HBITMAP, [](HBITMAP bitmap) { DeleteObject(bitmap); }>;
using UniquePen = Unique<HPEN, [](HPEN pen) { DeleteObject(pen); }>;
using UniqueBrush = Unique<HBRUSH, [](HBRUSH brush) { DeleteObject(brush); }>;
using UniqueFont = Unique<HFONT, [](HFONT font) { DeleteObject(font); }>;

// Selects a GDI object and puts the previous one back, so the object can be deleted safely.
class SelectScope {
public:
    SelectScope(HDC dc, HGDIOBJ object) : dc_(dc), previous_(SelectObject(dc, object)) {}
    ~SelectScope() { SelectObject(dc_, previous_); }
    SelectScope(const SelectScope&) = delete;
    SelectScope& operator=(const SelectScope&) = delete;

private:
    HDC dc_;
    HGDIOBJ previous_;
};
