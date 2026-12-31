"""A window that behaves in a way the tool's own test window does not. Prints its handle, then one line per click or request to close.

    python odd_window.py unaware|black|hang|pause|plain

unaware: ignores the scaling of the monitor, so Windows enlarges it. Has a red box at 200,100-240,140 of its own pixels.
black:   paints nothing but black inside its frame.
hang:    stops answering as soon as it is open.
pause:   does not answer for the first four seconds, and never closes.
plain:   nothing odd.
"""

import ctypes
import sys
import time
from ctypes import wintypes as w

mode = sys.argv[1]
user32, gdi32 = ctypes.WinDLL("user32"), ctypes.WinDLL("gdi32")
LRESULT = ctypes.c_ssize_t
WindowProc = ctypes.WINFUNCTYPE(LRESULT, w.HWND, w.UINT, w.WPARAM, w.LPARAM)

user32.SetThreadDpiAwarenessContext.argtypes = [ctypes.c_void_p]
user32.SetThreadDpiAwarenessContext(ctypes.c_void_p(-1 if mode == "unaware" else -4))
user32.DefWindowProcW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
user32.DefWindowProcW.restype = LRESULT
user32.CreateWindowExW.argtypes = [w.DWORD, w.LPCWSTR, w.LPCWSTR, w.DWORD, *[ctypes.c_int] * 4, w.HWND, w.HANDLE, w.HANDLE, ctypes.c_void_p]
user32.CreateWindowExW.restype = w.HWND
user32.SetWindowPos.argtypes = [w.HWND, w.HWND, *[ctypes.c_int] * 4, w.UINT]
user32.BeginPaint.argtypes = user32.EndPaint.argtypes = [w.HWND, ctypes.c_void_p]
user32.BeginPaint.restype = w.HDC
user32.FillRect.argtypes = [w.HDC, ctypes.c_void_p, w.HANDLE]
gdi32.CreateSolidBrush.restype = w.HANDLE


class WindowClass(ctypes.Structure):
    _fields_ = [
        ("style", w.UINT), ("procedure", WindowProc), ("class_extra", ctypes.c_int), ("window_extra", ctypes.c_int),
        ("instance", w.HANDLE), ("icon", w.HANDLE), ("cursor", w.HANDLE), ("background", w.HANDLE),
        ("menu", w.LPCWSTR), ("name", w.LPCWSTR),
    ]  # fmt: skip


@WindowProc
def procedure(window, message, wparam, lparam):
    if message == 0x0201:  # WM_LBUTTONDOWN
        print(ctypes.c_short(lparam & 0xFFFF).value, ctypes.c_short(lparam >> 16 & 0xFFFF).value, flush=True)
    if message == 0x0010:  # WM_CLOSE
        print("close", flush=True)
        if mode == "pause":
            return 0
    if message == 0x000F and mode == "unaware":  # WM_PAINT
        paint = ctypes.create_string_buffer(128)
        dc = user32.BeginPaint(window, paint)
        user32.FillRect(dc, ctypes.byref(w.RECT(200, 100, 240, 140)), gdi32.CreateSolidBrush(0x0000FF))
        user32.EndPaint(window, paint)
        return 0
    return user32.DefWindowProcW(window, message, wparam, lparam)


background = gdi32.CreateSolidBrush(0x000000 if mode == "black" else 0xFFFFFF)
definition = WindowClass(procedure=procedure, background=background, name="WindowPilotOddWindow")
user32.RegisterClassW(ctypes.byref(definition))
handle = user32.CreateWindowExW(0, definition.name, "Odd window", 0xCF0000, 50, 50, 400, 300, None, None, None, None)
user32.SetWindowPos(handle, 1, 0, 0, 0, 0, 0x53)  # show at the bottom without activating
message = w.MSG()
started = time.monotonic()
print(hex(handle), flush=True)
if mode == "pause":
    time.sleep(4)
while user32.GetMessageW(ctypes.byref(message), None, 0, 0) > 0:
    user32.TranslateMessage(ctypes.byref(message))
    user32.DispatchMessageW(ctypes.byref(message))
    if mode == "hang" and time.monotonic() - started > 0.3:
        time.sleep(120)
