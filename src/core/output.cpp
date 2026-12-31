#include "core/output.h"

#include <windows.h>
#include <winternl.h>

#include "core/text.h"

namespace {

// From the driver kit (ntifs.h); the normal SDK has no call that tells the state of the other end of a pipe.
struct PipeLocalInformation {
    ULONG type, configuration, maximumInstances, currentInstances;
    ULONG inboundQuota, readDataAvailable, outboundQuota, writeQuotaAvailable;
    ULONG state, end;
};
constexpr int kFilePipeLocalInformation = 24;
constexpr ULONG kPipeConnected = 3;

} // namespace

bool printText(const std::string& utf8) {
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0, written = 0;
    if (GetConsoleMode(output, &mode)) {
        // A console shows UTF-8 bytes in its own code page; UTF-16 is always right.
        const std::wstring text = toWide(utf8);
        return WriteConsoleW(output, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0;
    }
    for (size_t done = 0; done < utf8.size(); done += written)
        if (!WriteFile(output, utf8.data() + done, static_cast<DWORD>(utf8.size() - done), &written, nullptr) || !written) return false;
    return true;
}

bool printLine(const Json& json) { return printText(json.dump() + "\n"); }

bool isOutputAbandoned() {
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetFileType(output) != FILE_TYPE_PIPE) return false;
    // Writing nothing would also tell, but the reader would take it for the end of the output.
    using Query = NTSTATUS(NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, int);
    static const auto query = reinterpret_cast<Query>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationFile")));
    IO_STATUS_BLOCK status{};
    PipeLocalInformation information{};
    if (!query || query(output, &status, &information, sizeof(information), kFilePipeLocalInformation) < 0) return false;
    return information.state != kPipeConnected;
}
