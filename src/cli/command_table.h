#pragma once
#include <string>
#include <string_view>

#include "cli/options.h"

// The one place that knows which commands and options exist. Parsing and help both come from it.
const CommandSpec* findCommand(std::string_view name);

std::string overviewHelp();
std::string commandHelp(const CommandSpec& command);
