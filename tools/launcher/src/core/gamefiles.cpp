// Ringsmith launcher (ER-424): see gamefiles.h.
#include "gamefiles.h"
#include "settings.h"

#include <array>
#include <bit>
#include <cstring>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace ringsmith
{
namespace
{
// Sizes: LuciDin's own disc (decomp disc/extract, Sat 12 Dec 2026).
constexpr DiscFile kFiles[] = {
    {"SYSTEM.CNF", 58u},
    {"SLUS_200.15", 2485924u},
    {"IOPRP165.IMG", 98901u},
    {"ERDATA.BIN", 432832512u},
    {"VOICE/VOICEALL.ADX", 467734528u},
    {"IOP/FSIOPSND.IRX", 47553u},
    {"IOP/LIBSD.IRX", 24909u},
    {"IOP/MCMAN.IRX", 82021u},
    {"IOP/MCSERV.IRX", 5865u},
    {"IOP/MODHSYN.IRX", 36997u},
    {"IOP/MODMIDI.IRX", 19557u},
    {"IOP/PADMAN.IRX", 42613u},
    {"IOP/SDRDRV.IRX", 6865u},
    {"IOP/SIO2MAN.IRX", 8317u},
    {"AGETEC.PSS", 6766596u},
    {"ERDEMO.PSS", 55721988u},
    {"EROPEN.PSS", 60620804u},
    {"STAFF.PSS", 85770244u},
    {"TEXT0.PSS", 110051332u},
    {"TEXT1.PSS", 88752132u},
};
// The decomp's tools/regress_baseline.txt, "elf" line: disc/extract/SLUS_200.15, US v1.00.
constexpr const char *kMainSha1 = "6087a8cadb7538a849a4f5760502a39daa6a12af";
} // namespace

std::span<const DiscFile> discFiles() { return kFiles; }

std::string sha1Hex(std::string_view s)
{
    std::array<std::uint32_t, 5> h{0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string data(s);
    const std::uint64_t bits = static_cast<std::uint64_t>(s.size()) * 8u;
    data.push_back(static_cast<char>(0x80));
    while (data.size() % 64u != 56u)
        data.push_back('\0');
    for (int i = 7; i >= 0; --i)
        data.push_back(static_cast<char>((bits >> (i * 8)) & 0xFFu));
    for (std::size_t at = 0; at < data.size(); at += 64u)
    {
        std::uint32_t w[80];
        for (int i = 0; i < 16; ++i)
        {
            const auto *b = reinterpret_cast<const unsigned char *>(data.data() + at + static_cast<std::size_t>(i) * 4u);
            w[i] = (std::uint32_t{b[0]} << 24) | (std::uint32_t{b[1]} << 16) | (std::uint32_t{b[2]} << 8) | b[3];
        }
        for (int i = 16; i < 80; ++i)
            w[i] = std::rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        auto [a, b, c, d, e] = h;
        for (int i = 0; i < 80; ++i)
        {
            std::uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            const std::uint32_t t = std::rotl(a, 5) + f + e + k + w[i];
            e = d;
            d = c;
            c = std::rotl(b, 30);
            b = a;
            a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    std::string out;
    for (const std::uint32_t v : h)
        for (int i = 28; i >= 0; i -= 4)
            out += "0123456789abcdef"[(v >> i) & 15u];
    return out;
}

std::string bootFileOf(std::string_view cnf)
{
    while (!cnf.empty())
    {
        const auto nl = cnf.find('\n');
        const std::string_view line = cnf.substr(0, nl);
        cnf.remove_prefix(nl == std::string_view::npos ? cnf.size() : nl + 1);
        const auto eq = line.find('=');
        if (eq == std::string_view::npos || !sameText(trimmed(line.substr(0, eq)), "BOOT2"))
            continue;
        std::string v = trimmed(line.substr(eq + 1)); // cdrom0:\SLUS_200.15;1
        if (const auto semi = v.find(';'); semi != std::string::npos)
            v.resize(semi);
        if (const auto cut = v.find_last_of("\\/:"); cut != std::string::npos)
            v.erase(0, cut + 1);
        return trimmed(v);
    }
    return {};
}

std::vector<Finding> checkGameFiles(const fs::path &folder, Use use, bool writeTest)
{
    std::vector<Finding> out;
    std::error_code ec;
    if (folder.empty() || !fs::is_directory(folder, ec))
        return {{Problem::NoFolder, "", "Choose the folder with your game files. This one was not found."}};

    const auto cnf = readFile(folder / "SYSTEM.CNF", 4096u);
    if (!cnf)
        return {{Problem::NotAGame, "SYSTEM.CNF",
                 "This folder has no SYSTEM.CNF, so it does not hold a PlayStation 2 disc's files."}};
    if (const std::string boot = bootFileOf(*cnf); !sameText(boot, kMainFile))
        return {{Problem::OtherGame, "SYSTEM.CNF",
                 "This is another game, or another region. The port needs the US release (SLUS-20015)."}};

    for (const DiscFile &f : kFiles)
    {
        const fs::path p = folder / fs::path(f.path);
        const auto size = fs::is_regular_file(p, ec) ? fs::file_size(p, ec) : static_cast<std::uintmax_t>(-1);
        if (size == static_cast<std::uintmax_t>(-1))
            out.push_back({Problem::Missing, f.path, std::string(f.path) + " is missing."});
        else if (std::string_view(f.path) != "SYSTEM.CNF" && size != f.size) // SYSTEM.CNF was read above
            out.push_back({Problem::WrongSize, f.path,
                           std::string(f.path) + " is " + (size < f.size ? "incomplete" : "too large") + ": copy it again."});
        else if (std::string_view(f.path) == kMainFile)
        {
            const auto bytes = readFile(p, f.size);
            if (!bytes || sha1Hex(*bytes) != kMainSha1)
                out.push_back({Problem::WrongContent, f.path,
                               "The game's main file differs from the US release: modified or damaged."});
        }
    }

    if (use == Use::Extracted && writeTest)
    {
        const fs::path probe = freeName(folder / "ringsmith_write_test.tmp");
        std::string why;
        const bool ok = writeFileSwapped(probe, "test", &why);
        fs::remove(probe, ec);
        if (!ok)
            out.push_back({Problem::NotWritable, "",
                           "The game saves in this folder, but it cannot be written to. Choose another one, or let the "
                           "launcher copy the files."});
    }
    for (const char c : utf8(folder))
        if (static_cast<unsigned char>(c) >= 0x80u)
        {
            out.push_back({Problem::PathLetters, "",
                           "For now the folder's name may only use plain English letters, digits and signs."});
            break;
        }
    return out;
}

std::vector<Finding> checkProgram(const fs::path &program)
{
    std::error_code ec;
    if (!program.empty() && fs::is_regular_file(program, ec))
        return {};
    return {{Problem::NoProgram, utf8(program.filename()), "The game program was not found. Show the launcher where it is."}};
}

std::vector<fs::path> findDiscDrives()
{
    std::vector<fs::path> out;
#if defined(_WIN32)
    DWORD old = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &old); // no "insert a disc" box for an empty drive
    const DWORD drives = GetLogicalDrives();
    for (int i = 0; i < 26; ++i)
    {
        const wchar_t root[] = {static_cast<wchar_t>(L'A' + i), L':', L'\\', 0};
        if ((drives >> i & 1u) == 0u || GetDriveTypeW(root) != DRIVE_CDROM)
            continue;
        const auto cnf = readFile(fs::path(root) / "SYSTEM.CNF", 4096u);
        if (cnf && sameText(bootFileOf(*cnf), kMainFile))
            out.emplace_back(root);
    }
    SetThreadErrorMode(old, nullptr);
#endif
    return out;
}
} // namespace ringsmith
