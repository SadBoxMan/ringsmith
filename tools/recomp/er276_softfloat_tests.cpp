// ER-276 (Ringsmith): tests of the GS kernel's soft float (game_build ps2xRuntime/src/lib/gs/gpu/gs_softfloat.h)
// against the host CPU's own SSE instructions, under every MXCSR mode (RC x FTZ x DAZ = 16, exception masks set).
//
// Build: tools/recomp/build_er276_tests.bat (MSVC x64, /O2, /fp:precise, SSE2 baseline, as the runtime).
// Run:   er276_softfloat_tests.exe [exhaustive] [scale N] [threads N]
//        default: edge-domain pairs + random pairs per binary operation and mode, a sample of the unary domains;
//        "exhaustive": every binary32 bit pattern (and every int32) for the unary operations, in all 16 modes.
// Exit code 0 = no difference. Every difference is printed (first 20 per test).
//
// The reference side uses intrinsics so each operation is exactly one SSE instruction (addss, subss, mulss, divss,
// minss, maxss, comiss, cvttss2si, cvtsi2ss, cvtss2sd, addsd, subsd, mulsd, ucomisd, cvttsd2si r64), and the CRT's
// floorf / ceilf (the functions the renderer calls). Operands come from memory at run time (no constant folding).

#include "gs_softfloat.h" // from game_build ps2xRuntime/src/lib/gs/gpu (the build script passes /I)

#include <emmintrin.h>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace
{
    unsigned g_threads = 12;
    double g_scale = 1.0;
    bool g_exhaustive = false;
    std::mutex g_printMutex;
    std::atomic<uint64_t> g_totalCases{0};
    std::atomic<uint64_t> g_totalDiffs{0};

    const uint32_t kModes[16] = {
        0x1F80, 0x3F80, 0x5F80, 0x7F80,             // RNE, RDN, RUP, RTZ
        0x9F80, 0xBF80, 0xDF80, 0xFF80,             // + FTZ
        0x1FC0, 0x3FC0, 0x5FC0, 0x7FC0,             // + DAZ
        0x9FC0, 0xBFC0, 0xDFC0, 0xFFC0,             // + FTZ + DAZ
    };

    inline float bf(uint32_t u) { float f; std::memcpy(&f, &u, 4); return f; }
    inline uint32_t fb(float f) { uint32_t u; std::memcpy(&u, &f, 4); return u; }
    inline double bd(uint64_t u) { double d; std::memcpy(&d, &u, 8); return d; }
    inline uint64_t db(double d) { uint64_t u; std::memcpy(&u, &d, 8); return u; }

    struct Rng
    {
        uint64_t s;
        explicit Rng(uint64_t seed) : s(seed * 0x9E3779B97F4A7C15ull + 1) {}
        uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
        uint32_t u32() { return static_cast<uint32_t>(next() >> 16); }
    };

    // ---- reference (host SSE) ----
    __declspec(noinline) uint32_t refAdd32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_add_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refSub32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_sub_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refMul32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_mul_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refDiv32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_div_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refMin32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_min_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refMax32(uint32_t a, uint32_t b) { return fb(_mm_cvtss_f32(_mm_max_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b))))); }
    __declspec(noinline) uint32_t refGt32(uint32_t a, uint32_t b) { return static_cast<uint32_t>(_mm_comigt_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b)))); }
    __declspec(noinline) uint32_t refGe32(uint32_t a, uint32_t b) { return static_cast<uint32_t>(_mm_comige_ss(_mm_set_ss(bf(a)), _mm_set_ss(bf(b)))); }
    __declspec(noinline) uint32_t refToI32(uint32_t a) { return static_cast<uint32_t>(_mm_cvttss_si32(_mm_set_ss(bf(a)))); }
    __declspec(noinline) uint32_t refFromI32(uint32_t i) { return fb(_mm_cvtss_f32(_mm_cvtsi32_ss(_mm_setzero_ps(), static_cast<int>(i)))); }
    __declspec(noinline) uint64_t refToF64(uint32_t a) { return db(_mm_cvtsd_f64(_mm_cvtss_sd(_mm_setzero_pd(), _mm_set_ss(bf(a))))); }
    __declspec(noinline) uint32_t refFloor(uint32_t a) { return fb(floorf(bf(a))); }
    __declspec(noinline) uint32_t refCeil(uint32_t a) { return fb(ceilf(bf(a))); }
    __declspec(noinline) uint64_t refAdd64(uint64_t a, uint64_t b) { return db(_mm_cvtsd_f64(_mm_add_sd(_mm_set_sd(bd(a)), _mm_set_sd(bd(b))))); }
    __declspec(noinline) uint64_t refSub64(uint64_t a, uint64_t b) { return db(_mm_cvtsd_f64(_mm_sub_sd(_mm_set_sd(bd(a)), _mm_set_sd(bd(b))))); }
    __declspec(noinline) uint64_t refMul64(uint64_t a, uint64_t b) { return db(_mm_cvtsd_f64(_mm_mul_sd(_mm_set_sd(bd(a)), _mm_set_sd(bd(b))))); }
    __declspec(noinline) uint64_t refEq64(uint64_t a, uint64_t b) { return static_cast<uint64_t>(_mm_ucomieq_sd(_mm_set_sd(bd(a)), _mm_set_sd(bd(b)))); }
    __declspec(noinline) uint64_t refToI64(uint64_t a) { return static_cast<uint64_t>(_mm_cvttsd_si64(_mm_set_sd(bd(a)))); }

    void report(const char *test, uint32_t mode, uint64_t a, uint64_t b, uint64_t got, uint64_t want, uint64_t &shown)
    {
        g_totalDiffs.fetch_add(1);
        if (shown >= 20)
            return;
        ++shown;
        std::lock_guard<std::mutex> lk(g_printMutex);
        std::printf("  DIFF %s mxcsr=%04X a=%016llX b=%016llX sf=%016llX sse=%016llX\n", test, mode,
                    (unsigned long long)a, (unsigned long long)b, (unsigned long long)got, (unsigned long long)want);
    }

    // ---- domains ----
    std::vector<uint32_t> edge32()
    {
        const uint32_t exps[] = {0, 1, 2, 3, 22, 23, 24, 25, 26, 50, 100, 103, 120, 125, 126, 127,
                                 128, 129, 130, 140, 150, 151, 152, 153, 154, 180, 200, 230, 252, 253, 254, 255};
        std::vector<uint32_t> mants = {0, 1, 2, 3, 0x7FFFFF, 0x7FFFFE, 0x7FFFFD, 0x400000, 0x400001, 0x3FFFFF,
                                       0x200000, 0x100000, 0x000100, 0x0000FF, 0x600000, 0x7FFF00, 0x000001 << 22 | 1,
                                       0x5FFFFF, 0x0FFFFF, 0x1FFFFF, 0x7F0000, 0x00FFFF, 0x000080, 0x000040};
        Rng r(77);
        while (mants.size() < 64)
            mants.push_back(r.u32() & 0x7FFFFF);
        std::vector<uint32_t> v;
        for (uint32_t s = 0; s < 2; ++s)
            for (uint32_t e : exps)
                for (uint32_t m : mants)
                    v.push_back((s << 31) | (e << 23) | m);
        return v;
    }

    std::vector<uint64_t> edge64()
    {
        const uint32_t exps[] = {0, 1, 2, 3, 50, 51, 52, 53, 54, 100, 500, 800, 870, 896, 897, 900, 1000, 1020,
                                 1022, 1023, 1024, 1025, 1050, 1075, 1076, 1100, 1150, 1151, 1200, 2000, 2045, 2046, 2047};
        std::vector<uint64_t> mants = {0, 1, 2, 3, 0xFFFFFFFFFFFFFull, 0xFFFFFFFFFFFFEull, 0x8000000000000ull,
                                       0x8000000000001ull, 0x7FFFFFFFFFFFFull, 0x4000000000000ull,
                                       0x0000000000100ull, 0x00000000000FFull, 0xFFFFFE0000000ull,
                                       0x0000020000000ull, 0x0000010000000ull, 0x000001FFFFFFFull};
        Rng r(78);
        while (mants.size() < 48)
            mants.push_back(r.next() & 0xFFFFFFFFFFFFFull);
        std::vector<uint64_t> v;
        for (uint64_t s = 0; s < 2; ++s)
            for (uint32_t e : exps)
                for (uint64_t m : mants)
                    v.push_back((s << 63) | (static_cast<uint64_t>(e) << 52) | m);
        return v;
    }

    // random binary32 operand pair generator, several shapes
    void randPair32(Rng &r, uint32_t &a, uint32_t &b)
    {
        switch (r.u32() % 6)
        {
        case 0: a = r.u32(); b = r.u32(); break;
        case 1: { a = r.u32(); int32_t d = static_cast<int32_t>(r.u32() % 51) - 25;
                  uint32_t e = (a >> 23) & 0xFF; int32_t e2 = static_cast<int32_t>(e) + d; if (e2 < 0) e2 = 0; if (e2 > 254) e2 = 254;
                  b = (r.u32() & 0x807FFFFFu) | (static_cast<uint32_t>(e2) << 23); break; }
        case 2: a = (r.u32() & 0x8FFFFFFFu); b = (r.u32() & 0x8FFFFFFFu); break;                 // small / denormal area
        case 3: a = (r.u32() & 0x80FFF000u) | 0x3F000000u; b = (r.u32() & 0x80FFF000u) | 0x3F000000u; break; // short mantissas, exact-ish
        case 4: a = r.u32(); b = a ^ (r.u32() & 0x8000000Fu); break;                              // near-cancellation
        default: { a = r.u32() & 0x807FFFFFu | ((r.u32() % 30) << 23); b = r.u32() & 0x807FFFFFu | ((100 + r.u32() % 60) << 23); if (r.u32() & 1) std::swap(a, b); break; }
        }
    }

    void randPair64(Rng &r, uint64_t &a, uint64_t &b)
    {
        switch (r.u32() % 5)
        {
        case 0: a = r.next(); b = r.next(); break;
        case 1: { a = r.next(); int32_t d = static_cast<int32_t>(r.u32() % 121) - 60;
                  int32_t e = static_cast<int32_t>((a >> 52) & 0x7FF) + d; if (e < 0) e = 0; if (e > 2046) e = 2046;
                  b = (r.next() & 0x800FFFFFFFFFFFFFull) | (static_cast<uint64_t>(e) << 52); break; }
        case 2: a = r.next() & 0x80FFFFFFFFFFFFFFull; b = r.next() & 0x80FFFFFFFFFFFFFFull; break;
        case 3: { // doubles made from floats, as the renderer's z * (double)w
                  uint32_t fa = r.u32(), fbits = r.u32(); a = sf32_toF64(fa, 0x1F80); b = sf32_toF64(fbits, 0x1F80); break; }
        default: a = r.next(); b = a ^ (r.next() & 0x800000000000000Full); break;
        }
    }

    template <typename F>
    void parallelFor(uint64_t n, F &&fn)
    {
        std::vector<std::thread> ts;
        std::atomic<uint64_t> next{0};
        const uint64_t chunk = 1u << 16;
        for (unsigned t = 0; t < g_threads; ++t)
            ts.emplace_back([&, t] {
                for (;;)
                {
                    uint64_t start = next.fetch_add(chunk);
                    if (start >= n)
                        break;
                    uint64_t end = std::min(n, start + chunk);
                    fn(t, start, end);
                }
            });
        for (auto &t : ts)
            t.join();
    }

    struct BinOp32
    {
        const char *name;
        uint32_t (*ref)(uint32_t, uint32_t);
        uint32_t (*sf)(uint32_t, uint32_t, uint32_t);
    };

    uint32_t sfGt(uint32_t a, uint32_t b, uint32_t mx) { return sf32_gt(a, b, mx) ? 1u : 0u; }
    uint32_t sfGe(uint32_t a, uint32_t b, uint32_t mx) { return sf32_ge(a, b, mx) ? 1u : 0u; }
    uint32_t sfMin(uint32_t a, uint32_t b, uint32_t mx) { return sf32_minss(a, b, mx); }
    uint32_t sfMax(uint32_t a, uint32_t b, uint32_t mx) { return sf32_maxss(a, b, mx); }
    uint32_t sfAdd(uint32_t a, uint32_t b, uint32_t mx) { return sf32_add(a, b, mx); }
    uint32_t sfSub(uint32_t a, uint32_t b, uint32_t mx) { return sf32_sub(a, b, mx); }
    uint32_t sfMul(uint32_t a, uint32_t b, uint32_t mx) { return sf32_mul(a, b, mx); }
    uint32_t sfDiv(uint32_t a, uint32_t b, uint32_t mx) { return sf32_div(a, b, mx); }

    struct BinOp64
    {
        const char *name;
        uint64_t (*ref)(uint64_t, uint64_t);
        uint64_t (*sf)(uint64_t, uint64_t, uint32_t);
    };
    uint64_t sfAdd64(uint64_t a, uint64_t b, uint32_t mx) { return sf64_add(a, b, mx); }
    uint64_t sfSub64(uint64_t a, uint64_t b, uint32_t mx) { return sf64_sub(a, b, mx); }
    uint64_t sfMul64(uint64_t a, uint64_t b, uint32_t mx) { return sf64_mul(a, b, mx); }
    uint64_t sfEq64(uint64_t a, uint64_t b, uint32_t mx) { return sf64_eq(a, b, mx) ? 1u : 0u; }

    void testBin32(const BinOp32 &op, const std::vector<uint32_t> &edge, uint64_t randomCount)
    {
        for (uint32_t mode : kModes)
        {
            std::atomic<uint64_t> diffs{0};
            uint64_t shown = 0;
            std::mutex shownM;
            const uint64_t ne = static_cast<uint64_t>(edge.size()) * edge.size();
            parallelFor(ne + randomCount, [&](unsigned t, uint64_t s, uint64_t e) {
                _mm_setcsr(mode);
                Rng r(s * 31 + mode * 7 + t + 1);
                uint64_t local = 0;
                for (uint64_t i = s; i < e; ++i)
                {
                    uint32_t a, b;
                    if (i < ne) { a = edge[i / edge.size()]; b = edge[i % edge.size()]; }
                    else randPair32(r, a, b);
                    uint32_t want = op.ref(a, b);
                    uint32_t got = op.sf(a, b, mode);
                    if (got != want)
                    {
                        ++local;
                        std::lock_guard<std::mutex> lk(shownM);
                        report(op.name, mode, a, b, got, want, shown);
                    }
                }
                _mm_setcsr(0x1F80);
                diffs += local;
            });
            g_totalCases += ne + randomCount;
            std::printf("%-10s mxcsr=%04X cases=%llu diffs=%llu\n", op.name, mode, (unsigned long long)(ne + randomCount),
                        (unsigned long long)diffs.load());
        }
    }

    void testBin64(const BinOp64 &op, const std::vector<uint64_t> &edge, uint64_t randomCount)
    {
        for (uint32_t mode : kModes)
        {
            std::atomic<uint64_t> diffs{0};
            uint64_t shown = 0;
            std::mutex shownM;
            const uint64_t ne = static_cast<uint64_t>(edge.size()) * edge.size();
            parallelFor(ne + randomCount, [&](unsigned t, uint64_t s, uint64_t e) {
                _mm_setcsr(mode);
                Rng r(s * 37 + mode * 11 + t + 3);
                uint64_t local = 0;
                for (uint64_t i = s; i < e; ++i)
                {
                    uint64_t a, b;
                    if (i < ne) { a = edge[i / edge.size()]; b = edge[i % edge.size()]; }
                    else randPair64(r, a, b);
                    uint64_t want = op.ref(a, b);
                    uint64_t got = op.sf(a, b, mode);
                    if (got != want)
                    {
                        ++local;
                        std::lock_guard<std::mutex> lk(shownM);
                        report(op.name, mode, a, b, got, want, shown);
                    }
                }
                _mm_setcsr(0x1F80);
                diffs += local;
            });
            g_totalCases += ne + randomCount;
            std::printf("%-10s mxcsr=%04X cases=%llu diffs=%llu\n", op.name, mode, (unsigned long long)(ne + randomCount),
                        (unsigned long long)diffs.load());
        }
    }

    // Unary over 32-bit inputs: exhaustive (2^32) or a stride sample plus the edge domain.
    template <typename Ref, typename Sf>
    void testUnary32(const char *name, Ref ref, Sf sf, const std::vector<uint32_t> &edge)
    {
        for (uint32_t mode : kModes)
        {
            std::atomic<uint64_t> diffs{0};
            uint64_t shown = 0;
            std::mutex shownM;
            const uint64_t n = g_exhaustive ? (1ull << 32) : static_cast<uint64_t>(edge.size()) + static_cast<uint64_t>(20000000 * g_scale);
            parallelFor(n, [&](unsigned t, uint64_t s, uint64_t e) {
                _mm_setcsr(mode);
                Rng r(s + mode + t * 1000003ull);
                uint64_t local = 0;
                for (uint64_t i = s; i < e; ++i)
                {
                    uint32_t a;
                    if (g_exhaustive) a = static_cast<uint32_t>(i);
                    else a = (i < edge.size()) ? edge[i] : r.u32();
                    uint64_t want = ref(a);
                    uint64_t got = sf(a, mode);
                    if (got != want)
                    {
                        ++local;
                        std::lock_guard<std::mutex> lk(shownM);
                        report(name, mode, a, 0, got, want, shown);
                    }
                }
                _mm_setcsr(0x1F80);
                diffs += local;
            });
            g_totalCases += n;
            std::printf("%-10s mxcsr=%04X cases=%llu diffs=%llu%s\n", name, mode, (unsigned long long)n,
                        (unsigned long long)diffs.load(), g_exhaustive ? " (exhaustive)" : "");
        }
    }
}

int main(int argc, char **argv)
{
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "exhaustive") == 0) g_exhaustive = true;
        else if (std::strcmp(argv[i], "scale") == 0 && i + 1 < argc) g_scale = std::atof(argv[++i]);
        else if (std::strcmp(argv[i], "threads") == 0 && i + 1 < argc) g_threads = static_cast<unsigned>(std::atoi(argv[++i]));
        else if (std::strcmp(argv[i], "only") == 0 && i + 1 < argc) { ++i; } // reserved
    }
    std::printf("ER-276 soft-float tests: threads=%u scale=%g exhaustive=%d\n", g_threads, g_scale, g_exhaustive ? 1 : 0);
    const std::vector<uint32_t> e32 = edge32();
    const std::vector<uint64_t> e64 = edge64();
    const uint64_t rnd32 = static_cast<uint64_t>(50000000 * g_scale);
    const uint64_t rnd64 = static_cast<uint64_t>(30000000 * g_scale);

    const BinOp32 ops32[] = {
        {"add32", refAdd32, sfAdd}, {"sub32", refSub32, sfSub}, {"mul32", refMul32, sfMul}, {"div32", refDiv32, sfDiv},
        {"minss", refMin32, sfMin}, {"maxss", refMax32, sfMax}, {"comigt", refGt32, sfGt}, {"comige", refGe32, sfGe},
    };
    for (const auto &op : ops32)
        testBin32(op, e32, rnd32);

    const BinOp64 ops64[] = {
        {"add64", refAdd64, sfAdd64}, {"sub64", refSub64, sfSub64}, {"mul64", refMul64, sfMul64}, {"ucomieq64", refEq64, sfEq64},
    };
    for (const auto &op : ops64)
        testBin64(op, e64, rnd64);

    testUnary32("cvttss2si", [](uint32_t a) -> uint64_t { return refToI32(a); },
                [](uint32_t a, uint32_t mx) -> uint64_t { return static_cast<uint32_t>(sf32_toI32(a, mx)); }, e32);
    testUnary32("cvtsi2ss", [](uint32_t a) -> uint64_t { return refFromI32(a); },
                [](uint32_t a, uint32_t mx) -> uint64_t { return sf32_fromI32(static_cast<int32_t>(a), mx); }, e32);
    testUnary32("cvtss2sd", [](uint32_t a) -> uint64_t { return refToF64(a); },
                [](uint32_t a, uint32_t mx) -> uint64_t { return sf32_toF64(a, mx); }, e32);
    testUnary32("floorf", [](uint32_t a) -> uint64_t { return refFloor(a); },
                [](uint32_t a, uint32_t mx) -> uint64_t { return sf32_floor(a, mx); }, e32);
    testUnary32("ceilf", [](uint32_t a) -> uint64_t { return refCeil(a); },
                [](uint32_t a, uint32_t mx) -> uint64_t { return sf32_ceil(a, mx); }, e32);

    // cvttsd2si r64 over the edge domain and random doubles (and every double made from an edge float)
    {
        std::vector<uint32_t> dummy;
        for (uint32_t mode : kModes)
        {
            std::atomic<uint64_t> diffs{0};
            uint64_t shown = 0;
            std::mutex shownM;
            const uint64_t n = e64.size() + static_cast<uint64_t>(30000000 * g_scale);
            parallelFor(n, [&](unsigned t, uint64_t s, uint64_t e) {
                _mm_setcsr(mode);
                Rng r(s * 5 + mode + t);
                uint64_t local = 0;
                for (uint64_t i = s; i < e; ++i)
                {
                    uint64_t a;
                    if (i < e64.size()) a = e64[i];
                    else if (r.u32() & 1) a = r.next();
                    else a = sf64_add(sf32_toF64(r.u32() & 0x7FFFFFFF, 0x1F80), 0x3FE0000000000000ull, 0x1F80); // z + 0.5 shapes
                    uint64_t want = refToI64(a);
                    uint64_t got = sf64_toI64(a, mode);
                    if (got != want)
                    {
                        ++local;
                        std::lock_guard<std::mutex> lk(shownM);
                        report("cvttsd2si64", mode, a, 0, got, want, shown);
                    }
                }
                _mm_setcsr(0x1F80);
                diffs += local;
            });
            g_totalCases += n;
            std::printf("%-10s mxcsr=%04X cases=%llu diffs=%llu\n", "cvttsd2si64", mode, (unsigned long long)n,
                        (unsigned long long)diffs.load());
        }
    }

    std::printf("TOTAL cases=%llu diffs=%llu -> %s\n", (unsigned long long)g_totalCases.load(),
                (unsigned long long)g_totalDiffs.load(), g_totalDiffs.load() == 0 ? "PASS" : "FAIL");
    return g_totalDiffs.load() == 0 ? 0 : 1;
}
