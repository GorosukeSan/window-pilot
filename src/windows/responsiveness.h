#pragma once
#include <exception>
#include <memory>
#include <optional>
#include <stdexcept>
#include <thread>
#include <type_traits>

#include <windows.h>
#include <objbase.h>

#include "core/handles.h"

// Thrown instead of waiting for a program that has stopped answering.
struct NotResponding : std::runtime_error {
    NotResponding() : runtime_error("the window is not responding; wait --for responsive tells when it recovers") {}
};

bool isResponding(HWND window, DWORD timeoutMs = 2000);
void requireResponding(HWND window, DWORD timeoutMs = 2000);

// Runs `call`, which waits for the program of `window` to answer, and gives up when that takes too long or the
// window hangs. A call that is stuck inside Windows cannot be cancelled, so its thread is left behind until this
// process ends. For that reason `call` has to own everything it uses.
template <class Call>
auto callWindow(HWND window, DWORD maxMs, Call call) -> std::optional<std::invoke_result_t<Call&>> {
    struct State {
        UniqueHandle done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
        std::optional<std::invoke_result_t<Call&>> result;
        std::exception_ptr error;
    };
    const auto state = std::make_shared<State>();
    std::thread([state, call = std::move(call)]() mutable {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); // shares its objects with the main thread
        try {
            state->result = call();
        } catch (...) {
            state->error = std::current_exception();
        }
        if (SUCCEEDED(com)) CoUninitialize();
        SetEvent(state->done.get());
    }).detach();

    const ULONGLONG start = GetTickCount64();
    while (WaitForSingleObject(state->done.get(), 50) == WAIT_TIMEOUT)
        if (GetTickCount64() - start >= maxMs || IsHungAppWindow(window)) return std::nullopt;
    if (state->error) std::rethrow_exception(state->error);
    return std::move(state->result);
}

template <class Call>
auto requireAnswer(HWND window, Call call, DWORD maxMs = 60'000) {
    requireResponding(window);
    auto result = callWindow(window, maxMs, std::move(call));
    if (!result) throw NotResponding();
    return std::move(*result);
}
