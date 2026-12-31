// Ringsmith launcher (ER-425): the window. It draws what core/view.h lists, in the looks core/theme.h read.
//   ringsmith_launcher.exe [--settings <file>] [--shot <png> <page number>]
//   --shot draws one page into a picture and ends; its window stays hidden (for looking at the layout).
// GPL-3.0, as the port.
#include "../core/extract.h"
#include "../core/theme.h"
#include "../core/view.h"
#include "platform.h"

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <thread>

using namespace ringsmith;
namespace fs = std::filesystem;

namespace
{
// Copying the game files out of an ISO or disc, beside the window's own thread.
struct Copying
{
    std::thread thread;
    std::atomic<bool> running{false}, stop{false}, ended{false};
    std::atomic<std::uint64_t> done{0}, total{1};
    Extracted result = Extracted::Failed; // these two are read after ended
    std::string why;
    fs::path to;

    void start(const fs::path &from, const fs::path &folder)
    {
        finish();
        to = folder;
        stop = ended = false;
        done = 0;
        running = true;
        thread = std::thread([this, from]
                             {
            why.clear();
            result = extractGame(from, to, [this](const Progress &p) { done = p.done; total = p.total; return !stop; }, &why);
            ended = true; });
    }
    void finish()
    {
        stop = true;
        if (thread.joinable())
            thread.join();
        running = false;
    }
    ~Copying() { finish(); }
};

struct App
{
    Settings settings;
    Theme theme;
    Folders folders;
    std::set<std::string> supported;
    std::vector<MonitorInfo> monitors;
    std::vector<std::string> gpus, notices;
    std::vector<Crash> crashes;
    Ready ready;
    Environment env = processEnvironment();
    std::string problem; // the last thing that went wrong, shown until the next change
    std::string page;
    float scale = 1.0f;
    ImFont *titleFont = nullptr;
    Texture2D background{}, logo{};
    bool close = false;
    Copying copying;
    std::vector<fs::path> discs;

    explicit App(const fs::path &file) : folders(file) {}

    void store()
    {
        problem.clear();
        std::string why;
        if (!settings.save(&why))
            problem = "The settings could not be saved: " + why + ".";
    }
    void look()
    {
        ready = checkReady(settings, true);
        supported = supportedVariables(programPath(settings));
    }
    float px(float v) const { return std::floor(v * scale + 0.5f); }
};

ImVec4 colour(const App &a, Part p)
{
    const Colour c = a.theme.colours[p];
    return ImVec4(static_cast<float>(c.r) / 255.0f, static_cast<float>(c.g) / 255.0f, static_cast<float>(c.b) / 255.0f, static_cast<float>(c.a) / 255.0f);
}

void applyStyle(const App &a)
{
    ImGuiStyle &s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowPadding = ImVec2(10, 8);
    s.WindowBorderSize = 0;
    s.FramePadding = ImVec2(10, 6);
    s.ItemSpacing = ImVec2(10, 8);
    s.CellPadding = ImVec2(0, 6);
    s.FrameRounding = s.PopupRounding = s.ChildRounding = s.GrabRounding = a.theme.rounding;
    s.ScaleAllSizes(a.scale);
    ImVec4 *c = s.Colors;
    const ImVec4 clear(0, 0, 0, 0);
    c[ImGuiCol_WindowBg] = a.background.id ? clear : colour(a, Background);
    c[ImGuiCol_ChildBg] = c[ImGuiCol_ScrollbarBg] = clear;
    c[ImGuiCol_ScrollbarGrab] = colour(a, Control);
    c[ImGuiCol_ScrollbarGrabHovered] = c[ImGuiCol_ScrollbarGrabActive] = colour(a, ControlHover);
    c[ImGuiCol_PopupBg] = c[ImGuiCol_TableHeaderBg] = colour(a, Panel);
    c[ImGuiCol_Text] = colour(a, Text);
    c[ImGuiCol_TextDisabled] = colour(a, DimText);
    c[ImGuiCol_FrameBg] = c[ImGuiCol_Button] = c[ImGuiCol_Header] = c[ImGuiCol_Border] = c[ImGuiCol_Separator] = colour(a, Control);
    c[ImGuiCol_FrameBgHovered] = c[ImGuiCol_FrameBgActive] = c[ImGuiCol_ButtonHovered] = c[ImGuiCol_ButtonActive] = colour(a, ControlHover);
    c[ImGuiCol_HeaderHovered] = c[ImGuiCol_HeaderActive] = colour(a, ControlHover);
    c[ImGuiCol_CheckMark] = c[ImGuiCol_SliderGrab] = c[ImGuiCol_NavCursor] = colour(a, Accent);
    c[ImGuiCol_SliderGrabActive] = colour(a, AccentHover);
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0, 0, 0, 0.5f);
}

void loadFonts(App &a)
{
    ImGuiIO &io = ImGui::GetIO();
    const auto add = [&](const fs::path &own, const wchar_t *windows, float size) -> ImFont *
    {
        std::error_code ec;
        for (const fs::path &p : {own, platform::windowsFont(windows)})
            if (!p.empty() && fs::is_regular_file(p, ec))
                if (ImFont *f = io.Fonts->AddFontFromFileTTF(utf8(p).c_str(), size * a.scale))
                    return f;
        return io.Fonts->AddFontDefault();
    };
    io.FontDefault = add(a.theme.font, L"segoeui.ttf", a.theme.fontSize);
    a.titleFont = add(a.theme.titleFont.empty() ? a.theme.font : a.theme.titleFont, L"segoeuib.ttf", a.theme.titleSize);
}

Texture2D picture(const fs::path &p)
{
    Texture2D t{};
    const auto bytes = p.empty() ? std::nullopt : readFile(p, 64u * 1024u * 1024u); // read here: raylib's own reading takes no other letters
    if (!bytes)
        return t;
    const Image i = LoadImageFromMemory(".png", reinterpret_cast<const unsigned char *>(bytes->data()), static_cast<int>(bytes->size()));
    if (i.data)
    {
        t = LoadTextureFromImage(i);
        UnloadImage(i);
        SetTextureFilter(t, TEXTURE_FILTER_BILINEAR);
    }
    return t;
}

bool accentButton(const App &a, const char *label, ImVec2 size)
{
    ImGui::PushStyleColor(ImGuiCol_Button, colour(a, Accent));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, colour(a, AccentHover));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, colour(a, AccentHover));
    ImGui::PushStyleColor(ImGuiCol_Text, colour(a, AccentText));
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopStyleColor(4);
    return pressed;
}

void warning(const App &a, const std::string &text)
{
    ImGui::PushStyleColor(ImGuiCol_Text, colour(a, Warning));
    ImGui::TextWrapped("%s", text.c_str());
    ImGui::PopStyleColor();
}

void settingRow(App &a, const Row &r)
{
    const Setting &s = *r.setting;
    const std::string now = a.settings.value(s);
    const auto outside = a.settings.overriddenBy(s, a.env);
    ImGui::PushID(s.variable);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(r.label.c_str());
    ImGui::TableNextColumn();
    ImGui::BeginDisabled(outside.has_value());
    std::string chosen = now;
    if (s.type == Type::Switch)
    {
        bool on = now == "on";
        if (ImGui::Checkbox("##v", &on))
            chosen = on ? "on" : "off";
    }
    else if (s.type == Type::Number)
    {
        static std::string moving; // saved when the mouse lets go, not at every step
        int v = moving.empty() ? std::atoi(now.c_str()) : std::atoi(moving.c_str());
        ImGui::SetNextItemWidth(a.px(300));
        if (ImGui::SliderInt("##v", &v, r.low, r.high, "%d", ImGuiSliderFlags_AlwaysClamp))
            moving = std::to_string(v);
        if (ImGui::IsItemDeactivated() && !moving.empty())
        {
            chosen = moving;
            moving.clear();
        }
    }
    else
    {
        std::string shown = now;
        for (const Option &o : r.options)
            if (o.value == now)
                shown = o.label;
        ImGui::SetNextItemWidth(a.px(300));
        if (ImGui::BeginCombo("##v", shown.c_str()))
        {
            for (const Option &o : r.options)
            {
                if (ImGui::Selectable((o.label + "##" + o.value).c_str(), o.value == now))
                    chosen = o.value;
                if (o.value == now)
                    ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }
    }
    ImGui::EndDisabled();
    const Setting &aspect = *findSetting("video", "aspect"); // at 4:3 its variable decides the shape; 16:9 can still be chosen
    const auto shape = &s == findSetting("video", "wide_view") && now == "off" ? a.settings.overriddenBy(aspect, a.env) : std::nullopt;
    if (outside)
        ImGui::TextDisabled("Set to \"%s\" by %s, outside the launcher", outside->c_str(), s.variable);
    else if (shape)
        ImGui::TextDisabled("Set to \"%s\" by %s, outside the launcher", shape->c_str(), aspect.variable);
    else if (!r.help.empty())
    {
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - a.px(4)); // closer to its own control than to the next
        ImGui::PushStyleColor(ImGuiCol_Text, colour(a, DimText));
        ImGui::TextWrapped("%s", r.help.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::PopID();
    if (chosen != now && a.settings.set(s, chosen))
        a.store();
}

void settingTable(App &a, const Page &p, bool advanced)
{
    if (!ImGui::BeginTable(advanced ? "advanced" : "settings", 2))
        return;
    ImGui::TableSetupColumn("name", ImGuiTableColumnFlags_WidthFixed, a.px(200));
    ImGui::TableSetupColumn("value");
    for (const Row &r : p.rows)
        if (r.advanced == advanced)
            settingRow(a, r);
    ImGui::EndTable();
}

void settingPage(App &a, const Page &p)
{
    settingTable(a, p, false);
    const bool more = std::any_of(p.rows.begin(), p.rows.end(), [](const Row &r) { return r.advanced; });
    ImGui::Spacing();
    if (more)
    {
        ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(0, 0, 0, 0));
        if (ImGui::CollapsingHeader("Advanced"))
            settingTable(a, p, true);
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
    if (ImGui::Button("Reset all settings"))
        ImGui::OpenPopup("Reset all settings?");
    if (ImGui::BeginPopupModal("Reset all settings?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar))
    {
        ImGui::Dummy(ImVec2(0, a.px(6)));
        ImGui::Indent(a.px(16));
        ImGui::TextUnformatted("Put every setting back to its first value?\nYour game folder stays as it is.");
        if (ImGui::Button("Reset"))
        {
            resetToFirstRun(a.settings);
            a.store();
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel"))
            ImGui::CloseCurrentPopup();
        ImGui::Unindent(a.px(16));
        ImGui::Dummy(ImVec2(a.px(380), a.px(6)));
        ImGui::EndPopup();
    }
}

void filesPage(App &a)
{
    const Setting &files = *findSetting("game", "files"), &program = *findSetting("game", "program");
    const fs::path folder = pathFromUtf8(a.settings.value(files));
    ImGui::TextUnformatted("Your game files");
    ImGui::TextDisabled("%s", folder.empty() ? "No folder chosen yet" : utf8(folder).c_str());
    if (ImGui::Button("Choose folder..."))
        if (const fs::path p = platform::chooseFolder(GetWindowHandle(), folder); !p.empty() && a.settings.set(files, utf8(p)))
        {
            a.store();
            a.look();
        }
    if (!a.ready.files.empty() && a.ready.files[0].problem != Problem::NoFolder)
    {
        ImGui::SameLine();
        if (ImGui::Button("Check again"))
            a.look();
    }
    std::error_code ec;
    if (a.ready.files.empty() && fs::is_directory(folder / "mc0", ec))
    {
        ImGui::SameLine();
        if (ImGui::Button("Open memory card 1"))
            platform::open(folder / "mc0");
    }
    if (a.copying.running)
    {
        const std::uint64_t done = a.copying.done, total = std::max<std::uint64_t>(a.copying.total, 1u);
        ImGui::ProgressBar(static_cast<float>(static_cast<double>(done) / static_cast<double>(total)), ImVec2(a.px(400), 0),
                           (std::to_string(done / 1000000u) + " of " + std::to_string(total / 1000000u) + " MB").c_str());
        ImGui::SameLine();
        if (ImGui::Button("Stop"))
            a.copying.stop = true;
    }
    else if (!a.ready.files.empty())
    {
        const fs::path to = a.folders.base / "game";
        fs::path from;
        if (ImGui::Button("Copy from an ISO image..."))
            from = platform::chooseImage(GetWindowHandle());
        for (const fs::path &d : a.discs)
        {
            ImGui::SameLine();
            if (ImGui::Button(("Copy from the disc in " + utf8(d)).c_str()))
                from = d;
        }
        ImGui::TextDisabled("Copies about 1.3 GB to %s", utf8(to).c_str());
        ImGui::TextDisabled("Another kind of image (BIN, CHD, CSO)? Please convert it to ISO first.");
        if (!from.empty())
        {
            a.problem.clear();
            a.copying.start(from, to);
        }
    }
    if (a.ready.files.empty())
        ImGui::TextWrapped("Complete: the US release, SLUS-20015.");
    else if (!folder.empty()) // with none chosen the line above already says so
        for (const Finding &f : a.ready.files)
            warning(a, f.message);
    ImGui::TextDisabled("The port comes without the game. You need the files of your own US disc.");
    ImGui::Dummy(ImVec2(0, a.px(14)));
    ImGui::TextUnformatted("The game program");
    ImGui::TextDisabled("%s", utf8(programPath(a.settings)).c_str());
    if (ImGui::Button("Choose program..."))
        if (const fs::path p = platform::chooseProgram(GetWindowHandle(), programPath(a.settings).parent_path()); !p.empty() && a.settings.set(program, utf8(p)))
        {
            a.store();
            a.look();
        }
    for (const Finding &f : a.ready.program)
        warning(a, f.message);
}

void crashPage(App &a)
{
    std::error_code ec;
    if (a.crashes.empty())
        ImGui::TextUnformatted("No crashes recorded.");
    if (!a.crashes.empty() && ImGui::Button("Open folder"))
        platform::open(a.folders.crashes);
    if (fs::exists(a.folders.lastLog(), ec))
    {
        if (!a.crashes.empty())
            ImGui::SameLine();
        if (ImGui::Button("Open the last run's log"))
            platform::open(a.folders.lastLog());
    }
    if (a.crashes.empty() || !ImGui::BeginTable("crashes", 3, ImGuiTableFlags_BordersInnerH))
        return;
    ImGui::TableSetupColumn("When", ImGuiTableColumnFlags_WidthFixed, a.px(170));
    ImGui::TableSetupColumn("Why");
    ImGui::TableSetupColumn("", ImGuiTableColumnFlags_WidthFixed, a.px(150));
    ImGui::TableHeadersRow();
    int remove = -1;
    for (int i = 0; i < static_cast<int>(a.crashes.size()); ++i)
    {
        const Crash &c = a.crashes[static_cast<std::size_t>(i)];
        ImGui::PushID(i);
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(c.time.c_str());
        ImGui::TableNextColumn();
        ImGui::AlignTextToFramePadding();
        ImGui::TextWrapped("%s", c.reason.c_str());
        ImGui::TableNextColumn();
        if (ImGui::Button("Open"))
            platform::open(c.file);
        ImGui::SameLine();
        if (ImGui::Button("Delete"))
            remove = i;
        ImGui::PopID();
    }
    ImGui::EndTable();
    if (remove >= 0)
    {
        deleteCrash(a.folders, a.crashes[static_cast<std::size_t>(remove)]);
        a.crashes = listCrashes(a.folders);
    }
}

void play(App &a)
{
    if (a.copying.running)
        return;
    a.look(); // the files may have changed since the window opened
    if (!a.ready.ok())
    {
        a.page = "Game files";
        return;
    }
    a.store();
    if (!a.problem.empty())
        return;
    if (startWatcher(platform::programFolder() / "ringsmith_watch.exe", a.settings.file(), &a.problem))
        a.close = true;
}

void draw(App &a)
{
    if (a.copying.running && a.copying.ended)
    {
        a.copying.finish();
        if (a.copying.result == Extracted::Done)
        {
            a.settings.set(*findSetting("game", "files"), utf8(a.copying.to));
            a.store();
        }
        else if (a.copying.result == Extracted::Failed)
            a.problem = a.copying.why;
        a.look();
    }
    const float w = static_cast<float>(GetScreenWidth()), h = static_cast<float>(GetScreenHeight());
    const float side = a.px(24);
    if (a.background.id)
    {
        const float bw = static_cast<float>(a.background.width), bh = static_cast<float>(a.background.height);
        const float k = std::max(w / bw, h / bh);
        DrawTexturePro(a.background, {0, 0, bw, bh}, {(w - bw * k) / 2, (h - bh * k) / 2, bw * k, bh * k}, {0, 0}, 0, WHITE);
    }
    rlImGuiBegin();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(ImVec2(w, h));
    ImGui::Begin("launcher", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // title
    const float titleHeight = a.px(a.theme.titleSize * 1.35f);
    ImGui::SetCursorPos(ImVec2(side, a.px(14)));
    if (a.logo.id)
    {
        rlImGuiImageSize(&a.logo, static_cast<int>(static_cast<float>(a.logo.width) * titleHeight / static_cast<float>(a.logo.height)), static_cast<int>(titleHeight));
        ImGui::SameLine();
    }
    ImGui::PushFont(a.titleFont, a.theme.titleSize * a.scale);
    ImGui::TextUnformatted(a.theme.title.c_str());
    ImGui::PopFont();

    // pages
    const auto pages = settingPages(a.settings, a.supported, a.monitors, a.gpus);
    std::vector<std::string> names;
    for (const Page &p : pages)
        names.push_back(p.name);
    names.insert(names.end(), {"Game files", "Crash list"});
    if (std::find(names.begin(), names.end(), a.page) == names.end())
        a.page = names[0];
    ImGui::SetCursorPos(ImVec2(side, a.px(22) + titleHeight));
    for (const std::string &n : names)
    {
        const bool here = n == a.page;
        ImGui::PushStyleColor(ImGuiCol_Button, here ? colour(a, Control) : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, colour(a, here ? Accent : DimText));
        if (ImGui::Button(n.c_str()))
        {
            a.page = n;
            if (n == "Crash list")
                a.crashes = listCrashes(a.folders);
        }
        ImGui::PopStyleColor(2);
        ImGui::SameLine();
    }
    ImGui::NewLine();

    // the page
    const float bar = a.px(76), top = ImGui::GetCursorPosY() + a.px(6);
    ImGui::SetCursorPos(ImVec2(side, top));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colour(a, Panel));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(a.px(20), a.px(16)));
    ImGui::BeginChild("page", ImVec2(w - 2 * side, h - top - bar), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
    for (std::size_t i = 0; i < a.notices.size(); ++i)
    {
        warning(a, a.notices[i]);
        if (i + 1 == a.notices.size())
        {
            if (ImGui::Button("OK, got it"))
                a.notices.clear();
            ImGui::Spacing();
        }
    }
    if (a.page == "Game files")
        filesPage(a);
    else if (a.page == "Crash list")
        crashPage(a);
    else
        for (const Page &p : pages)
            if (p.name == a.page)
                settingPage(a, p);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();

    // the bar below
    const ImVec2 button(a.px(170), a.px(46));
    ImGui::SetCursorPos(ImVec2(side, h - bar + (bar - ImGui::GetTextLineHeight()) / 2));
    ImGui::PushTextWrapPos(w - side - button.x - a.px(16));
    if (!a.problem.empty())
        warning(a, a.problem);
    else if (a.copying.running)
        ImGui::TextDisabled("Copying the game files...");
    else if (!a.ready.files.empty())
        warning(a, a.ready.files[0].problem == Problem::NoFolder ? "Choose your game folder first." : "Something is wrong with the game files: see Game files.");
    else if (!a.ready.program.empty())
        warning(a, "The game program was not found: see Game files.");
    else
        ImGui::TextDisabled("Ready to play (US release)");
    ImGui::PopTextWrapPos();
    ImGui::SetCursorPos(ImVec2(w - side - button.x, h - bar + (bar - button.y) / 2));
    if (accentButton(a, "PLAY", button))
        play(a);
    ImGui::End();
    rlImGuiEnd();
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    fs::path file = platform::programFolder() / "ringsmith.ini", shot;
    int shotPage = 0;
    for (int i = 1; i < argc; ++i)
    {
        const std::wstring_view v = argv[i];
        if (v == L"--settings" && i + 1 < argc)
            file = fs::absolute(argv[++i]);
        else if (v == L"--shot" && i + 2 < argc)
        {
            shot = fs::absolute(argv[++i]);
            shotPage = std::stoi(argv[++i]);
        }
    }
    if (shot.empty() && platform::alreadyOpen())
        return 0;

    App a(file);
    if (const FileState st = a.settings.load(file); st != FileState::Good)
    {
        a.notices = startNotices(a.settings, "");
        a.settings.startNew();
    }
    const std::string lastLog = readFile(a.folders.lastLog(), 64u * 1024u * 1024u).value_or("");
    if (a.settings.state() == FileState::Good)
        a.notices = startNotices(a.settings, lastLog);
    if (!a.settings.given(*findSetting("game", "files")))
        if (const fs::path p = guessGameFolder(a.folders.base); !p.empty())
            a.settings.set(*findSetting("game", "files"), utf8(p));
    settleShape(a.settings);
    a.gpus = gpuNames(lastLog);
    a.crashes = listCrashes(a.folders);
    a.theme = loadTheme(platform::programFolder() / "theme");
    a.notices.insert(a.notices.end(), a.theme.notes.begin(), a.theme.notes.end());
    a.look();
    if (!a.ready.ok())
    {
        a.page = "Game files";
        a.discs = findDiscDrives();
    }

    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_HIDDEN | FLAG_VSYNC_HINT);
    InitWindow(a.theme.width, a.theme.height, "Ringsmith launcher");
    if (!IsWindowReady())
    {
        platform::message("The launcher needs OpenGL 3.3. Please update your graphics driver.");
        return 1;
    }
    SetExitKey(KEY_NULL);
    SetTargetFPS(0);
    for (int i = 0; i < GetMonitorCount(); ++i)
    {
        const Vector2 p = GetMonitorPosition(i);
        a.monitors.push_back({static_cast<int>(p.x), static_cast<int>(p.y), GetMonitorWidth(i), GetMonitorHeight(i), i == 0}); // GLFW lists the primary first
    }
    a.scale = std::clamp(GetWindowScaleDPI().x, 1.0f, 4.0f);
    SetWindowSize(static_cast<int>(a.px(static_cast<float>(a.theme.width))), static_cast<int>(a.px(static_cast<float>(a.theme.height))));
    const int m = GetCurrentMonitor();
    const Vector2 at = GetMonitorPosition(m);
    SetWindowPosition(static_cast<int>(at.x) + (GetMonitorWidth(m) - GetScreenWidth()) / 2, static_cast<int>(at.y) + (GetMonitorHeight(m) - GetScreenHeight()) / 2);
    a.background = picture(a.theme.background);
    a.logo = picture(a.theme.logo);

    rlImGuiBeginInitImGui();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    loadFonts(a);
    rlImGuiEndInitImGui();
    applyStyle(a);

    if (!shot.empty())
    {
        const auto pages = settingPages(a.settings, a.supported, a.monitors, a.gpus);
        a.page = shotPage < static_cast<int>(pages.size()) ? pages[static_cast<std::size_t>(shotPage)].name : shotPage == static_cast<int>(pages.size()) ? "Game files" : "Crash list";
        const RenderTexture2D rt = LoadRenderTexture(GetScreenWidth(), GetScreenHeight());
        for (int i = 0; i < 4; ++i) // ImGui lays out over a few frames
        {
            BeginDrawing();
            BeginTextureMode(rt);
            ClearBackground(BLACK);
            draw(a);
            EndTextureMode();
            EndDrawing();
        }
        Image img = LoadImageFromTexture(rt.texture);
        ImageFlipVertical(&img);
        ImageFormat(&img, PIXELFORMAT_UNCOMPRESSED_R8G8B8);
        ExportImage(img, utf8(shot).c_str());
        UnloadImage(img);
        UnloadRenderTexture(rt);
        rlImGuiShutdown();
        CloseWindow();
        return 0;
    }

    ClearWindowState(FLAG_WINDOW_HIDDEN);
    // Draws only when something happens: after an event a few frames more, so that ImGui can settle. With a pad
    // connected it looks 30 times a second, because a pad sends no window events.
    int awake = 4;
    while (!WindowShouldClose() && !a.close)
    {
        const bool pad = IsGamepadAvailable(0) && IsWindowFocused();
        if (awake > 0 || pad)
            DisableEventWaiting();
        else
            EnableEventWaiting();
        SetTargetFPS(pad && awake <= 0 ? 30 : 0);
        const bool slept = awake <= 0 && !pad;
        BeginDrawing();
        ClearBackground(BLACK);
        draw(a);
        EndDrawing();
        awake = slept || ImGui::IsAnyItemActive() || a.copying.running ? 4 : std::max(awake - 1, 0);
    }
    rlImGuiShutdown();
    CloseWindow();
    return 0;
}
