#pragma once
// AUTO SCAN of a cabin on the monitor. In VR the MOD's own pad carries the scan to the game; here the game keeps the player's
// own pad or keyboard, and one press of the button the player scans with is added to it: D-pad down, or the key of the game's
// own table. Every half second (scan_panel.hpp), one press for each frame that asks, never in a menu (the caller).
#include "scan_pad.hpp"
#include <windows.h>
#include <algorithm>
#include <mutex>

namespace ac6::desktop {
class ScanTap {
public:
    // Present, every frame. `key`: 0 the player has the pad, else the keyboard and this is the DirectInput code of the scan key;
    // below 0 the keyboard without such a key.
    void publish(ScanRequest asked, int key, bool front, ULONGLONG now) {
        std::lock_guard lock(guard);
        now = clock = std::max(clock, now);                      // read before the lock: never behind what the other thread had
        if (key != code) { scan.cancel(); code = key; }
        scan.publish(front && key >= 0 && key < 256 ? asked : ScanRequest{}, {}, now);
    }
    // What the game is about to get. True: the press is in it.
    bool pad(XINPUT_GAMEPAD& p, DWORD& packet, ULONGLONG now) {
        std::lock_guard lock(guard);
        const bool down = !code && !(p.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) && read(p, now);
        packet += serial;                                        // a sample that differs has another number
        return down;
    }
    bool keys(BYTE* k, ULONGLONG now) {
        std::lock_guard lock(guard);
        XINPUT_GAMEPAD p{};
        if (code <= 0 || !read(p, now)) return false;
        k[code] |= 0x80;
        return true;
    }
private:
    bool read(XINPUT_GAMEPAD& p, ULONGLONG now) {
        now = clock = std::max(clock, now);
        scan.read(p, now, serial);
        return (p.wButtons & XINPUT_GAMEPAD_DPAD_DOWN) != 0;
    }
    std::mutex guard;
    ScanDelivery scan;
    DWORD serial{};
    ULONGLONG clock{};
    int code{};
};
inline ScanTap& scanTap() { static ScanTap tap; return tap; }
}  // namespace ac6::desktop
