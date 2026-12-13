// Ringsmith launcher (ER-426): see extract.h.
#include "extract.h"
#include "settings.h"

#include <algorithm>
#include <cstring>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <io.h>
#include <share.h>

namespace fs = std::filesystem;

namespace ringsmith
{
namespace
{
constexpr std::uint64_t kSector = 2048u;

std::uint32_t le32(const unsigned char *p)
{
    return p[0] | (std::uint32_t{p[1]} << 8) | (std::uint32_t{p[2]} << 16) | (std::uint32_t{p[3]} << 24);
}

using File = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;
File openShared(const fs::path &p, const wchar_t *mode) { return File(_wfsopen(p.c_str(), mode, _SH_DENYWR), &std::fclose); }

std::string megabytes(std::uint64_t n) { return std::to_string((n + 999999u) / 1000000u) + " MB"; }
} // namespace

bool IsoImage::read(std::uint64_t offset, void *to, std::size_t bytes) const
{
    return m_file && offset <= m_size && bytes <= m_size - offset &&
           _fseeki64(m_file.get(), static_cast<long long>(offset), SEEK_SET) == 0 &&
           std::fread(to, 1, bytes, m_file.get()) == bytes;
}

bool IsoImage::open(const fs::path &p, std::string *why)
{
    const auto fail = [&](const char *t) { if (why) *why = t; m_file.reset(); return false; };
    m_file = openShared(p, L"rb");
    if (!m_file)
        return fail("The image file cannot be opened.");
    _fseeki64(m_file.get(), 0, SEEK_END);
    m_size = static_cast<std::uint64_t>(std::max<long long>(0, _ftelli64(m_file.get())));
    unsigned char s[kSector];
    // other ways to keep a disc: named, with what to do (LuciDin, Sat 12 Dec 2026)
    static constexpr struct { std::string_view start; const char *message; } kOther[] = {
        {"MComprHD", "This is a CHD image. Please convert it to an ISO image first, for example with chdman (extractdvd)."},
        {"CISO", "This is a CSO image. Please convert it to an ISO image first, for example with maxcso (--decompress)."},
        {"ZISO", "This is a ZSO image. Please convert it to an ISO image first, for example with maxcso (--decompress)."},
        {"PK\x03\x04", "This is a ZIP archive. Please unpack it first, then choose the ISO image inside."},
        {"7z\xBC\xAF\x27\x1C", "This is a 7z archive. Please unpack it first, then choose the ISO image inside."},
        {"Rar!", "This is a RAR archive. Please unpack it first, then choose the ISO image inside."},
        {"\x1F\x8B", "This is a GZ archive. Please unpack it first, then choose the ISO image inside."},
    };
    for (const auto &o : kOther)
        if (read(0, s, o.start.size()) && std::memcmp(s, o.start.data(), o.start.size()) == 0)
            return fail(o.message);
    if (sameText(utf8(p.extension()), ".cue"))
        return fail("This CUE file only describes an image. Please make an ISO image from your disc, or convert the BIN file beside it to ISO.");
    static constexpr unsigned char kRaw[12] = {0, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 0};
    if (read(0, s, 12u) && std::memcmp(s, kRaw, 12u) == 0)
        return fail("This is a raw image (BIN). Please convert it to an ISO image first, or make an ISO image from your disc.");
    if (!read(16u * kSector, s, kSector) || s[0] != 1u || std::memcmp(s + 1, "CD001", 5) != 0)
        return fail("This file is not an ISO disc image. If it is another kind of image, please convert it to ISO first.");
    if (s[128] != 0u || s[129] != 8u) // sector size, 2048
        return fail("This disc image has an unusual format.");
    m_root = {le32(s + 156 + 2) * kSector, le32(s + 156 + 10), true};
    return true;
}

std::optional<IsoImage::Entry> IsoImage::find(std::string_view path) const
{
    Entry at = m_root;
    while (!path.empty())
    {
        const auto cut = path.find('/');
        const std::string_view name = path.substr(0, cut);
        path.remove_prefix(cut == std::string_view::npos ? path.size() : cut + 1u);
        if (!at.folder || at.size > 4u * 1024u * 1024u) // no folder of this game is near that
            return std::nullopt;
        std::vector<unsigned char> d(static_cast<std::size_t>(at.size));
        if (!read(at.offset, d.data(), d.size()))
            return std::nullopt;
        std::optional<Entry> found;
        for (std::size_t i = 0; i < d.size() && !found;)
        {
            const std::size_t len = d[i];
            if (len == 0u) // records do not cross sectors: the rest of this one is empty
            {
                i = (i / kSector + 1u) * kSector;
                continue;
            }
            if (len < 34u || len > d.size() - i || 33u + d[i + 32u] > len)
                return std::nullopt; // damaged
            std::string_view n(reinterpret_cast<const char *>(&d[i + 33u]), d[i + 32u]);
            n = n.substr(0, n.find(';'));
            if (sameText(n, name) && !(d[i + 25u] & 0x80u)) // 0x80: a file in several pieces, which this disc has none of
                found = Entry{le32(&d[i + 2u]) * kSector, le32(&d[i + 10u]), (d[i + 25u] & 2u) != 0u};
            i += len;
        }
        if (!found)
            return std::nullopt;
        at = *found;
    }
    return at;
}

Extracted extractGame(const fs::path &source, const fs::path &folder, const OnProgress &on, std::string *why, std::span<const DiscFile> files)
{
    const auto fail = [&](std::string t) { if (why) *why = std::move(t); return Extracted::Failed; };
    std::error_code ec;
    for (const char c : utf8(folder))
        if (static_cast<unsigned char>(c) >= 0x80u)
            return fail("For now the folder's name may only use plain English letters, digits and signs.");

    // the source, whole and right, before anything is written
    const bool isFolder = fs::is_directory(source, ec);
    IsoImage iso;
    if (!isFolder)
    {
        std::string w;
        if (!iso.open(source, &w))
            return fail(w);
    }
    else if (fs::equivalent(source, folder, ec))
        return fail("The files are already in this folder.");
    std::string cnf;
    if (isFolder)
        cnf = readFile(source / "SYSTEM.CNF", 4096u).value_or("");
    else if (const auto e = iso.find("SYSTEM.CNF"); e && !e->folder && e->size <= 4096u)
    {
        cnf.resize(static_cast<std::size_t>(e->size));
        if (!iso.read(e->offset, cnf.data(), cnf.size()))
            cnf.clear();
    }
    if (cnf.empty())
        return fail("This is not a PlayStation 2 disc.");
    if (!sameText(bootFileOf(cnf), kMainFile))
        return fail("This is another game, or another region. The port needs the US release (SLUS-20015).");

    struct Job
    {
        const DiscFile *file;
        std::uint64_t offset;
        bool have;
    };
    std::vector<Job> jobs;
    Progress p;
    std::uint64_t needed = 0;
    for (const DiscFile &f : files)
    {
        Job j{&f, 0, false};
        std::uint64_t size = 0;
        bool there = false;
        if (isFolder)
        {
            there = fs::is_regular_file(source / f.path, ec);
            size = there ? fs::file_size(source / f.path, ec) : 0u;
        }
        else if (const auto e = iso.find(f.path); e && !e->folder)
        {
            there = true;
            size = e->size;
            j.offset = e->offset;
        }
        if (!there || size != f.size)
            return fail(std::string(f.path) + (there ? " on this disc has the wrong size" : " is not on this disc") + ": the image or disc is damaged or incomplete.");
        const fs::path to = folder / fs::path(f.path);
        if (fs::exists(to, ec))
        {
            if (!fs::is_regular_file(to, ec) || fs::file_size(to, ec) != f.size)
                return fail(std::string(f.path) + " is already in this folder, but it is another file. Choose an empty folder.");
            j.have = true;
            p.done += f.size;
        }
        else
            needed += f.size;
        p.total += f.size;
        jobs.push_back(j);
    }
    fs::create_directories(folder, ec);
    if (!fs::is_directory(folder, ec))
        return fail("The folder cannot be made there.");
    const auto space = fs::space(folder, ec);
    if (!ec && space.available < needed + 64u * 1024u * 1024u)
        return fail("Not enough free space: " + megabytes(needed) + " are needed, " + megabytes(space.available) + " are free.");

    std::vector<char> buffer(4u * 1024u * 1024u);
    for (const Job &j : jobs)
    {
        p.file = j.file->path;
        if (!on(p))
            return Extracted::Stopped;
        if (j.have)
            continue;
        const fs::path to = folder / fs::path(j.file->path);
        fs::path part = to;
        part += ".part"; // gets its name only when it is whole
        fs::create_directories(to.parent_path(), ec);
        File in(nullptr, &std::fclose);
        if (isFolder && !(in = openShared(source / j.file->path, L"rb")))
            return fail(p.file + " cannot be opened on the disc.");
        File out = openShared(part, L"wb");
        if (!out)
            return fail("The folder cannot be written to.");
        const auto drop = [&] { out.reset(); fs::remove(part, ec); };
        for (std::uint64_t at = 0; at < j.file->size;)
        {
            const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(buffer.size(), j.file->size - at));
            const bool got = isFolder ? std::fread(buffer.data(), 1, n, in.get()) == n : iso.read(j.offset + at, buffer.data(), n);
            if (!got)
            {
                drop();
                return fail(p.file + " cannot be read: the disc or image is damaged.");
            }
            if (std::fwrite(buffer.data(), 1, n, out.get()) != n)
            {
                drop();
                return fail(p.file + " cannot be written: is the drive full?");
            }
            at += n;
            p.done += n;
            if (!on(p))
            {
                drop();
                return Extracted::Stopped;
            }
        }
        const bool whole = std::fflush(out.get()) == 0 && FlushFileBuffers(reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(out.get()))));
        if (!whole || std::fclose(out.release()) != 0 || !MoveFileExW(part.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH))
        {
            drop();
            return fail(p.file + " cannot be written: is the drive full?");
        }
        SetFileAttributesW(to.c_str(), FILE_ATTRIBUTE_NORMAL);
    }
    p.file.clear();
    on(p);
    return Extracted::Done;
}
} // namespace ringsmith
