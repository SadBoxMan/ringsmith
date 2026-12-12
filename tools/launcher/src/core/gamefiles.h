// Ringsmith launcher (ER-424): is this folder (or drive) the player's own copy of the US game, complete?
// (docs/launcher_design.md section 4.3). Sizes and one hash only; no game data. GPL-3.0, as the port.
#pragma once
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ringsmith
{
struct DiscFile
{
    const char *path; // with '/'
    std::uint64_t size;
};
std::span<const DiscFile> discFiles(); // the files the port uses (DUMMY.OUT, the disc's filler, is not one)

enum class Problem
{
    NoFolder,     // the path is empty or no folder
    NotAGame,     // no SYSTEM.CNF
    OtherGame,    // SYSTEM.CNF names another program
    Missing,
    WrongSize,
    WrongContent, // the main file's hash
    NotWritable,
    PathLetters,
    NoProgram,
};

struct Finding
{
    Problem problem;
    std::string file;    // the file it is about, if any
    std::string message; // for the player
};

enum class Use { Extracted, Disc }; // a disc is not asked to be writable

// Empty = good. writeTest: try a file in the folder (Extracted only); off for a read-only look.
std::vector<Finding> checkGameFiles(const std::filesystem::path &folder, Use use, bool writeTest);
std::vector<Finding> checkProgram(const std::filesystem::path &program);

// CD / DVD drives (a mounted image is one) whose disc has a SYSTEM.CNF naming the US game.
std::vector<std::filesystem::path> findDiscDrives();

std::string bootFileOf(std::string_view systemCnf); // "SLUS_200.15", or "" when there is no BOOT2 line
std::string sha1Hex(std::string_view bytes);
constexpr const char *kMainFile = "SLUS_200.15";
} // namespace ringsmith
