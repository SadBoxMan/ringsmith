// ER-429 offline tests: the keyboard / mouse logic (kbm_map) and the hooks (er_free_look) against a memory image,
// at 60, 30 and 20 steps a second. No game file, no window. With a file name: replays a PS2X_KBM_RECORD file.
#include "runtime/er_free_look.h"
#include "runtime/kbm_map.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace kbm;
namespace fl = er_free_look;

static int g_checks = 0, g_fails = 0;
static void check(bool ok, const std::string &what)
{
    ++g_checks;
    if (!ok && ++g_fails <= 40)
        std::printf("FAIL %s\n", what.c_str());
}

// ---- memory image ----
static std::vector<uint8_t> M(0x02000000);
template <typename T>
static T rd(uint32_t a)
{
    T v;
    std::memcpy(&v, &M[a], sizeof v);
    return v;
}
template <typename T>
static void wr(uint32_t a, T v)
{
    std::memcpy(&M[a], &v, sizeof v);
}

enum : uint32_t
{
    PITCH = 0x1FF350, YAW = 0x1FF354, STEER = 0x1FF490, PAUSE = 0x1FF4FC, DEAD = 0x1FF500, MASKS = 0x1FF504,
    LVL_UP = 0x1FF540, LVL_DN = 0x1FF541, CHARGE = 0x1FF8A4, LOCK = 0x1FFAA4, SLOT = 0x1FFAF1, RINGS = 0x1FFAF2,
    MENU_OPEN = 0x1FFAFC, SLOWED = 0x1FFB04, WIN = 0x3496C0, SHOWN = 0x3496C4, BTN = 0x35B828, INV = 0x35B82C,
    TABLE = 0x35B8DC, RECS = 0x900000
};
enum : uint16_t
{
    SEL = 1, START = 8, UP = 0x10, RIGHT = 0x20, DOWN = 0x40, LEFT = 0x80, L2 = 0x100, R2 = 0x200, L1 = 0x400,
    R1 = 0x800, TRI = 0x1000, CIR = 0x2000, CRO = 0x4000, SQU = 0x8000
};
enum
{
    ESC = 0x01, K1 = 0x02, BKSP = 0x0E, TAB = 0x0F, Q = 0x10, W = 0x11, E = 0x12, R = 0x13, ENTER = 0x1C, A = 0x1E,
    S = 0x1F, D = 0x20, F = 0x21, SHIFT = 0x2A, SPACE = 0x39, AUP = 0xC8, ALEFT = 0xCB, ARIGHT = 0xCD, ADOWN = 0xD0
};

static void setMasks(int type)
{
    // func_00119C08, Controller Configuration Type-A .. Type-D
    static const uint32_t t[4][8] = {{0x10, 0x40, 0x80, 0x20, 0x400, 0x100, 0x800, 0x200},
                                     {0x10, 0x40, 0x80, 0x20, 0x200, 0x400, 0x800, 0x100},
                                     {0x10, 0x40, 0x400, 0x800, 0x80, 0x100, 0x20, 0x200},
                                     {0x10, 0x40, 0x200, 0x800, 0x80, 0x400, 0x20, 0x100}};
    for (int i = 0; i < 8; ++i)
        wr<uint32_t>(MASKS + 4 * i, t[type][i]);
}
static void setRings(int filledMask, int slot)
{
    wr<uint32_t>(TABLE, RECS);
    M[RECS] = 0xFF; // ring 0 = nothing
    for (int i = 0; i < 5; ++i)
    {
        const int id = (filledMask >> i & 1) ? 3 + 7 * i : 0;
        M[RINGS + i] = static_cast<uint8_t>(id);
        if (id)
            M[RECS + id * 0x100] = static_cast<uint8_t>(i);
    }
    M[SLOT] = static_cast<uint8_t>(slot);
    wr<int32_t>(SHOWN, slot);
    wr<int32_t>(WIN, 0);
    wr<int16_t>(CHARGE, 100);
}
static void resetMemory()
{
    std::memset(&M[0x1FF000], 0, 0x2000);
    std::memset(&M[0x349600], 0, 0x200);
    std::memset(&M[0x35B800], 0, 0x200);
    setMasks(0);
    setRings(0x1F, 0);
}

// ---- a small model of the game's main loop around the hooks ----
static std::vector<Event> g_script; // sorted by time
static size_t g_scriptPos = 0;
static TimeUs g_now = 0;
static bool g_capture = false;
static void hostDrain(std::vector<Event> &out)
{
    while (g_scriptPos < g_script.size() && g_script[g_scriptPos].t <= g_now)
        out.push_back(g_script[g_scriptPos++]);
}
static TimeUs hostNow() { return g_now; }
static void hostCapture(bool on) { g_capture = on; }

struct StepLog
{
    uint16_t word = 0;    // the pad word of the read
    uint32_t walkBtn = 0; // what func_00119FE0 was given
    uint32_t actBtn = 0;  // what func_00126338 was given
    uint32_t inv = 0;     // D_0035B82C in this step
    bool walked = false;
};
static StepLog *g_log = nullptr;
static int g_walkOrig = 0, g_actOrig = 0;
static std::function<void()> g_inWalk;
static void origWalk(uint8_t *, R5900Context *, PS2Runtime *)
{
    ++g_walkOrig;
    if (g_log)
    {
        g_log->walkBtn = rd<uint32_t>(BTN);
        g_log->walked = true;
    }
    if (g_inWalk)
        g_inWalk();
}
static void origAct(uint8_t *, R5900Context *, PS2Runtime *)
{
    ++g_actOrig;
    if (g_log)
        g_log->actBtn = rd<uint32_t>(BTN);
}

static const TimeUs T0 = 1000000;

struct Sim
{
    int hz;
    TimeUs t0 = T0;
    int step = 0;
    std::vector<StepLog> log;
    std::function<bool(int, TimeUs)> inMenu;  // true: this step is a menu loop (no walking function)
    std::function<uint16_t(int, TimeUs)> pad; // the pad's own buttons
    std::function<void(int, TimeUs)> before;  // before the step

    Sim(int hz_, const fl::Settings &s, std::vector<Event> script) : hz(hz_)
    {
        std::stable_sort(script.begin(), script.end(), [](const Event &a, const Event &b) { return a.t < b.t; });
        g_script = std::move(script);
        g_scriptPos = 0;
        fl::configure(s, fl::Host{hostDrain, hostNow, hostCapture});
        fl::setOriginals(origWalk, origAct);
        wr<uint32_t>(INV, 0xFFFFFFFFu);
        wr<uint32_t>(BTN, 0);
        g_capture = false;
    }
    void run(double seconds)
    {
        const int n = static_cast<int>(std::lround(seconds * hz));
        for (int i = 0; i < n; ++i)
            one();
    }
    void one()
    {
        g_now = t0 + static_cast<TimeUs>(step) * 1000000 / hz;
        if (before)
            before(step, g_now);
        const bool menu = inMenu && inMenu(step, g_now);
        StepLog l;
        const uint16_t p = pad ? pad(step, g_now) : uint16_t(0);
        l.word = static_cast<uint16_t>(p | fl::padRead(p));
        wr<uint32_t>(BTN, l.word);
        l.inv = rd<uint32_t>(INV);
        g_log = &l;
        if (!menu)
        {
            g_now += 300; // the rest of the step so far
            fl::walkHook(M.data(), nullptr, nullptr);
            fl::actHook(M.data(), nullptr, nullptr);
        }
        g_log = nullptr;
        wr<uint32_t>(INV, ~rd<uint32_t>(BTN));
        log.push_back(l);
        ++step;
    }
    int presses(uint16_t bit) const // edges as the menus see them
    {
        int n = 0;
        uint16_t prev = 0;
        for (const StepLog &l : log)
        {
            n += (l.word & bit) && !(prev & bit);
            prev = l.word;
        }
        return n;
    }
    int held(uint16_t bit) const
    {
        int n = 0;
        for (const StepLog &l : log)
            n += (l.word & bit) != 0;
        return n;
    }
    int walkPresses(uint32_t bit) const
    {
        int n = 0;
        for (const StepLog &l : log)
            n += l.walked && (l.walkBtn & bit) && (l.inv & bit);
        return n;
    }
    int walkHeld(uint32_t bit) const
    {
        int n = 0;
        for (const StepLog &l : log)
            n += l.walked && (l.walkBtn & bit);
        return n;
    }
    int actPresses(uint32_t bit) const
    {
        int n = 0;
        for (const StepLog &l : log)
            n += l.walked && (l.actBtn & bit) && (l.inv & bit);
        return n;
    }
};

static Event ev(double ms, Event::Kind k, int a = 0, int b = 0)
{
    Event e;
    e.t = T0 + static_cast<TimeUs>(ms * 1000);
    e.kind = k;
    e.a = a;
    e.b = b;
    return e;
}
static Event dn(double ms, int in) { return ev(ms, Event::Kind::Down, in); }
static Event up(double ms, int in) { return ev(ms, Event::Kind::Up, in); }
static Event wh(double ms, int n) { return ev(ms, Event::Kind::Wheel, n); }
static Event mv(double ms, int x, int y) { return ev(ms, Event::Kind::Move, x, y); }
static void click(std::vector<Event> &s, double ms, int in, double len)
{
    s.push_back(dn(ms, in));
    s.push_back(up(ms + len, in));
}

static const int kRates[3] = {60, 30, 20};
static fl::Settings FL(bool on = true)
{
    fl::Settings s;
    s.freeLook = on;
    return s;
}
static float f(uint32_t a) { return rd<float>(a); }
static bool near_(float a, float b, float e = 1e-4f) { return std::fabs(a - b) <= e; }
static bool always(int, TimeUs) { return true; }

// ---- 1. the layout ----
static void testLayout()
{
    const Layout &l = Layout::defaults();
    bool seen[static_cast<int>(Action::Count)]{};
    for (int c = 0; c < 2; ++c)
        for (int i = 0; i < kInputCount; ++i)
            seen[static_cast<int>(l.action[c][i])] = true;
    for (int a = 1; a < static_cast<int>(Action::Count); ++a)
        check(seen[a], "layout: action " + std::to_string(a) + " has an input");
    for (int c = 0; c < 2; ++c)
        for (int fkey : {0x3B, 0x43, 0x58})
            check(l.action[c][fkey] == Action::None, "layout: F1, F9, F12 stay free");

    struct Row
    {
        int in;
        int walk, menu;
    };
    const Row rows[] = {{W, UP, UP}, {S, DOWN, DOWN}, {A, L1, LEFT}, {D, R1, RIGHT}, {ALEFT, LEFT, LEFT},
                        {ARIGHT, RIGHT, RIGHT}, {AUP, L2, UP}, {ADOWN, R2, DOWN}, {kMouseLeft, TRI, CRO},
                        {kMouseRight, SQU, CIR}, {kMouseMiddle, L2 | R2, 0}, {E, CRO, CRO}, {SPACE, CRO, CRO},
                        {Q, SEL, SEL}, {ESC, START, CIR}, {TAB, START, START}, {ENTER, 0, CRO}, {BKSP, 0, CIR},
                        {F, 0, TRI}, {R, 0, SQU}, {SHIFT, 0, 0}, {K1, 0, 0}, {kMouseX1, 0, 0}, {0x39 | kExt, 0, 0}};
    for (const Row &r : rows)
        for (int c = 0; c < 2; ++c)
        {
            Mapper m;
            m.read(0, static_cast<Context>(c), Masks{});
            Event e;
            e.t = 1000;
            e.a = r.in;
            m.push(e);
            const int got = m.read(2000, static_cast<Context>(c), Masks{});
            check(got == (c ? r.walk : r.menu), "layout: input " + std::to_string(r.in) + " context " + std::to_string(c));
        }
    // the game's own masks: the keys keep their meaning in every Controller Configuration
    for (int type = 0; type < 4; ++type)
    {
        resetMemory();
        setMasks(type);
        const int keys[8] = {W, S, ALEFT, ARIGHT, A, AUP, D, ADOWN};
        for (int i = 0; i < 8; ++i)
        {
            Sim sim(60, FL(), {dn(50, keys[i])});
            sim.run(0.2);
            check(sim.log.back().word == rd<uint32_t>(MASKS + 4 * i),
                  "layout: mask " + std::to_string(i) + " type " + std::to_string(type));
        }
    }
}

// ---- 2. presses, holds, wheel, contexts ----
static void testButtons(int hz)
{
    const std::string at = " at " + std::to_string(hz);
    resetMemory();
    // every click counts once, however short and wherever it falls between two steps
    for (double off = 0; off < 50; off += 3.1)
    {
        std::vector<Event> s;
        for (int i = 0; i < 8; ++i)
            click(s, 100 + off + i * 130, kMouseLeft, 4);
        Sim sim(hz, FL(), s);
        sim.run(1.5);
        check(sim.walkPresses(TRI) == 8, "short clicks: 8 attacks" + at + ", got " + std::to_string(sim.walkPresses(TRI)));
        check(sim.held(TRI) == 8, "short clicks last one step" + at);
    }
    // pressed, released and pressed again within one step: two presses in the end
    for (double off = 0; off < 50; off += 1.7)
    {
        Sim sim(hz, FL(), {dn(200 + off, kMouseLeft), up(262 + off, kMouseLeft), dn(264 + off, kMouseLeft), up(330 + off, kMouseLeft)});
        sim.run(0.8);
        check(sim.walkPresses(TRI) == 2, "a quick second click is a second attack" + at + " off " + std::to_string(off));
    }
    { // held keys: as long as the hand holds them; the keyboard's repeat changes nothing
        Sim sim(hz, FL(), {dn(100, W), dn(350, W), dn(383, W), up(600, W)});
        sim.run(1.0);
        check(sim.presses(UP) == 1, "W held: one press" + at);
        check(std::abs(sim.held(UP) - hz / 2) <= 1, "W held half a second" + at);
    }
    { // the wheel in a menu: one press per notch, none lost, a released step between two
        Sim sim(hz, FL(), {wh(100, -3), wh(110, -1), wh(160, -2)});
        sim.inMenu = always;
        sim.run(2.0);
        check(sim.presses(DOWN) == 6 && sim.held(DOWN) == 6, "6 notches down = 6 presses" + at + ", got " + std::to_string(sim.presses(DOWN)));
        Sim back(hz, FL(), {wh(101, -5), wh(102, 5)});
        back.inMenu = always;
        back.run(1.0);
        check(back.held(DOWN) == 0 && back.held(UP) == 0, "scrolling back within a step" + at);
        Sim spin(hz, FL(), {wh(100, -500)});
        spin.inMenu = always;
        spin.run(3.0);
        check(spin.presses(DOWN) == 16, "a free-spinning wheel is cut at 16" + at);
    }
    { // a press older than 250 ms that is over is gone; one still held counts
        setRings(0x1F, 0);
        wr<float>(YAW, 0);
        Sim sim(hz, FL(), {dn(101, E), up(150, E), dn(110, W), wh(120, -2), mv(130, 900, 0)});
        sim.run(0.1);
        sim.t0 += 600000; // a loading pause
        sim.run(0.5);
        check(sim.held(CRO) == 0, "an old press is dropped" + at);
        check(sim.held(UP) > 0, "a key still held counts" + at);
        check(M[SLOT] == 0, "old notches are dropped" + at);
        check(f(YAW) == 0, "old movement is dropped" + at);
    }
    { // the click that ends a conversation does not swing the sword; W held through it goes on walking
        Sim sim(hz, FL(), {dn(50, W), dn(420, kMouseLeft), up(700, kMouseLeft), dn(800, kMouseLeft), up(850, kMouseLeft)});
        sim.before = [](int, TimeUs t) { wr<uint8_t>(LOCK, t >= T0 + 200000 && t < T0 + 520000 ? 1 : 0); };
        sim.run(1.2);
        wr<uint8_t>(LOCK, 0);
        int cross = 0, upLocked = 0, upAfter = 0, triEarly = 0;
        for (size_t i = 0; i < sim.log.size(); ++i)
        {
            const TimeUs t = static_cast<TimeUs>(i) * 1000000 / hz;
            const uint16_t w = sim.log[i].word;
            cross += (w & CRO) != 0;
            if (t >= 200000 && t < 520000)
                upLocked += (w & UP) != 0;
            if (t >= 520000)
                upAfter += (w & UP) == 0;
            if (t < 790000)
                triEarly += (w & TRI) != 0;
        }
        check(cross > 0, "left click answers the conversation" + at);
        check(upLocked == 0, "W counts as released in the conversation" + at);
        check(upAfter == 0, "W goes on after it" + at);
        check(triEarly == 0, "the click does not become an attack" + at);
        check(sim.walkPresses(TRI) == 1, "the next click does" + at);
    }
    { // Esc opens the menu once and, held on, does not close it again; a new press does
        Sim sim(hz, FL(), {dn(100, ESC), up(700, ESC), dn(900, ESC), up(950, ESC)});
        sim.inMenu = [](int, TimeUs t) { return t >= T0 + 250000 && t < T0 + 1000000; };
        sim.run(1.3);
        check(sim.presses(START) == 1, "Esc: START once" + at);
        check(sim.presses(CIR) == 1, "Esc: back once" + at);
    }
    { // focus lost: everything released at once, until pressed again
        Sim sim(hz, FL(), {dn(101, W), dn(110, kMouseRight), ev(399, Event::Kind::ReleaseAll), up(500, W), dn(701, W), up(800, W)});
        sim.run(1.2);
        int bad = 0;
        for (size_t i = 0; i < sim.log.size(); ++i)
        {
            const TimeUs t = static_cast<TimeUs>(i) * 1000000 / hz;
            if (t >= 400000 && t < 700000)
                bad += sim.log[i].word != 0;
        }
        check(bad == 0, "focus lost: no button" + at);
        check(sim.presses(UP) == 2, "pressed again after it" + at);
    }
    { // middle click: both look buttons for one step, however long it is held
        Sim sim(hz, FL(), {dn(100, kMouseMiddle), up(600, kMouseMiddle)});
        sim.run(1.0);
        check(sim.held(L2) == 1 && sim.held(R2) == 1, "middle click: one step of look up + down" + at);
    }
}

// ---- 3. interact and slow walking ----
static void testCross(int hz)
{
    const std::string at = " at " + std::to_string(hz);
    resetMemory();
    {
        Sim sim(hz, FL(), {dn(100, SHIFT), up(600, SHIFT)});
        sim.run(1.0);
        check(std::abs(sim.walkHeld(CRO) - hz / 2) <= 1, "Shift: slow walking while held" + at);
        check(sim.actPresses(CRO) == 0, "Shift never interacts" + at);
        check(sim.held(CRO) == 0, "Shift is no Cross for anybody else" + at);
    }
    for (int key : {E, SPACE})
    {
        Sim sim(hz, FL(), {dn(100, key), up(600, key), dn(700, key), up(704, key)});
        sim.run(1.0);
        check(sim.walkHeld(CRO) == 0, "E does not slow the walk" + at);
        check(sim.actPresses(CRO) == 2, "E interacts once per press" + at + ", got " + std::to_string(sim.actPresses(CRO)));
    }
    { // both at once
        Sim sim(hz, FL(), {dn(100, SHIFT), dn(300, E), up(350, E), dn(500, E), up(550, E), up(900, SHIFT)});
        sim.run(1.0);
        check(sim.actPresses(CRO) == 2, "E with Shift held: both presses seen" + at);
        check(std::abs(sim.walkHeld(CRO) - hz * 8 / 10) <= 1, "and the walk stays slow" + at);
    }
    { // Cross on a pad still does both, and once
        Sim sim(hz, FL(), {});
        sim.pad = [](int, TimeUs t) { return static_cast<uint16_t>(t >= T0 + 200000 && t < T0 + 500000 ? CRO : 0); };
        sim.run(1.0);
        check(sim.actPresses(CRO) == 1, "the pad's Cross acts once" + at);
        check(std::abs(sim.walkHeld(CRO) - hz * 3 / 10) <= 1, "the pad's Cross slows the walk" + at);
    }
    { // the first hook did not run in this step (D_001FF890 + 0x26D set): the second changes nothing
        Sim sim(hz, FL(), {dn(100, E)});
        sim.run(0.5);
        fl::padRead(0);
        wr<uint32_t>(BTN, 0x1234C000u);
        fl::actHook(M.data(), nullptr, nullptr);
        check(rd<uint32_t>(BTN) == 0x1234C000u, "second hook alone changes nothing" + at);
    }
    { // other buttons pass through both hooks
        Sim sim(hz, FL(), {dn(50, W), dn(60, E), dn(70, SHIFT)});
        sim.pad = [](int, TimeUs) { return static_cast<uint16_t>(TRI | R2); };
        sim.run(0.4);
        check(sim.log.back().walkBtn == (UP | TRI | R2 | CRO) && sim.log.back().actBtn == (UP | TRI | R2 | CRO), "other bits stay" + at);
    }
}

// ---- 4. free-look ----
static std::vector<Event> hand(int total, int totalY, int ms) // a movement in 1 ms pieces, like a 1000 Hz mouse
{
    std::vector<Event> s;
    int x = 0, y = 0;
    for (int i = 1; i <= ms; ++i)
    {
        const int nx = static_cast<int>(static_cast<long long>(total) * i / ms);
        const int ny = static_cast<int>(static_cast<long long>(totalY) * i / ms);
        s.push_back(mv(100 + i * 0.977, nx - x, ny - y));
        x = nx;
        y = ny;
    }
    return s;
}
static void fresh()
{
    resetMemory();
    wr<float>(YAW, 0.1f);
    wr<float>(PITCH, 0.2f);
}
static void testLook(int hz)
{
    const std::string at = " at " + std::to_string(hz);
    const float rad = 0.04f * 3.14159265f / 180.0f;
    {
        fresh();
        Sim sim(hz, FL(), hand(1000, -300, 400));
        sim.run(1.0);
        check(near_(f(YAW), 0.1f + 1000 * rad), "right turns right, the same angle" + at + " " + std::to_string(f(YAW)));
        check(near_(f(PITCH), 0.2f + 300 * rad), "up looks up, the same angle" + at);
    }
    {
        fresh();
        Sim sim(hz, FL(false), hand(1000, -300, 400));
        sim.run(1.0);
        check(f(YAW) == 0.1f && f(PITCH) == 0.2f, "free-look off: the angles stay" + at);
        check(!g_capture, "free-look off: pointer free" + at);
    }
    {
        fresh();
        fl::Settings s = FL();
        s.sensitivity = 2.0f;
        s.vertical = 0.5f;
        s.invertY = true;
        Sim sim(hz, s, hand(500, -300, 200));
        sim.run(1.0);
        check(near_(f(YAW), 0.1f + 1000 * rad) && near_(f(PITCH), 0.2f - 300 * rad), "sensitivity, vertical, invert Y" + at);
    }
    {
        fresh();
        wr<int16_t>(SLOWED, 5);
        Sim sim(hz, FL(), hand(1000, -300, 400));
        sim.run(1.0);
        check(near_(f(YAW), 0.1f + 500 * rad) && near_(f(PITCH), 0.2f + 150 * rad), "the slowing effect halves it" + at);
    }
    // the wrap: 36000 counts = four full turns, either way, ends where it began and never leaves +-pi
    for (int dir : {-1, 1})
    {
        fresh();
        float worst = 0;
        g_inWalk = [&] { worst = std::max(worst, std::fabs(f(YAW))); };
        Sim sim(hz, FL(), hand(dir * 36000, 0, 900));
        sim.run(1.5);
        g_inWalk = nullptr;
        check(near_(f(YAW), 0.1f, 2e-3f), "four turns end where they began" + at + " " + std::to_string(f(YAW)));
        check(worst <= 3.1415927f, "yaw stays within pi" + at);
        fresh();
        Sim jump(hz, FL(), {mv(100, dir * 67500, 0)}); // 7.5 turns in one event
        jump.run(0.5);
        float want = 0.1f + dir * 3.14159265f;
        if (want > 3.1415927f)
            want -= 6.2831853f;
        check(near_(f(YAW), want, 2e-3f) && std::fabs(f(YAW)) <= 3.1415927f, "many turns in one step" + at + " " + std::to_string(f(YAW)));
    }
    { // the pitch limit: 57 degrees, and back down at once from there
        fresh();
        Sim sim(hz, FL(), {mv(100, 0, -5000), mv(300, 0, 100)});
        sim.run(0.25);
        check(f(PITCH) == 1.0f, "up to the limit" + at);
        sim.run(0.25);
        check(near_(f(PITCH), 1.0f - 100 * rad), "and back" + at);
        fresh();
        Sim low(hz, FL(), {mv(100, 0, 5000)});
        low.run(0.25);
        check(f(PITCH) == -1.0f, "down to the limit" + at);
    }

    // every guard: the movement is thrown away, not saved up, and works again afterwards
    struct Guard
    {
        const char *name;
        std::function<void(bool)> set;
    };
    const Guard guards[] = {
        {"player locked", [](bool on) { wr<uint8_t>(LOCK, on); }},
        {"input pause", [](bool on) { wr<uint32_t>(PAUSE, on ? 40 : 0); }},
        {"dead", [](bool on) { wr<uint16_t>(DEAD, on); }},
        {"script steers", [](bool on) { wr<uint8_t>(STEER, on); }},
        {"menu opening", [](bool on) { wr<uint8_t>(MENU_OPEN, on); }},
    };
    for (const Guard &gd : guards)
    {
        fresh();
        gd.set(true);
        Sim sim(hz, FL(), {mv(100, 500, 100), mv(390, 500, 100), mv(801, 10, 0)});
        sim.run(0.5);
        check(f(YAW) == 0.1f && f(PITCH) == 0.2f, std::string("guard ") + gd.name + at);
        gd.set(false);
        sim.run(0.2);
        check(f(YAW) == 0.1f && f(PITCH) == 0.2f, std::string("not saved up: ") + gd.name + at);
        sim.run(0.4);
        check(near_(f(YAW), 0.1f + 10 * rad), std::string("works again: ") + gd.name + at);
    }
    // the same guards one by one, straight at the function (the context above hides "locked")
    for (const Guard &gd : guards)
    {
        fresh();
        gd.set(true);
        fl::turnView(M.data(), 100, 100, FL());
        check(f(YAW) == 0.1f && f(PITCH) == 0.2f, std::string("turnView guard ") + gd.name);
    }
    fresh();
    wr<uint32_t>(PAUSE, 1); // the game counts 1 down to 0 before it looks
    fl::turnView(M.data(), 10, 0, FL());
    check(near_(f(YAW), 0.1f + 10 * rad), "a pause of 1 is over");
    {
        fresh();
        wr<uint8_t>(LVL_UP, 3);
        wr<uint8_t>(LVL_DN, 3);
        Sim sim(hz, FL(), {mv(100, 100, 100)});
        sim.run(0.3);
        check(f(PITCH) == 0.2f && near_(f(YAW), 0.1f + 100 * rad), "levelling: only the pitch waits" + at);
        fresh();
        wr<uint8_t>(LVL_UP, 3);
        Sim one(hz, FL(), {mv(100, 0, 100)});
        one.run(0.3);
        check(near_(f(PITCH), 0.2f - 100 * rad), "one look button is not levelling" + at);
    }
    { // after a menu the movement made in it is gone; the pointer is ours only while walking
        fresh();
        Sim sim(hz, FL(), {mv(395, 700, 0), mv(601, 10, 0)});
        sim.inMenu = [](int, TimeUs t) { return t >= T0 + 200000 && t < T0 + 400000; };
        sim.run(0.15);
        check(g_capture, "pointer held while walking" + at);
        sim.run(0.15);
        sim.one();
        check(!g_capture, "pointer free in a menu" + at);
        sim.run(0.6);
        check(g_capture, "held again after it" + at);
        check(near_(f(YAW), 0.1f + 10 * rad), "movement from the menu is dropped" + at);
    }
}

// ---- 4b. the look limit (ER-435) ----
static void testLimit(int hz)
{
    const std::string at = " at " + std::to_string(hz);
    const float rad = 0.04f * 3.14159265f / 180.0f;
    const float limit = 75.0f * 3.14159265f / 180.0f;
    float v = 0;
    check(fl::lookLimitFromText("57", v) && v == 1.0f, "57 is the game's own 1.0, to the bit");
    check(fl::lookLimitFromText("57.1", v) && v == 1.0f, "never below the game's own");
    check(fl::lookLimitFromText("75", v) && near_(v, limit, 1e-6f), "75 degrees, the top");
    check(fl::lookLimitFromText("70", v) && near_(v, 70 * 3.14159265f / 180.0f, 1e-6f), "70 degrees");
    for (const char *bad : {"", "56", "75.5", "76", "85", "90", "-75", "abc", "75x", "nan", "1.0"})
    {
        v = -1;
        check(!fl::lookLimitFromText(bad, v) && v == -1, std::string("refused: ") + bad);
    }
    check(fl::Settings{}.lookLimit == 1.0f, "nothing set: 1.0");
    check(fl::g_lookLimitBits == 0x3F800000u, "nothing set: the generated code loads 1.0");
    fl::Settings s = FL();
    fl::lookLimitFromText("75", s.lookLimit);
    for (int dir : {-1, 1})
    {
        fresh();
        Sim sim(hz, s, {mv(100, 0, dir * 9000), mv(300, 0, dir * -100)});
        sim.run(0.25);
        check(f(PITCH) == -dir * s.lookLimit, "up and down to 75" + at);
        sim.run(0.25);
        check(near_(f(PITCH), -dir * (limit - 100 * rad)), "and back from there" + at);
    }
}

// ---- 5. rings ----
struct RingState
{
    int slot, charge, win, shown;
    bool operator==(const RingState &) const = default;
};
static RingState ringState()
{
    return {M[SLOT], rd<int16_t>(CHARGE), rd<int32_t>(WIN), rd<int32_t>(SHOWN)};
}
// the decomp's func_00119FE0 (the Circle part) and func_0017A298, written out again for the model
static void gameCircle(RingState &r, int filled)
{
    if (filled == 0)
        return;
    int i;
    for (i = 0; i < 5; ++i)
    {
        r.slot = (r.slot + 1) % 5;
        if (filled >> r.slot & 1)
            break;
    }
    if (i == 5)
        return;
    r.win = r.win != 0 ? 0xA4 : 0xB4;
    if (r.shown != r.slot)
        r.charge = 0;
    r.shown = r.slot;
}
static void testRings(int hz)
{
    const std::string at = " at " + std::to_string(hz);
    for (int filled = 0; filled < 32; ++filled)
        for (int slot = 0; slot < 5; ++slot)
        {
            const std::string w = " filled " + std::to_string(filled) + " slot " + std::to_string(slot) + at;
            for (int key = 0; key < 2; ++key)
            { // next = exactly what Circle does
                resetMemory();
                setRings(filled, slot);
                RingState want = ringState();
                gameCircle(want, filled);
                Sim sim(hz, FL(), key ? std::vector<Event>{dn(100, R), up(150, R)} : std::vector<Event>{wh(100, -1)});
                sim.run(0.3);
                check(ringState() == want, "next ring" + w);
                check(sim.held(CIR) == 0, "no Circle needed" + w);
            }
            { // several notches at once = Circle several times
                resetMemory();
                setRings(filled, slot);
                RingState want = ringState();
                for (int i = 0; i < 3; ++i)
                    gameCircle(want, filled);
                Sim sim(hz, FL(), {wh(100, -3)});
                sim.run(0.3);
                check(ringState() == want, "three notches" + w);
            }
            { // previous: the next step leads back, so it walks the same circle the other way
                resetMemory();
                setRings(filled, slot);
                Sim sim(hz, FL(), {wh(100, 1)});
                sim.run(0.3);
                const int s = M[SLOT];
                check(filled == 0 ? s == slot : (filled >> s & 1) != 0, "previous lands on a ring" + w);
                if (filled >> slot & 1)
                {
                    RingState r{s, 0, 0, s};
                    gameCircle(r, filled);
                    check(r.slot == slot, "previous is next backwards" + w);
                }
                check(rd<int16_t>(CHARGE) == (s != slot ? 0 : 100), "a change costs the charge" + w);
            }
            for (int key = 0; key < 5; ++key)
            { // 1 to 5, free-look off
                resetMemory();
                setRings(filled, slot);
                RingState want = ringState();
                if (key != slot && (filled >> key & 1))
                    want = {key, 0, 0xB4, key};
                Sim sim(hz, FL(false), {dn(100, K1 + key), up(130, K1 + key)});
                sim.run(0.3);
                check(ringState() == want, "key " + std::to_string(key + 1) + w);
            }
        }
    // guards, and nothing saved up
    for (uint32_t a : {LOCK, MENU_OPEN, DEAD})
    {
        resetMemory();
        wr<uint8_t>(a, 1);
        Sim sim(hz, FL(), {dn(100, K1 + 2), wh(150, -1)});
        sim.run(0.3);
        check(M[SLOT] == 0 && rd<int16_t>(CHARGE) == 100, "ring guard" + at);
        fl::ringCommand(M.data(), 2);
        check(M[SLOT] == 0, "ringCommand guard" + at);
        wr<uint8_t>(a, 0);
        sim.run(0.3);
        check(M[SLOT] == 0, "ring command not saved up" + at);
    }
    { // the pad's Circle stays the game's own
        resetMemory();
        Sim sim(hz, FL(), {});
        sim.pad = [](int, TimeUs t) { return static_cast<uint16_t>(t > T0 + 100000 ? CIR : 0); };
        sim.run(0.3);
        check(sim.walkPresses(CIR) == 1 && M[SLOT] == 0, "the pad's Circle reaches the game" + at);
    }
    { // 2 then right click in one step: the charge is gone before the game looks, as with Circle + Square
        resetMemory();
        int chargeSeen = -1;
        bool cast = false;
        g_inWalk = [&]
        {
            if ((rd<uint32_t>(BTN) & SQU) && !cast)
            {
                cast = true;
                chargeSeen = rd<int16_t>(CHARGE);
            }
        };
        Sim sim(hz, FL(), {dn(101, K1 + 1), dn(101.1, kMouseRight), up(105, K1 + 1), up(105.1, kMouseRight)});
        sim.run(0.3);
        g_inWalk = nullptr;
        check(cast && chargeSeen == 0, "ring change and magic in one step" + at);
    }
}

// ---- 6. counts ----
static void testPlumbing()
{
    resetMemory();
    Sim sim(60, FL(), {});
    g_walkOrig = g_actOrig = 0;
    sim.run(2.0);
    check(g_walkOrig == 120 && g_actOrig == 120, "each original runs once per step");
    check(fl::walkHookCalls() == 120 && fl::padReads() == 120, "hook calls = pad reads");
    // with no input the hooks leave the whole image as it is
    resetMemory();
    wr<float>(YAW, 1.25f);
    wr<float>(PITCH, -0.5f);
    setRings(0x15, 2);
    Sim idle(60, FL(), {});
    std::vector<uint8_t> before = M;
    idle.run(1.0);
    std::memcpy(&before[INV], &M[INV], 4); // the model's own write
    check(M == before, "no input: memory unchanged");
}

// ---- 7. the record: written by a run, replayed, the same results ----
static int replay(const char *path, bool quiet)
{
    std::FILE *fp = std::fopen(path, "r");
    if (!fp)
    {
        std::printf("cannot open %s\n", path);
        return -1;
    }
    char line[1024];
    fl::Settings s;
    int version = 0, freeLook = 0, inv = 0;
    if (!std::fgets(line, sizeof line, fp) ||
        std::sscanf(line, "er429 %d freelook %d deg %f sens %f vert %f invert %d limit %f", &version, &freeLook,
                    &s.degreesPerCount, &s.sensitivity, &s.vertical, &inv, &s.lookLimit) < 6 || version != 1)
    {
        std::printf("not a record file\n");
        std::fclose(fp);
        return -1;
    }
    s.freeLook = freeLook != 0;
    s.invertY = inv != 0;
    Mapper m;
    long events = 0, reads = 0, walking = 0, steps = 0, acts = 0, bad = 0, n = 1, moves = 0, rings = 0;
    while (std::fgets(line, sizeof line, fp))
    {
        ++n;
        if (!std::strchr(line, '\n'))
            break; // cut off at the end of the run
        bool ok = true;
        if (line[0] == 'E')
        {
            long long t;
            char k;
            int a, b;
            ok = std::sscanf(line, "E %lld %c %d %d", &t, &k, &a, &b) == 4;
            if (ok)
            {
                Event e;
                e.t = t;
                e.a = a;
                e.b = b;
                e.kind = k == 'D' ? Event::Kind::Down : k == 'U' ? Event::Kind::Up : k == 'W' ? Event::Kind::Wheel
                         : k == 'M' ? Event::Kind::Move : Event::Kind::ReleaseAll;
                m.push(e);
                ++events;
                moves += k == 'M';
            }
        }
        else if (line[0] == 'R')
        {
            unsigned long long r;
            long long t;
            int c;
            unsigned v[8], pad, bits;
            ok = std::sscanf(line, "R %llu %lld %d %x %x %x %x %x %x %x %x %x > %x", &r, &t, &c, v, v + 1, v + 2, v + 3,
                             v + 4, v + 5, v + 6, v + 7, &pad, &bits) == 13;
            if (ok)
            {
                Masks k;
                uint16_t *to[8] = {&k.forward, &k.back, &k.turnLeft, &k.turnRight, &k.stepLeft, &k.lookUp, &k.stepRight, &k.lookDown};
                for (int i = 0; i < 8; ++i)
                    *to[i] = static_cast<uint16_t>(v[i]);
                ok = m.read(t, static_cast<Context>(c), k) == bits;
                ++reads;
                walking += c;
            }
        }
        else if (line[0] == 'H')
        {
            unsigned long long r;
            long long t;
            int c, pc, used = 0;
            unsigned q[9], i[7], o[7];
            ok = std::sscanf(line, "H %llu %lld %d %d%n", &r, &t, &c, &pc, &used) == 4;
            const char *p = line + used;
            char *e = nullptr;
            for (unsigned &x : q)
                x = static_cast<unsigned>(std::strtoul(p, &e, 16)), p = e;
            for (unsigned &x : i)
                x = static_cast<unsigned>(std::strtoul(p, &e, 16)), p = e;
            ok = ok && std::strncmp(p, " >", 2) == 0;
            p += 2;
            for (unsigned &x : o)
                x = static_cast<unsigned>(std::strtoul(p, &e, 16)), p = e;
            ok = ok && *p == '\n';
            if (ok)
            {
                resetMemory();
                setRings(static_cast<int>(q[8]), static_cast<int>(i[0]));
                wr<uint8_t>(LOCK, static_cast<uint8_t>(q[0]));
                wr<uint32_t>(PAUSE, q[1]);
                wr<uint16_t>(DEAD, static_cast<uint16_t>(q[2]));
                wr<uint8_t>(STEER, static_cast<uint8_t>(q[3]));
                wr<uint8_t>(MENU_OPEN, static_cast<uint8_t>(q[4]));
                wr<uint16_t>(SLOWED, static_cast<uint16_t>(q[5]));
                wr<uint8_t>(LVL_UP, static_cast<uint8_t>(q[6]));
                wr<uint8_t>(LVL_DN, static_cast<uint8_t>(q[7]));
                wr<uint16_t>(CHARGE, static_cast<uint16_t>(i[1]));
                wr<uint32_t>(WIN, i[2]);
                wr<uint32_t>(SHOWN, i[3]);
                wr<uint32_t>(BTN, i[4]);
                wr<uint32_t>(YAW, i[5]);
                wr<uint32_t>(PITCH, i[6]);
                int dx, dy;
                m.takeLook(t, dx, dy);
                const std::vector<int8_t> cmds = m.takeRing();
                if (c == 1)
                {
                    for (int8_t x : cmds)
                        fl::ringCommand(M.data(), x);
                    rings += static_cast<long>(cmds.size());
                    if (s.freeLook)
                        fl::turnView(M.data(), dx, dy, s);
                    fl::setCross(M.data(), pc != 0 || m.slowWalk());
                }
                const unsigned got[7] = {M[SLOT], rd<uint16_t>(CHARGE), rd<uint32_t>(WIN), rd<uint32_t>(SHOWN),
                                         rd<uint32_t>(BTN), rd<uint32_t>(YAW), rd<uint32_t>(PITCH)};
                for (int z = 0; z < 7; ++z)
                    ok = ok && got[z] == o[z];
                ++steps;
            }
        }
        else if (line[0] == 'A')
            ++acts;
        if (!ok && ++bad <= 10)
            std::printf("line %ld differs: %s", n, line);
    }
    std::fclose(fp);
    if (!quiet || bad)
        std::printf("replay %s: %ld events (%ld moves), %ld pad reads (%ld walking), %ld walking steps, %ld second hooks, "
                    "%ld ring commands, %ld lines different\n", path, events, moves, reads, walking, steps, acts, rings, bad);
    return bad == 0 && reads > 0 ? 0 : 1;
}

static void testRecord(int hz, const char *path)
{
    resetMemory();
    setRings(0x1B, 1);
    std::vector<Event> s;
    unsigned seed = 429;
    auto rnd = [&](int n)
    {
        seed = seed * 1103515245u + 12345u;
        return static_cast<int>((seed >> 16) % static_cast<unsigned>(n));
    };
    const int keys[19] = {W, S, A, D, E, SPACE, SHIFT, R, Q, ESC, TAB, K1, K1 + 2, K1 + 4, kMouseLeft, kMouseRight, kMouseMiddle, AUP, ALEFT};
    for (double t = 20; t < 20000; t += 3 + rnd(40))
    {
        const int k = rnd(10);
        if (k < 5)
            s.push_back(mv(t, rnd(400) - 200, rnd(200) - 100));
        else if (k < 8)
            click(s, t, keys[rnd(19)], 1 + rnd(300));
        else if (k < 9)
            s.push_back(wh(t, rnd(2) ? rnd(3) + 1 : -2));
        else if (rnd(10) == 0)
            s.push_back(ev(t, Event::Kind::ReleaseAll));
    }
    Sim sim(hz, FL(), s);
    check(fl::record(path), "record file opens");
    sim.inMenu = [](int, TimeUs t) { return ((t - T0) / 1000000) % 4 == 3; };
    sim.before = [](int step, TimeUs)
    {
        wr<uint8_t>(LOCK, (step / 37) % 5 == 4);
        wr<uint16_t>(SLOWED, (step / 90) % 3 == 2);
        wr<uint32_t>(PAUSE, step % 101 == 0);
    };
    sim.run(20.0);
    fl::configure(FL(), {}); // closes the file
    check(replay(path, false) == 0, "the record replays the same at " + std::to_string(hz));
}

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "--tmp") != 0)
        return replay(argv[1], false);
    const std::string tmp = argc > 2 ? argv[2] : ".";
    testLayout();
    for (int hz : kRates)
    {
        testButtons(hz);
        testCross(hz);
        testLook(hz);
        testLimit(hz);
        testRings(hz);
        testRecord(hz, (tmp + "/er429_record_" + std::to_string(hz) + ".txt").c_str());
    }
    testPlumbing();
    std::printf("er429 tests: %d checks, %d failed\n", g_checks, g_fails);
    return g_fails != 0;
}
