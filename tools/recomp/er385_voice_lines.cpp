// ER-385 (docs/recomp_spike.md section 78): the disc's own sound modules play every spoken line of the disc on the emulated IOP,
// without the game: the commands the game's code sends, the sector numbers of the EE's disc map, and the chip's output compared
// sample by sample with the disc's samples times the volumes.
//   er385_voice_lines <boot folder> [first] [count] [skip]
// "skip": before each line ten others are broken off after 0 to 59 frames. Reads the player's own disc files (SLUS_200.15, IOP,
// VOICE) and writes nothing. Exit code 1 if a line differs. Build: er385_voice_lines.bat (after the IOP tests' build).
// ER-388: the driver starts with the game's reverb (spike 81); the lines must still come out dry, sample for sample.
#include "ps2x/iop/iop_subsystem.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>
using namespace ps2x::iop;
namespace
{
    constexpr uint32_t kVoiceBase = 0x133991u; // where the EE's search puts \VOICE\VOICEALL.ADX in the game's runs
    struct TheHost final : IopHost
    {
        std::vector<uint8_t> guest = std::vector<uint8_t>(0x1000u);
        std::vector<int16_t> out;
        std::string voice;
        uint32_t voiceSectors = 0u;
        uint64_t voiceSize = 0u;
        std::map<uint64_t, std::FILE *> files;
        uint64_t next = 0u;
        uint64_t reads = 0u;
        bool readGuest(uint32_t a, void *d, size_t n) const override { if (a + n > guest.size()) return false; std::memcpy(d, guest.data() + a, n); return true; }
        bool writeGuest(uint32_t a, const void *s, size_t n) override { if (a + n > guest.size()) return false; std::memcpy(guest.data() + a, s, n); return true; }
        bool zeroGuest(uint32_t a, size_t n) override { if (a + n > guest.size()) return false; std::memset(guest.data() + a, 0, n); return true; }
        bool normalizeGuestAddress(uint32_t a, uint32_t &n) const override { n = a; return true; }
        uint32_t allocateIopHandle(IopHandleKind) override { return 0x1000u; }
        uint32_t allocateGuest(uint32_t, uint32_t) override { return 0u; }
        void freeGuest(uint32_t) override {}
        void audioCommand(uint32_t, uint32_t, GuestBuffer, GuestBuffer) override {}
        void audioSamples(const int16_t *f, size_t n) override { out.insert(out.end(), f, f + n * 2u); }
        std::string hostPath(HostPathKind) const override { return {}; }
        std::string translateGuestPath(std::string_view p) const override { return std::string(p); }
        uint64_t openHostFile(std::string_view p) override { std::FILE *f = std::fopen(std::string(p).c_str(), "rb"); if (!f) return 0u; files[++next] = f; return next; }
        bool hostFileSize(uint64_t h, uint64_t &s) const override { auto i = files.find(h); if (i == files.end()) return false; _fseeki64(i->second, 0, SEEK_END); s = (uint64_t)_ftelli64(i->second); return true; }
        bool readHostFile(uint64_t h, uint64_t o, void *d, size_t n, size_t &r) override { r = 0; auto i = files.find(h); if (i == files.end()) return false; ++reads; _fseeki64(i->second, (int64_t)o, SEEK_SET); r = std::fread(d, 1, n, i->second); return true; }
        void closeHostFile(uint64_t h) override { if (auto i = files.find(h); i != files.end()) { std::fclose(i->second); files.erase(i); } }
        int32_t memoryCard(const MemoryCardRequest &) override { return 0; }
        bool hasGuestFunction(uint32_t) const override { return false; }
        bool invokeGuestFunction(uint64_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t *) override { return false; }
        bool findDiscFile(uint32_t s, HostDiscFile &f) const override
        {
            if (s < kVoiceBase || s - kVoiceBase >= voiceSectors) return false;
            f = {voice, kVoiceBase, voiceSectors, voiceSize}; return true;
        }
        void log(LogLevel l, std::string_view m) override { if (l != LogLevel::Info) std::fprintf(stderr, "[host] %.*s\n", (int)m.size(), m.data()); }
    };
    constexpr uint64_t kFrame = 294'912'000ull * 1001u / 60'000u;
    int32_t vol(int32_t x, int32_t v) { return (x * v) >> 15; }
}
int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    _putenv("PS2X_SPU2=1");
    const std::string boot = argv[1];
    std::vector<std::array<uint32_t, 3>> lines;
    {
        // The game's table (0x330940): sectors from the start of the voice file, 128 lines for each of 128 areas, 0 = none.
        std::ifstream elf(boot + "\\SLUS_200.15", std::ios::binary); std::vector<uint8_t> b((std::istreambuf_iterator<char>(elf)), {});
        const auto word = [&](size_t at) { uint32_t v = 0u; if (at + 4u <= b.size()) std::memcpy(&v, b.data() + at, 4u); return v; };
        for (uint32_t h = word(28u), n = word(44u) & 0xFFFFu; n != 0u; --n, h += 32u)
            if (word(h) == 1u && word(h + 8u) <= 0x330940u && word(h + 8u) + word(h + 16u) >= 0x340940u)
                for (uint32_t i = 0u; i < 0x4000u; ++i)
                    if (const uint32_t sector = word(word(h + 4u) + 0x330940u - word(h + 8u) + i * 4u); sector != 0u || i == 128u)
                        lines.push_back({sector, i / 128u, i % 128u}); // area 1's first line is the file's first
    }
    if (lines.empty()) { std::printf("no table of lines in SLUS_200.15\n"); return 2; }
    const size_t first = argc > 2 ? std::strtoul(argv[2], nullptr, 0) : 0u, count = argc > 3 ? std::strtoul(argv[3], nullptr, 0) : lines.size();
    TheHost host;
    host.voice = boot + "\\VOICE\\VOICEALL.ADX";
    std::FILE *disc = std::fopen(host.voice.c_str(), "rb");
    if (!disc) return 3;
    _fseeki64(disc, 0, SEEK_END); host.voiceSize = (uint64_t)_ftelli64(disc); host.voiceSectors = (uint32_t)((host.voiceSize + 2047u) / 2048u);
    IopSubsystem iop(host);
    for (const char *m : {"LIBSD", "MODMIDI", "MODHSYN", "SDRDRV", "FSIOPSND"})
        if (iop.loadModule(boot + "\\IOP\\" + m + ".IRX").moduleId < 0) { std::printf("module %s does not load\n", m); return 4; }
    iop.runEeCycles(kFrame);
    double longest = 0.0;
    auto rpc = [&](uint32_t cmd, uint32_t a = 0, uint32_t b = 0, uint32_t c = 0)
    {
        const std::array<uint32_t, 16> w{cmd, a, b, c}; host.writeGuest(0x100u, w.data(), sizeof w);
        RpcRequest r{}; r.sid = 0x1010u; r.function = cmd; r.send = {0x100u, 64u}; r.receive = {0x200u, 16u};
        const auto t = std::chrono::steady_clock::now();
        const bool ok = iop.handleRpc(r).handled;
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count(); longest = std::max(longest, took);
        if (took > 5.0) std::fprintf(stderr, "[slow] command %X %u: %.1f ms, %llu samples so far\n", cmd, a, took, (unsigned long long)host.out.size() / 2u);
        uint32_t v = 0; host.readGuest(0x200u, &v, 4u); if (!ok) { std::printf("no answer to %X\n", cmd); std::exit(5); } return v;
    };
    auto frame = [&] { for (int i = 0; i < 4096; ++i) iop.runEeCycles(kFrame / 4096u); }; // many small slices, as in the game
    // The start of the driver as func_00163FC8 does it.
    rpc(0x10); rpc(0x30, 0x3FFF, 0x3FFF); rpc(0xA0); rpc(0x100, 0xA, 0x800);
    // ER-388: with the game's reverb, as func_00163FC8 sets it through func_001CDEA0 and func_001CDFD0: command 0x40070 sends the 24-byte
    // record itself (mode 4 with 0x100, depth 0x2700 on both sides, 0x28 and 0x28, 0x2700 and 0x2700). ER385_NO_EFFECT=1: as ER-385's tool.
    if (const char *e = std::getenv("ER385_NO_EFFECT"); e == nullptr || e[0] != '1')
    {
        std::array<uint8_t, 64> record{};
        const uint32_t words[2]{1u, 0x104u}, delay = 0x28u, feedback = 0x28u;
        const uint16_t depth = 0x2700u;
        std::memcpy(record.data(), words, 8u);
        for (const size_t at : {size_t{8}, size_t{0xA}, size_t{0x14}, size_t{0x16}})
            std::memcpy(record.data() + at, &depth, 2u);
        std::memcpy(record.data() + 0xC, &delay, 4u);
        std::memcpy(record.data() + 0x10, &feedback, 4u);
        host.writeGuest(0x100u, record.data(), record.size());
        RpcRequest r{}; r.sid = 0x1010u; r.function = 0x40070u; r.send = {0x100u, 64u}; r.receive = {0x200u, 16u};
        if (!iop.handleRpc(r).handled) { std::printf("no answer to the effect command\n"); return 5; }
    }
    rpc(0x40);
    for (int i = 0; i < 30; ++i) frame();
    uint64_t compared = 0, differ = 0, bad = 0, lines_ok = 0, cutLines = 0, cutSamples = 0; int cutPeak = 0; size_t cutLongest = 0, leadMin = 9999, leadMax = 0; bool open = false; int maxPolls = 0;
    const auto start = std::chrono::steady_clock::now();
    for (size_t k = first; k < std::min(lines.size(), first + count); ++k)
    {
        const auto [sector, area, line] = lines[k];
        uint32_t size = 0; _fseeki64(disc, (int64_t)sector * 2048 + 36, SEEK_SET); if (std::fread(&size, 4, 1, disc) != 1) return 6;
        std::vector<uint8_t> raw(size); _fseeki64(disc, (int64_t)(sector + 1u) * 2048, SEEK_SET); if (std::fread(raw.data(), 1, size, disc) != size) return 6;
        const size_t n = size / 1024u * 256u; std::vector<int16_t> want(n * 2u);
        for (size_t b = 0; b < n / 256u; ++b) for (size_t i = 0; i < 256u; ++i) for (size_t c = 0; c < 2u; ++c)
        { int16_t v; std::memcpy(&v, raw.data() + b * 1024u + c * 512u + i * 2u, 2); want[(b * 256u + i) * 2u + c] = (int16_t)vol(vol(v, 0x7FFF), 0x7FFE); }
        // With "skip": between two lines ten others are broken off after 0 to 59 frames, as a player does who skips.
        static uint32_t seed = 1u; int broken = argc > 4 ? 10 : 0;
        for (; broken != 0; --broken)
        {
            seed = seed * 1664525u + 1013904223u; const uint32_t other = lines[(seed >> 8) % lines.size()][0]; const int frames = (seed >> 20) % 60;
            if (open) { rpc(0x3050, 1); rpc(0x3030, 1); }
            rpc(0x30C0, 1, kVoiceBase + other, 0x10000); open = true; bool started = false;
            for (int i = 0; i < frames; ++i) { if (!started && rpc(0x30B0) != 0u) { rpc(0x3020, 1, 0); started = true; } for (int q = 0; q < 4096; ++q) iop.runEeCycles(kFrame / 4096u + (seed & 15u)); }
        }
        // func_00164890, then func_00164928 once a frame, then func_00164948.
        if (open) { rpc(0x3050, 1); rpc(0x3030, 1); }
        host.out.clear();
        const uint32_t ret = rpc(0x30C0, 1, kVoiceBase + sector, 0x10000); open = true;
        int polls = 1; while (rpc(0x30B0) == 0u && polls < 100) { frame(); ++polls; }
        maxPolls = std::max(maxPolls, polls);
        const size_t from = host.out.size() / 2u;
        rpc(0x3020, 1, 0);
        for (size_t want_frames = n / 800u + 45u; want_frames != 0u; --want_frames) frame();
        const size_t have = host.out.size() / 2u; size_t lead = 0, k0 = 0;
        while (k0 < n && std::abs(want[k0 * 2]) < 40 && std::abs(want[k0 * 2 + 1]) < 40) ++k0;
        bool found = false;
        for (lead = 0; lead < 2048u && from + lead + n <= have; ++lead)
            if (std::memcmp(&host.out[(from + lead + k0) * 2u], &want[k0 * 2u], std::min<size_t>(64u, n - k0) * 4u) == 0) { found = true; break; }
        uint64_t d = 0; size_t firstBad = 0;
        if (found) for (size_t i = 0; i < n; ++i) if (std::memcmp(&host.out[(from + lead + i) * 2u], &want[i * 2u], 4u) != 0 && d++ == 0) firstBad = i;
        // The driver switches the stream off when its last block has been handed to the chip: up to 512 samples are never heard.
        if (d != 0 && firstBad + 512u >= n)
        {
            bool silent = true; int pk = 0; uint64_t c0 = 0;
            for (size_t i = firstBad; i < n; ++i) { silent = silent && host.out[(from + lead + i) * 2u] == 0 && host.out[(from + lead + i) * 2u + 1u] == 0; pk = std::max({pk, std::abs((int)want[i * 2]), std::abs((int)want[i * 2 + 1])}); ++c0; }
            if (silent) { ++cutLines; cutSamples += c0; cutPeak = std::max(cutPeak, pk); cutLongest = std::max(cutLongest, (size_t)c0); d = 0; compared -= c0; }
        }
        if (found) { leadMin = std::min(leadMin, lead); leadMax = std::max(leadMax, lead); }
        int tail = 0; size_t tailLen = 0;
        if (found) for (size_t i = from + lead + n; i < have; ++i) for (int c = 0; c < 2; ++c) if (host.out[i * 2 + c]) { tail = std::max(tail, std::abs((int)host.out[i * 2 + c])); tailLen = i - (from + lead + n) + 1; }
        compared += found ? n : 0; differ += d; const bool ok = found && d == 0 && tail == 0 && ret == 0; lines_ok += ok; bad += !ok;
        if (!ok || k == first) std::printf("line %u/%u sector %u: %zu samples, answer %u, %d polls, %s lead %zu, %llu differ (first %zu), after the end: peak %d for %zu samples\n", area, line, sector, n, ret, polls, found ? "found," : "NOT FOUND", lead, (unsigned long long)d, firstBad, tail, tailLen);
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%llu lines equal, %llu not; %llu stereo samples compared (%.1f s), %llu differ; ready after at most %d polls; longest command %.3f ms; %llu file reads; took %.1f s\n",
                (unsigned long long)lines_ok, (unsigned long long)bad, (unsigned long long)compared, compared / 48000.0, (unsigned long long)differ, maxPolls, longest, (unsigned long long)host.reads, s);
    std::printf("%llu lines lose their last samples to the driver's stop: %llu in all, %zu at most in one line, peak %d; sound starts %zu to %zu samples after the start command\n", (unsigned long long)cutLines, (unsigned long long)cutSamples, cutLongest, cutPeak, leadMin, leadMax);
    return bad ? 1 : 0;
}
