// The game's window on a monitor that is smaller than the picture (window_fit.hpp): its measures, then a real window that is never shown,
// on monitors made up here, with the hooks of boot.cpp in this process. The test asks as the game does; `stranger` as everybody else.
#include "window_fit.hpp"
#include <MinHook.h>
#include <cstdio>
#include <cstring>
#pragma comment(lib, "user32.lib")
using namespace ac6::windowfit;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::printf("window_fit check failed at %d: %s\n", __LINE__, #__VA_ARGS__); return 1; } } while (false)

static int measures() {
    CHECK(within({3840, 2160}, {1914, 1011}) == Size{1792, 1008} && within({2560, 1440}, {1914, 1011}) == Size{1792, 1008});
    CHECK(within({2560, 1440}, {2554, 1371}) == Size{2432, 1368});              // on a monitor of its own size: the frame and the taskbar
    CHECK(within({2560, 1440}, {3834, 2091}) == Size{2560, 1440});               // room enough: as it is
    CHECK(within({3440, 1440}, {1914, 1011}) == Size{1892, 792} && within({2560, 1600}, {1914, 1011}) == Size{1616, 1010});
    CHECK(!within({2560, 1440}, {0, 500}) && !within({0, 0}, {1914, 1011}));
    for (const Size p : {Size{2560, 1440}, Size{3200, 1800}, Size{3840, 2160}, Size{3440, 1440}, Size{2560, 1600}, Size{1366, 768}})
        for (long w = 300; w < 4000; w += 37) for (long h = 200; h < 2300; h += 41) {
            const Size s = within(p, {w, h});
            CHECK(s && s.w <= w && s.h <= h && s.w <= p.w && s.h <= p.h);
            CHECK(std::abs(double(s.w) / s.h - double(p.w) / p.h) * s.h < 1.01);        // less than a pixel out of shape
            CHECK(s == p || s.w + 86 > w || s.h + 48 > h);                               // and not smaller than it has to be
        }
    CHECK(floorDiv(-1, 4) == -1 && floorDiv(-4, 4) == -1 && floorDiv(7, 4) == 1 && floorDiv(0, 4) == 0);
    return 0;
}

static RECT monitor;
static HWND window;
static unsigned lines;
static char last[160];
static RECT kept;
static int clips;
static bool strange;
static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM w, LPARAM l) {
    if (msg == WM_GETMINMAXINFO) {              // a single monitor of 1920x1080, as Windows says it there
        reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize = {1936, 1096};
        after(h, msg, l, 0);
        return 0;
    }
    before(h, msg, l);
    const auto r = DefWindowProcW(h, msg, w, l);
    after(h, msg, l, r);
    return r;
}
static BOOL WINAPI fakeClip(const RECT* r) { ++clips; if (r) kept = *r; return TRUE; }       // the real mouse stays free
static bool same(const RECT& r, long a, long b, long c, long d) { return r.left == a && r.top == b && r.right == c && r.bottom == d; }
// As the game does it: the frame around the picture, and the size without a new place.
static void ask(Size s, DWORD style = 0xca0000, int x = 0, int y = 0, UINT flags = SWP_NOMOVE) {
    RECT r{0, 0, s.w, s.h};
    AdjustWindowRect(&r, style, FALSE);
    SetWindowPos(window, nullptr, x, y, r.right - r.left, r.bottom - r.top, flags | SWP_NOZORDER | SWP_NOACTIVATE);
}
static RECT truth() { RECT r{}; strange = true; GetClientRect(window, &r); strange = false; return r; }
static RECT told() { RECT r{}; GetClientRect(window, &r); return r; }
static RECT outside() { RECT r{}; GetWindowRect(window, &r); return r; }
static bool inside(const RECT& a, const RECT& b) { return a.left >= b.left && a.top >= b.top && a.right <= b.right && a.bottom <= b.bottom; }

static int live() {
    CHECK(MH_Initialize() == MH_OK);
    const auto user = GetModuleHandleW(L"user32.dll");
    const bool in = install([&](const char* name, auto detour, auto original) {
        const auto at = reinterpret_cast<void*>(GetProcAddress(user, name));
        return at && MH_CreateHook(at, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original)) == MH_OK && MH_EnableHook(at) == MH_OK;
    }, true, [](void* at) { return at != nullptr && !strange; }, [](const char* line) { ++lines; strncpy_s(last, line, _TRUNCATE); });
    CHECK(in);
    realClip = &fakeClip;
    fit.room = [](POINT) { return monitor; };
    monitor = {0, 0, 1920, 1040};
    WNDCLASSW c{};
    c.lpfnWndProc = proc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"AC6VR window fit";
    CHECK(RegisterClassW(&c));
    RECT r{0, 0, 3840, 2160};
    AdjustWindowRect(&r, 0xca0000, FALSE);
    window = CreateWindowExW(0, c.lpszClassName, L"", 0xca0000, 0, 0, r.right - r.left, r.bottom - r.top, nullptr, nullptr, c.hInstance, nullptr);
    CHECK(window && !IsWindowVisible(window));
    // The frame is Windows' own: 1776x999 are left of 1920x1040 with 16 and 39, 1792x1008 with 6 and 29.
    const Size fits = within({3840, 2160}, {monitor.right - (r.right - r.left - 3840), monitor.bottom - (r.bottom - r.top - 2160)});
    CHECK(fits.w >= 1760 && fits.w * 9 == fits.h * 16);
    // Made too large, then fitted; the game is told what it asked for, all others the truth.
    CHECK(same(told(), 0, 0, 3840, 2160) && same(truth(), 0, 0, fits.w, fits.h) && inside(outside(), monitor) && fit.asked() == Size{3840, 2160});
    CHECK(lines >= 2);
    for (const Size s : {Size{2560, 1440}, Size{3200, 1800}, Size{2560, 1440}, Size{2560, 1440}}) {      // the game's own menu, and the same again
        ask(s);
        CHECK(same(told(), 0, 0, s.w, s.h) && same(truth(), 0, 0, fits.w, fits.h) && inside(outside(), monitor));
    }
    // A corner that was kept from a day with other monitors, and one that has room: only as far as it has to.
    ask({2560, 1440}, 0xca0000, -900, -500, 0);
    CHECK(outside().left == 0 && outside().top == 0);
    ask({2560, 1440}, 0xca0000, 60, 0, 0);
    CHECK(outside().left == 60 && inside(outside(), monitor));
    // The mouse: corners and middle, both ways, never more than a pixel of the monitor off, and nothing outside counts as inside.
    POINT corner{};
    strange = true; ClientToScreen(window, &corner); strange = false;
    for (const POINT p : {POINT{0, 0}, POINT{fits.w - 1, fits.h - 1}, POINT{fits.w / 2, fits.h / 2}, POINT{333, 777}}) {
        POINT q{corner.x + p.x, corner.y + p.y};
        ScreenToClient(window, &q);
        CHECK(q.x >= 0 && q.y >= 0 && q.x < 2560 && q.y < 1440 && std::abs(q.x - p.x * 2560. / fits.w) <= 1 && std::abs(q.y - p.y * 1440. / fits.h) <= 1);
        ClientToScreen(window, &q);
        CHECK(std::abs(q.x - corner.x - p.x) <= 1 && std::abs(q.y - corner.y - p.y) <= 1);
    }
    POINT out{corner.x - 1, corner.y + fits.h};
    ScreenToClient(window, &out);
    CHECK(out.x < 0 && out.y >= 1440);
    // Kept in the window as the game does it: the corner and the size that it was told.
    POINT from{};
    RECT size = told();
    ClientToScreen(window, &from);
    const RECT limits{from.x, from.y, from.x + size.right, from.y + size.bottom};
    CHECK(ClipCursor(&limits) && clips == 1 && same(kept, corner.x, corner.y, corner.x + fits.w, corner.y + fits.h));
    const RECT other{5, 6, 700, 800};
    CHECK(ClipCursor(&other) && same(kept, 5, 6, 700, 800) && ClipCursor(nullptr) && clips == 3);
    // Moved by its title: the size stays. To the taskbar and back: the same picture, not a smaller one.
    SetWindowPos(window, nullptr, 300, 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    CHECK(outside().left == 300 && same(told(), 0, 0, 2560, 1440) && same(truth(), 0, 0, fits.w, fits.h));
    WINDOWPOS back{window, nullptr, 300, 200, outside().right - outside().left, outside().bottom - outside().top, SWP_NOZORDER};
    CHECK(!fit.changing(window, back) && fit.asked() == Size{2560, 1440} && back.x == 300);
    // A picture that has room, a monitor that has room, the game's full screens: the game's own window, and no answer is changed.
    ask({1280, 720});
    CHECK(!fit.asked() && same(told(), 0, 0, 1280, 720) && same(truth(), 0, 0, 1280, 720));
    monitor = {1920, -300, 5760, 1820};
    ask({2560, 1440}, 0xca0000, 2000, 0, 0);
    CHECK(!fit.asked() && same(truth(), 0, 0, 2560, 1440) && outside().left == 2000);
    monitor = {0, 0, 1920, 1040};
    ask({2560, 1440});
    CHECK(fit.asked() == Size{2560, 1440} && same(truth(), 0, 0, fits.w, fits.h));
    SetWindowLongW(window, GWL_STYLE, LONG(0x80000000));
    ask({1920, 1080}, 0x80000000, 0, 0, 0);
    CHECK(!fit.asked() && same(told(), 0, 0, 1920, 1080) && same(truth(), 0, 0, 1920, 1080));
    SetWindowLongW(window, GWL_STYLE, 0xca0000);
    ask({3840, 2160});
    CHECK(same(told(), 0, 0, 3840, 2160) && same(truth(), 0, 0, fits.w, fits.h));
    // A window of somebody else in the same process is left alone.
    const HWND second = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 640, 480, nullptr, nullptr, c.hInstance, nullptr);
    CHECK(second && GetClientRect(second, &r) && same(r, 0, 0, 640, 480));
    DestroyWindow(second);
    DestroyWindow(window);
    CHECK(!fit.asked() && MH_Uninitialize() == MH_OK);
    return 0;
}

int main() {
    if (measures() || live()) return 1;
    std::printf("window_fit: the picture's shape on every monitor, the game's own size in every answer, the mouse where it is seen\n");
    return 0;
}
