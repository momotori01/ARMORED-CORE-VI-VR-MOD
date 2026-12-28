#pragma once
// The lens flares' fade is worked out once a frame, by the game's own run of it.
//
// The second eye is the frame's command lists run again (replay_stereo.cpp). For every flare the game runs a small compute
// shader, Ffx\CS_GXFfxtessellateLensFlare (one thread, one dispatch a flare): it looks up the flare's source in the depth
// picture and moves a kept value, colorRate in wDepthTestParam, one step towards "seen" or "hidden". The step is
// cs_elapsedTime / cs_fadeSec; the value is read back from the same buffer in the next frame (the game's own shader, read
// 2026-12-23: build/tmp/ws-perf/right-eye/shaders/CS_GXFfxtessellateLensFlare.txt, lines 505 to 560).
// Run again for the second eye, it takes a second step in the same frame: flares fade in and out twice as fast as in the
// game, and a source that one eye sees and the other does not pulls the value to and fro. The pass costs the second eye
// 0.11 to 0.15 ms (frame_cost tables of 2026-12-23, with whatever stands between its marks).
//
// Here the dispatches of that shader stay out of the second run, as those of the particle simulation do
// (ReplaySimulateOnce). The second eye draws its flares with the value the first eye's run left: the same brightness in
// both eyes. Barriers, state and everything else are recorded as before.
//
// AC6VR_FLARE_ONCE=0 as before (the first value, until the game has been looked at with it), 1 once a frame,
// 1a three seconds each in turn, to compare in one run.
#include <windows.h>
#include <atomic>
#include <cstdint>
#include <string_view>
#include "eye_history.hpp"
#include "light_level.hpp"

namespace ac6::flareonce {

inline constexpr int kFirst = 0;
inline const light::Own& own() {
    static const light::Own v = light::own(L"AC6VR_FLARE_ONCE", 1);
    return v;
}
// For the whole session: the pipelines are only looked at when this is not 0.
[[nodiscard]] inline int requested() { return own().value >= 0 ? own().value : kFirst; }
[[nodiscard]] constexpr bool use(int wish, bool turns, uint64_t milliseconds) {
    return wish > 0 && !(turns && milliseconds / 3000 % 2);
}

// By the shader's debug name, path and all: "..\Ffx\CS_GXFfxtessellateLensFlare.cpo.pdb". Not ...LensFlareClear, which
// sets the buffer up: twice does no harm there.
[[nodiscard]] constexpr bool isFlare(std::string_view name) {
    if (const auto at = name.find_last_of("/\\"); at != name.npos) name.remove_prefix(at + 1);
    return name.substr(0, name.find('.')) == "CS_GXFfxtessellateLensFlare";
}

// Compute pipelines of that shader: one or two, looked up at every pipeline change of the recording threads.
inline eyehistory::Pipelines pipelines;

inline std::atomic<bool> now{};                   // the lists that are recorded now leave the flares' fade out of the second eye
inline std::atomic<unsigned long long> left{};    // dispatches kept out of the second run, for the log
// Once a present, on the presenting thread. What holds for the lists recorded from now on.
inline bool frame(uint64_t milliseconds) {
    const bool on = use(requested(), own().turns, milliseconds);
    now.store(on, std::memory_order_relaxed);
    return on;
}

// One recording of one command list, with its shadow. Only the recording thread touches it.
struct List {
    bool flare{};   // the pipeline bound now is the flares' fade
};
// replay_stereo.cpp, at Reset, ClearState and SetPipelineState; with no pipeline (SetPipelineState1) nothing is bound.
inline void bound(List& l, const void* pipeline) { l.flare = pipeline && pipelines.has(pipeline); }
// replay_stereo.cpp, for Dispatch and ExecuteIndirect: true when the call must not be recorded for the second eye.
[[nodiscard]] inline bool leaveOut(const List& l) {
    if (!l.flare || !now.load(std::memory_order_relaxed)) return false;
    left.fetch_add(1, std::memory_order_relaxed);
    return true;
}

} // namespace ac6::flareonce
