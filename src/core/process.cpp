#include "core/process.h"

#include "core/handles.h"

namespace {

UniqueHandle openForQuery(DWORD pid) { return UniqueHandle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)); }

std::optional<bool> tokenIsElevated(HANDLE process) {
    HANDLE raw = nullptr;
    if (!OpenProcessToken(process, TOKEN_QUERY, &raw)) return std::nullopt;
    const UniqueHandle token(raw);
    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    if (!GetTokenInformation(token.get(), TokenElevation, &elevation, sizeof(elevation), &size)) return std::nullopt;
    return elevation.TokenIsElevated != 0;
}

} // namespace

std::wstring processPath(DWORD pid) {
    const UniqueHandle process = openForQuery(pid);
    if (!process) return {};
    std::wstring path(32768, L'\0'); // the longest path Windows can return
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process.get(), 0, path.data(), &length)) return {};
    path.resize(length);
    return path;
}

std::wstring processName(DWORD pid) {
    const std::wstring path = processPath(pid);
    return path.substr(path.find_last_of(L'\\') + 1); // npos + 1 == 0: no folder part
}

std::optional<bool> isElevated(DWORD pid) {
    const UniqueHandle process = openForQuery(pid);
    return process ? tokenIsElevated(process.get()) : std::nullopt;
}

bool isSelfElevated() { return tokenIsElevated(GetCurrentProcess()).value_or(false); }

unsigned long long processStartTime(DWORD pid) {
    const UniqueHandle process = openForQuery(pid);
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!process || !GetProcessTimes(process.get(), &created, &exited, &kernel, &user)) return 0;
    return (static_cast<unsigned long long>(created.dwHighDateTime) << 32) | created.dwLowDateTime;
}
