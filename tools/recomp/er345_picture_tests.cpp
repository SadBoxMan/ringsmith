// ER-428: tests of the picture options (er345_picture) with the build tree's own source. No game, no game data.
//   (nothing)  the numbers: places and the vsync guard. No window, no graphics card.
//   --gpu      draws a made-up picture into a texture behind a hidden window and compares every pixel with the presenter's
//              lines of always and with the same filter computed here. Uses the graphics card for some seconds.
//   --cost     the graphics card's time for one picture, per choice and size.
//   --vsync [x width height y]  a window that can be seen, without the focus, for about 20 s: the delay vsync adds.
//   --draw off|plain|wait <seconds>  only draws, 1920 x 1080: the window's load beside another measurement.
// Build and run: build_er345_picture_tests.bat.
#include "er345_picture.h"
#include "er345_picture_place.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace er345_picture;

static int g_checks = 0, g_failed = 0;
static void check(bool ok, const std::string &what)
{
    ++g_checks;
    if (!ok && ++g_failed <= 30)
        std::printf("FAILED: %s\n", what.c_str());
}

static std::string text(const Place &p)
{
    char b[96];
    std::snprintf(b, sizeof(b), "%g,%g %gx%g", p.x, p.y, p.w, p.h);
    return b;
}
static void same(const Place &p, const char *want)
{
    check(text(p) == want, "place: got " + text(p) + ", wanted " + want);
}

static void placeTests()
{
    same(place(Shape::Square, 640, 448, 640, 448), "0,0 640x448");
    same(place(Shape::Tv, 640, 448, 640, 448), "21,0 597x448");
    same(place(Shape::Tv, 640, 448, 1280, 960), "0,0 1280x960");
    same(place(Shape::Square, 640, 448, 1280, 960), "0,32 1280x896");
    same(place(Shape::Tv, 640, 448, 1920, 1080), "240,0 1440x1080");
    same(place(Shape::Square, 640, 448, 1920, 1080), "188,0 1543x1080");
    same(place(Shape::Stretch, 640, 448, 1920, 1080), "0,0 1920x1080");
    same(place(Shape::Tv, 640, 448, 1080, 1920), "0,555 1080x810");
    same(place(Shape::Tv, 640, 224, 1920, 1080), "240,0 1440x1080"); // the shape is the TV's, not the picture's
    same(place(Shape::Tv, 1280, 896, 1920, 1080), "240,0 1440x1080"); // ER-218: a larger picture changes no place
    same(place(Shape::Square, 1280, 896, 1920, 1080), "188,0 1543x1080");
    same(place(Shape::Wide, 640, 448, 1920, 1080), "0,0 1920x1080"); // ER-445: the 16:9 view
    same(place(Shape::Wide, 640, 448, 1280, 960), "0,120 1280x720");
    same(place(Shape::Wide, 640, 448, 640, 448), "0,44 640x360");
    same(place(Shape::Wide, 640, 448, 2560, 1080), "320,0 1920x1080");
    for (const Shape s : {Shape::Square, Shape::Tv, Shape::Stretch, Shape::Wide})
        for (int w = 1; w <= 4000; w += 13)
            for (int h = 1; h <= 2400; h += 17)
            {
                const Place p = place(s, 640, 448, float(w), float(h));
                const bool inside = p.x >= 0 && p.y >= 0 && p.w >= 1 && p.h >= 1 && p.x + p.w <= w && p.y + p.h <= h;
                const bool whole = p.x == std::floor(p.x) && p.y == std::floor(p.y) && p.w == std::floor(p.w) && p.h == std::floor(p.h);
                const bool middle = std::abs((w - p.w) - 2 * p.x) <= 1 && std::abs((h - p.h) - 2 * p.y) <= 1;
                const double want = s == Shape::Tv ? 4.0 / 3 : s == Shape::Wide ? 16.0 / 9 : s == Shape::Square ? 640.0 / 448 : double(w) / h;
                const bool shape = std::abs(p.w - p.h * want) <= 0.51 * (1 + want) || p.w == 1 || p.h == 1;
                const bool full = p.w == w || p.h == h;
                ++g_checks;
                if (!inside || !whole || !middle || !shape || !full)
                    check(false, "a window of " + std::to_string(w) + "x" + std::to_string(h) + ": " + text(p));
            }
}

// A loop that draws every `step` seconds while vsync waits for it, or every 1/60 s while the timer does.
static void guardTests()
{
    for (const int hz : {50, 60, 75, 120, 144, 180, 240, 360})
    {
        VsyncGuard g;
        bool ever = false;
        for (int i = 0; i < hz * 30; ++i)
            ever = g.timerNeeded(double(i) / hz, hz, false) || ever;
        check(!ever, "a driver that waits at " + std::to_string(hz) + " Hz: never the timer");
    }
    {
        VsyncGuard g; // the driver lets a few pictures through at first
        bool ever = false;
        double t = 0;
        for (int i = 0; i < 2000; ++i, t += i < 4 ? 0.0002 : 1.0 / 60)
            ever = g.timerNeeded(t, 60, false) || ever;
        check(!ever, "four quick pictures at the start are no free run");
    }
    for (const int hz : {0, 60, 144, 180})
    {
        VsyncGuard g; // a driver that never waits: 3000 pictures a second while the timer is off
        double t = 0, firstAt = -1;
        int draws = 0;
        while (t < 60)
        {
            const bool timer = g.timerNeeded(t, hz, false);
            if (timer && firstAt < 0)
                firstAt = t;
            t += timer ? 1.0 / 60 : 1.0 / 3000;
            ++draws;
        }
        check(firstAt >= 0 && firstAt < 0.3, "a free run is stopped within 0.3 s");
        check(draws < 60 * 60 + 6 * 800, "and looked for again only every 10 s: " + std::to_string(draws));
    }
    VsyncGuard g;
    check(g.timerNeeded(1.0, 144, true) && g.timerNeeded(1.1, 144, true), "minimised: the timer");
    check(!g.timerNeeded(1.2, 144, false), "seen again: vsync at once");
    check(!g.timerNeeded(1.5, 0, false), "a monitor without a known rate: vsync");
}

// ---------------------------------------------------------------- with the graphics card

static constexpr int kTexW = 640, kTexH = 512, kW = 640, kH = 448;
static std::vector<uint8_t> g_src; // the whole texture, as UploadFrame fills it: 448 lines, then zeros

static const uint8_t *texel(int x, int y)
{
    return &g_src[static_cast<std::size_t>((std::clamp(y, 0, kH - 1) * kTexW + std::clamp(x, 0, kW - 1)) * 4)];
}

static void makePicture()
{
    g_src.assign(std::size_t(kTexW) * kTexH * 4, 0);
    uint32_t r = 12345;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x)
        {
            r = r * 1664525u + 1013904223u;
            uint8_t *p = &g_src[std::size_t(y * kTexW + x) * 4];
            p[0] = uint8_t(r >> 24);
            p[1] = uint8_t(x < 320 ? 255 : (x + y) & 255);
            p[2] = uint8_t((x ^ y) & 1 ? 255 : 0);
            p[3] = 255;
        }
}

static void setOptions(const char *shape, const char *filter)
{
    _putenv_s("PS2X_ASPECT", shape);
    _putenv_s("PS2X_FILTER", filter);
    er345_picture::open();
}

// ps2_runtime.cpp's lines of always
static void drawAsAlways(Texture2D tex, const Rectangle &srcRect)
{
    const float screenWidth = static_cast<float>(GetScreenWidth());
    const float screenHeight = static_cast<float>(GetScreenHeight());
    const float scale = std::min(screenWidth / srcRect.width, screenHeight / srcRect.height);
    const float dstWidth = srcRect.width * scale;
    const float dstHeight = srcRect.height * scale;
    const Rectangle dstRect{(screenWidth - dstWidth) * 0.5f, (screenHeight - dstHeight) * 0.5f, dstWidth, dstHeight};
    DrawTexturePro(tex, srcRect, dstRect, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
}

static std::vector<uint8_t> drawn(int w, int h, Texture2D tex, bool always, bool *took = nullptr)
{
    SetWindowSize(w, h);
    PollInputEvents();
    check(GetScreenWidth() == w && GetScreenHeight() == h, "the window has the size asked for");
    const RenderTexture2D target = LoadRenderTexture(w, h);
    const Rectangle src{0.0f, 0.0f, float(kW), float(kH)};
    BeginTextureMode(target);
    ClearBackground(BLACK);
    const bool mine = !always && er345_picture::draw(tex, src);
    if (took != nullptr)
        *took = mine;
    if (!mine)
        drawAsAlways(tex, src);
    EndTextureMode();
    Image im = LoadImageFromTexture(target.texture);
    ImageFlipVertical(&im);
    std::vector<uint8_t> out(static_cast<uint8_t *>(im.data), static_cast<uint8_t *>(im.data) + std::size_t(w) * h * 4);
    UnloadImage(im);
    UnloadRenderTexture(target);
    return out;
}

// What one axis of a filter takes at a pixel: two texels and the second one's part.
struct Mix { int a, b; double part; };
static Mix mixAt(Filter f, int pixel, double start, double size, int texels)
{
    const double ratio = texels / size, at = (pixel + 0.5 - start) * ratio;
    if (f == Filter::Sharp)
        return {int(std::floor(at - 0.002)), int(std::floor(at + 0.002)), 0.0}; // two where a pixel's middle is on a border
    double p = at;
    if (f == Filter::Crisp && ratio < 1.0)
    {
        const double border = std::floor(at + 0.5);
        p = border + std::clamp((at - border) / ratio, -0.5, 0.5);
    }
    p = std::clamp(p, 0.5, texels - 0.5) - 0.5;
    return {int(std::floor(p)), int(std::floor(p)) + 1, p - std::floor(p)};
}

static void gpuTests()
{
    const struct { int w, h; } sizes[] = {{640, 448}, {1280, 960}, {1280, 896}, {1440, 1080}, {1920, 1080}, {1324, 993}, {961, 701}, {401, 299}, {2560, 1440}};
    const Image im{g_src.data(), kTexW, kTexH, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    for (const auto &size : sizes)
    {
        const std::string in = " at " + std::to_string(size.w) + "x" + std::to_string(size.h);
        Texture2D tex = LoadTextureFromImage(im);
        const std::vector<uint8_t> always = drawn(size.w, size.h, tex, true);
        for (const auto &[shape, filter] : {std::pair{"", ""}, {"square", ""}, {"", "sharp"}, {"square", "sharp"}, {"big", "big"}})
        {
            bool took = true;
            setOptions(shape, filter);
            check(drawn(size.w, size.h, tex, false, &took) == always && !took, "nothing set, or the same as that: the picture of always" + in);
        }
        for (const auto &[shapeName, shape] : {std::pair{"4:3", Shape::Tv}, {"square", Shape::Square}, {"stretch", Shape::Stretch}})
            for (const auto &[filterName, filter] : {std::pair{"sharp", Filter::Sharp}, {"smooth", Filter::Smooth}, {"crisp", Filter::Crisp}})
            {
                if (shape == Shape::Square && filter == Filter::Sharp)
                    continue;
                setOptions(shapeName, filterName);
                bool took = false;
                UnloadTexture(tex);
                tex = LoadTextureFromImage(im);
                const std::vector<uint8_t> got = drawn(size.w, size.h, tex, false, &took);
                const Place p = place(shape, float(kW), float(kH), float(size.w), float(size.h));
                int worst = 0, off = 0, outside = 0, dark = 0;
                for (int y = 0; y < size.h; ++y)
                {
                    const Mix my = mixAt(filter, y, p.y, p.h, kH);
                    for (int x = 0; x < size.w; ++x)
                    {
                        const uint8_t *q = &got[std::size_t(y * size.w + x) * 4];
                        if (x < p.x || y < p.y || x >= p.x + p.w || y >= p.y + p.h)
                        {
                            outside += q[0] != 0 || q[1] != 0 || q[2] != 0;
                            continue;
                        }
                        const Mix mx = mixAt(filter, x, p.x, p.w, kW);
                        dark += x < p.x + p.w * 0.49 && q[1] != 255; // the left half is full green, down to the last line
                        int diff = 0;
                        for (int c = 0; c < 3; ++c)
                        {
                            const double top = texel(mx.a, my.a)[c] * (1 - mx.part) + texel(mx.b, my.a)[c] * mx.part;
                            const double low = texel(mx.a, my.b)[c] * (1 - mx.part) + texel(mx.b, my.b)[c] * mx.part;
                            diff = std::max(diff, int(std::abs(q[c] - (top * (1 - my.part) + low * my.part)) + 0.5));
                        }
                        if (filter == Filter::Sharp)
                        {
                            bool one = false;
                            for (const int tx : {mx.a, mx.b})
                                for (const int ty : {my.a, my.b})
                                    one = one || std::memcmp(q, texel(tx, ty), 3) == 0;
                            diff = one ? 0 : 255;
                        }
                        worst = std::max(worst, diff);
                        off += diff > 4;
                    }
                }
                const std::string what = std::string(shapeName) + " " + filterName + in;
                std::printf("%-28s place %-18s worst %3d, over 4: %d of %d\n", what.c_str(), text(p).c_str(), worst, off, int(p.w * p.h));
                check(took && outside == 0 && dark == 0, what + ": bars black, edges clean (" + std::to_string(outside) + ", " + std::to_string(dark) + ")");
                // the card mixes with 8 bits of position: 1/256 of 255 a step in each direction
                check(off == 0, what + ": as computed here");
                const bool twice = p.w == 2 * kW && p.h == 2 * kH;
                if (filter == Filter::Crisp && twice)
                {
                    bool even = true;
                    for (int y = 0; y < 2 * kH; ++y)
                        for (int x = 0; x < 2 * kW; ++x)
                            even = even && std::memcmp(&got[std::size_t((y + int(p.y)) * size.w + x + int(p.x)) * 4], texel(x / 2, y / 2), 3) == 0;
                    check(even, what + ": at exactly twice the size every pixel is a clean 2 x 2");
                }
            }
        UnloadTexture(tex);
    }
}

extern "C" void *glfwGetProcAddress(const char *); // raylib contains GLFW
template <class F> static F gl(const char *name) { return reinterpret_cast<F>(glfwGetProcAddress(name)); }

static void costTests()
{
    const auto genQueries = gl<void(__stdcall *)(int, unsigned *)>("glGenQueries");
    const auto beginQuery = gl<void(__stdcall *)(unsigned, unsigned)>("glBeginQuery");
    const auto endQuery = gl<void(__stdcall *)(unsigned)>("glEndQuery");
    const auto getQuery = gl<void(__stdcall *)(unsigned, unsigned, uint64_t *)>("glGetQueryObjectui64v");
    constexpr unsigned kTimeElapsed = 0x88BF, kResult = 0x8866;
    unsigned query = 0;
    genQueries(1, &query);
    const Image im{g_src.data(), kTexW, kTexH, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    std::printf("the card's time for one picture, microseconds: middle of 400 (95 of 100 are below)\n");
    for (const auto &[w, h] : {std::pair{1280, 960}, {1920, 1080}, {2560, 1440}, {3840, 2160}})
    {
        SetWindowSize(w, h);
        PollInputEvents();
        const RenderTexture2D target = LoadRenderTexture(w, h);
        for (const char *shape : {"", "4:3", "stretch"})
            for (const char *filter : {"sharp", "smooth", "crisp"})
            {
                setOptions(shape, filter);
                Texture2D tex = LoadTextureFromImage(im);
                const Rectangle src{0.0f, 0.0f, float(kW), float(kH)};
                std::vector<double> us;
                for (int i = 0; i < 420; ++i)
                {
                    BeginTextureMode(target);
                    beginQuery(kTimeElapsed, query);
                    ClearBackground(BLACK);
                    if (!er345_picture::draw(tex, src))
                        drawAsAlways(tex, src);
                    EndTextureMode();
                    endQuery(kTimeElapsed);
                    uint64_t ns = 0;
                    getQuery(query, kResult, &ns);
                    if (i >= 20)
                        us.push_back(double(ns) / 1000.0);
                }
                std::sort(us.begin(), us.end());
                std::printf("%dx%d %-8s %-7s %7.1f (%.1f)\n", w, h, *shape ? shape : "square", filter, us[us.size() / 2], us[us.size() * 95 / 100]);
                UnloadTexture(tex);
            }
        UnloadRenderTexture(target);
    }
}

extern "C" __declspec(dllimport) int __stdcall GetProcessTimes(void *, void *, void *, void *, void *); // <windows.h> and raylib.h clash
extern "C" __declspec(dllimport) void *__stdcall GetCurrentProcess();
static double processorSeconds()
{
    uint64_t made = 0, ended = 0, kernel = 0, user = 0;
    GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user);
    return double(kernel + user) * 1e-7;
}

// How long a drawn picture waits in the driver with vsync on, without and with glFinish after the swap, and how even the
// loop is. Needs a window that can be seen (a hidden one does not wait for the monitor); it never takes the focus.
static void vsyncTests(int argc, char **argv)
{
    const auto genQueries = gl<void(__stdcall *)(int, unsigned *)>("glGenQueries");
    const auto queryCounter = gl<void(__stdcall *)(unsigned, unsigned)>("glQueryCounter");
    const auto getQuery = gl<void(__stdcall *)(unsigned, unsigned, uint64_t *)>("glGetQueryObjectui64v");
    const auto getInteger = gl<void(__stdcall *)(unsigned, int64_t *)>("glGetInteger64v");
    const auto finish = gl<void(__stdcall *)()>("glFinish");
    constexpr unsigned kTimestamp = 0x8E28, kResult = 0x8866;
    const int x = argc > 2 ? std::atoi(argv[2]) : 2020, w = argc > 3 ? std::atoi(argv[3]) : 1280, h = argc > 4 ? std::atoi(argv[4]) : 960;
    const Image im{g_src.data(), kTexW, kTexH, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    const Texture2D tex = LoadTextureFromImage(im);
    setOptions("4:3", "crisp");
    SetWindowPosition(x, argc > 5 ? std::atoi(argv[5]) : 60);
    SetWindowSize(w, h);
    SetWindowState(FLAG_WINDOW_UNFOCUSED); // shown without taking the focus
    ClearWindowState(FLAG_WINDOW_HIDDEN);
    SetWindowState(FLAG_VSYNC_HINT);
    for (const bool wait : {false, true, false, true})
    {
        const double busy0 = processorSeconds(), from = GetTime();
        constexpr int kN = 600, kRing = 16;
        unsigned q[kRing];
        genQueries(kRing, q);
        std::vector<double> late, step;
        double t0[kRing]{}, last = GetTime();
        // both clocks at one moment
        finish();
        int64_t gpu0 = 0;
        getInteger(kTimestamp, &gpu0);
        const double cpu0 = GetTime();
        for (int i = 0; i < kN; ++i)
        {
            if (i >= kRing)
            {
                uint64_t ns = 0;
                getQuery(q[i % kRing], kResult, &ns);
                if (i > 60)
                    late.push_back((double(int64_t(ns) - gpu0) * 1e-9 + cpu0 - t0[i % kRing]) * 1000);
            }
            t0[i % kRing] = GetTime(); // here the presenter takes the game's newest picture
            BeginDrawing();
            ClearBackground(BLACK);
            er345_picture::draw(tex, Rectangle{0, 0, float(kW), float(kH)});
            EndDrawing();
            queryCounter(q[i % kRing], kTimestamp); // the card has done the swap
            if (wait)
                finish();
            const double now = GetTime();
            if (i > 60)
                step.push_back((now - last) * 1000);
            last = now;
        }
        std::sort(late.begin(), late.end());
        std::sort(step.begin(), step.end());
        std::printf("%d Hz, %dx%d, %s: a draw every %.2f ms (1 of 100 below %.2f, above %.2f); from the draw to the swap %.2f ms (above %.2f: 1 of 20); processor %.0f %% of one core\n",
                    GetMonitorRefreshRate(GetCurrentMonitor()), w, h, wait ? "glFinish" : "plain   ", step[step.size() / 2], step[step.size() / 100],
                    step[step.size() * 99 / 100], late[late.size() / 2], late[late.size() * 95 / 100],
                    100.0 * (processorSeconds() - busy0) / (GetTime() - from));
    }
    UnloadTexture(tex);
}

// Draws as the game's window does and nothing else, as a load beside a measurement: off (60 FPS timer), plain (vsync), wait
// (vsync with glFinish, as the game does it).
static void drawOnly(int argc, char **argv)
{
    const std::string how = argc > 2 ? argv[2] : "off";
    const double until = GetTime() + (argc > 3 ? std::atof(argv[3]) : 5.0);
    const auto finish = gl<void(__stdcall *)()>("glFinish");
    const Image im{g_src.data(), kTexW, kTexH, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8};
    const Texture2D tex = LoadTextureFromImage(im);
    setOptions("4:3", "crisp");
    SetWindowPosition(0, 0);
    SetWindowSize(1920, 1080);
    SetWindowState(FLAG_WINDOW_UNFOCUSED);
    ClearWindowState(FLAG_WINDOW_HIDDEN);
    if (how == "off")
        SetTargetFPS(60);
    else
        SetWindowState(FLAG_VSYNC_HINT);
    int draws = 0;
    const double from = GetTime();
    for (; GetTime() < until; ++draws)
    {
        if (draws % 3 == 0 || how == "off")
            UpdateTexture(tex, g_src.data()); // a new picture of the game: 60 a second
        BeginDrawing();
        ClearBackground(BLACK);
        er345_picture::draw(tex, Rectangle{0, 0, float(kW), float(kH)});
        EndDrawing();
        if (how == "wait")
            finish();
    }
    std::printf("%s: %.1f draws a second\n", how.c_str(), draws / (GetTime() - from));
    UnloadTexture(tex);
}

int main(int argc, char **argv)
{
    const std::string mode = argc > 1 ? argv[1] : "";
    if (mode.empty())
    {
        placeTests();
        guardTests();
    }
    else
    {
        SetTraceLogLevel(LOG_WARNING);
        SetConfigFlags(FLAG_WINDOW_HIDDEN | FLAG_WINDOW_UNDECORATED | FLAG_WINDOW_UNFOCUSED);
        InitWindow(640, 448, "er345_picture_tests");
        makePicture();
        if (mode == "--gpu")
            gpuTests();
        else if (mode == "--cost")
            costTests();
        else if (mode == "--vsync")
            vsyncTests(argc, argv);
        else if (mode == "--draw")
            drawOnly(argc, argv);
        CloseWindow();
    }
    std::printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
