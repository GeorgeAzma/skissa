/*
 *  SPDX-FileCopyrightText: 2026 GeorgeAzma <lumi.main.mail@gmail.com>
 *
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "KisStartFrame.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{

const wchar_t *const className = L"SkissaStartFrame";
constexpr UINT inquireMessage = WM_APP + 1;
constexpr UINT finishMessage = WM_APP + 2;
/// The softest picture is worked out this many times smaller
constexpr int coarse = 4;
constexpr double enterTime = 180;
constexpr double exitTime = 160;
/// Skissa never took over
constexpr double longest = 120000;

using Pixels = std::vector<uint32_t>;

double now()
{
    LARGE_INTEGER count, second;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&second);
    return 1000.0 * count.QuadPart / second.QuadPart;
}

/// Each row averaged over \p radius pixels to either side, and written as a column: twice blurs both ways
Pixels blurredAcross(const Pixels &from, int width, int height, int radius)
{
    Pixels to(from.size());
    const int count = 2 * radius + 1;
    for (int y = 0; y < height; y++) {
        const uint32_t *row = &from[size_t(y) * width];
        int sum[3] = {0, 0, 0};
        auto add = [&](int x, int sign) {
            const uint32_t pixel = row[std::min(std::max(x, 0), width - 1)];
            for (int c = 0; c < 3; c++) sum[c] += sign * int((pixel >> (8 * c)) & 0xff);
        };
        for (int x = -radius; x <= radius; x++) add(x, 1);
        for (int x = 0; x < width; x++) {
            to[size_t(x) * height + y] = uint32_t(sum[0] / count) | uint32_t(sum[1] / count) << 8 | uint32_t(sum[2] / count) << 16;
            add(x + radius + 1, 1);
            add(x - radius, -1);
        }
    }
    return to;
}

/// \p from blurred, \p radius in its own pixels
Pixels softened(const Pixels &from, int width, int height, int radius)
{
    const int w = (width + coarse - 1) / coarse, h = (height + coarse - 1) / coarse;
    Pixels small(size_t(w) * h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned sum[3] = {0, 0, 0}, count = 0;
            for (int j = y * coarse; j < std::min(height, (y + 1) * coarse); j++) {
                for (int i = x * coarse; i < std::min(width, (x + 1) * coarse); i++, count++) {
                    const uint32_t pixel = from[size_t(j) * width + i];
                    for (int c = 0; c < 3; c++) sum[c] += (pixel >> (8 * c)) & 0xff;
                }
            }
            small[size_t(y) * w + x] = sum[0] / count | sum[1] / count << 8 | sum[2] / count << 16;
        }
    }
    const int reach = std::max(1, radius / coarse);
    for (int pass = 0; pass < 2; pass++) small = blurredAcross(blurredAcross(small, w, h, reach), h, w, reach);

    // back to full size, between the four nearest
    Pixels to(from.size());
    for (int y = 0; y < height; y++) {
        const int fy = std::max(0, (2 * y + 1) * 128 / coarse - 128);
        const int y0 = std::min(fy >> 8, h - 1), y1 = std::min(y0 + 1, h - 1);
        const uint32_t v = fy & 255;
        const uint32_t *upper = &small[size_t(y0) * w], *lower = &small[size_t(y1) * w];
        for (int x = 0; x < width; x++) {
            const int fx = std::max(0, (2 * x + 1) * 128 / coarse - 128);
            const int x0 = std::min(fx >> 8, w - 1), x1 = std::min(x0 + 1, w - 1);
            const uint32_t u = fx & 255;
            auto mix = [](uint32_t a, uint32_t b, uint32_t t) {
                const uint32_t rb = ((a & 0xff00ff) * (256 - t) + (b & 0xff00ff) * t) >> 8;
                const uint32_t g = ((a & 0x00ff00) * (256 - t) + (b & 0x00ff00) * t) >> 8;
                return (rb & 0xff00ff) | (g & 0x00ff00);
            };
            to[size_t(y) * width + x] = mix(mix(upper[x0], upper[x1], u), mix(lower[x0], lower[x1], u), v);
        }
    }
    return to;
}

struct Frame {
    KisStartFrame::Look look;
    Pixels light;
    Pixels strong;
    Pixels shown;
    HANDLE ready {nullptr};
    HWND window {nullptr};
    double since {0};
    /// When it was told to leave, and how sharp it was then
    double leaving {-1};
    double sharpThen {0};
    int alpha {0};
    int done {0};
    bool fixed {false};

    /// 0 soft to 1 sharp. Never quite there by itself, and never at rest: how far the start is can only be guessed.
    double sharpness(double at) const
    {
        const double sharp = 1 - std::exp(-1.6 * (at - since) / std::max(500, look.expected));
        if (leaving < 0) return sharp;
        return sharpThen + (1 - sharpThen) * std::min(1.0, (at - leaving) / exitTime);
    }

    void mix(double sharp)
    {
        const double soft = (1 - sharp) * 2;
        const Pixels &a = soft > 1 ? light : look.pixels;
        const Pixels &b = soft > 1 ? strong : light;
        const uint32_t t = uint32_t(std::lround(256 * (soft > 1 ? soft - 1 : soft)));
        const uint32_t s = 256 - t;
        const uint32_t *from = a.data(), *to = b.data();
        uint32_t *out = shown.data();
        const size_t count = shown.size();
        for (size_t i = 0; i < count; i++) {
            const uint32_t rb = ((from[i] & 0xff00ff) * s + (to[i] & 0xff00ff) * t) >> 8;
            const uint32_t g = ((from[i] & 0x00ff00) * s + (to[i] & 0x00ff00) * t) >> 8;
            out[i] = (rb & 0xff00ff) | (g & 0x00ff00);
        }
    }

    void draw(HDC to) const
    {
        BITMAPINFO info {};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = look.width;
        info.bmiHeader.biHeight = -look.height;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        SetDIBitsToDevice(to, 0, 0, look.width, look.height, 0, 0, 0, look.height, shown.data(), &info, DIB_RGB_COLORS);
    }

    void step()
    {
        const double at = now();
        if (at - since > longest || (leaving >= 0 && at - leaving >= exitTime)) {
            DestroyWindow(window);
            return;
        }
        mix(sharpness(at));
        HDC to = GetDC(window);
        draw(to);
        ReleaseDC(window, to);
        double opaque = std::min(1.0, (at - since) / enterTime);
        opaque = 1 - (1 - opaque) * (1 - opaque) * (1 - opaque);
        if (leaving >= 0) opaque *= 1 - (at - leaving) / exitTime;
        const int next = int(std::lround(255 * opaque));
        if (next != alpha) SetLayeredWindowAttributes(window, 0, BYTE(alpha = next), LWA_ALPHA);
    }
};

LRESULT CALLBACK frameProc(HWND window, UINT message, WPARAM w, LPARAM l)
{
    Frame *frame = reinterpret_cast<Frame *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!frame) return DefWindowProcW(window, message, w, l);
    switch (message) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT paint;
        frame->draw(BeginPaint(window, &paint));
        EndPaint(window, &paint);
        return 0;
    }
    case WM_TIMER:
        frame->step();
        return 0;
    case WM_NCHITTEST:
        return frame->fixed ? HTCLIENT : HTCAPTION;
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONUP:
        return 0;
    case WM_EXITSIZEMOVE:
        frame->done |= KisStartFrame::Moved;
        return 0;
    case WM_CLOSE:
        // done as soon as there is something to close
        frame->done |= KisStartFrame::Closed;
        ShowWindow(window, SW_HIDE);
        return 0;
    case inquireMessage:
        return frame->done;
    case finishMessage:
        if (frame->leaving < 0) {
            const double at = now();
            frame->sharpThen = frame->sharpness(at);
            frame->leaving = at;
            // what is under it is there to be used
            SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) | WS_EX_TRANSPARENT);
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, w, l);
    }
}

DWORD WINAPI run(void *data)
{
    Frame *frame = static_cast<Frame *>(data);
    // its place is in the screen's own pixels
    using SetAwareness = HANDLE(WINAPI *)(HANDLE);
    if (auto set = reinterpret_cast<SetAwareness>(
            reinterpret_cast<void *>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext")))) {
        set(reinterpret_cast<HANDLE>(-4)); // per monitor, version 2
    }
    const KisStartFrame::Look &look = frame->look;
    const RECT place {look.x, look.y, look.x + look.width, look.y + look.height};
    MONITORINFO monitor {};
    monitor.cbSize = sizeof(monitor);
    // not where a screen was that is gone
    if (GetMonitorInfoW(MonitorFromRect(&place, MONITOR_DEFAULTTONULL), &monitor)) {
        // one that fills the screen stays
        frame->fixed = look.width >= monitor.rcWork.right - monitor.rcWork.left && look.height >= monitor.rcWork.bottom - monitor.rcWork.top;
        WNDCLASSW kind {};
        kind.lpfnWndProc = frameProc;
        // this code is both in skissa.exe and in the library
        kind.hInstance = GetModuleHandleW(nullptr);
        kind.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_APPSTARTING));
        kind.lpszClassName = className;
        wchar_t program[MAX_PATH] = L"";
        GetModuleFileNameW(nullptr, program, MAX_PATH);
        PrivateExtractIconsW(program, 0, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), &kind.hIcon, nullptr, 1, 0);
        RegisterClassW(&kind);
        frame->window = CreateWindowExW(WS_EX_APPWINDOW | WS_EX_LAYERED, className, L"Skissa", WS_POPUP, look.x, look.y, look.width, look.height,
                                        nullptr, nullptr, kind.hInstance, nullptr);
    }
    HWND window = frame->window;
    if (window) {
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(frame));
        SetLayeredWindowAttributes(window, 0, 0, LWA_ALPHA);
        frame->light = softened(look.pixels, look.width, look.height, 10);
        frame->strong = softened(look.pixels, look.width, look.height, 36);
        frame->shown = frame->strong;
        frame->since = now();
        ShowWindow(window, SW_SHOWNORMAL);
        SetForegroundWindow(window);
        SetTimer(window, 1, 10, nullptr);
    }
    SetEvent(frame->ready);
    if (window) {
        MSG message;
        while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
    }
    CloseHandle(frame->ready);
    delete frame;
    return 0;
}

} // namespace

HWND KisStartFrame::show(Look &&look)
{
    if (look.width < 1 || look.height < 1 || look.pixels.size() != size_t(look.width) * look.height) return nullptr;
    auto *frame = new Frame;
    frame->look = std::move(look);
    HANDLE ready = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    frame->ready = ready;
    // the thread closes its own
    HANDLE waited = nullptr;
    DuplicateHandle(GetCurrentProcess(), ready, GetCurrentProcess(), &waited, 0, FALSE, DUPLICATE_SAME_ACCESS);
    HANDLE thread = CreateThread(nullptr, 0, run, frame, 0, nullptr);
    if (!thread) {
        CloseHandle(ready);
        CloseHandle(waited);
        delete frame;
        return nullptr;
    }
    CloseHandle(thread);
    // on screen before any loading begins, which holds back threads that start
    WaitForSingleObject(waited, 1000);
    CloseHandle(waited);
    return current();
}

HWND KisStartFrame::current()
{
    for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, className, nullptr));) {
        DWORD process = 0;
        GetWindowThreadProcessId(window, &process);
        if (process == GetCurrentProcessId()) return window;
    }
    return nullptr;
}

int KisStartFrame::inquire(HWND frame)
{
    DWORD_PTR done = 0;
    SendMessageTimeoutW(frame, inquireMessage, 0, 0, SMTO_ABORTIFHUNG, 200, &done);
    return int(done);
}

void KisStartFrame::finish(HWND frame)
{
    PostMessageW(frame, finishMessage, 0, 0);
}
