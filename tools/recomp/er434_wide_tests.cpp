// ER-445: offline tests of the 16:9 view's hooks (er434_wide) with the build tree's own source, against the game's own
// functions as the recompiler generated them (they stay in the tree, outside git). No window, no graphics card, no game file.
// Build and run: build_er434_wide_tests.bat.
#include "er434_wide.h"

#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <string>
#include <vector>

#define GAME(name) void name(uint8_t *, R5900Context *, PS2Runtime *)
GAME(func_001D7B18_0x1d7b18);
GAME(func_001BF260_0x1bf260);
GAME(func_0012C098_0x12c098);
GAME(func_00111620_0x111620);
GAME(func_001C9B38_0x1c9b38);
GAME(func_001C9B88_0x1c9b88);

// ---- the few parts of the runtime these functions use ----
extern const uint32_t g_ps2RecompiledFunctionTableBase = 0x100000u;
extern const uint32_t g_ps2RecompiledFunctionTableEnd = 0x1F0344u;
extern const uint32_t g_ps2RecompiledFunctionTableSlotCount = 245969u;
PS2Runtime::RecompiledFunction g_ps2RecompiledFunctionTable[245969u] = {};
static PS2Runtime::RecompiledFunction &slot(uint32_t a) { return g_ps2RecompiledFunctionTable[(a - 0x100000u) >> 2]; }
bool PS2Runtime::hasFunction(uint32_t a) const { return slot(a) != nullptr; }
static int g_replaced = 0;
bool PS2Runtime::replaceFunction(uint32_t a, RecompiledFunction f)
{
    ++g_replaced;
    slot(a) = f;
    return true;
}
bool PS2Runtime::dispatchGuestBranch(uint8_t *rdram, R5900Context *ctx, uint32_t target, uint32_t, uint32_t after, GuestBranchKind, const char *)
{
    if (slot(target) == nullptr)
        std::printf("no function 0x%x\n", target), std::exit(2);
    ctx->pc = target;
    slot(target)(rdram, ctx, this);
    return ctx->pc == after;
}
// memory outside the main 32 MB: none of these functions goes there
[[noreturn]] static void outside() { std::printf("an address outside main memory\n"); std::exit(2); }
uint32_t PS2Runtime::Load32(uint8_t *, R5900Context *, uint32_t) { outside(); }
uint64_t PS2Runtime::Load64(uint8_t *, R5900Context *, uint32_t) { outside(); }
__m128i PS2Runtime::Load128(uint8_t *, R5900Context *, uint32_t) { outside(); }
void PS2Runtime::Store32(uint8_t *, R5900Context *, uint32_t, uint32_t) { outside(); }
void PS2Runtime::Store64(uint8_t *, R5900Context *, uint32_t, uint64_t) { outside(); }
void PS2Runtime::Store128(uint8_t *, R5900Context *, uint32_t, __m128i) { outside(); }
void PS2Memory::write8(uint32_t, uint8_t) { outside(); }
static bool g_pause = false; // the scheduler wants the EE back
static int g_pauses = 0;
bool PS2Runtime::eeCheckpointDue(uint32_t) noexcept { g_pauses += g_pause; return g_pause; }
static bool g_wide = false;
namespace er345_picture { bool wide() { return g_wide; } }
// ER-446: what the 2D's part of install() needs; none of its functions is in this test's table, so it stays out
uint32_t PS2Runtime::guestMalloc(uint32_t, uint32_t) { return 0; }
namespace er345_settings { std::optional<std::string> fromVariable(const char *, const char *) { return std::nullopt; } }

// ---- the tests ----
static int g_checks = 0, g_failed = 0;
static void check(bool ok, const std::string &what)
{
    ++g_checks;
    if (!ok && ++g_failed <= 30)
        std::printf("FAILED: %s\n", what.c_str());
}

static std::vector<uint8_t> M(0x02000000);
alignas(16) static R5900Context g_ctx;
static PS2Runtime *const kRuntime = reinterpret_cast<PS2Runtime *>(M.data()); // never looked into
static float rf(uint32_t a) { float f; std::memcpy(&f, &M[a], 4); return f; }
static void wf(uint32_t a, float f) { std::memcpy(&M[a], &f, 4); }
static void call(uint32_t f)
{
    R5900Context *ctx = &g_ctx;
    SET_GPR_U32(ctx, 29, 0x1FFF000u);
    SET_GPR_U32(ctx, 31, 0x100008u);
    g_ctx.pc = f;
    kRuntime->dispatchGuestBranch(M.data(), &g_ctx, f, 0, 0x100008u, PS2Runtime::GuestBranchKind::DirectCall, "test");
    for (int i = 0; g_pause && g_ctx.pc != 0x100008u; ++i) // what the scheduler does after a pause: on at the same place
    {
        check(i < 4, "a paused function ends");
        if (i >= 4)
            return;
        g_pause = false;
        slot(f == 0x12C098u ? 0x12C0DCu : f)(M.data(), &g_ctx, kRuntime);
        g_pause = true;
    }
    check(g_ctx.pc == 0x100008u, "the function came back to its caller");
}

static void originals()
{
    slot(0x1D7B18) = func_001D7B18_0x1d7b18;
    slot(0x1BF260) = func_001BF260_0x1bf260;
    slot(0x12C098) = slot(0x12C0DC) = func_0012C098_0x12c098;
    slot(0x111620) = func_00111620_0x111620;
    slot(0x1C9B38) = func_001C9B38_0x1c9b38;
    slot(0x1C9B88) = func_001C9B88_0x1c9b88;
    slot(0x119FE0) = [](uint8_t *, R5900Context *ctx, PS2Runtime *) { ctx->pc = GPR_U32(ctx, 31); };
}

// func_00100F70, main.c:803 and 804
static void boot()
{
    const struct { uint32_t to; float x, y; } two[] = {{0x1FF100, 1.0f, 0.5f}, {0x1FF140, 0.04f, 0.02f}};
    for (const auto &t : two)
    {
        const float f[] = {512.0f, t.x, t.y, 2048.0f, 2048.0f, 0.0f, 16777215.0f, 1.0f};
        std::memcpy(&g_ctx.f[12], f, sizeof(f));
        wf(0x1FFF000, 65536.0f);
        R5900Context *ctx = &g_ctx;
        SET_GPR_U32(ctx, 4, t.to);
        call(0x1D7B18);
    }
}

static void zoom(float v)
{
    R5900Context *ctx = &g_ctx;
    SET_GPR_U32(ctx, 4, 0x900000u);
    wf(0x900008, v);
    call(0x1BF260);
}

static bool nearCentre(float x, float y, float z, int limitX, int limitY)
{
    R5900Context *ctx = &g_ctx;
    wf(0x900010, x); wf(0x900014, y); wf(0x900018, z); wf(0x90001C, 1.0f);
    SET_GPR_U32(ctx, 4, 0x900010u);
    SET_GPR_S32(ctx, 5, limitX);
    SET_GPR_S32(ctx, 6, limitY);
    call(0x12C098);
    return GPR_S32(ctx, 2) != 0;
}

struct Seen { std::vector<float> matrices; std::vector<bool> answers; };
struct Point { float x, y, z; int lx, ly; };
static std::vector<Point> points()
{
    std::vector<Point> p;
    for (const auto &[lx, ly] : {std::pair{0x50, 0x96}, std::pair{0x12C, 0x64}}) // func_00147018, func_00147100
        for (float z : {-900.0f, -2.0f, 1.5f, 40.0f, 333.0f, 1200.0f, 7001.0f})
            for (int i = -480; i <= 480; ++i)       // to twice the limit
                for (int k = -9; k <= 9; ++k)
                    p.push_back({(lx * 2.0f * i / 480.0f + 0.013f) * std::abs(z) / 512.0f, ly * 1.5f * k / 9.0f * std::abs(z) / 256.0f, z, lx, ly});
    return p;
}
static Seen run(const std::vector<Point> &ps)
{
    Seen s;
    boot();
    for (uint32_t a = 0x1FF100; a < 0x1FF180; a += 4) s.matrices.push_back(rf(a));
    for (float v : {512.0f, 700.25f, 1024.0f}) { zoom(v); s.matrices.push_back(rf(0x1FF100)); s.matrices.push_back(rf(0x1FF114)); }
    boot();
    std::memcpy(&M[0x1FF200], &M[0x1FF100], 64); // a camera at the origin that looks along z
    for (const Point &p : ps) s.answers.push_back(nearCentre(p.x, p.y, p.z, p.lx, p.ly));
    return s;
}

int main()
{
    const std::vector<Point> ps = points();
    originals();
    er434_wide::install(*kRuntime);
    check(g_replaced == 0, "nothing set: nothing is replaced");
    const Seen own = run(ps);
    check(own.matrices[0] == 512.0f && own.matrices[5] == 256.0f, "the game's own projection: 512 and 256");

    g_wide = true;
    er434_wide::install(*kRuntime);
    check(g_replaced == 3, "the wide view replaces three functions");
    const Seen wide = run(ps);
    check(wide.matrices[0] == 384.0f, "the wide projection: x 384.0, got " + std::to_string(wide.matrices[0]));
    for (std::size_t i = 0; i < own.matrices.size(); ++i)
    {
        const bool x = i == 0 || i == 16 || (i >= 32 && i % 2 == 0);
        check(wide.matrices[i] == (x ? own.matrices[i] * 0.75f : own.matrices[i]), "matrix number " + std::to_string(i));
    }

    int yes = 0, differ = 0;
    for (std::size_t i = 0; i < ps.size(); ++i)
    {
        yes += own.answers[i];
        if (own.answers[i] == wide.answers[i])
            continue;
        ++differ;
        const double px = ps[i].x * 512.0 / ps[i].z; // the pixel in the game's own view
        check(wide.answers[i] && px >= ps[i].lx + 0.99 && px <= ps[i].lx + 1.34, "differs at pixel " + std::to_string(px));
    }
    check(yes > 10000 && yes < int(ps.size()) - 10000, "the grid lies on both sides of the rule");
    std::printf("enemy rule: %zu points, %d inside, %d differ (all within a third of a pixel past the right limit)\n", ps.size(), yes, differ);

    g_pause = true; // the scheduler interrupts where the generated function lets it
    int paused = 0;
    for (std::size_t i = 0; i < ps.size(); i += 7)
        paused += nearCentre(ps[i].x, ps[i].y, ps[i].z, ps[i].lx, ps[i].ly) != wide.answers[i];
    check(g_pauses > 100, "the rule was really interrupted: " + std::to_string(g_pauses));
    check(paused == 0, "with pauses the rule says the same: " + std::to_string(paused) + " differ");
    g_pause = false;

    originals(); // the test switch
    _putenv_s("PS2X_WIDE_TEST", "keys");
    er434_wide::install(*kRuntime);
    boot();
    call(0x119FE0);
    check(rf(0x1FF100) == 384.0f && er434_wide::g_shown, "no key: no change");
    er434_wide::g_change = true;
    call(0x119FE0);
    check(rf(0x1FF100) == 512.0f && rf(0x1FF140) == own.matrices[16] && !er434_wide::g_shown, "F5: the game's own view");
    zoom(700.25f);
    check(rf(0x1FF100) == 700.25f, "and its own zoom");
    bool same = true;
    boot();
    std::memcpy(&M[0x1FF200], &M[0x1FF100], 64);
    for (std::size_t i = 0; i < ps.size(); i += 5) same = same && nearCentre(ps[i].x, ps[i].y, ps[i].z, ps[i].lx, ps[i].ly) == own.answers[i];
    check(same, "and its own rule");
    er434_wide::g_change = true;
    call(0x119FE0);
    check(rf(0x1FF100) == 384.0f && er434_wide::g_shown, "F5 again: wide");

    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
