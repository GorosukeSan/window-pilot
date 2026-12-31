#include "input/virtual_cursor.h"

#include <filesystem>
#include <format>
#include <fstream>

#include "core/files.h"
#include "core/process.h"
#include "core/text.h"
#include "windows/window_info.h"

namespace fs = std::filesystem;

namespace {

fs::path cursorFolder() { return dataFolder() / L"cursors"; }

fs::path cursorFile(HWND window) { return cursorFolder() / std::format(L"0x{:X}.txt", reinterpret_cast<uintptr_t>(window)); }

// Windows reuses window handles. A point must never carry over to a window that got the handle later.
unsigned long long ownerId(HWND window) { return processStartTime(windowProcess(window)); }

void removeFilesOfClosedWindows() {
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(cursorFolder(), error)) {
        const auto handle = parseUnsigned(entry.path().stem().native());
        if (handle && !IsWindow(reinterpret_cast<HWND>(static_cast<uintptr_t>(*handle)))) fs::remove(entry.path(), error);
    }
}

} // namespace

std::optional<POINT> loadVirtualCursor(HWND window) {
    std::ifstream file(cursorFile(window));
    POINT point{};
    DWORD pid = 0;
    unsigned long long owner = 0;
    if (!(file >> point.x >> point.y >> pid >> owner)) return std::nullopt;
    if (pid != windowProcess(window) || owner != ownerId(window)) return std::nullopt;
    return point;
}

void saveVirtualCursor(HWND window, POINT client) {
    removeFilesOfClosedWindows();
    const fs::path path = cursorFile(window);
    createParentFolders(path);
    std::ofstream file(path, std::ios::trunc);
    file << client.x << ' ' << client.y << ' ' << windowProcess(window) << ' ' << ownerId(window) << '\n';
}

void forgetVirtualCursor(HWND window) {
    std::error_code error;
    fs::remove(cursorFile(window), error);
}
