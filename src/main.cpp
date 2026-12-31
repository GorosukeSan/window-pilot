#include <format>

#include <windows.h>
#include <objbase.h>

#include "cli/command_table.h"
#include "core/error.h"
#include "core/output.h"
#include "core/text.h"

namespace {

struct ComApartment {
    ComApartment() { result = CoInitializeEx(nullptr, COINIT_MULTITHREADED); }
    ~ComApartment() {
        if (SUCCEEDED(result)) CoUninitialize();
    }
    HRESULT result;
};

const CommandSpec& requireCommand(const std::wstring& word) {
    const CommandSpec* command = findCommand(toUtf8(toLower(word)));
    if (!command) fail(std::format("unknown command \"{}\" (window-pilot help lists them)", toUtf8(word)));
    return *command;
}

int run(std::vector<std::wstring> words) {
    if (words.empty() || ((words[0] == L"help" || words[0] == L"--help") && words.size() == 1)) {
        printText(overviewHelp());
        return 0;
    }
    if (words[0] == L"--version" && words.size() == 1) {
        printLine(Json::object().set("ok", true).set("name", "window-pilot").set("version", WINDOW_PILOT_VERSION));
        return 0;
    }
    const bool helpFirst = words[0] == L"help" && words.size() == 2;
    const CommandSpec& command = requireCommand(words[helpFirst ? 1 : 0]);
    if (helpFirst || words.back() == L"--help") {
        printText(commandHelp(command));
        return 0;
    }
    words.erase(words.begin());
    return command.run(Args(command, words));
}

} // namespace

int wmain(int argc, wchar_t** argv) {
    // Without this Windows would hand out scaled coordinates that differ from the pixels in a screenshot.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const ComApartment com;
    try {
        return run({argv + 1, argv + argc});
    } catch (const std::exception& error) {
        printLine(Json::object().set("ok", false).set("error", error.what()));
        return 1;
    }
}
