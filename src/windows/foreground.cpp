#include "windows/foreground.h"

namespace {

bool waitUntilForeground(HWND window, int attempts) {
    for (int i = 0; i < attempts && !isForeground(window); ++i) Sleep(20);
    return isForeground(window);
}

} // namespace

bool isForeground(HWND window) {
    const HWND foreground = GetAncestor(GetForegroundWindow(), GA_ROOT);
    return foreground && foreground == GetAncestor(window, GA_ROOT); // both are null when nothing is in front and the window is gone
}

bool bringToFront(HWND window) {
    const HWND root = GetAncestor(window, GA_ROOT);
    if (IsIconic(root)) ShowWindow(root, SW_RESTORE);
    if (isForeground(root)) return true;
    if (SetForegroundWindow(root) && isForeground(root)) return true;

    // Windows only lets the foreground thread hand over the foreground. Sharing its input state
    // counts as being that thread.
    const DWORD self = GetCurrentThreadId();
    const DWORD foregroundThread = GetWindowThreadProcessId(GetForegroundWindow(), nullptr);
    const bool attached = foregroundThread && foregroundThread != self && AttachThreadInput(self, foregroundThread, TRUE);
    BringWindowToTop(root);
    SetForegroundWindow(root);
    if (attached) AttachThreadInput(self, foregroundThread, FALSE);
    if (waitUntilForeground(root, 10)) return true;

    // The process that produced the last input event may also change the foreground: a mouse move by zero is enough.
    INPUT input{.type = INPUT_MOUSE};
    input.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &input, sizeof(input));
    SetForegroundWindow(root);
    return waitUntilForeground(root, 15);
}
