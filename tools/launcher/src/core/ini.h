// Ringsmith launcher (ER-424): the settings file's text format. One source file for the launcher and the game (ER-427).
// UTF-8, "[section]", "key = value", whole-line comments with ';' or '#'. Everything the program does not know
// (comments, unknown keys, odd lines, line ends) is kept when the file is written back. GPL-3.0, as the port.
#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ringsmith
{
constexpr std::size_t kMaxSettingsBytes = 256u * 1024u;

std::string trimmed(std::string_view s);
std::string lowered(std::string_view s); // ASCII only
bool sameText(std::string_view a, std::string_view b); // ASCII case ignored
bool validUtf8(std::string_view s);

class Ini
{
public:
    // False when the text cannot be a settings file (a NUL byte, not UTF-8, over kMaxSettingsBytes); the Ini is then
    // empty and why says what is wrong.
    bool parse(std::string_view text, std::string *why = nullptr);
    std::string text() const;

    // Section and key names ignore ASCII case. A key given twice: the last one counts.
    std::optional<std::string> get(std::string_view section, std::string_view key) const;
    void set(std::string_view section, std::string_view key, std::string_view value);
    void comment(std::string_view line); // appends "; line"
    std::vector<std::pair<std::string, std::string>> entries(std::string_view section) const;
    const std::vector<int> &oddLines() const { return m_odd; } // line numbers (from 1) that are none of the three forms

private:
    enum class Kind { Other, Section, Entry };
    struct Line
    {
        Kind kind = Kind::Other;
        std::string raw, section, key, value;
    };
    std::vector<Line> m_lines;
    std::vector<int> m_odd;
    std::string m_eol = "\n";
    bool m_bom = false;
};
} // namespace ringsmith
