// Ringsmith launcher (ER-424): see settings.h.
#include "settings.h"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstdlib>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <share.h>
#endif

namespace fs = std::filesystem;

namespace ringsmith
{
namespace
{
// Variables read before main() starts (PS2X_SPEEDUPS, PS2X_XGKICK_PATH, PS2X_VIF1_UNPACK, PS2X_VU1_BULK,
// PS2X_VU1_CAPTURE) must never be added here: the game reads this file too late for them.
// The PS2X_WINDOW_*, PS2X_ASPECT, PS2X_FILTER, PS2X_VSYNC (ER-427, ER-428) and PS2X_VOLUME (ER-389) variables are
// not in the game yet; it ignores them until then.
constexpr Setting kSettings[] = {
    {"game", "files", Type::Text, "", "", "", ""},
    {"game", "program", Type::Text, "", "ps2EntryRunner.exe", "ps2EntryRunner.exe", ""},
    {"window", "mode", Type::Choice, "PS2X_WINDOW_MODE", "windowed", "windowed", "windowed|borderless|fullscreen"},
    {"window", "size", Type::Size, "PS2X_WINDOW_SIZE", "640x448", "1280x960", ""},
    {"window", "monitor", Type::Monitor, "PS2X_WINDOW_MONITOR", "primary", "primary", ""},
    {"window", "fps_title", Type::Switch, "PS2X_FPS_TITLE", "on", "on", ""},
    {"video", "renderer", Type::Choice, "PS2X_GS_RENDERER", "hardware", "hardware", "hardware|software"},
    {"video", "aspect", Type::Choice, "PS2X_ASPECT", "square", "4:3", "4:3|square|stretch"},
    {"video", "filter", Type::Choice, "PS2X_FILTER", "sharp", "crisp", "sharp|smooth|crisp"},
    {"video", "vsync", Type::Switch, "PS2X_VSYNC", "off", "off", ""},
    {"sound", "enabled", Type::Switch, "PS2X_AUDIO", "off", "on", ""},
    {"sound", "volume", Type::Number, "PS2X_VOLUME", "100", "100", "0|100"},
    {"input", "pad_start_analog", Type::Switch, "PS2X_PAD_START_ANALOG", "off", "off", ""},
    {"input", "pad_analog_triggers", Type::Switch, "PS2X_PAD_ANALOG_TRIGGERS", "off", "off", ""},
    {"input", "pad_stick_as_dpad", Type::Switch, "PS2X_PAD_STICK_AS_DPAD", "off", "off", ""},
    {"advanced", "hw_arith", Type::Choice, "PS2X_GS_HW_ARITH", "hf", "hf", "hf|sf"},
    {"advanced", "gpu", Type::Choice, "PS2X_GS_HW_DEVICE", "auto", "auto", "auto|0|1|2|3|4|5|6|7"},
};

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

std::optional<int> number(std::string_view s)
{
    int v = 0;
    const auto r = std::from_chars(s.data(), s.data() + s.size(), v);
    if (s.empty() || r.ec != std::errc{} || r.ptr != s.data() + s.size())
        return std::nullopt;
    return v;
}

// "AxB" or "A,B"
std::optional<std::pair<int, int>> twoNumbers(std::string_view s, char between)
{
    const auto at = s.find(between);
    if (at == std::string_view::npos)
        return std::nullopt;
    const auto a = number(trimmed(s.substr(0, at))), b = number(trimmed(s.substr(at + 1)));
    if (!a || !b)
        return std::nullopt;
    return std::pair{*a, *b};
}
} // namespace

std::span<const Setting> allSettings() { return kSettings; }

const Setting *findSetting(std::string_view section, std::string_view key)
{
    for (const Setting &s : kSettings)
        if (sameText(section, s.section) && sameText(key, s.key))
            return &s;
    return nullptr;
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
        const auto n = number(v);
        if (!n || *n < *number(limits[0]) || *n > *number(limits[1]))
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

Environment processEnvironment()
{
    return [](const char *name) -> std::optional<std::string>
    {
#if defined(_WIN32)
        char *v = nullptr;
        std::size_t n = 0;
        if (_dupenv_s(&v, &n, name) != 0 || v == nullptr)
            return std::nullopt;
        std::string out(v);
        std::free(v);
        return out;
#else
        const char *v = std::getenv(name);
        return v ? std::optional<std::string>(v) : std::nullopt;
#endif
    };
}

// ---------------------------------------------------------------- files

std::string utf8(const fs::path &p)
{
    const std::u8string u = p.u8string();
    return std::string(u.begin(), u.end());
}

fs::path pathFromUtf8(std::string_view s) { return fs::path(std::u8string(s.begin(), s.end())); }

fs::path freeName(const fs::path &wanted)
{
    std::error_code ec;
    if (!fs::exists(wanted, ec))
        return wanted;
    for (int i = 2;; ++i)
    {
        fs::path p = wanted;
        p.replace_filename(wanted.stem());
        p += "-" + std::to_string(i);
        p += wanted.extension();
        if (!fs::exists(p, ec))
            return p;
    }
}

namespace
{
FILE *openFile(const fs::path &p, const char *mode)
{
#if defined(_WIN32)
    const std::wstring m(mode, mode + std::char_traits<char>::length(mode));
    return _wfsopen(p.c_str(), m.c_str(), _SH_DENYNO);
#else
    return std::fopen(p.c_str(), mode);
#endif
}
} // namespace

std::optional<std::string> readFile(const fs::path &p, std::size_t limit, bool *exists)
{
    std::error_code ec;
    const auto st = fs::status(p, ec);
    if (exists)
        *exists = st.type() != fs::file_type::not_found; // a status that cannot be read counts as existing
    if (!fs::is_regular_file(st))
        return std::nullopt;
    FILE *f = openFile(p, "rb");
    if (!f)
        return std::nullopt;
    std::string out;
    char buf[65536];
    std::size_t n = 0;
    while (out.size() < limit && (n = std::fread(buf, 1, std::min(sizeof(buf), limit - out.size()), f)) > 0)
        out.append(buf, n);
    const bool bad = std::ferror(f) != 0;
    std::fclose(f);
    if (bad)
        return std::nullopt;
    return out;
}

bool writeFileSwapped(const fs::path &p, std::string_view bytes, std::string *why)
{
    const auto fail = [&](const char *what) { if (why) *why = what; return false; };
    fs::path tmp = p;
    tmp += ".tmp";
    FILE *f = openFile(tmp, "wb");
    if (!f)
        return fail("the folder cannot be written to");
    bool ok = std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fflush(f) == 0;
#if defined(_WIN32)
    ok = ok && FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(f))));
#endif
    ok = std::fclose(f) == 0 && ok;
    std::error_code ec;
    if (!ok)
    {
        fs::remove(tmp, ec);
        return fail("the disk did not take the file (is it full?)");
    }
#if defined(_WIN32)
    ok = MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
#else
    fs::rename(tmp, p, ec);
    ok = !ec;
#endif
    if (!ok)
    {
        fs::remove(tmp, ec);
        return fail("the old file could not be replaced (is it open elsewhere, or write-protected?)");
    }
    return true;
}

// ---------------------------------------------------------------- Settings

FileState Settings::load(const fs::path &file)
{
    *this = Settings{};
    m_file = file;
    bool exists = false;
    const auto text = readFile(file, kMaxSettingsBytes + 1u, &exists);
    if (!text)
    {
        m_state = exists ? FileState::Unreadable : FileState::Missing;
        if (exists)
            m_notes.push_back({"", "", "the settings file cannot be opened; the defaults are used"});
        return m_state;
    }
    std::string why;
    if (!m_ini.parse(*text, &why))
    {
        m_state = FileState::Broken;
        m_notes.push_back({"", "", why + "; the defaults are used"});
        return m_state;
    }
    m_state = FileState::Good;
    check();
    return m_state;
}

void Settings::check()
{
    m_notes.clear();
    m_version = kSettingsVersion;
    if (const auto v = m_ini.get("file", "version"))
    {
        const auto n = number(*v);
        if (n && *n >= 1)
            m_version = *n;
        else
            m_notes.push_back({"file", "version", "\"" + *v + "\" is not a version; read as version 1"});
    }
    if (m_version > kSettingsVersion)
        m_notes.push_back({"file", "version", "written by a newer program; the settings this one knows are used"});
    for (const int line : m_ini.oddLines())
        m_notes.push_back({"", "", "line " + std::to_string(line) + " is not a setting; it is ignored"});
    for (const Setting &s : kSettings)
        if (const auto v = m_ini.get(s.section, s.key); v && !normalized(s, *v) && !(s.type == Type::Text))
            m_notes.push_back({s.section, s.key,
                               "\"" + *v + "\" is not a value of " + s.key + "; the default, " + s.builtIn + ", is used"});
}

void Settings::startNew()
{
    const fs::path file = m_file;
    const FileState state = m_state;
    *this = Settings{};
    m_file = file;
    m_state = state;
    m_ini.comment("Ringsmith settings. The launcher writes this file; you can also edit it by hand.");
    m_ini.set("file", "version", std::to_string(kSettingsVersion));
    for (const Setting &s : kSettings)
        m_ini.set(s.section, s.key, s.firstRun);
}

bool Settings::save(std::string *why)
{
    std::error_code ec;
    if (m_state == FileState::Unreadable)
    {
        if (why)
            *why = "the settings file exists but cannot be opened, so it is left alone";
        return false;
    }
    if (m_state == FileState::Broken)
    {
        fs::path aside = m_file;
        aside.replace_extension(".broken.ini");
        fs::rename(m_file, freeName(aside), ec);
        if (ec)
        {
            if (why)
                *why = "the broken settings file could not be moved aside";
            return false;
        }
        m_state = FileState::Missing;
    }
    if (m_state == FileState::Good && m_version != kSettingsVersion)
    {
        // No older version exists yet. When one does, its conversion goes here: after the copy, before the write.
        fs::path copy = m_file;
        copy.replace_extension(".v" + std::to_string(m_version) + ".ini");
        if (!fs::exists(copy, ec) && !fs::copy_file(m_file, copy, ec))
        {
            if (why)
                *why = "the settings file of another version could not be copied first";
            return false;
        }
        // a newer file keeps its version number: this program changed only settings it knows
    }
    if (!writeFileSwapped(m_file, m_ini.text(), why))
        return false;
    m_state = FileState::Good;
    check();
    return true;
}

bool Settings::given(const Setting &s) const
{
    const auto v = m_ini.get(s.section, s.key);
    return v && normalized(s, *v);
}

std::string Settings::value(const Setting &s) const
{
    if (const auto v = m_ini.get(s.section, s.key))
        if (const auto n = normalized(s, *v))
            return *n;
    return s.builtIn;
}

bool Settings::set(const Setting &s, std::string_view value)
{
    const auto n = normalized(s, value);
    if (!n)
        return false;
    m_ini.set(s.section, s.key, *n);
    return true;
}

std::optional<std::string> Settings::overriddenBy(const Setting &s, const Environment &env) const
{
    if (!*s.variable)
        return std::nullopt;
    const auto v = env(s.variable);
    return v && !v->empty() ? v : std::nullopt;
}

std::vector<std::pair<std::string, std::string>> Settings::variables(const Environment &env) const
{
    std::vector<std::pair<std::string, std::string>> out;
    for (const Setting &s : kSettings)
    {
        if (!*s.variable || !given(s) || overriddenBy(s, env))
            continue;
        std::string v = value(s);
        if (s.type == Type::Switch)
            v = v == "on" ? "1" : "0";
        if (std::string_view(s.key) == "gpu" && v == "auto")
            continue; // unset is the game's own choice
        out.emplace_back(s.variable, v);
    }
    return out;
}
} // namespace ringsmith
