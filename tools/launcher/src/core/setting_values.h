// Ringsmith: what one setting is and which values it takes. One source file for the launcher and the game (ER-427): the
// game's copies of this file and of ini.* (src/lib/ringsmith in its patch) have the same bytes. GPL-3.0, as the port.
#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace ringsmith
{
enum class Type { Switch, Choice, Number, Size, Monitor, Text };

struct Setting
{
    const char *section, *key;
    Type type;
    const char *variable;  // the environment variable that sets it and always wins; "" = none
    const char *builtIn;   // what the game does when nothing is set (as shipped / as today)
    const char *firstRun;  // what the launcher writes into a new file
    const char *choices;   // Choice: "a|b|c"; Number: "low|high"
};

// The value in its one written form ("ON" -> "on"), or nothing when it is not a value of this setting.
std::optional<std::string> normalized(const Setting &s, std::string_view value);

std::optional<int> wholeNumber(std::string_view s);
// "AxB" or "A,B"
std::optional<std::pair<int, int>> twoNumbers(std::string_view s, char between);
} // namespace ringsmith
