// Ringsmith launcher (ER-424): what the settings are, their values and the rules for odd files
// (docs/launcher_design.md section 3). GPL-3.0, as the port.
#pragma once
#include "ini.h"

#include <filesystem>
#include <functional>
#include <span>

namespace ringsmith
{
constexpr int kSettingsVersion = 1;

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

std::span<const Setting> allSettings();
const Setting *findSetting(std::string_view section, std::string_view key);

// The value in its one written form ("ON" -> "on"), or nothing when it is not a value of this setting.
std::optional<std::string> normalized(const Setting &s, std::string_view value);

enum class FileState
{
    Missing,    // no file yet
    Good,
    Broken,     // not a settings file
    Unreadable, // it exists but cannot be opened (locked, no rights): never overwritten
};

struct Note
{
    std::string section, key, text;
};

using Environment = std::function<std::optional<std::string>(const char *)>;
Environment processEnvironment();

class Settings
{
public:
    // Reads the file; nothing on disk changes.
    FileState load(const std::filesystem::path &file);
    // Launcher only: a new set with the first-run values (after Missing, or after Broken, when save() first moves the
    // broken file to <name>.broken.ini).
    void startNew();
    // Launcher only. Written to a temporary file, then swapped in. A file of another version is copied first.
    bool save(std::string *why = nullptr);

    std::string value(const Setting &s) const; // the file's value if it is a good one, else the built-in default
    bool given(const Setting &s) const;        // the file has a good value
    bool set(const Setting &s, std::string_view value);
    std::optional<std::string> overriddenBy(const Setting &s, const Environment &env) const; // the variable's value

    // The variables the game needs for this file: only good values, only where the environment has none.
    std::vector<std::pair<std::string, std::string>> variables(const Environment &env) const;

    FileState state() const { return m_state; }
    int fileVersion() const { return m_version; }
    const std::vector<Note> &notes() const { return m_notes; }
    const std::filesystem::path &file() const { return m_file; }
    Ini &ini() { return m_ini; }
    const Ini &ini() const { return m_ini; }

private:
    void check();
    std::filesystem::path m_file;
    Ini m_ini;
    FileState m_state = FileState::Missing;
    int m_version = kSettingsVersion;
    std::vector<Note> m_notes;
};

// Helpers shared with the other parts.
std::optional<std::string> readFile(const std::filesystem::path &p, std::size_t limit, bool *exists = nullptr);
bool writeFileSwapped(const std::filesystem::path &p, std::string_view bytes, std::string *why = nullptr);
std::string utf8(const std::filesystem::path &p);
std::filesystem::path pathFromUtf8(std::string_view s);
std::filesystem::path freeName(const std::filesystem::path &wanted); // name.ext, name-2.ext, ...
} // namespace ringsmith
