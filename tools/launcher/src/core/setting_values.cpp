// Ringsmith: see setting_values.h.
#include "setting_values.h"

#include "ini.h"

#include <charconv>
#include <vector>

namespace ringsmith
{
namespace
{
std::vector<std::string_view> split(std::string_view s)
{
    std::vector<std::string_view> out;
    while (true)
    {
        const auto bar = s.find('|');
        out.push_back(s.substr(0, bar));
        if (bar == std::string_view::npos)
            return out;
        s.remove_prefix(bar + 1);
    }
}
} // namespace

std::optional<int> wholeNumber(std::string_view s)
{
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || r.ec != std::errc{} || r.ptr != s.data() + s.size())
        return std::nullopt;
    return v;
}

std::optional<std::pair<int, int>> twoNumbers(std::string_view s, char between)
{
    const auto at = s.find(between);
    if (at == std::string_view::npos)
        return std::nullopt;
    const auto a = wholeNumber(trimmed(s.substr(0, at))), b = wholeNumber(trimmed(s.substr(at + 1)));
    if (!a || !b)
        return std::nullopt;
    return std::pair{*a, *b};
}

std::optional<std::string> normalized(const Setting &s, std::string_view given)
{
    const std::string v = trimmed(given), low = lowered(v);
    switch (s.type)
    {
    case Type::Switch:
        if (low == "on" || low == "yes" || low == "true" || low == "1")
            return "on";
        if (low == "off" || low == "no" || low == "false" || low == "0")
            return "off";
        return std::nullopt;
    case Type::Choice:
        for (const auto c : split(s.choices))
            if (low == c)
                return low;
        return std::nullopt;
    case Type::Number:
    {
        const auto limits = split(s.choices);
        const auto n = wholeNumber(v);
        if (!n || *n < *wholeNumber(limits[0]) || *n > *wholeNumber(limits[1]))
            return std::nullopt;
        return std::to_string(*n);
    }
    case Type::Size:
    {
        const auto n = twoNumbers(low, 'x');
        if (!n || n->first < 320 || n->second < 224 || n->first > 16384 || n->second > 16384)
            return std::nullopt;
        return std::to_string(n->first) + "x" + std::to_string(n->second);
    }
    case Type::Monitor:
    {
        if (low == "primary")
            return low;
        const auto n = twoNumbers(low, ',');
        if (!n)
            return std::nullopt;
        return std::to_string(n->first) + "," + std::to_string(n->second);
    }
    case Type::Text:
        if (v.empty())
            return std::nullopt;
        return v;
    }
    return std::nullopt;
}
} // namespace ringsmith
