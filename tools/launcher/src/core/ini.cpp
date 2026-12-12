// Ringsmith launcher (ER-424): see ini.h.
#include "ini.h"

namespace ringsmith
{
std::string trimmed(std::string_view s)
{
    const auto space = [](char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; };
    while (!s.empty() && space(s.front()))
        s.remove_prefix(1);
    while (!s.empty() && space(s.back()))
        s.remove_suffix(1);
    return std::string(s);
}

std::string lowered(std::string_view s)
{
    std::string out(s);
    for (char &c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return out;
}

bool sameText(std::string_view a, std::string_view b) { return a.size() == b.size() && lowered(a) == lowered(b); }

bool validUtf8(std::string_view s)
{
    for (std::size_t i = 0; i < s.size();)
    {
        const unsigned c = static_cast<unsigned char>(s[i]);
        std::size_t n = 0;
        unsigned cp = 0, least = 0;
        if (c < 0x80)
        {
            ++i;
            continue;
        }
        if ((c & 0xE0) == 0xC0) { n = 1; cp = c & 0x1F; least = 0x80; }
        else if ((c & 0xF0) == 0xE0) { n = 2; cp = c & 0x0F; least = 0x800; }
        else if ((c & 0xF8) == 0xF0) { n = 3; cp = c & 0x07; least = 0x10000; }
        else return false;
        if (n >= s.size() - i)
            return false;
        for (std::size_t k = 1; k <= n; ++k)
        {
            const unsigned d = static_cast<unsigned char>(s[i + k]);
            if ((d & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (d & 0x3F);
        }
        if (cp < least || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += n + 1;
    }
    return true;
}

bool Ini::parse(std::string_view text, std::string *why)
{
    *this = Ini{};
    const auto bad = [&](const char *reason) { if (why) *why = reason; return false; };
    if (text.size() > kMaxSettingsBytes)
        return bad("the file is far too large for a settings file");
    if (text.find('\0') != std::string_view::npos)
        return bad("the file is not plain text");
    if (!validUtf8(text))
        return bad("the file is not UTF-8 text");
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
    {
        m_bom = true;
        text.remove_prefix(3);
    }
    if (const auto nl = text.find('\n'); nl != std::string_view::npos && nl > 0 && text[nl - 1] == '\r')
        m_eol = "\r\n";
    std::string section;
    int number = 0;
    while (!text.empty())
    {
        const auto nl = text.find('\n');
        std::string_view raw = text.substr(0, nl);
        text.remove_prefix(nl == std::string_view::npos ? text.size() : nl + 1);
        if (!raw.empty() && raw.back() == '\r')
            raw.remove_suffix(1);
        ++number;
        Line line;
        line.raw = std::string(raw);
        const std::string t = trimmed(raw);
        if (!t.empty() && t[0] != ';' && t[0] != '#')
        {
            const auto eq = t.find('=');
            if (t.front() == '[' && t.back() == ']')
            {
                section = lowered(trimmed(std::string_view(t).substr(1, t.size() - 2)));
                line.kind = Kind::Section;
            }
            else if (eq != std::string::npos && eq > 0)
            {
                line.kind = Kind::Entry;
                line.key = lowered(trimmed(std::string_view(t).substr(0, eq)));
                line.value = trimmed(std::string_view(t).substr(eq + 1));
            }
            else
                m_odd.push_back(number);
        }
        line.section = section;
        m_lines.push_back(std::move(line));
    }
    return true;
}

std::string Ini::text() const
{
    std::string out = m_bom ? "\xEF\xBB\xBF" : "";
    for (const Line &l : m_lines)
        out += l.raw + m_eol;
    return out;
}

std::optional<std::string> Ini::get(std::string_view section, std::string_view key) const
{
    const std::string s = lowered(section), k = lowered(key);
    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it)
        if (it->kind == Kind::Entry && it->section == s && it->key == k)
            return it->value;
    return std::nullopt;
}

void Ini::set(std::string_view section, std::string_view key, std::string_view value)
{
    const std::string s = lowered(section), k = lowered(key);
    std::string v = trimmed(value);
    for (char &c : v) // one line per value, whatever comes in
        if (c == '\n' || c == '\r' || c == '\0')
            c = ' ';
    Line entry;
    entry.kind = Kind::Entry;
    entry.section = s;
    entry.key = k;
    entry.value = v;
    entry.raw = std::string(key) + " =" + (v.empty() ? "" : " " + v);
    for (auto it = m_lines.rbegin(); it != m_lines.rend(); ++it)
        if (it->kind == Kind::Entry && it->section == s && it->key == k)
        {
            if (it->value != v)
                *it = entry;
            return;
        }
    // behind the section's last setting: a comment after it may belong to the next section
    std::size_t at = m_lines.size();
    bool found = false;
    for (std::size_t i = 0; i < m_lines.size(); ++i)
        if (m_lines[i].section == s && m_lines[i].kind != Kind::Other)
        {
            at = i + 1;
            found = true;
        }
    if (!found)
    {
        if (!m_lines.empty() && !trimmed(m_lines.back().raw).empty())
        {
            Line blank;
            blank.section = m_lines.back().section;
            m_lines.push_back(blank);
        }
        Line head;
        head.kind = Kind::Section;
        head.section = s;
        head.raw = "[" + s + "]";
        m_lines.push_back(head);
        at = m_lines.size();
    }
    m_lines.insert(m_lines.begin() + static_cast<std::ptrdiff_t>(at), entry);
}

void Ini::comment(std::string_view line)
{
    Line l;
    l.raw = "; " + std::string(line);
    l.section = m_lines.empty() ? std::string() : m_lines.back().section;
    m_lines.push_back(l);
}

std::vector<std::pair<std::string, std::string>> Ini::entries(std::string_view section) const
{
    std::vector<std::pair<std::string, std::string>> out;
    const std::string s = lowered(section);
    for (const Line &l : m_lines)
        if (l.kind == Kind::Entry && l.section == s)
            out.emplace_back(l.key, l.value);
    return out;
}
} // namespace ringsmith
