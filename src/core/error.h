#pragma once
#include <stdexcept>
#include <string>

// Every expected failure is reported this way: main() turns it into {"ok":false,"error":...} and exit code 1.
[[noreturn]] inline void fail(const std::string& message) { throw std::runtime_error(message); }
