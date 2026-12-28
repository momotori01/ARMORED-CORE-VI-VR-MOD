#pragma once
// What the cabin hides of the world outside: everything below its rim. A marker behind the instrument
// panel is inside the eye's picture and still not to be seen.
//
// The rim is one closed line in cabin metres (y up, z towards the nose): the hood of the centre display,
// the outer edges of the two side consoles, the walls beside the seat, the back of the seat. Taken from
// the stock mesh (cockpit.ac6mesh, without the sticks) all the way round the eye point, and compared with
// the mesh from seven places of the head: they differ in at most 2 % of the directions, all of them next
// to the rim. The pilot's hands and legs and the arms of the AC are not in it. docs/marker_world.md.
#include "controls.hpp"
#include <array>

namespace ac6::cabinrim {
inline constexpr std::array<Vec, 18> line{{
    {0, .785f, .711f},        {.146f, .783f, .641f},    {.318f, .692f, .547f},    {.400f, .676f, .505f},   {.490f, .549f, .394f},
    {.554f, .587f, .080f},    {.582f, .895f, -.503f},   {.548f, 1.050f, -.636f},  {.389f, 1.417f, -.815f}, {0, 1.485f, -.837f},
    {-.389f, 1.417f, -.815f}, {-.548f, 1.050f, -.636f}, {-.582f, .895f, -.503f},  {-.554f, .587f, .080f},  {-.490f, .549f, .394f},
    {-.400f, .676f, .505f},   {-.318f, .692f, .547f},   {-.146f, .783f, .641f},
}};
// Whether the cabin stands between an eye at `from` and what lies in the direction `to`, both in cabin
// space. `slack`: how far below the rim still counts as in the open, as a tangent.
[[nodiscard]] inline bool hides(Vec from, Vec to, float slack = 0) noexcept {
    if (!finite(from) || !finite(to)) return false;
    const float flat = std::sqrt(to.x * to.x + to.z * to.z);
    for (size_t i = 0; i < line.size(); ++i) {
        const Vec &a = line[i], &b = line[(i + 1) % line.size()];
        const float nx = b.x - a.x, nz = b.z - a.z, ox = a.x - from.x, oz = a.z - from.z;
        const float det = to.x * nz - to.z * nx;
        if (std::abs(det) < 1e-9f) continue;
        const float t = (ox * nz - oz * nx) / det, u = (ox * to.z - oz * to.x) / det;
        if (t > 0 && u >= 0 && u <= 1 && from.y + t * (to.y + slack * flat) < a.y + u * (b.y - a.y)) return true;
    }
    return false;
}
// The same for a point of the world and one eye.
[[nodiscard]] inline bool hides(const Eye& eye, Vec point, float slack = 0) noexcept {
    const auto &o = eye.optical, &c = eye.cabin;
    const Vec to = minus(point, o.position);
    const Vec in = plus(plus(scale(c.right, dot(to, o.right)), scale(c.up, dot(to, o.up))), scale(c.forward, dot(to, o.forward)));
    return hides(plus(c.position, eyePoint), in, slack);
}
}  // namespace ac6::cabinrim
