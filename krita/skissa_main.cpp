/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

// skissa.exe. Loading krita.dll and all it needs takes from half a second to several (after an update Windows checks
// each file), with nothing on screen, since no window can be made before that. So this shows the frame kept as Skissa
// was last left (KisStartWindow::keepFrame()) first, on a thread of its own, and only then loads it. KisStartWindow
// takes over from it with the same picture, alive.

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <cstdlib>
#include <string>

namespace
{

struct Frame {
    HBITMAP picture {nullptr};
    int x {0};
    int y {0};
    int width {0};
    int height {0};
    HANDLE shown {nullptr};
};

LRESULT CALLBACK frameProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        HDC to = BeginPaint(window, &paint);
        if (HBITMAP picture = reinterpret_cast<HBITMAP>(GetWindowLongPtrW(window, GWLP_USERDATA))) {
            HDC from = CreateCompatibleDC(to);
            HGDIOBJ before = SelectObject(from, picture);
            RECT all;
            GetClientRect(window, &all);
            BitBlt(to, 0, 0, all.right, all.bottom, from, 0, 0, SRCCOPY);
            SelectObject(from, before);
            DeleteDC(from);
        }
        EndPaint(window, &paint);
        return 0;
    }
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
    case WM_TIMER: // Skissa never took over
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, w, l);
    }
}

DWORD WINAPI showFrame(void *data)
{
    Frame *frame = static_cast<Frame *>(data);
    // where it is was kept in the screen's own pixels
    using SetAwareness = HANDLE(WINAPI *)(HANDLE);
    if (auto set = reinterpret_cast<SetAwareness>(
            reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext")))) {
        set(reinterpret_cast<HANDLE>(-4)); // per monitor, version 2
    }
    const RECT place {frame->x, frame->y, frame->x + frame->width, frame->y + frame->height};
    HWND window = nullptr;
    // not where a screen was that is gone
    if (MonitorFromRect(&place, MONITOR_DEFAULTTONULL)) {
        WNDCLASSW kind {};
        kind.lpfnWndProc = frameProc;
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_APPSTARTING));
        kind.lpszClassName = L"SkissaStartFrame";
        RegisterClassW(&kind);
        // found by its process' id
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kind.lpszClassName, std::to_wstring(GetCurrentProcessId()).c_str(), WS_POPUP,
                                 frame->x, frame->y, frame->width, frame->height, nullptr, nullptr, kind.hInstance, nullptr);
    }
    if (window) {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(frame->picture));
        ShowWindow(window, SW_SHOWNOACTIVATE);
        UpdateWindow(window);
        SetTimer(window, 1, 60000, nullptr);
    }
    SetEvent(frame->shown);
    if (!window) return 0;
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    return 0;
}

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

    static Frame frame;
    const std::wstring file = folder + L"\\start-frame.bmp";
    FILE *place = _wfopen((file + L".txt").c_str(), L"r");
    if (!place) return;
    const int read = std::fscanf(place, "%d %d %d %d", &frame.x, &frame.y, &frame.width, &frame.height);
    std::fclose(place);
    if (read != 4 || frame.width < 1 || frame.height < 1) return;
    frame.picture = static_cast<HBITMAP>(LoadImageW(nullptr, file.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
    if (!frame.picture) return;
    frame.shown = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE thread = CreateThread(nullptr, 0, showFrame, &frame, 0, nullptr);
    if (!thread) return;
    // on screen before the loading begins, which holds back threads that start
    WaitForSingleObject(frame.shown, 500);
    CloseHandle(thread);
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
