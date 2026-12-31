"""Runs test_desktop.py on a desktop of its own that is never shown.

Windows can have several desktops at once, and only one of them receives the user's input. Windows on another one
cannot cover anything or take the focus. The clipboard is shared by all desktops, so the tests never write to it
here; `--clipboard` runs that single test in a separate window station, which has its own clipboard.
"""

import ctypes
import os
import subprocess
import sys
from ctypes import wintypes
from pathlib import Path

GENERIC_ALL = 0x10000000
STARTF_USESTDHANDLES = 0x100

user32 = ctypes.WinDLL("user32", use_last_error=True)
advapi32 = ctypes.WinDLL("advapi32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)


class StartupInfo(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD), ("reserved", wintypes.LPWSTR), ("desktop", wintypes.LPWSTR), ("title", wintypes.LPWSTR),
        ("x", wintypes.DWORD), ("y", wintypes.DWORD), ("width", wintypes.DWORD), ("height", wintypes.DWORD),
        ("columns", wintypes.DWORD), ("rows", wintypes.DWORD), ("fill", wintypes.DWORD), ("flags", wintypes.DWORD),
        ("show", wintypes.WORD), ("reserved_size", wintypes.WORD), ("reserved_data", ctypes.c_void_p),
        ("stdin", wintypes.HANDLE), ("stdout", wintypes.HANDLE), ("stderr", wintypes.HANDLE),
    ]  # fmt: skip


class ProcessInformation(ctypes.Structure):
    _fields_ = [("process", wintypes.HANDLE), ("thread", wintypes.HANDLE), ("pid", wintypes.DWORD), ("tid", wintypes.DWORD)]


for function in (user32.CreateDesktopW, user32.CreateWindowStationW, user32.GetProcessWindowStation, kernel32.GetStdHandle):
    function.restype = wintypes.HANDLE
user32.CreateDesktopW.argtypes = [wintypes.LPCWSTR, ctypes.c_void_p, ctypes.c_void_p, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
user32.CreateWindowStationW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p]
user32.SetProcessWindowStation.argtypes = [wintypes.HANDLE]
user32.SetUserObjectSecurity.argtypes = [wintypes.HANDLE, ctypes.c_void_p, ctypes.c_void_p]
advapi32.ConvertStringSecurityDescriptorToSecurityDescriptorW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, ctypes.c_void_p, ctypes.c_void_p]
kernel32.LocalFree.argtypes = [ctypes.c_void_p]
user32.GetUserObjectInformationW.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p]
kernel32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
kernel32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
kernel32.SetHandleInformation.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD]


def check(value):
    if not value:
        raise ctypes.WinError(ctypes.get_last_error())
    return value


def allow_low_integrity(desktop):
    """Lets the test for blocked windows start a program with fewer rights here."""
    descriptor = ctypes.c_void_p()
    check(advapi32.ConvertStringSecurityDescriptorToSecurityDescriptorW("S:(ML;;NW;;;LW)", 1, ctypes.byref(descriptor), None))
    label = wintypes.DWORD(0x10)  # LABEL_SECURITY_INFORMATION
    check(user32.SetUserObjectSecurity(desktop, ctypes.byref(label), descriptor))
    kernel32.LocalFree(descriptor)


def create_place(own_clipboard):
    """Returns "station\\desktop" for CreateProcess. Both live until this process ends."""
    name = f"WindowPilotTests{os.getpid()}"
    if not own_clipboard:
        allow_low_integrity(check(user32.CreateDesktopW(name, None, None, 0, GENERIC_ALL, None)))
        return name
    station = check(user32.CreateWindowStationW(None, 0, GENERIC_ALL, None))  # only administrators may choose a name
    original = user32.GetProcessWindowStation()
    check(user32.SetProcessWindowStation(station))
    check(user32.CreateDesktopW(name, None, None, 0, GENERIC_ALL, None))
    check(user32.SetProcessWindowStation(original))
    station_name = ctypes.create_unicode_buffer(256)
    check(user32.GetUserObjectInformationW(station, 2, station_name, ctypes.sizeof(station_name), None))
    return f"{station_name.value}\\{name}"


def run(command, place):
    startup = StartupInfo(cb=ctypes.sizeof(StartupInfo), desktop=place, flags=STARTF_USESTDHANDLES)
    for field, number in (("stdin", -10), ("stdout", -11), ("stderr", -12)):
        handle = kernel32.GetStdHandle(number & 0xFFFFFFFF)
        kernel32.SetHandleInformation(handle, 1, 1)  # make it inheritable
        setattr(startup, field, handle)
    process = ProcessInformation()
    line = ctypes.create_unicode_buffer(subprocess.list2cmdline(command))
    check(kernel32.CreateProcessW(None, line, None, None, True, 0, None, None, ctypes.byref(startup), ctypes.byref(process)))
    kernel32.WaitForSingleObject(process.process, 0xFFFFFFFF)
    code = wintypes.DWORD()
    check(kernel32.GetExitCodeProcess(process.process, ctypes.byref(code)))
    return code.value


if __name__ == "__main__":
    arguments = sys.argv[1:]
    own_clipboard = "--clipboard" in arguments
    os.environ["WINDOW_PILOT_TEST_HIDDEN"] = "1"
    if own_clipboard:
        os.environ["WINDOW_PILOT_TEST_CLIPBOARD"] = "1"
        arguments = ["Clipboard"]
    tests = Path(__file__).with_name("test_desktop.py")
    sys.exit(run([sys.executable, str(tests), *arguments], create_place(own_clipboard)))
