#pragma once
// Which camera the picture of this present was drawn with.
//
// The game draws behind its own simulation: the picture in the back buffer at a present was not drawn with the camera
// written just before it, but with an earlier one (docs/marker_world.md, "The picture is a frame older"; measured in two
// missions on 2026-12-23: 13 to 17 ms at 75 Hz). Cabin, markers and the pose given to the headset must all be of the
// camera the picture has, or they slide over the world while head or AC turn: 2.7 degrees at 200 degrees a second.
//
// How many frames it is, is not assumed. The picture's own scene constants hold its camera (ReplayStereoSceneCameras in
// the changed replay_stereo.cpp), and the pairs written lately are compared with it. Where nothing can be read, the
// distance seen last is used.
//
//   Line::wrote()   once per present, first: what the game thread wrote since the present before
//   Line::find()    then: the pair of this picture
//   Line::ahead()   how many frames later than the next one a picture asked for now is shown: the head is predicted
//                   for that time (Display::start)
//
// AC6VR_PICTURE_POSE: 1 (or not set) as above, 0 the newest pair as before 42c, 2..60 changes between both every so many
// seconds, for a comparison in one run. The counts are logged in every case.
#include "stereo.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <utility>

// In the changed replay_stereo.cpp (CMakeLists.txt). Calls take(context, view, place) with the cameras of the frame's scene
// constants until it returns false: view = three rows (axis, offset), right, up and forward. Returns how many it gave.
namespace ervr { int ReplayStereoSceneCameras(void* context, bool (*take)(void*, const float*, const float*)); }

namespace ac6::picture {

// Radians, the widest of the three axes. Small angles only.
inline float turned(const Camera& a, const Camera& b) {
    const auto off = [](Vec x, Vec y) { const Vec d = minus(x, y); return std::sqrt(dot(d, d)); };
    return std::max({off(a.right, b.right), off(a.up, b.up), off(a.forward, b.forward)});
}
inline float moved(const Camera& a, const Camera& b) {
    const Vec d = minus(a.position, b.position);
    return std::sqrt(dot(d, d));
}

struct Tally {
    unsigned presents{};
    std::array<unsigned, 4> behind{};  // pictures drawn with the camera of 0, 1, 2, 3 and more presents before
    unsigned foreign{};                // drawn with none of ours: the game's own camera, or ours with something added
    unsigned unread{};                 // no scene constants in the frame, or no pair to compare them with
    unsigned mixed{};                  // more than one of our cameras in the constants of one picture
    float turn{}, shift{};             // the largest difference between the picture and the pair taken: radians, metres
    float lateTurn{}, lateShift{};     // and between the picture and the newest pair, which was taken before 42c
    float oddTurn{}, oddShift{};       // foreign pictures: how far the nearest of their cameras was from the usual pair, the largest
};
inline void text(const Tally& t, unsigned ahead, bool on, char* out, size_t size) {
    constexpr float deg = 57.29578f;
    std::snprintf(out, size, "Picture pose: on=%d presents=%u drawn 0/1/2/3+ cameras before=%u/%u/%u/%u foreign=%u unread=%u "
        "ahead=%u | pair off the picture max %.4f deg %.4f m, the newest pair max %.3f deg %.3f m | mixed=%u, none of ours: "
        "nearest max %.3f deg %.3f m", int(on), t.presents,
        t.behind[0], t.behind[1], t.behind[2], t.behind[3], t.foreign, t.unread, ahead,
        t.turn * deg, t.shift, t.lateTurn * deg, t.lateShift, t.mixed, t.oddTurn * deg, t.oddShift);
}

struct Found {
    std::optional<Pair> pair;  // as it was written; Pair::shownAt() gives it the time of this present
    bool eye{};                // the picture is one of our eyes, with or without its pair: never a flat menu
    int behind{-1};            // presents since it was written, -1 unknown
};

class Line {
public:
    static constexpr unsigned kept = 8, furthest = 3;
private:
    // A camera is taken for a pair's within these; the nearest one wins. The game's own camera is metres away.
    static constexpr float nearTurn = .01f, nearShift = .1f;
    // Pairs this close to each other are the same picture: the usual distance decides (a head that holds still).
    static constexpr float same = 2e-4f;
    // Cameras that agree, cameras looked at. All scene blocks of a picture have one camera (161 runs, some 400000 frames of
    // the replay's own count: none ever stood elsewhere). Should they differ after all, up to `most` of them vote.
    static constexpr unsigned enough = 6, most = 96;

    struct Entry { bool eye{}; std::optional<Pair> pair; };
    std::array<Entry, kept> ring{};
    unsigned newest{}, usual{1}, other{}, agreed{};
    Tally counts;

    Entry& at(unsigned behind) { return ring[(newest + kept - behind) % kept]; }
    static float score(const Camera& a, const Camera& b) {
        const float t = turned(a, b), m = moved(a, b);
        return t <= nearTurn && m <= nearShift ? t + m * (nearTurn / nearShift) : -1.f;  // NaN: -1
    }
    struct Owner { int behind{-1}; float off{}; bool clear{}; };  // clear: no other pair would do
    Owner whose(const Camera& c) {
        std::array<float, kept> off;
        float best = 1;
        for (unsigned i = 0; i < kept; ++i) {
            const auto& e = at(i);
            off[i] = e.pair ? score(e.pair->eye[0].camera, c) : -1.f;
            if (off[i] >= 0) best = std::min(best, off[i]);
        }
        int found = -1;
        unsigned like = 0;
        for (unsigned i = 0; i < kept; ++i) {
            if (off[i] < 0 || off[i] > best + same) continue;
            ++like;
            const auto far_ = [&](int k) { return std::abs(k - int(usual)); };
            if (found < 0 || far_(int(i)) < far_(found)) found = int(i);
        }
        return {found, found < 0 ? 0 : off[size_t(found)], like == 1};
    }
    void learn(unsigned behind) {
        if (behind == usual) { agreed = 0; return; }
        if (behind != other) { other = behind; agreed = 0; }
        if (++agreed >= 8) { usual = behind; agreed = 0; }
    }
public:
    void wrote(const std::optional<Pair>& pair, bool eye) {
        newest = (newest + 1) % kept;
        ring[newest] = {eye, pair};
    }
    [[nodiscard]] bool any() const {
        return std::any_of(ring.begin(), ring.end(), [](const Entry& e) { return e.eye || e.pair; });
    }
    // scan(take): calls take(camera) for the cameras of the picture's scene constants until it returns false.
    // `match` false: the newest pair, whatever the picture has. It is counted all the same.
    template <class Scan>
    Found find(Scan&& scan, bool match = true) {
        std::array<unsigned, kept> votes{};
        std::array<std::pair<float, Camera>, kept> by{};  // the nearest camera of each
        unsigned looked = 0, hits = 0, sure = 0;
        float odd = 10, oddShift = 0;  // the camera nearest to the usual pair, should none match
        if (!any()) return {};
        if (std::any_of(ring.begin(), ring.end(), [](const Entry& e) { return e.pair.has_value(); })) scan([&](const Camera& c) {
            ++looked;
            if (const Owner o = whose(c); o.behind >= 0) {
                const auto i = size_t(o.behind);
                if (!votes[i]++ || o.off < by[i].first) by[i] = {o.off, c};
                sure += o.clear;
                if (++hits >= enough && votes[i] == hits) return false;
            } else if (const auto& e = at(usual).pair; e && !hits) {
                if (const float t = turned(e->eye[0].camera, c); t < odd) odd = t, oddShift = moved(e->eye[0].camera, c);
            }
            return looked < most;
        });
        ++counts.presents;
        const auto top = unsigned(std::max_element(votes.begin(), votes.end()) - votes.begin());
        Found out;
        if (hits) {
            out = {at(top).pair, true, int(top)};
            ++counts.behind[std::min(top, furthest)];
            counts.mixed += votes[top] != hits;
            if (sure == hits) learn(std::min(top, furthest));
            if (const auto& late = at(0).pair) {
                counts.lateTurn = std::max(counts.lateTurn, turned(late->eye[0].camera, by[top].second));
                counts.lateShift = std::max(counts.lateShift, moved(late->eye[0].camera, by[top].second));
            }
        } else if (looked) {
            // Not one of ours, or ours with something the game put on top (a shake) after it was read back. The pair of the
            // usual distance is nearer to it than no picture at all; where the write was missed there is none.
            ++counts.foreign;
            if (odd < 10) counts.oddTurn = std::max(counts.oddTurn, odd), counts.oddShift = std::max(counts.oddShift, oddShift);
            out = {at(usual).pair, at(usual).eye, -1};
        } else {
            ++counts.unread;
            out = {at(usual).pair, at(usual).eye, -1};
        }
        if (!match) out = {at(0).pair, at(0).eye, 0};
        if (hits && out.pair) {
            counts.turn = std::max(counts.turn, turned(out.pair->eye[0].camera, by[top].second));
            counts.shift = std::max(counts.shift, moved(out.pair->eye[0].camera, by[top].second));
        }
        return out;
    }
    [[nodiscard]] unsigned ahead() const { return usual; }
    Tally take() { return std::exchange(counts, {}); }
};

// AC6VR_PICTURE_POSE as a number, -1 not set.
constexpr bool matching(int set, uint64_t now) {
    return set >= 2 && set <= 60 ? now / (uint64_t(set) * 1000) % 2 != 0 : set != 0;
}

} // namespace ac6::picture
