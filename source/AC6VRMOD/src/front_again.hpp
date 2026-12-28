#pragma once
// Back from the headset's own menu with another window in front of the game's.
//
// SteamVR's menu can work the windows of the desktop, and whatever was used there stays in front of Windows when the menu closes.
// The headset shows the cabin and gives the game the controllers, but the game is not the window in front, and there the hands
// are nobody's: the levers stayed dead until somebody clicked on the game (seven times for 5 to 24 s, 2026-12-24).
// So for a few seconds after the headset has given the controllers back, the game asks Windows for its place. Not later: a
// window that the player brings to the front by himself stays there.
#include <windows.h>
#include <thread>
#include <utility>

namespace ac6 {
class FrontAgain {
public:
    static constexpr ULONGLONG settle=250,again=700,most=4000,calm=1000,tell=1000;  // ms
    // Once a frame. `given`: the headset gives the game its controllers, and somebody has it on. `front`: the game is the window in
    // front. True: ask for it now.
    bool step(bool given,bool front,ULONGLONG now) noexcept {
        waited=0;
        if(!given){*this={};return false;}
        if(!std::exchange(had,true)){since=next=now;next+=settle;open=true;good=front?now:0;}
        if(front){
            if(behind){waited=now-behind;behind=0;}
            if(!good) good=now;
            if(now-good>=calm) open=false;      // there, and it stays
            return false;
        }
        good=0;
        if(!behind){behind=now;told=false;}
        if(now-since>=most) open=false;
        if(!open || now<next) return false;
        next=now+again;
        return true;
    }
    // For the log: true once for every time that it is not in front for longer than a moment; and how long that was, in the frame
    // in which it ends.
    bool stuck(ULONGLONG now) noexcept {return behind && !told && now-behind>=tell && (told=true);}
    ULONGLONG lasted() const noexcept {return waited>=tell?waited:0;}
private:
    bool had{},open{},told{};
    ULONGLONG since{},next{},good{},behind{},waited{};
};
// The largest window of this program that is to be seen.
inline HWND ownWindow() noexcept {
    struct Found {HWND window{};LONGLONG size{};} found;
    EnumWindows([](HWND w,LPARAM to)->BOOL{
        DWORD owner=0;
        GetWindowThreadProcessId(w,&owner);
        RECT r{};
        if(owner!=GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w,GW_OWNER) || !GetWindowRect(w,&r)) return TRUE;
        auto& best=*reinterpret_cast<Found*>(to);
        const auto size=IsIconic(w)?LONGLONG(1):LONGLONG(r.right-r.left)*(r.bottom-r.top);
        if(size>best.size) best={w,size};
        return TRUE;
    },reinterpret_cast<LPARAM>(&found));
    return found.window;
}
// Not on the thread of the pictures: Windows may wait for the one that has the window.
inline void askForFront(){
    std::thread([]{
        const auto w=ownWindow();
        if(!w) return;
        if(IsIconic(w)) ShowWindowAsync(w,SW_RESTORE);
        // Only a program that has had some input may come to the front. This is one that moves and presses nothing.
        INPUT nothing{};
        nothing.type=INPUT_MOUSE;
        SendInput(1,&nothing,sizeof nothing);
        SetForegroundWindow(w);
    }).detach();
}
} // namespace ac6
