#pragma once
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

enum class OptionKind {
    Flag,        // --name
    Text,        // --name <text>, must not be empty
    TextOrEmpty, // --name <text>
    Integer,     // --name <whole number within [min, max]>
    Real,        // --name <number within [min, max]>
    Choice,      // --name <one of the words in `value`, separated by |>
};

struct OptionSpec {
    std::string_view name;
    OptionKind kind;
    std::string_view value; // placeholder shown in help, or the list of choices
    std::string_view help;
    double min = 0, max = 0; // for Integer and Real
};
using OptionGroup = std::vector<OptionSpec>;

class Args;

struct CommandSpec {
    std::string_view name;
    std::string_view section;
    std::string_view action; // choices of the word after the command ("get|set"); empty = none. The word is required.
    std::vector<const OptionGroup*> options;
    std::string_view summary;
    std::string_view details; // extra help text, may be empty
    int (*run)(const Args&);

    const OptionSpec* findOption(std::string_view optionName) const;
};

// The parsed command line. Everything is validated here, before a command does anything:
// unknown options, missing values, repeated options, stray words and numbers out of range all fail.
class Args {
public:
    // `words` starts after the command name.
    Args(const CommandSpec& command, const std::vector<std::wstring>& words);

    std::string_view command() const { return command_.name; }
    const std::string& action() const { return action_; }

    // Asking for an option that the command does not declare is a bug and throws.
    bool has(std::string_view name) const;
    bool isDeclared(std::string_view name) const { return command_.findOption(name) != nullptr; }
    std::wstring text(std::string_view name) const; // empty when absent
    std::string choice(std::string_view name, std::string_view fallback) const;
    std::optional<int> integer(std::string_view name) const;
    int integer(std::string_view name, int fallback) const { return integer(name).value_or(fallback); }
    std::optional<double> real(std::string_view name) const;
    double real(std::string_view name, double fallback) const { return real(name).value_or(fallback); }

private:
    const std::wstring* find(std::string_view name) const;

    const CommandSpec& command_;
    std::string action_;
    std::map<std::string, std::wstring, std::less<>> values_;
};
