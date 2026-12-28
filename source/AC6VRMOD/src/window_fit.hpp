#pragma once
#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <numeric>
// For the headset the game draws 2560x1440 to 3840x2160, in a window of that size: on a monitor of 1920x1080 up to three
// quarters of it lay outside, and whoever streamed that monitor showed the upper left part alone (2026-12-26). Here the
// window, and only the window, gets as large as the monitor has room for, in the picture's own shape. Windows scales the
// picture into it (the game's swap chain is flip-discard with the stretch that is the default), and what a capture of the
// game itself takes, the buffer, has all its pixels as before.
// The game reads the size of its window and draws at that size. So its own questions are answered with the size that it
// asked for, and the mouse is converted both ways. Everybody else in the process (the add-on, ReShade, DXGI) sees the truth.
namespace ac6::windowfit {
struct Size {
    long w{},h{};
    bool operator==(const Size&) const=default;
    explicit operator bool() const noexcept {return w>0 && h>0;}
};
// The largest picture of this shape in that room, never larger than itself. In whole steps of the shape (16 by 9) where the
// shape has small ones: then the shape is the same to the pixel.
inline Size within(Size picture,Size room) noexcept {
    if(!picture || !room) return {};
    if(picture.w<=room.w && picture.h<=room.h) return picture;
    const long parts=std::gcd(picture.w,picture.h);
    const Size step{picture.w/parts,picture.h/parts};
    if(step.w<=64 && step.h<=64)
        if(const long n=std::min(room.w/step.w,room.h/step.h);n>0) return {n*step.w,n*step.h};
    const double s=std::min(double(room.w)/picture.w,double(room.h)/picture.h);
    return {std::clamp(std::lround(picture.w*s),1L,room.w),std::clamp(std::lround(picture.h*s),1L,room.h)};
}
constexpr long floorDiv(long long a,long long b) noexcept {
    const auto q=a/b;
    return long(a%b && (a<0)!=(b<0)?q-1:q);
}
class Window {
public:
    // The free area of the monitor that holds this point, or of the nearest one. A test puts its own monitors here.
    RECT (*room)(POINT)=[](POINT at)->RECT{
        MONITORINFO m{sizeof m};
        return GetMonitorInfoW(MonitorFromPoint(at,MONITOR_DEFAULTTONEAREST),&m)?m.rcWork:RECT{};
    };
    decltype(&GetClientRect) client=&GetClientRect;       // Windows' own, past the hooks
    decltype(&ClientToScreen) screen=&ClientToScreen;

    // WM_WINDOWPOSCHANGING, before the game sees it. True when the size was changed here.
    bool changing(HWND h,WINDOWPOS& p) noexcept {
        const auto style=DWORD(GetWindowLongW(h,GWL_STYLE));
        if((style&WS_CAPTION)!=WS_CAPTION){asked_=0;return false;}      // the game's full screens: the monitor's own size
        if((p.flags&SWP_NOSIZE) || (style&WS_MINIMIZE)) return false;
        const Size frame=frameOf(style),want{p.cx-frame.w,p.cy-frame.h};
        if(!want || (asked() && want==shown_.load())) return false;            // back from the taskbar, with the size it has
        POINT at{p.x,p.y};
        if(p.flags&SWP_NOMOVE){
            RECT now{};
            if(GetWindowRect(h,&now)) at={now.left,now.top};
        }
        // The upper left corner that is to be seen: the window's own lies in the frame, or a few pixels outside.
        const RECT area=room({at.x+frame.w/2+1,at.y+frame.w/2+1});
        const Size space{area.right-area.left-frame.w,area.bottom-area.top-frame.h},fits=within(want,space);
        if(!fits || fits==want){asked_=0;return false;}
        window_=h;
        shown_=fits;
        asked_=uint64_t(uint32_t(want.w))<<32|uint32_t(want.h);
        p.cx=fits.w+frame.w;
        p.cy=fits.h+frame.h;
        p.x=std::clamp(at.x,area.left,area.right-p.cx);
        p.y=std::clamp(at.y,area.top,area.bottom-p.cy);
        p.flags&=~UINT(SWP_NOMOVE);
        return true;
    }
    // Windows says nothing of a new window's size in WM_WINDOWPOSCHANGING: once, at the end of WM_CREATE.
    bool created(HWND h) noexcept {
        RECT r{};
        if(!GetWindowRect(h,&r)) return false;
        WINDOWPOS p{h,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER|SWP_NOACTIVATE|SWP_NOOWNERZORDER};
        return changing(h,p) && SetWindowPos(h,nullptr,p.x,p.y,p.cx,p.cy,p.flags);
    }
    void gone(HWND h) noexcept {if(h==window_) asked_=0;}

    // What the game asked for, and what is on the monitor. Nothing while the window has the game's own size.
    Size asked() const noexcept {const auto v=asked_.load();return {long(v>>32),long(uint32_t(v))};}
    Size shown() const noexcept {return shown_.load();}

    // The game's own questions, after Windows' answer.
    void clientRect(HWND h,RECT& r) const noexcept {
        const auto a=asked();
        if(a && h==window_ && r.right>0 && r.bottom>0) r={0,0,a.w,a.h};     // 0 by 0 on the taskbar: as it is
    }
    void fromScreen(HWND h,POINT& p) const noexcept {
        Size a,real;
        if(scale(h,a,real)) p={floorDiv(1LL*p.x*a.w,real.w),floorDiv(1LL*p.y*a.h,real.h)};
    }
    void toScreen(HWND h,POINT& p) const noexcept {             // before Windows adds the window's place
        Size a,real;
        if(scale(h,a,real)) p={floorDiv(1LL*p.x*real.w+a.w/2,a.w),floorDiv(1LL*p.y*real.h+a.h/2,a.h)};
    }
    // The game keeps the mouse in its window: the corner from ClientToScreen, and the size that it was told.
    // Known by its measures and not by the caller: ReShade stands in between.
    bool clip(RECT& r) const noexcept {
        Size a,real;
        POINT corner{};
        if(!scale(window_,a,real) || !screen(window_,&corner) || r.left!=corner.x || r.top!=corner.y ||
           r.right-r.left!=a.w || r.bottom-r.top!=a.h) return false;
        r.right=r.left+real.w;
        r.bottom=r.top+real.h;
        return true;
    }
private:
    static Size frameOf(DWORD style) noexcept {
        RECT r{};
        AdjustWindowRect(&r,style,FALSE);                       // as the game does it
        return {r.right-r.left,r.bottom-r.top};
    }
    bool scale(HWND h,Size& a,Size& real) const noexcept {
        RECT r{};
        a=asked();
        if(!a || !h || h!=window_ || !client(h,&r) || r.right<=0 || r.bottom<=0) return false;
        real={r.right,r.bottom};
        return true;
    }
    std::atomic<HWND> window_{};
    std::atomic<uint64_t> asked_{};
    std::atomic<Size> shown_{};
};

// Between the game and Windows: one window, one game. `ours` tells by the return address who asks.
inline Window fit;
inline bool (*ours)(void*);
inline void (*say)(const char*);
inline std::atomic<unsigned> said{};
inline decltype(&GetClientRect) realClient;
inline decltype(&ScreenToClient) realToClient;
inline decltype(&ClientToScreen) realToScreen;
inline decltype(&ClipCursor) realClip;
inline void tell(unsigned bit,const char* what) noexcept {          // once each, and only while the window is smaller
    if(!fit.asked() || (said.fetch_or(bit)&bit) || !say) return;
    char line[96];
    snprintf(line,sizeof line,"Game window: %s in the picture's own pixels",what);
    say(line);
}
inline void tellSize(long x,long y) noexcept {
    const Size a=fit.asked(),s=fit.shown();
    char line[128];
    snprintf(line,sizeof line,"Game window: %ldx%ld at %ld,%ld for a picture of %ldx%ld",s.w,s.h,x,y,a.w,a.h);
    if(say) say(line);
}
__declspec(noinline) inline BOOL WINAPI answerClient(HWND h,LPRECT r){
    const bool game=ours(_ReturnAddress());
    const BOOL ok=realClient(h,r);
    if(ok && game && r){fit.clientRect(h,*r);tell(1,"its size");}
    return ok;
}
__declspec(noinline) inline BOOL WINAPI answerToClient(HWND h,LPPOINT p){
    const bool game=ours(_ReturnAddress());
    const BOOL ok=realToClient(h,p);
    if(ok && game && p){fit.fromScreen(h,*p);tell(2,"the mouse");}
    return ok;
}
__declspec(noinline) inline BOOL WINAPI answerToScreen(HWND h,LPPOINT p){
    if(ours(_ReturnAddress()) && p){fit.toScreen(h,*p);tell(4,"a place for the mouse");}
    return realToScreen(h,p);
}
inline BOOL WINAPI answerClip(const RECT* r){
    if(!r) return realClip(r);
    RECT mine=*r;
    if(fit.clip(mine)) tell(8,"the mouse's limits");
    return realClip(&mine);
}
// `hook(name,detour,original)`: a function of user32.dll. All of it or nothing: a smaller window without the answers would make the
// game draw fewer pixels. `mouse`: also ClipCursor, which a run in the background answers by itself.
template<class Hook> bool install(Hook&& hook,bool mouse,bool (*game)(void*),void (*log)(const char*)){
    ours=game;
    say=log;
    if(!hook("GetClientRect",&answerClient,&realClient) || !hook("ScreenToClient",&answerToClient,&realToClient) ||
       !hook("ClientToScreen",&answerToScreen,&realToScreen) || (mouse && !hook("ClipCursor",&answerClip,&realClip))) return false;
    fit.client=realClient;
    fit.screen=realToScreen;
    return true;
}
// The window's messages, around what the game does with them.
inline void before(HWND h,UINT msg,LPARAM l) noexcept {
    if(msg!=WM_WINDOWPOSCHANGING || !l) return;
    auto& p=*reinterpret_cast<WINDOWPOS*>(l);
    if(fit.changing(h,p)) tellSize(p.x,p.y);
}
inline void after(HWND h,UINT msg,LPARAM l,LRESULT result) noexcept {
    if(msg==WM_NCDESTROY) fit.gone(h);
    RECT now{};
    if(msg==WM_CREATE && result!=-1 && fit.created(h) && GetWindowRect(h,&now)) tellSize(now.left,now.top);
    if(msg==WM_GETMINMAXINFO && l){
        // Windows cuts a new window to the size of all monitors together. Until 42t this said 2624x1568, also for 3840x2160 on a
        // single small monitor, and the game drew that.
        auto& most=reinterpret_cast<MINMAXINFO*>(l)->ptMaxTrackSize;
        most.x=std::max(4096L,most.x);
        most.y=std::max(2304L,most.y);
    }
}
}
