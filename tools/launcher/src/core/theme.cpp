// Ringsmith launcher (ER-425): see theme.h.
#include "theme.h"
#include "settings.h"

#include <charconv>

namespace fs = std::filesystem;

namespace ringsmith
{
namespace
{
constexpr const char *kNames[kParts] = {"background", "panel", "text", "dim_text", "control", "control_hover",
                                        "accent", "accent_hover", "accent_text", "warning"};

bool colour(std::string_view s, Colour &out)
{
    if (!s.empty() && s[0] == '#')
        s.remove_prefix(1);
    std::uint32_t v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v, 16);
    if ((s.size() != 6u && s.size() != 8u) || r.ec != std::errc{} || r.ptr != s.data() + s.size())
        return false;
    if (s.size() == 6u)
        v = (v << 8) | 0xFFu;
    out = {static_cast<std::uint8_t>(v >> 24), static_cast<std::uint8_t>(v >> 16), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)};
    return true;
}
} // namespace

const char *partName(Part p) { return kNames[p]; }

Theme loadTheme(const fs::path &folder)
{
    Theme t;
    t.colours = {{{22, 24, 29}, {30, 33, 40}, {232, 230, 224}, {158, 160, 166}, {46, 50, 60}, {62, 67, 80},
                  {186, 146, 72}, {208, 168, 92}, {20, 18, 14}, {224, 124, 92}}};
    const auto text = readFile(folder / "theme.ini", kMaxSettingsBytes + 1u);
    if (!text)
        return t;
    Ini ini;
    std::string why;
    if (!ini.parse(*text, &why))
    {
        t.notes.push_back("theme.ini: " + why);
        return t;
    }
    const auto note = [&](const char *key, const std::string &v) { t.notes.push_back(std::string("theme.ini: ") + key + " = " + v + " is not usable"); };
    for (int i = 0; i < kParts; ++i)
        if (const auto v = ini.get("colours", kNames[i]); v && !v->empty() && !colour(*v, t.colours[static_cast<std::size_t>(i)]))
            note(kNames[i], *v);
    const auto number = [&](const char *section, const char *key, float low, float high, float &out)
    {
        const auto v = ini.get(section, key);
        if (!v || v->empty())
            return;
        float n = 0;
        const auto r = std::from_chars(v->data(), v->data() + v->size(), n);
        if (r.ec == std::errc{} && r.ptr == v->data() + v->size() && n >= low && n <= high)
            out = n;
        else
            note(key, *v);
    };
    float w = static_cast<float>(t.width), h = static_cast<float>(t.height);
    number("layout", "width", 640.0f, 1920.0f, w);
    number("layout", "height", 480.0f, 1080.0f, h);
    number("layout", "rounding", 0.0f, 20.0f, t.rounding);
    number("font", "size", 12.0f, 40.0f, t.fontSize);
    number("font", "title_size", 12.0f, 96.0f, t.titleSize);
    t.width = static_cast<int>(w);
    t.height = static_cast<int>(h);
    if (const auto v = ini.get("layout", "title"))
        t.title = *v; // empty: no title text, for a logo
    const auto file = [&](const char *section, const char *key, fs::path &out)
    {
        const auto v = ini.get(section, key);
        if (!v || v->empty())
            return;
        const fs::path p = pathFromUtf8(*v);
        std::error_code ec;
        bool inside = !p.is_absolute() && !p.has_root_name();
        for (const auto &piece : p)
            inside = inside && piece != "..";
        if (inside && fs::is_regular_file(folder / p, ec)) // a theme uses its own folder only
            out = folder / p;
        else
            note(key, *v);
    };
    file("font", "file", t.font);
    file("font", "title_file", t.titleFont);
    file("pictures", "background", t.background);
    file("pictures", "logo", t.logo);
    return t;
}
} // namespace ringsmith
