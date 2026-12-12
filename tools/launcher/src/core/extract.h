// Ringsmith launcher (ER-426): copies the game's files out of the player's own ISO image or disc into a folder
// (docs/launcher_design.md section 4.3). GPL-3.0, as the port.
#pragma once
#include "gamefiles.h"

#include <cstdio>
#include <functional>
#include <memory>
#include <optional>

namespace ringsmith
{
// The plain file system of a CD / DVD image (ISO 9660, 2,048-byte sectors).
class IsoImage
{
public:
    struct Entry
    {
        std::uint64_t offset = 0, size = 0; // bytes
        bool folder = false;
    };
    bool open(const std::filesystem::path &p, std::string *why);
    std::optional<Entry> find(std::string_view path) const; // "IOP/LIBSD.IRX"; letter case ignored
    bool read(std::uint64_t offset, void *to, std::size_t bytes) const;

private:
    std::unique_ptr<std::FILE, int (*)(std::FILE *)> m_file{nullptr, &std::fclose};
    std::uint64_t m_size = 0;
    Entry m_root;
};

struct Progress
{
    std::uint64_t done = 0, total = 0;
    std::string file;
};
using OnProgress = std::function<bool(const Progress &)>; // false = stop

enum class Extracted { Done, Stopped, Failed };

// source: an ISO file, or a folder / drive that holds the disc's files. Files already complete in the folder are
// kept, so an interrupted copy goes on where it was. Anything else of theirs there is an error, never overwritten;
// memory cards and other files are not touched.
Extracted extractGame(const std::filesystem::path &source, const std::filesystem::path &folder, const OnProgress &on,
                      std::string *why, std::span<const DiscFile> files = discFiles());
} // namespace ringsmith
