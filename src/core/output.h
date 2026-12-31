#pragma once
#include <string>

#include "core/json.h"

// Both return false when nobody can receive the output any more.
bool printText(const std::string& utf8);
bool printLine(const Json& json); // one result = one line on stdout

bool isOutputAbandoned(); // stdout is a pipe whose reader has gone away
