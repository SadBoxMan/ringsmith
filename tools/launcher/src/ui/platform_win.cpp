// Ringsmith launcher (ER-425): see platform.h.
#include "platform.h"
#include "../core/settings.h"

#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

namespace fs = std::filesystem;

namespace platform
{
fs::path programFolder()
{
    std::wstring name(32768u, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return fs::path(name).parent_path();
}

fs::path windowsFont(const wchar_t *file)
{
    wchar_t dir[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(dir, MAX_PATH);
    return n == 0 || n >= MAX_PATH ? fs::path() : fs::path(dir) / L"Fonts" / file;
}

static fs::path choose(void *window, const fs::path &start, const wchar_t *title, const COMDLG_FILTERSPEC *kind) // no kind = a folder
{
    fs::path out;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog *d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&d))))
    {
        FILEOPENDIALOGOPTIONS o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR | (kind ? FOS_FILEMUSTEXIST : FOS_PICKFOLDERS));
        d->SetTitle(title);
        if (kind)
            d->SetFileTypes(1, kind);
        IShellItem *at = nullptr;
        if (!start.empty() && SUCCEEDED(SHCreateItemFromParsingName(start.c_str(), nullptr, IID_PPV_ARGS(&at))))
        {
            d->SetFolder(at);
            at->Release();
        }
        IShellItem *got = nullptr;
        PWSTR path = nullptr;
        if (SUCCEEDED(d->Show(static_cast<HWND>(window))) && SUCCEEDED(d->GetResult(&got)))
        {
            if (SUCCEEDED(got->GetDisplayName(SIGDN_FILESYSPATH, &path)))
            {
                out = path;
                CoTaskMemFree(path);
            }
            got->Release();
        }
        d->Release();
    }
    if (SUCCEEDED(init))
        CoUninitialize();
    return out;
}

fs::path chooseFolder(void *window, const fs::path &start) 
{
    return choose(window, start, L"Choose the folder with your game files", nullptr);
}
fs::path chooseProgram(void *window, const fs::path &start)
{
    constexpr COMDLG_FILTERSPEC kind = {L"Programs (*.exe)", L"*.exe"};
    return choose(window, start, L"Choose the game program", &kind);
}
fs::path chooseImage(void *window)
{
    constexpr COMDLG_FILTERSPEC kind = {L"Disc images", L"*.iso;*.bin;*.img;*.cue;*.chd;*.cso;*.zso;*.mdf"}; // others than ISO get an explanation
    return choose(window, {}, L"Choose your own disc image", &kind);
}

bool open(const fs::path &p)
{
    return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", p.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

void message(const std::string &text) { MessageBoxW(nullptr, ringsmith::pathFromUtf8(text).c_str(), L"Ringsmith", MB_OK | MB_ICONERROR); }

bool alreadyOpen()
{
    static HANDLE h = CreateMutexW(nullptr, FALSE, L"Local\\RingsmithLauncherOpen"); // held until the program ends
    if (!h || GetLastError() != ERROR_ALREADY_EXISTS)
        return false;
    if (const HWND w = FindWindowW(nullptr, L"Ringsmith launcher"))
        SetForegroundWindow(w);
    return true;
}
} // namespace platform
