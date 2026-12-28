#pragma once
// The game draws only as wide a picture as the lenses show.
//
// From the seat the game draws one picture of 16:9 that is tall enough for both lenses, and so much wider than they are:
// with the Index 40 % of its columns are never seen by either eye (docs/performance.md). Here the view is made narrower,
// and the picture has fewer columns in the same measure. What is seen keeps its pixels, the rest is not drawn at all.
//
// The game can do this by itself. It holds a scaling of the picture (its dynamic resolution): the world is drawn into the
// corner of the same buffers, and the pass that lays the menus and the HUD over it stretches the world to the full size.
// So nothing changes its size for the menus, the HUD and the headset's side. The scale is one number, and one function
// (0x1423A7BA0) makes a scale for x and one for y of it, for every pass. Here the number is a sign for "so many columns,
// so many rows", which only that function has to understand: 1 - k/65536, as good as 1 for whoever takes it as it is.
//
// AC6 1.09, 0x1422E55F0, the beginning of a picture (rbx the renderer, r14 the view, r15 its camera):
//   0x1422E5C54  the scales for this picture stand at renderer +1004 and +1014 (four numbers each: the world, the world
//                after smoothing, and the same for the effects). The sign goes there, and view+B0 says "scaled".
//   0x1422E5F12  the camera's shape (+6C) has been set from the size of the view. It is made narrower as well.
//   0x1423A7C63  the end of 0x1423A7BA0: xmm6 the scale asked for, [rsp+48] and [rsp+4C] the answer for x and y.
// Only the view that camera.cpp has made narrower is touched, told by its vertical angle: that angle carries a mark, a
// ten-thousandth of itself, so that a wide view is never taken for a narrow one, whichever thread is ahead.
//
// What is seen does change a little: the game measures the brightness and the glow over the picture it has, and that ends
// earlier now. The user has looked at the pictures and wants it (2026-12-24): on from the start.
//
// How many columns stay is worked out from the angles and the cant of the headset that is worn, for every frame. One that
// needs the whole width keeps it.
//
// AC6VR_NARROW_VIEW=1 on (default), 0 off, 1a three seconds on, three seconds off.
// AC6VR_FINENESS=50 to 99: the world in so many hundredths of the columns and rows, for the picture as wide as it is then. That one does
// change what is seen: it is there to know what fewer pixels give. The HUD stays as fine as it is. 90a takes turns too.
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace ac6::narrow {
inline constexpr uintptr_t kBegin=0x22e5c54,kShape=0x22e5f12,kScale=0x23a7c63;
inline constexpr unsigned char kBeginBytes[]={0x45,0x38,0xae,0xb0,0,0,0,0x74,0x0a,0xf3,0x0f,0x10,0x83,0x14,0x10,0};
inline constexpr unsigned char kShapeBytes[]={0x48,0x8b,0x8e,0xb0,0xc6,0,0,0xe8,0x72,0x07,0x0d,0};
inline constexpr unsigned char kScaleBytes[]={0x48,0x8b,0x44,0x24,0x48,0x48,0x8b,0x5c,0x24,0x40};
inline constexpr size_t kVertical=0x50,kRatio=0x6c,kScaled=0xb0,kScales=0x1004;
inline constexpr int kSteps=80;          // 32 columns of 2560, 24 of 1920, 48 of 3840: whole tiles of 8 everywhere
inline constexpr int kRows=45;           // 32 rows of 1440, 24 of 1080, 48 of 2160
inline constexpr float kBorder=.10f;     // more than the lenses reach, on each side: 128 pixels of 2560 for what blur and shading read there,
                                          // and for near things at the right edge, which the game picks by the left eye (0.2 to 0.3 m)
inline constexpr float kMark=1.0004f;

inline int requested() {
    static const int level=[]{
        wchar_t v[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_NARROW_VIEW",v,4);
        if(!n) return 1;
        return (n==1 || (n==2 && v[1]==L'a')) && v[0]==L'1'?int(n):0;
    }();
    return level;
}
inline bool resting(int level,uint64_t milliseconds) { return level==2 && milliseconds/3000%2; }

// Hundredths, 100 = as fine as the game's own picture.
inline int fineness() {
    static const int value=[]{
        wchar_t v[5]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_FINENESS",v,5);
        if(n<2 || n>3 || v[0]<L'5' || v[0]>L'9' || v[1]<L'0' || v[1]>L'9' || (n==3 && v[2]!=L'a')) return 100;
        return ((v[0]-L'0')*10+v[1]-L'0')*(n==3?-1:1);
    }();
    return std::abs(value);
}
inline bool takesTurns() {
    static const bool value=[]{
        wchar_t v[5]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_FINENESS",v,5);
        return requested()==2 || (n==3 && v[2]==L'a' && fineness()<100);
    }();
    return value;
}
inline bool wantsAny() { return requested() || fineness()<100; }

// What is asked of the game. part: how much of the wide picture's width is looked at, in 80ths. columns and rows: how much of the buffers
// is drawn into, in 80ths and 45ths. columns 0: nothing is asked for.
struct View {
    float vertical{};
    uint8_t part{},columns{},rows{},spare{};
    bool operator==(const View&) const=default;
};
inline std::atomic<View> wanted{};       // the newest. Written by recent.put()
inline std::atomic<uint32_t> width{};    // of the game's picture, from the add-on; 0 = not known yet
// The columns have to be whole tiles of the game (8 pixels, and at half the size too), in every 80th: 1920, 2560, 3200, 3840.
[[nodiscard]] constexpr bool fits(uint32_t w) noexcept { return w && w%640==0; }
inline std::atomic<uint32_t> narrowed{},shaped{},asked{};   // pictures, cameras, passes since the start
static_assert(std::atomic<View>::is_always_lock_free);

inline bool ready{};   // the places are known and hooked

// A picture as wide as it is high. The right eye's search for the camera passes such a one by (CSFindScene in CMakeLists.txt: the game
// draws square ones for its own use). With 16:9 it would be 45 of the 80 steps: a lens a little higher than wide.
[[nodiscard]] inline bool square(float part,float aspect) noexcept { return std::abs(part*aspect-1)<.01f; }
// The part of the columns that is needed, when the lenses reach `share` of the half width. 1 = all of them.
[[nodiscard]] inline float part(float share,float aspect) noexcept {
    if(!(share>.2f) || !(share<1)) return 1;
    float n=std::ceil((share+kBorder)*kSteps-1e-3f);
    if(square(n/kSteps,aspect)) ++n;
    return n<kSteps?n/kSteps:1;
}
// The part that is used: the one before stays while it is enough and at most a step too wide. The angles tremble in their last digits
// with the head, and at the edge of a step the picture would change its width from frame to frame.
[[nodiscard]] inline float held(float before,float needed,float aspect) noexcept {
    return before>=needed && before-needed<1.5f/kSteps && before<1 && needed<1 && !square(before,aspect)?before:needed;
}
// Left of the columns for that part, and of the rows, at a fineness in hundredths. Never less than asked for.
[[nodiscard]] inline View view(float vertical,float part,int fine) noexcept {
    const float f=std::clamp(fine,50,100)/100.f;
    const auto up=[](float v,int most){return uint8_t(std::clamp(int(std::ceil(v*most-1e-3f)),1,most));};
    const View v{vertical,up(part,kSteps),up(part*f,kSteps),up(f,kRows)};
    return v.columns<kSteps || v.rows<kRows?v:View{};
}
// A pair of eyes over the wide picture, now over this part of its width, and marked. False: left as it was.
template<class Pair> bool apply(Pair& p,float left) noexcept {
    if(!(left>.2f && left<=1)) return false;
    p.tanX*=left;
    p.tanY*=kMark;
    for(auto& e:p.eye) for(int i:{0,4,8}){   // u and v times z, 0 to z over the picture
        const float z=e.warp[i+2];
        e.warp[i]=.5f*(z+(2*e.warp[i]-z)/left);
        e.warp[i+1]=.5f*(z+(2*e.warp[i+1]-z)/kMark);
    }
    return true;
}

// How much of the width is looked at under this pair, from its own angles. 1 for a wide one.
template<class Pair> [[nodiscard]] float left(const Pair& p) noexcept {
    const float wide=p.tanY*p.gameAspect;
    const float n=wide>0?p.tanX/wide*kMark:1;
    return n>.2f && n<.999f?n:1;
}
// Eye::warp for the buffers the world is drawn into, where it fills only the upper left part.
template<class Pair> [[nodiscard]] auto drawn(const Pair& p,int eye,View v) noexcept {
    auto w=p.eye[eye].warp;
    if(v.columns) for(int i:{0,4,8}){ w[i]*=float(v.columns)/kSteps; w[i+1]*=float(v.rows)/kRows; }
    return w;
}

// The sign for these columns and rows, and back. x 0 = not a sign, an ordinary scale.
struct Scale { float x{},y{}; };
[[nodiscard]] inline float sign(View v) noexcept { return 1-float((kSteps+1-v.columns)+(kSteps+1)*(kRows-v.rows))/65536; }
[[nodiscard]] inline Scale scale(float s) noexcept {
    const float f=(1-s)*65536;
    if(!(f>=2 && f<(kSteps+1)*(kRows/2+1)) || f!=std::floor(f)) return {};
    const int k=int(f),n=kSteps+1-k%(kSteps+1),r=kRows-k/(kSteps+1);
    return n>kSteps?Scale{}:Scale{float(n)/kSteps,float(r)/kRows};
}
[[nodiscard]] inline bool ours(const unsigned char* camera,View v) noexcept {
    if(!camera || !v.columns) return false;
    float vertical;
    std::memcpy(&vertical,camera+kVertical,4);
    return std::abs(vertical-v.vertical)<4e-5f;
}
// The last views that were asked for: a picture may begin when the camera of the next one is written already. One writer (camera.cpp).
class Recent {
    struct Slot { std::atomic<View> view{}; std::atomic<uint64_t> until{}; };
    std::array<Slot,3> slots{};
    size_t next{};
    std::atomic<uint64_t> changed{},written{};
public:
    static constexpr uint64_t kLasts=250;   // ms after it was asked for last
    View put(View v,uint64_t now) noexcept {
        if(v.columns){
            Slot* to{};
            for(auto& s:slots) if(s.view.load(std::memory_order_relaxed)==v) to=&s;
            if(!to){
                to=&slots[next++%slots.size()];
                to->until.store(0,std::memory_order_release);
                to->view.store(v,std::memory_order_release);
            }
            to->until.store(now+kLasts,std::memory_order_release);
        }
        const View was=wanted.exchange(v,std::memory_order_relaxed);
        if(!(was==v)) changed.store(now,std::memory_order_relaxed);
        written.store(now,std::memory_order_relaxed);
        return was;
    }
    // The newest one that this camera has been written for.
    [[nodiscard]] View match(const unsigned char* camera,uint64_t now) const noexcept {
        const View newest=wanted.load(std::memory_order_relaxed);
        View best{};
        uint64_t last=0;
        for(const auto& s:slots){
            const auto until=s.until.load(std::memory_order_acquire);
            const View v=s.view.load(std::memory_order_acquire);
            if((until>=now || v==newest) && until>last && ours(camera,v)){   // the newest one also after a long picture
                best=v;
                last=until;
            }
        }
        return best;
    }
    // The same has been asked for in every picture of the last half second.
    [[nodiscard]] bool steady(uint64_t now) const noexcept {
        return wanted.load(std::memory_order_relaxed).columns && now-changed.load(std::memory_order_relaxed)>500 &&
               now-written.load(std::memory_order_relaxed)<100;
    }
};
inline Recent recent;
// The renderer has one set of the numbers, and the passes read it later on. If other pictures begin beside the cockpit's (a mirror, a
// second view: the AC in the parts menu of a pause), some passes would take the wrong ones: then no view is made narrower.
// It comes back when they have ended for certain: for some seconds every picture that begins has the angle of the cockpit's wide camera,
// and none begins more often than that camera is written. In doubt it stays wide: that costs time and no part of a picture. Each time it
// had to go, the wait is twice as long, so that a view that comes and goes does not take it along.
struct WideCamera { float vertical{}; uint32_t at{}; };
static_assert(std::atomic<WideCamera>::is_always_lock_free);
class Traffic {
public:
    static constexpr uint64_t kWait=3000,kGap=250;   // ms: alone for so long, and the longest time between two of its pictures
    static constexpr uint32_t kEnough=90;            // pictures in that time
private:
    uint32_t own{},other{};
    std::atomic<WideCamera> wide{};                   // the cockpit's, while nothing is narrow
    std::atomic<uint32_t> cameras{};
    uint64_t since{},last{};
    uint32_t begun{},from{};
    void quiet(float vertical,uint64_t now) noexcept {
        const auto c=wide.load(std::memory_order_acquire);
        const auto told=cameras.load(std::memory_order_relaxed);
        if(!(c.vertical>0) || uint32_t(now)-c.at>kGap || !(std::abs(vertical-c.vertical)<4e-5f)){ since=0; return; }
        if(!since || now-last>kGap){ since=now?now:1; begun=0; from=told; }
        last=now;
        if(++begun>told-from+3){ since=0; return; }   // twice a frame with the same angle: a mirror. 3: the camera may be ahead or behind
        if(now-since<wait() || begun<kEnough) return;
        since=0;own=other=0;
        several.store(false,std::memory_order_relaxed);
    }
public:
    std::atomic<uint32_t> others{},times{};          // since the start, for the log
    std::atomic<bool> several{};
    [[nodiscard]] uint64_t wait() const noexcept { return kWait<<std::min(std::max(times.load(std::memory_order_relaxed),1u)-1,4u); }
    // The cockpit's camera has been written, with the whole width because of `several`.
    void camera(float vertical,uint64_t now) noexcept {
        wide.store({vertical,uint32_t(now)},std::memory_order_release);
        cameras.fetch_add(1,std::memory_order_relaxed);
    }
    void picture(bool narrow,bool steady,float vertical=0,uint64_t now=0) noexcept {
        if(several.load(std::memory_order_relaxed)){ quiet(vertical,now); return; }
        if(!steady){own=other=0;return;}
        if(!narrow) others.fetch_add(1,std::memory_order_relaxed);
        ++(narrow?own:other);
        if(other>8){                                 // of 64 at most; at once, not at the end of them
            own=other=0;since=0;
            times.fetch_add(1,std::memory_order_relaxed);
            several.store(true,std::memory_order_relaxed);
        }
        else if(own+other>=64) own=other=0;
    }
};
inline Traffic traffic;
// The view's own word for "scaled", put back for a wide view: the game sets it once, not for every picture. Kept for each view
// that was changed, as two of them may come in turns. A view that was never changed is not written to.
class Marks {
    struct Entry { const unsigned char* view{}; unsigned char before{}; };
    std::array<Entry,16> all{};    // more than the game has; the oldest gives way
    size_t next{};
    Entry* find(const unsigned char* view) noexcept {
        for(auto& e:all) if(e.view==view) return &e;
        return nullptr;
    }
public:
    void narrow(unsigned char* view) noexcept {
        auto* e=find(view);
        if(!e){
            e=find(nullptr);
            if(!e) e=&all[next++%all.size()];
            *e={view,view[kScaled]};
        }
        else if(view[kScaled]!=1) e->before=view[kScaled];    // written by the game since
        view[kScaled]=1;
    }
    void wide(unsigned char* view) noexcept {
        auto* e=view?find(view):nullptr;
        if(!e) return;
        if(view[kScaled]==1) view[kScaled]=e->before;
        *e={};
    }
};
// `scales`: the renderer from +1004 on. The game writes four numbers, and makes the four behind them by the number at +102C
// (0x1422DC5A0). At times it reads its four, changes the first and writes them back (0x141277AF1): a sign may stand beside a number of
// its own, so each is looked at by itself. `game`: the four that the game itself had there last.
inline constexpr size_t kOutput=10;      // +102C, how large the output is to the buffers: 1 unless the window has another size
inline bool begin(unsigned char* view,const unsigned char* camera,float* scales,std::array<float,4>& game,View v,Marks& marks) noexcept {
    bool signs=false;
    for(size_t i=0;i<8;++i){
        const bool marked=scale(scales[i]).x>0;
        signs=signs || marked;
        if(i<4 && !marked) game[i]=scales[i];
    }
    if(view && ours(camera,v) && std::abs(scales[kOutput]-1)<1e-4f){
        std::fill_n(scales,8,sign(v));
        marks.narrow(view);
        return true;
    }
    marks.wide(view);
    if(signs) for(size_t i=0;i<4;++i){ scales[i]=game[i]; scales[i+4]=game[i]*scales[kOutput]; }
    return false;
}
inline bool shape(unsigned char* camera,View v) noexcept {
    float r;
    if(!ours(camera,v)) return false;
    std::memcpy(&r,camera+kRatio,4);
    if(!(r>1 && r<4)) return false;
    r*=float(v.part)/kSteps;
    std::memcpy(camera+kRatio,&r,4);
    return true;
}
template<class Registers> void beginning(Registers* r,void*) {
    static Marks marks;
    static std::mutex guard;       // once a picture; whichever threads begin them
    static std::array<float,4> game{1,1,1,1};
    auto* view=reinterpret_cast<unsigned char*>(r->r14);
    if(!view || !r->rbx) return;
    std::lock_guard lock(guard);
    const auto now=GetTickCount64();
    const auto* camera=reinterpret_cast<const unsigned char*>(r->r15);
    const bool thin=begin(view,camera,reinterpret_cast<float*>(r->rbx+kScales),game,recent.match(camera,now),marks);
    if(thin) narrowed.fetch_add(1,std::memory_order_relaxed);
    float vertical=0;
    if(camera) std::memcpy(&vertical,camera+kVertical,4);
    traffic.picture(thin,recent.steady(now),vertical,now);
}
template<class Registers> void scaling(Registers* r,void*) {
    const Scale xy=scale(r->xmm[6].f[0]);
    if(!(xy.x>0)) return;
    std::memcpy(reinterpret_cast<void*>(r->rsp+0x48),&xy,sizeof(xy));
    asked.fetch_add(1,std::memory_order_relaxed);
}
template<class Registers> void shaping(Registers* r,void*) {
    auto* camera=reinterpret_cast<unsigned char*>(r->r15);
    if(shape(camera,recent.match(camera,GetTickCount64()))) shaped.fetch_add(1,std::memory_order_relaxed);
}
} // namespace ac6::narrow
