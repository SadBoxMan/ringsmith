// ER-446: offline tests of the 2D in the 16:9 view (er434_wide's H4 and H5) with the build tree's own source, against the
// game's own 2D functions as the recompiler generated them (they stay in the tree, outside git). No window, no graphics card,
// no game file. Build and run: build_er446_wide_2d_tests.bat.
//
// Each draw goes once through the hooks and once into the game's own function with the corners narrowed here by the
// design's formula (widescreen_design.md 4, H4: x' = a + (x - a) * 3/4, a = left edge, centre or right edge), from the same
// memory. The packets that reach func_00104478 must be the same bytes, and the caller's memory must be as before.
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
GAME(func_00178700_0x178700);
GAME(func_0017B000_0x17b000);
GAME(func_0017B380_0x17b380);
GAME(func_0017ADC0_0x17adc0);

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
static constexpr uint32_t kRing = 0x01800000u; // where the test's heap gives the copies
static int g_mallocs = 0;
uint32_t PS2Runtime::guestMalloc(uint32_t size, uint32_t)
{
    ++g_mallocs;
    return size == 256u * 64u ? kRing : 0u;
}
// The scratchpad (0x70000000, 16 KB) and the two GIF / DMA status registers the game waits on; nothing else outside main memory.
static std::vector<uint8_t> SPR(0x4000);
static uint8_t *special(uint32_t a, uint32_t n)
{
    if (a >= 0x70000000u && a + n <= 0x70004000u)
        return &SPR[a - 0x70000000u];
    std::printf("an address outside main memory: 0x%x\n", a);
    std::exit(2);
}
static bool hardware(uint32_t a) { return a == 0x1000A000u || a == 0x10003020u; }
uint32_t PS2Runtime::Load32(uint8_t *, R5900Context *, uint32_t a)
{
    if (hardware(a))
        return 0;
    uint32_t v;
    std::memcpy(&v, special(a, 4), 4);
    return v;
}
uint64_t PS2Runtime::Load64(uint8_t *, R5900Context *, uint32_t a)
{
    uint64_t v;
    std::memcpy(&v, special(a, 8), 8);
    return v;
}
__m128i PS2Runtime::Load128(uint8_t *, R5900Context *, uint32_t a)
{
    __m128i v;
    std::memcpy(&v, special(a, 16), 16);
    return v;
}
void PS2Runtime::Store32(uint8_t *, R5900Context *, uint32_t a, uint32_t v) { std::memcpy(special(a, 4), &v, 4); }
void PS2Runtime::Store64(uint8_t *, R5900Context *, uint32_t a, uint64_t v) { std::memcpy(special(a, 8), &v, 8); }
void PS2Runtime::Store128(uint8_t *, R5900Context *, uint32_t a, __m128i v) { std::memcpy(special(a, 16), &v, 16); }
void PS2Memory::write8(uint32_t a, uint8_t v) { *special(a, 1) = v; }
static bool g_pause = false; // the scheduler wants the EE back
static int g_pauses = 0;
bool PS2Runtime::eeCheckpointDue(uint32_t) noexcept { g_pauses += g_pause; return g_pause; }
static bool g_wide = false;
namespace er345_picture { bool wide() { return g_wide; } }
static std::optional<std::string> g_hudSetting;
namespace er345_settings { std::optional<std::string> fromVariable(const char *, const char *key) { return std::strcmp(key, "wide_hud") == 0 ? g_hudSetting : std::nullopt; } }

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
static R5900Context *const ctx = &g_ctx; // for the register macros

// The game's places (gp 0x360B70): the two packet buffers and which one is next.
constexpr uint32_t kBuffers = 0x35B920u, kWhich = 0x35B898u, kBufA = 0x00A00000u, kBufB = 0x00A10000u;
constexpr uint32_t kSp = 0x01FFF000u, kCaller = 0x01FFE000u; // the caller's stack and its records
constexpr uint32_t kBack = 0x100008u;                     // where a test's call comes back to

static volatile int g_mark = 0; // keeps the stand-ins apart: the linker folds functions with the same code into one
static std::vector<uint8_t> g_packet; // what reached func_00104478 last
static int g_sent = 0;

// A return address inside each kind of caller: real ones of the game, after its calls of func_00178700 (each a resume entry
// of the generated table): func_00178C60, func_0017A300, func_00166900 (anything else), func_00177858.
constexpr uint32_t kInHud = 0x178E80u, kInRings = 0x17A4E0u, kInOther = 0x166A08u, kInText = 0x177C88u;

static void wr(uint32_t a, int32_t v) { std::memcpy(&M[a], &v, 4); }
static int32_t rd(uint32_t a) { int32_t v; std::memcpy(&v, &M[a], 4); return v; }

static void stubs()
{
    slot(0x104478) = [](uint8_t *rdram, R5900Context *c, PS2Runtime *) {
        const uint32_t at = GPR_U32(c, 4), n = GPR_U32(c, 5);
        g_packet.assign(rdram + at, rdram + at + n * 16u);
        ++g_sent;
        c->pc = GPR_U32(c, 31);
    };
    slot(0x110748) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 1; c->pc = GPR_U32(c, 31); };
}

static void originals()
{
    std::fill(std::begin(g_ps2RecompiledFunctionTable), std::end(g_ps2RecompiledFunctionTable), nullptr);
    stubs();
    slot(0x178700) = slot(0x178900) = slot(0x1789A4) = func_00178700_0x178700;
    slot(0x17B000) = slot(0x17B344) = func_0017B000_0x17b000;
    slot(0x17B380) = slot(0x17B6C8) = func_0017B380_0x17b380;
    slot(0x17ADC0) = slot(0x17AE14) = slot(0x17AF08) = slot(0x17AF90) = slot(0x17AFB0) = func_0017ADC0_0x17adc0;
    // H1-H3 and the walk (only their presence matters here)
    for (uint32_t a : {0x1D7B18u, 0x1BF260u, 0x12C098u, 0x119FE0u})
        slot(a) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 2; c->pc = GPR_U32(c, 31); };
    // the HUD's two functions and the one other caller: each a function of its own, entered at a return address
    slot(0x178C60) = slot(kInHud) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 3; c->pc = GPR_U32(c, 31); };
    slot(0x17A300) = slot(kInRings) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 4; c->pc = GPR_U32(c, 31); };
    slot(0x166900) = slot(kInOther) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 5; c->pc = GPR_U32(c, 31); };
    // H5's six (they only come back)
    slot(0x101F20) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 6; c->pc = GPR_U32(c, 31); };
    slot(0x101A58) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 7; c->pc = GPR_U32(c, 31); };
    slot(0x103160) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 8; c->pc = GPR_U32(c, 31); };
    slot(0x1032D8) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 9; c->pc = GPR_U32(c, 31); };
    slot(0x1C4FF0) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 10; c->pc = GPR_U32(c, 31); };
    slot(0x117630) = [](uint8_t *, R5900Context *c, PS2Runtime *) { g_mark = 11; c->pc = GPR_U32(c, 31); };
}

// The text functions, as far as H4 sees them. func_00177858 makes its frame (0x110), keeps its return address at sp + 0xF0
// and calls the sprite function with the caller's corners; func_00177730 and func_001777F0 jump to it (the generated code
// calls it straight, past the table), so that its return address is their caller's. A little garbage is left where the
// game's own function would leave its registers, to show that only sp + 0xF0 is read.
static uint32_t g_textCorners = 0;
static void textDraw(uint8_t *r, R5900Context *c, PS2Runtime *rt)
{
    const uint32_t ra = GPR_U32(c, 31), sp = GPR_U32(c, 29) - 0x110u;
    SET_GPR_U32(c, 29, sp);
    std::memcpy(r + sp + 0xF0, &ra, 4);
    const uint32_t junk = 0x178E80u;
    std::memcpy(r + sp + 0xE0, &junk, 4);
    std::memcpy(r + sp + 0x100, &junk, 4);
    SET_GPR_U32(c, 5, g_textCorners);
    SET_GPR_U32(c, 31, kInText);
    rt->dispatchGuestBranch(r, c, 0x178700, 0, kInText, PS2Runtime::GuestBranchKind::DirectCall, "text");
    SET_GPR_U32(c, 29, sp + 0x110u);
    SET_GPR_U32(c, 31, ra);
    c->pc = ra;
}
static void textFunctions()
{
    slot(0x177858) = slot(kInText) = textDraw;
    slot(0x177730) = [](uint8_t *r, R5900Context *c, PS2Runtime *rt) { c->pc = 0x177858u; textDraw(r, c, rt); };
    slot(0x1777F0) = [](uint8_t *r, R5900Context *c, PS2Runtime *rt) { c->pc = 0x177858u; textDraw(r, c, rt); };
}

// A fresh game state: packet buffers, the scratchpad, a caller's records.
static void fresh()
{
    std::memset(&M[kBufA], 0, 0x20000);
    std::memset(&M[kRing], 0xEE, 256 * 64);
    std::fill(SPR.begin(), SPR.end(), uint8_t(0));
    wr(kBuffers, kBufA);
    wr(kBuffers + 4, kBufB);
    wr(kWhich, 0);
    g_packet.clear();
}

static void call(uint32_t f, uint32_t ra = kBack)
{
    SET_GPR_U32(ctx, 28, 0x360B70u);
    SET_GPR_U32(ctx, 29, kSp);
    SET_GPR_U32(ctx, 31, ra);
    g_ctx.pc = f;
    kRuntime->dispatchGuestBranch(M.data(), &g_ctx, f, 0, ra, PS2Runtime::GuestBranchKind::DirectCall, "test");
    for (int i = 0; g_pause && g_ctx.pc != ra; ++i) // what the scheduler does after a pause: on at the same place, without the hook
    {
        check(i < 8, "a paused function ends");
        if (i >= 8)
            return;
        g_pause = false;
        slot(g_ctx.pc)(M.data(), &g_ctx, kRuntime);
        g_pause = true;
    }
    check(g_ctx.pc == ra, "the function came back to its caller");
}

// The design's formula, written here on its own (doubles; exact for these numbers).
static int32_t formula(int32_t x, int anchor) { return int32_t(anchor + std::floor(0.75 * (x - anchor) + 0.5)); }
constexpr int kLeft = 0x6C00, kMiddle = 0x8000, kRight = 0x9400;

struct Draw
{
    uint32_t fn;      // 0x178700, 0x17B000, 0x17B380
    uint32_t corners; // how many
    int reg;          // which register holds them
    int32_t x[4];
};

// Lays out a draw's records at kCaller (colours, corners, uv) and its registers, as a caller of the game does.
static void setUp(const Draw &d, const int32_t *xs)
{
    for (uint32_t i = 0; i < 16; ++i)
        wr(kCaller + i * 4, 0x40 + int32_t(i)); // four colours
    for (uint32_t i = 0; i < d.corners; ++i)
    {
        wr(kCaller + 0x100 + i * 16, xs[i]);
        wr(kCaller + 0x104 + i * 16, 0x7900 + int32_t(i) * 0x80);
        wr(kCaller + 0x108 + i * 16, 0x0124F7F0);
        wr(kCaller + 0x10C + i * 16, 0);
    }
    for (uint32_t i = 0; i < 4; ++i)
        wr(kCaller + 0x200 + i * 4, 0x3F000000 + int32_t(i) * 0x100000); // uv floats
    const uint32_t c = kCaller, v = kCaller + 0x100, uv = kCaller + 0x200;
    const uint64_t tag = 0x4007F805DD30B940ull;
    if (d.fn == 0x17B380)
    {
        SET_GPR_U32(ctx, 4, c); SET_GPR_U32(ctx, 5, c + 16); SET_GPR_U32(ctx, 6, c + 32); SET_GPR_U32(ctx, 7, c + 48);
        SET_GPR_U32(ctx, 8, v); SET_GPR_U64(ctx, 9, tag); SET_GPR_U32(ctx, 10, uv); SET_GPR_S32(ctx, 11, 0x200000);
    }
    else
    {
        SET_GPR_U32(ctx, 4, c); SET_GPR_U32(ctx, 5, v); SET_GPR_U64(ctx, 6, tag); SET_GPR_U32(ctx, 7, uv);
        SET_GPR_S32(ctx, 8, 0x302B4000); SET_GPR_S32(ctx, 9, 1);
    }
}

// Through the hooks (installed) and into the game's own (originals with the formula's corners). Returns false on a difference.
static int g_compared = 0;
static void compare(const Draw &d, uint32_t ra, int anchor, bool narrowed, const std::string &what)
{
    // through the hooks
    fresh();
    setUp(d, d.x);
    const std::vector<uint8_t> before(M.begin() + kCaller, M.begin() + kCaller + 0x300);
    const uint32_t ringBefore = 0;
    (void)ringBefore;
    call(d.fn, ra);
    const std::vector<uint8_t> hooked = g_packet;
    const std::vector<uint8_t> after(M.begin() + kCaller, M.begin() + kCaller + 0x300);
    check(before == after, what + ": the caller's memory is as before");
    // the game's own, from the same state, the corners narrowed by the formula
    PS2Runtime::RecompiledFunction ours = slot(d.fn);
    slot(d.fn) = d.fn == 0x178700 ? func_00178700_0x178700 : d.fn == 0x17B000 ? func_0017B000_0x17b000 : func_0017B380_0x17b380;
    fresh();
    int32_t xs[4];
    for (uint32_t i = 0; i < d.corners; ++i)
        xs[i] = narrowed ? formula(d.x[i], anchor) : d.x[i];
    setUp(d, xs);
    const bool pause = g_pause;
    g_pause = false;
    call(d.fn, ra);
    g_pause = pause;
    slot(d.fn) = ours;
    check(!hooked.empty() && hooked == g_packet, what + ": the same packet as the game's own with the formula's corners");
    ++g_compared;
}

static void box(int32_t x, int32_t w, uint32_t ra, int anchor, bool narrowed, const std::string &what)
{
    auto run = [&](int32_t bx, int32_t bw) {
        fresh();
        SET_GPR_S32(ctx, 4, bx); SET_GPR_S32(ctx, 5, 37); SET_GPR_S32(ctx, 6, bw); SET_GPR_S32(ctx, 7, 11);
        SET_GPR_U32(ctx, 8, 0x102030u); SET_GPR_S32(ctx, 9, 0x60);
        call(0x17ADC0, ra);
        return g_packet;
    };
    const std::vector<uint8_t> hooked = run(x, w);
    PS2Runtime::RecompiledFunction ours = slot(0x17ADC0);
    slot(0x17ADC0) = func_0017ADC0_0x17adc0;
    // the formula in whole pixels: the box's two edges, a = 0, 320 or 640
    const int a = (anchor - 0x6C00) / 16;
    const int32_t x0 = narrowed ? int32_t(a + std::floor(0.75 * (x - a) + 0.5)) : x;
    const int32_t x1 = narrowed ? int32_t(a + std::floor(0.75 * (x + w - a) + 0.5)) : x + w;
    const bool pause = g_pause;
    g_pause = false;
    const std::vector<uint8_t> own = run(x0, x1 - x0);
    g_pause = pause;
    slot(0x17ADC0) = ours;
    check(!hooked.empty() && hooked == own, what + ": the same box as the game's own with the formula's edges");
    ++g_compared;
}

static int anchorFor(uint32_t ra, bool edges)
{
    if (!edges)
        return kMiddle;
    return ra == kInHud ? kLeft : ra == kInRings ? kRight : kMiddle;
}

// A grid of corners: every 1/16 pixel near the edges and the centre, coarser elsewhere, and past both sides.
static std::vector<int32_t> xs()
{
    std::vector<int32_t> v;
    for (int32_t x = 0x6000; x <= 0xA000; x += 37)
        v.push_back(x);
    for (int32_t c : {0x6C00, 0x8000, 0x9400})
        for (int32_t x = c - 40; x <= c + 40; ++x)
            v.push_back(x);
    return v;
}

static void allDraws(bool edges, const std::string &what)
{
    const std::vector<int32_t> X = xs();
    for (uint32_t ra : {kInHud, kInRings, kInOther})
    {
        const int a = anchorFor(ra, edges);
        for (std::size_t i = 0; i + 1 < X.size(); i += 3)
        {
            const int32_t x0 = X[i], x1 = X[(i * 7 + 5) % X.size()];
            const bool full = std::min(x0, x1) <= kLeft && std::max(x0, x1) >= kRight - 16;
            compare({0x178700, 2, 5, {x0, x1, 0, 0}}, ra, a, !full, what + " sprite " + std::to_string(x0) + ".." + std::to_string(x1));
            const int32_t x2 = X[(i * 13 + 1) % X.size()], x3 = X[(i * 5 + 3) % X.size()];
            const bool full4 = std::min({x0, x1, x2, x3}) <= kLeft && std::max({x0, x1, x2, x3}) >= kRight - 16;
            if (i % 9 == 0)
            {
                compare({0x17B000, 4, 5, {x0, x1, x2, x3}}, ra, a, !full4, what + " quad");
                compare({0x17B380, 4, 8, {x2, x0, x3, x1}}, ra, a, !full4, what + " quad of four colours");
            }
        }
        for (int32_t x = -40; x <= 680; x += 7)
            for (int32_t w : {0, 1, 3, 16, 100, 333, 640, 700})
                box(x, w, ra, a, !(x <= 0 && x + w >= 639), what + " box " + std::to_string(x) + "+" + std::to_string(w));
    }
}

static void textChain(bool edges, const std::string &what)
{
    // func_00177730 from the HUD, func_001777F0 from the rings, func_00177858 from elsewhere, func_00177730 from elsewhere
    const struct { uint32_t fn, ra; int anchor; } cases[] = {
        {0x177730, kInHud, kLeft}, {0x1777F0, kInRings, kRight}, {0x177858, kInOther, kMiddle}, {0x177730, kInOther, kMiddle},
        {0x177858, kInHud, kLeft}, {0x177858, kInRings, kRight}, {0x1777F0, kInHud, kLeft}};
    for (const auto &k : cases)
        for (int32_t x0 : {0x6C10, 0x7100, 0x7FF3, 0x8C00, 0x93E0})
        {
            Draw d{0x178700, 2, 5, {x0, x0 + 0xC0, 0, 0}};
            fresh();
            setUp(d, d.x);
            g_textCorners = kCaller + 0x100;
            call(k.fn, k.ra);
            const std::vector<uint8_t> hooked = g_packet;
            // the game's own sprite function, called straight, with the formula's corners
            PS2Runtime::RecompiledFunction ours = slot(0x178700);
            slot(0x178700) = func_00178700_0x178700;
            fresh();
            const int a = edges ? k.anchor : kMiddle;
            const int32_t n[2] = {formula(d.x[0], a), formula(d.x[1], a)};
            setUp(d, n);
            call(0x178700, kInText);
            slot(0x178700) = ours;
            check(!hooked.empty() && hooked == g_packet, what + ": text from 0x" + std::to_string(k.ra) + " anchored as its caller");
            ++g_compared;
        }
}

static void sameAsGame(const std::string &what) // nothing narrowed: the packet of the game's own function, corners as given
{
    const std::vector<int32_t> X = xs();
    for (std::size_t i = 0; i + 1 < X.size(); i += 11)
    {
        compare({0x178700, 2, 5, {X[i], X[i + 1], 0, 0}}, kInHud, kMiddle, false, what + " sprite");
        box(X[i] / 16 - 1728, 50, kInRings, kMiddle, false, what + " box");
    }
}

int main()
{
    originals();
    textFunctions();
    er434_wide::install(*kRuntime);
    check(g_replaced == 0, "nothing set: nothing is replaced");
    er434_wide::g_flat = false;
    sameAsGame("nothing set");

    // the wide view, HUD at the edges (the default)
    g_wide = true;
    g_replaced = 0;
    er434_wide::install(*kRuntime);
    check(g_replaced == 3 + 4 + 6, "the wide view with its 2D replaces 13 functions: " + std::to_string(g_replaced));
    check(er434_wide::g_flat, "the start is a 4:3 screen (the memory card check, then the title)");
    sameAsGame("a 4:3 screen");
    check(g_mallocs == 0, "a 4:3 screen takes no memory");
    call(0x117630); // the world
    check(!er434_wide::g_flat, "the world: 16:9");
    allDraws(true, "edges");
    check(g_mallocs == 1, "one block for the copies");
    textChain(true, "edges");

    // the scheduler interrupts inside the game's functions: the copy is still there when they go on without the hook
    g_pause = true;
    g_pauses = 0;
    allDraws(true, "edges, with pauses");
    check(g_pauses > 1000, "the functions were really interrupted: " + std::to_string(g_pauses));
    g_pause = false;

    // H5: what makes the picture 4:3 and what ends it
    const struct { uint32_t fn; int32_t a0; bool flat; const char *what; } h5[] = {
        {0x101F20, 0, true, "the title"}, {0x117630, 0, false, "the world"}, {0x101A58, 0, false, "the menu in the game"},
        {0x101A58, 1, false, "the menu in the game, 1"}, {0x101A58, 2, true, "the menu from the title"}, {0x117630, 0, false, "the world"},
        {0x103160, 0, true, "loading"}, {0x117630, 0, false, "the world"}, {0x1032D8, 0, true, "loading 2"}, {0x117630, 0, false, "the world"},
        {0x1C4FF0, 0, true, "a movie"}, {0x117630, 0, false, "the world"}};
    for (const auto &k : h5)
    {
        SET_GPR_S32(ctx, 4, k.a0);
        call(k.fn);
        check(er434_wide::g_flat == k.flat, std::string("H5: ") + k.what);
    }
    call(0x101F20);
    sameAsGame("the title");
    call(0x117630);

    // the test switch's 4:3 view (F5): the 2D as the game draws it
    er434_wide::g_shown = false;
    sameAsGame("F5's 4:3 view");
    er434_wide::g_shown = true;

    // HUD in the middle: everything about the centre
    originals();
    textFunctions();
    g_hudSetting = "middle";
    g_replaced = 0;
    er434_wide::install(*kRuntime);
    check(g_replaced == 3 + 4 + 6, "HUD in the middle: the same 13 functions: " + std::to_string(g_replaced));
    call(0x117630);
    allDraws(false, "middle");
    textChain(false, "middle");

    const er434_wide::Counts n = er434_wide::counts();
    std::printf("H4: %d draws compared; narrowed %llu left, %llu middle, %llu right; %llu over the whole width; %llu elsewhere\n", g_compared,
                (unsigned long long)n.narrowed[0], (unsigned long long)n.narrowed[1], (unsigned long long)n.narrowed[2],
                (unsigned long long)n.fullWidth, (unsigned long long)n.elsewhere);
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed != 0;
}
