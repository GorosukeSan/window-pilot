#include "windows/responsiveness.h"

bool isResponding(HWND window, DWORD timeoutMs) {
    if (IsHungAppWindow(window)) return false;
    DWORD_PTR ignored = 0;
    SetLastError(ERROR_SUCCESS);
    if (SendMessageTimeoutW(window, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, timeoutMs, &ignored)) return true;
    return GetLastError() == ERROR_ACCESS_DENIED; // blocked by Windows, which says nothing about the program
}

void requireResponding(HWND window, DWORD timeoutMs) {
    if (!isResponding(window, timeoutMs)) throw NotResponding();
}
