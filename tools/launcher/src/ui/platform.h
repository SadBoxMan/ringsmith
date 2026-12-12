// Ringsmith launcher (ER-425): the few Windows calls of the window part, kept apart because windows.h and raylib.h
// use the same names. GPL-3.0, as the port.
#pragma once
#include <filesystem>
#include <string>

namespace platform
{
std::filesystem::path programFolder();
std::filesystem::path windowsFont(const wchar_t *file);
std::filesystem::path chooseFolder(void *window, const std::filesystem::path &start);  // empty = cancelled
std::filesystem::path chooseProgram(void *window, const std::filesystem::path &start); // the same
std::filesystem::path chooseImage(void *window);                                       // the same
bool open(const std::filesystem::path &fileOrFolder);
void message(const std::string &text);
bool alreadyOpen(); // a second launcher: the first one is brought to the front
} // namespace platform
