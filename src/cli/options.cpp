#include "cli/options.h"

#include <algorithm>
#include <format>
#include <stdexcept>

#include "core/error.h"
#include "core/text.h"

namespace {

// Returns the word in the spelling of the list, or nothing when it is not in the list.
std::optional<std::string> matchChoice(std::string_view choices, std::wstring_view word) {
    for (const std::wstring& choice : split(toWide(choices), L'|'))
        if (equalsIgnoreCase(choice, word)) return toUtf8(choice);
    return std::nullopt;
}

void checkRange(const OptionSpec& option, std::optional<double> number, std::string_view kindName, const std::wstring& value) {
    if (!number) fail(std::format("--{} expects {}, got \"{}\"", option.name, kindName, toUtf8(value)));
    if (*number < option.min || *number > option.max)
        fail(std::format("--{} must be between {} and {}, got {}", option.name, option.min, option.max, toUtf8(value)));
}

void validate(const OptionSpec& option, const std::wstring& value) {
    switch (option.kind) {
    case OptionKind::Flag:
    case OptionKind::TextOrEmpty: break;
    case OptionKind::Text:
        // An empty value usually comes from an unset shell variable. Ignoring it would widen the
        // window selection without anybody noticing.
        if (value.empty()) fail(std::format("--{} is empty", option.name));
        break;
    case OptionKind::Integer: checkRange(option, parseInteger(value), "a whole number", value); break;
    case OptionKind::Real: checkRange(option, parseReal(value), "a number", value); break;
    case OptionKind::Choice:
        if (!matchChoice(option.value, value))
            fail(std::format("--{} must be one of {}, got \"{}\"", option.name, option.value, toUtf8(value)));
        break;
    }
}

bool isOption(std::wstring_view word) { return word.size() > 2 && word.starts_with(L"--"); }

} // namespace

const OptionSpec* CommandSpec::findOption(std::string_view optionName) const {
    for (const OptionGroup* group : options)
        for (const OptionSpec& option : *group)
            if (option.name == optionName) return &option;
    return nullptr;
}

Args::Args(const CommandSpec& command, const std::vector<std::wstring>& words) : command_(command) {
    for (size_t i = 0; i < words.size(); ++i) {
        const std::wstring& word = words[i];
        if (!isOption(word)) {
            if (command.action.empty() || !action_.empty())
                fail(std::format("unexpected word \"{}\" (quote values that contain spaces)", toUtf8(word)));
            const auto action = matchChoice(command.action, word);
            if (!action) fail(std::format("{} must be followed by one of {}, got \"{}\"", command.name, command.action, toUtf8(word)));
            action_ = *action;
            continue;
        }

        const size_t equals = word.find(L'=');
        const std::string name = toUtf8(std::wstring_view(word).substr(2, equals == std::wstring::npos ? equals : equals - 2));
        const OptionSpec* option = command.findOption(name);
        if (!option) fail(std::format("unknown option --{} for {} (see: window-pilot help {})", name, command.name, command.name));
        if (values_.contains(name)) fail(std::format("--{} is given twice", name));

        std::wstring value;
        if (option->kind == OptionKind::Flag) {
            if (equals != std::wstring::npos) fail(std::format("--{} takes no value", name));
        } else if (equals != std::wstring::npos) {
            value = word.substr(equals + 1);
        } else {
            // "--title --exact" is a forgotten title, not a window called "--exact".
            const bool missing = i + 1 >= words.size() ||
                                 (isOption(words[i + 1]) && command.findOption(toUtf8(std::wstring_view(words[i + 1]).substr(2))));
            if (missing) fail(std::format("--{} needs a value (use --{}=... for a value that looks like an option)", name, name));
            value = words[++i];
        }
        validate(*option, value);
        values_.emplace(name, std::move(value));
    }
    if (!command.action.empty() && action_.empty()) fail(std::format("{} must be followed by one of {}", command.name, command.action));
}

const std::wstring* Args::find(std::string_view name) const {
    if (!command_.findOption(name)) throw std::logic_error(std::format("{} does not declare --{}", command_.name, name));
    const auto found = values_.find(name);
    return found == values_.end() ? nullptr : &found->second;
}

bool Args::has(std::string_view name) const { return find(name) != nullptr; }

std::wstring Args::text(std::string_view name) const {
    const std::wstring* value = find(name);
    return value ? *value : std::wstring();
}

std::string Args::choice(std::string_view name, std::string_view fallback) const {
    const std::wstring* value = find(name);
    return value ? *matchChoice(command_.findOption(name)->value, *value) : std::string(fallback);
}

std::optional<int> Args::integer(std::string_view name) const {
    const std::wstring* value = find(name);
    return value ? parseInteger(*value) : std::nullopt;
}

std::optional<double> Args::real(std::string_view name) const {
    const std::wstring* value = find(name);
    return value ? parseReal(*value) : std::nullopt;
}
