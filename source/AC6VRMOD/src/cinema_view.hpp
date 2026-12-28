#pragma once
// The opening a cutscene of the game is seen through in the headset, and the camera its picture is drawn with (BACKLOG 199, docs/body_camera.md "演出の窓").
//
// Until 42u3 the opening had exactly the lens of the game's camera. A scene goes from cut to cut between 7 and 100 degrees across; on the monitor every one of them fills the same
// screen, here a telephoto shot was a small hole in the black with the AC as far away as it really is: "from cut to cut the view went further away, until the launch from the catapult".
//   the opening   never smaller than a film is: 70 degrees across. A wider lens is seen as wide as it is, as before
//   the scene     behind it is nearer by as much as the opening is wider than the lens. What is seen is the game's space with its way ahead shortened: a thing keeps its true size and
//                 stands closer, both eyes and a head that moves see one and the same such space, and nothing of a cut goes on into the next: all of it is of this lens alone
//   the camera    looks along the game's own one and not along the head: the picture has its points where the opening is, 1.4 times the lens and not all that the head could see.
//                 It is rolled by a degree, which the way back to the eyes undoes. By that a picture drawn with it is told from one that was drawn with the game's own camera, which
//                 otherwise stands three centimetres beside it (picture_pose.hpp)
// All of it is linear in the eye's picture, so Eye::warp and CinemaMask hold it to the point.
#include "stereo.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <utility>

namespace ac6::cinemaview {
inline constexpr float kMetres = 2;          // to the plane of the opening, as in projectCinema
inline constexpr float kAcross = .7f;        // half of the smallest opening, tangent: a film, 2.8 m across at two metres
inline constexpr float kMargin = 1.4f;       // of the picture around the lens, for a head that moves. More only when it leans further
inline constexpr float kMost = 4;
inline constexpr float kRoll = .02f;         // radians, twice what picture::Line takes for the same camera
inline constexpr float kNarrowest = .03f;    // radians from the top to the bottom. The game's narrowest cut has .068

inline std::atomic<bool> wanted{};           // the newest camera is one for a cutscene

// How many times nearer. 1 for a lens as wide as the opening, or wider.
[[nodiscard]] inline float nearer(float verticalFov, float aspect) noexcept {
    const float across = std::tan(.5f*verticalFov)*aspect;
    return across > 0 && std::isfinite(across) ? std::max(1.f, kAcross/across) : 1.f;
}

// For a pair of Seat::locate over the game's camera `base`, with its lens. False: left as it was.
inline bool apply(Pair& pair, const Camera& base, float verticalFov, float aspect) noexcept {
    const float up = std::tan(.5f*verticalFov), across = up*aspect;
    if (!(verticalFov >= kNarrowest && verticalFov < 3.f && aspect > .2f && aspect < 5.f) || !base.usable()) return false;
    const float m = nearer(verticalFov, aspect), c = std::cos(kRoll), s = std::sin(kRoll);
    // From the axes of the opening (right, up, ahead) to those of the camera.
    const auto into = [&](Vec v) { v.x /= m; v.y /= m; return Vec{c*v.x + s*v.y, c*v.y - s*v.x, v.z}; };
    // How much of the lens both eyes see through the opening: 1 is all of it and no more.
    float need = 1;
    for (const auto& e : pair.eye) for (const float x : {-1.f, 1.f}) for (const float y : {-1.f, 1.f}) {
        const Vec o = e.cabin.position, r = into({x*m*across*kMetres - o.x, y*m*up*kMetres - o.y, kMetres - o.z});
        if (!finite(r)) return false;
        need = r.z > .1f ? std::max({need, std::abs(r.x)/(across*r.z), std::abs(r.y)/(up*r.z)}) : kMost;
    }
    need = std::min(need, kMost);
    const float wide = need*1.02f <= kMargin ? kMargin : std::min(kMost, std::ceil(need*10.2f)*.1f);
    const Vec right = plus(scale(base.right, c), scale(base.up, s)), over = minus(scale(base.up, c), scale(base.right, s));
    pair.tanY = wide*up;
    pair.tanX = wide*across;
    pair.opening = 2*std::atan(m*up);
    pair.sight = std::min(1.f, std::ceil(20*need/wide)*.05f);
    for (auto& e : pair.eye) {
        const Vec o = e.cabin.position;
        e.camera = {right, over, base.forward, plus(base.position, scale(plus(plus(scale(base.right, o.x), scale(base.up, o.y)), scale(base.forward, o.z*m)), e.units))};
        const auto column = [&](int at, Vec ray) {
            const Vec r = into(ray);
            e.warp[at] = .5f*(r.z + r.x/pair.tanX);
            e.warp[at + 1] = .5f*(r.z - r.y/pair.tanY);
            e.warp[at + 2] = r.z;
        };
        column(0, plus(e.cabin.forward, plus(scale(e.cabin.right, e.l), scale(e.cabin.up, e.u))));
        column(4, scale(e.cabin.right, e.r - e.l));
        column(8, scale(e.cabin.up, e.d - e.u));
    }
    return true;
}
// The part of the picture that is seen through the opening, as an Eye::warp: for unseen::Rates. It stays while the head turns, so one set of rates does for a scene.
[[nodiscard]] inline std::array<float, 12> seen(const Pair& pair) noexcept {
    const float from = .5f - .5f*pair.sight;
    return {from, from, 1, 0, pair.sight, 0, 0, 0, 0, pair.sight, 0, 0};
}

// One line for a cut: what the lens was, what was seen, where the eyes were. The numbers of a run are the proof that every cut begins at the right place.
class Watch {
    Camera base{};
    float lens{};
    bool any{};
public:
    struct Seen { unsigned frames{}; float lens[2]{1e3f, 0}, shown[2]{1e3f, 0}, nearer{}, off{}, wide{}; } now;
    unsigned cuts{};
    // True with the first frame of a cut: `before` is what the one before it had.
    bool add(const Camera& camera, float verticalFov, float aspect, const Pair& pair, Seen& before) noexcept {
        const Vec way = minus(camera.position, base.position);
        const float turn = dot(camera.forward, base.forward), across = std::tan(.5f*verticalFov)*aspect;
        const bool cut = !any || turn < .995f || dot(way, way) > 9 || !(std::abs(across/lens - 1) < .1f);
        any = true;
        base = camera;
        lens = across;
        if (cut) { before = now; now = {}; ++cuts; }
        const float m = nearer(verticalFov, aspect), degrees = 114.59156f;
        const float is = std::atan(across)*degrees, as = std::atan(std::tan(.5f*pair.opening)*aspect)*degrees;
        const Vec mid = minus(scale(plus(pair.eye[0].camera.position, pair.eye[1].camera.position), .5f), camera.position);
        const Vec o{dot(mid, camera.right), dot(mid, camera.up), dot(mid, camera.forward)/m};
        ++now.frames;
        now.lens[0] = std::min(now.lens[0], is); now.lens[1] = std::max(now.lens[1], is);
        now.shown[0] = std::min(now.shown[0], as); now.shown[1] = std::max(now.shown[1], as);
        now.nearer = std::max(now.nearer, m);
        now.off = std::max(now.off, std::sqrt(dot(o, o))/pair.eye[0].units);
        now.wide = std::max(now.wide, pair.tanX/across);
        return cut;
    }
    // After the last one: true once, with what it had.
    bool end(Seen& before) noexcept { return std::exchange(any, false) && (before = std::exchange(now, {}), true); }
};
}  // namespace ac6::cinemaview
