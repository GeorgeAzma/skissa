/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

// skissa.exe. Loading krita.dll and all it needs takes from half a second to several (after an update Windows checks
// each file), with nothing on screen, since no window can be made before that. So this first shows the picture kept as
// Skissa was last left (KisStartWindow::keep()), and only then loads it.

#include <windows.h>

#include "KisStartFrame.h"

#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <string>

namespace
{

std::wstring variable(const wchar_t *name)
{
    wchar_t value[1024];
    const DWORD length = GetEnvironmentVariableW(name, value, 1024);
    return length > 0 && length < 1024 ? std::wstring(value, length) : std::wstring();
}

/// KisProfile::configFolder(), which can't be asked yet
std::wstring profileFolder()
{
    const std::wstring local = variable(L"LOCALAPPDATA");
    if (local.empty()) return std::wstring();
    if (GetEnvironmentVariableW(L"KRITA_DEV_PROFILE", nullptr, 0) == 0) return local + L"\\Skissa";
    const std::wstring apart = variable(L"KRITA_DEV_APART");
    // the dev build's own profile lies elsewhere
    return apart.empty() ? std::wstring() : local + L"\\qttest\\Skissa dev apart" + (apart == L"1" ? L"" : L" " + apart);
}

void showStartFrame()
{
    const std::wstring folder = profileFolder();
    if (folder.empty()) return;
    // the first Skissa of this profile, for as long as it runs: another only hands over to it
    std::wstring name = L"Local\\SkissaStartFrame" + folder;
    for (size_t i = 6; i < name.size(); i++) {
        if (name[i] == L'\\') name[i] = L'/';
    }
    CreateMutexW(nullptr, FALSE, name.c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS) return;
    // files to open, exports and the like show something else
    if (__argc > 1) return;

    const std::wstring file = folder + L"\\start-frame.bmp";
    KisStartFrame::Look look;
    FILE *place = _wfopen((file + L".txt").c_str(), L"r");
    if (!place) return;
    const int read = std::fscanf(place, "%d %d %d %d %d", &look.x, &look.y, &look.width, &look.height, &look.expected);
    std::fclose(place);
    if (read < 4 || look.width < 1 || look.height < 1 || look.width > 16384 || look.height > 16384) return;
    HBITMAP picture = static_cast<HBITMAP>(LoadImageW(nullptr, file.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
    if (!picture) return;
    BITMAP kept {};
    GetObjectW(picture, sizeof(kept), &kept);
    if (kept.bmWidth == look.width && kept.bmHeight == look.height) {
        look.pixels.resize(size_t(look.width) * look.height);
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = look.width;
        info.bmiHeader.biHeight = -look.height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        HDC screen = GetDC(nullptr);
        GetDIBits(screen, picture, 0, UINT(look.height), look.pixels.data(), &info, DIB_RGB_COLORS);
        ReleaseDC(nullptr, screen);
        KisStartFrame::show(std::move(look));
    }
    DeleteObject(picture);
}

} // namespace

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int)
{
    showStartFrame();

    HMODULE krita = LoadLibraryW(L"krita.dll");
    using Main = int (*)(int, char **);
    const auto run = krita ? reinterpret_cast<Main>(reinterpret_cast<void *>(GetProcAddress(krita, "krita_main"))) : nullptr;
    if (!run) {
        wchar_t text[128];
        std::swprintf(text, 128, L"Skissa's files are damaged or missing (%lu). Installing it again puts them back.", GetLastError());
        MessageBoxW(nullptr, text, L"Skissa", MB_OK | MB_ICONERROR);
        return 1;
    }
    return run(__argc, __argv);
}
