// Ringsmith launcher (ER-425): the looks, read from theme/theme.ini; no drawing here. Every value has a built-in
// default, so a missing folder, file or key only means the plain look. GPL-3.0, as the port.
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ringsmith
{
struct Colour
{
    std::uint8_t r, g, b, a = 255;
};
enum Part { Background, Panel, Text, DimText, Control, ControlHover, Accent, AccentHover, AccentText, Warning, kParts };
struct Theme
{
    std::array<Colour, kParts> colours;
    int width = 820, height = 600; // at 100% Windows scaling
    float fontSize = 18.0f, titleSize = 34.0f;
    float rounding = 4.0f;
    std::string title = "ETERNAL RING";
    std::filesystem::path font, titleFont;       // empty = Segoe UI from Windows
    std::filesystem::path background, logo;      // pictures (PNG); empty = none
    std::vector<std::string> notes;              // what was wrong in the file
};
Theme loadTheme(const std::filesystem::path &folder);
const char *partName(Part p);
} // namespace ringsmith
