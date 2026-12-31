#include "core/files.h"

#include <iterator>
#include <string_view>

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>

#include "core/error.h"
#include "core/text.h"

namespace fs = std::filesystem;

namespace {

// The error_code overloads are used because the text of a filesystem_error is not UTF-8.
void createFolders(const fs::path& folder) {
    std::error_code error;
    fs::create_directories(folder, error);
    if (error && !fs::is_directory(folder, error)) fail("cannot create the folder: " + toUtf8(folder.native()));
}

std::wstring environmentVariable(const wchar_t* name) {
    const DWORD size = GetEnvironmentVariableW(name, nullptr, 0);
    if (!size) return {};
    std::wstring value(size, L'\0');
    value.resize(GetEnvironmentVariableW(name, value.data(), size));
    return value;
}

fs::path defaultDataFolder() {
    wchar_t* localAppData = nullptr;
    const HRESULT result = SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData);
    const fs::path folder = SUCCEEDED(result) ? fs::path(localAppData) : fs::path();
    CoTaskMemFree(localAppData);
    if (folder.empty()) fail("the local app data folder is not available; set WINDOW_PILOT_HOME");
    return folder / L"WindowPilotCli";
}

} // namespace

fs::path dataFolder() {
    const std::wstring home = environmentVariable(L"WINDOW_PILOT_HOME");
    const fs::path folder = home.empty() ? defaultDataFolder() : absolutePath(home);
    createFolders(folder);
    return folder;
}

void createParentFolders(const fs::path& file) {
    if (file.has_parent_path()) createFolders(file.parent_path());
}

fs::path absolutePath(const std::wstring& path) {
    std::error_code error;
    const fs::path result = fs::absolute(path, error);
    if (error) fail("not a usable path: " + toUtf8(path));
    return result;
}

std::ofstream openLog(const fs::path& file, bool append) {
    createParentFolders(file);
    std::ofstream log(file, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!log) fail("cannot write the log file: " + toUtf8(file.native()));
    return log;
}

std::wstring readTextFile(const fs::path& file) {
    std::ifstream input(file, std::ios::binary);
    if (!input) fail("cannot read the file: " + toUtf8(file.native()));
    const std::string bytes{std::istreambuf_iterator<char>(input), {}};
    std::string_view text = bytes;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    return toWide(text);
}
