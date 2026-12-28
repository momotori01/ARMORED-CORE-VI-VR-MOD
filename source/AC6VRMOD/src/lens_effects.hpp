#pragma once
// Three effects of the game's last picture steps belong to a camera, not to eyes. In a headset they turn with the head
// and lie differently in each eye. From the seat they are left out:
// - red and blue drawn apart towards the rim (2.8 pixels at the edge of 2560x1440, measured)
// - the darker corners
// - the blur outwards from the middle while boosting. It takes the own shoulders with it, which stand still to the eye.
//
// AC6 1.09: 0x14230ADD0(tone map step, settings) copies the settings of the scene into the step for every picture:
// +0x108 whether red and blue are drawn apart, +0x10C and +0x110 how far, +0x138 the strength of the dark corners
// (names from the game's own debug menu at 0x142306C90). The hook at its last instruction writes the two after the
// game has. 0x14130E6B0(blur step, four numbers, ...) takes the blur: the third number is its strength, and the step
// is not drawn at 0 (0x14130E6E0; docs/screen_effects_vr.md). Its one caller keeps the four on its own stack and never
// reads them again. The hook at the entry sets the strength to 0. Nothing has to be given back: without a fresh want
// the game's next copy is the game's own.
//
// Without a word the blur alone is left out, in the headset: the user saw it as a depth of field on everything far away (178),
// for the cabin stays sharp in front of it. On the monitor it stays. In a recorded check the key F9 gives it back (xr.cpp).
// AC6VR_LENS_EFFECTS=1 leaves all three out, 1a three seconds out, three seconds as the game has it, 2 only the
// colours, 3 only the blur. 0: not hooked at all.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <cstring>

namespace ac6::lenseffects {
inline constexpr uintptr_t kFunction=0x230add0,kSite=0x230ae7e;
// From the first instruction to the return.
inline constexpr unsigned char kBytes[]={
    0x80,0xb9,0x88,0x07,0x00,0x00,0x00,0x0f,0x85,0xa7,0x00,0x00,0x00,0x8b,0x02,0x89,0x41,0x40,0x8b,0x42,0x04,0x89,0x41,0x60,
    0x8b,0x42,0x08,0x89,0x41,0x64,0x8b,0x42,0x0c,0x89,0x41,0x68,0x8b,0x42,0x10,0x89,0x41,0x6c,0x83,0x7a,0x14,0x00,0x0f,0x95,
    0xc0,0x88,0x41,0x78,0x8b,0x42,0x18,0x89,0x81,0x80,0x00,0x00,0x00,0x8b,0x42,0x1c,0x89,0x81,0x84,0x00,0x00,0x00,0x8b,0x42,
    0x20,0x89,0x41,0x7c,0x8b,0x42,0x24,0x89,0x81,0x88,0x00,0x00,0x00,0x8b,0x42,0x28,0x89,0x81,0x8c,0x00,0x00,0x00,0x8b,0x42,
    0x2c,0x89,0x81,0x90,0x00,0x00,0x00,0x0f,0xb6,0x42,0x30,0x88,0x81,0x94,0x00,0x00,0x00,0x83,0x7a,0x34,0x00,0x0f,0x95,0xc0,
    0x88,0x81,0x08,0x01,0x00,0x00,0x8b,0x42,0x38,0x89,0x81,0x0c,0x01,0x00,0x00,0x8b,0x42,0x3c,0x89,0x81,0x10,0x01,0x00,0x00,
    0x8b,0x42,0x40,0x89,0x81,0x38,0x01,0x00,0x00,0x8b,0x42,0x44,0x89,0x81,0x3c,0x01,0x00,0x00,0x8b,0x42,0x48,0x89,0x81,0x40,
    0x01,0x00,0x00,0x8b,0x42,0x4c,0x89,0x81,0x44,0x01,0x00,0x00,0xc3};
static_assert(sizeof(kBytes)==0xb5 && kSite-kFunction==sizeof(kBytes)-7);
inline constexpr size_t kApart=0x108,kNear=0x10c,kFar=0x110,kCorners=0x138;
inline constexpr uintptr_t kBlurSite=0x130e6b0;
inline constexpr unsigned char kBlurBytes[]={
    0x0f,0x28,0x02,0x0f,0x11,0x81,0xe0,0x00,0x00,0x00,0x41,0x0f,0x28,0x00,0x0f,0x11,0x81,0xf0,0x00,0x00,0x00,
    0x41,0x0f,0x28,0x01,0x0f,0x11,0x81,0x00,0x01,0x00,0x00,0xc3};
inline constexpr size_t kStrength=8;
inline constexpr uint64_t kFresh=250;   // ms: the seat asks with every camera of the game

enum Level { off,all,turns,colours,blur };
[[nodiscard]] inline Level level(const wchar_t* v) noexcept {
    return !v?off:!wcscmp(v,L"1")?all:!wcscmp(v,L"1a")?turns:!wcscmp(v,L"2")?colours:!wcscmp(v,L"3")?blur:off;
}
inline constexpr Level kFirst=blur;          // nothing was said
[[nodiscard]] inline Level given(const wchar_t* v,unsigned long n) noexcept { return !n?kFirst:n<4?level(v):off; }
inline Level requested() {
    static const Level l=[]{
        wchar_t v[4]{};
        const auto n=GetEnvironmentVariableW(L"AC6VR_LENS_EFFECTS",v,4);
        return given(v,n);
    }();
    return l;
}
inline std::atomic<uint64_t> asked{};        // when the seat last drew
inline std::atomic<uint32_t> pictures{};     // left out since the start
struct Seen { float nearest{},farthest{},corners{}; };
inline std::atomic<uint32_t> told{};         // the game's own numbers, once
inline Seen seen{};
inline std::atomic<float> blurred{};         // the first blur left out: its strength

// vr: the picture goes to a headset. On the monitor the game keeps all of it.
inline void seat(uint64_t now,bool vr) noexcept { asked.store(vr?now:0,std::memory_order_relaxed); }

// The key of a recorded check: the game's own blur, or none again. Returns whether it is left out now.
inline std::atomic<bool> games{};
inline bool next() noexcept {
    const bool now=!games.load(std::memory_order_relaxed);
    games.store(now,std::memory_order_relaxed);
    return !now;
}

// AC6VR_ZOOM_BLUR=a (test runs): the key by itself, every three seconds: none, then the game's.
[[nodiscard]] inline bool swings() {
    static const bool s=[]{ wchar_t v[4]{};return GetEnvironmentVariableW(L"AC6VR_ZOOM_BLUR",v,4)==1 && v[0]==L'a'; }();
    return s;
}
inline void swing(bool wantedToo,uint64_t now) noexcept { if(wantedToo) games.store(now/3000%2!=0,std::memory_order_relaxed); }

inline bool wanted(Level l,uint64_t now,uint64_t from) noexcept {
    return l!=off && from && now-from<=kFresh && !(l==turns && now/3000%2);
}
// The step right after the game has copied its settings. False: left as it is.
inline bool leave(unsigned char* step,Level l,uint64_t now,uint64_t from) noexcept {
    if(!step || l==blur || !wanted(l,now,from)) return false;
    if(!told.load(std::memory_order_relaxed)){
        std::memcpy(&seen.nearest,step+kNear,4);
        std::memcpy(&seen.farthest,step+kFar,4);
        std::memcpy(&seen.corners,step+kCorners,4);
        told.store(step[kApart]?2u:1u,std::memory_order_release);
    }
    step[kApart]=0;
    const float none=0;
    if(l!=colours) std::memcpy(step+kCorners,&none,4);
    return true;
}
template<class Registers> void copied(Registers* r,void*) {
    if(leave(reinterpret_cast<unsigned char*>(r->rcx),requested(),GetTickCount64(),asked.load(std::memory_order_relaxed)))
        pictures.fetch_add(1,std::memory_order_relaxed);
}
// The four numbers on their way into the blur step. False: left as they are.
inline bool still(unsigned char* four,Level l,uint64_t now,uint64_t from) noexcept {
    if(!four || l==colours || games.load(std::memory_order_relaxed) || !wanted(l,now,from)) return false;
    float strength;
    std::memcpy(&strength,four+kStrength,4);
    if(!(strength>0)) return false;
    float none=0;
    std::memcpy(four+kStrength,&none,4);
    blurred.compare_exchange_strong(none,strength,std::memory_order_release,std::memory_order_relaxed);
    return true;
}
template<class Registers> void blurring(Registers* r,void*) {
    swing(swings(),GetTickCount64());
    still(reinterpret_cast<unsigned char*>(r->rdx),requested(),GetTickCount64(),asked.load(std::memory_order_relaxed));
}
} // namespace ac6::lenseffects
