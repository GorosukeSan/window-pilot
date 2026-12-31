#pragma once
#include <optional>
#include <string>

#include <windows.h>

std::wstring processPath(DWORD pid);
std::wstring processName(DWORD pid); // "notepad.exe", empty when the process cannot be opened

std::optional<bool> isElevated(DWORD pid); // nullopt when Windows does not say
bool isSelfElevated();

// Together with the id this identifies one run of a process, because Windows reuses ids.
unsigned long long processStartTime(DWORD pid);
