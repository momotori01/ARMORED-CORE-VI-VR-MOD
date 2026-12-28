#pragma once
// The game's HUD on the display of the cabin (BACKLOG 112 and 117): drawn into the picture of each eye after the world and
// before the cabin. So the instruments, the desks, the frame, the levers and the pilot stand in front of it, as they do in
// front of the world. Until 42l it was a layer of its own over the finished eyes, two metres ahead: the compass was seen
// through the instrument panel, and each eye saw the FCS circle beside the enemy that it lies on, 1.8 degrees apart.
//
//   the board    all of the HUD, as large as before in each eye and 50 m away. 64 mm between the eyes are 0.07 degrees there.
//   the circle   and all that hangs on it: where the AC aims (hud_aim.hpp, BACKLOG 127), the rest of the board stays. While it is behind
//                the instruments, marks on their edge point down to it.
//   the strips   the compass over the lines of the COM, and the red "ACS LOAD LIMIT" under the circle, going with it. At the game's own places they
//                lie behind the instruments. In 42m the compass was on the display itself, over the instruments: nearer than
//                their far edge and yet hidden by it when the pilot leaned forward (BACKLOG 130). Now it is as far as the board.
//   the gauges   that the instruments show (panel_mask.hpp) are left out of the board.
//
// A page of the game (its menu, a lesson, a scene seen from the seat) stays a layer, to be read to its last line; raised()
// lifts it off the instruments.
#include "ac6_blit.h"
#include "controls.hpp"
#include "hud_aim.hpp"
#include "hud_assist.hpp"
#include "hud_stage.hpp"
#include "panel_mask.hpp"
#include "stereo.hpp"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>

namespace ac6::hudglass {
inline constexpr float kFar = 50.f;     // metres
// Where a strip is in the picture, in shares of the stage: left, top, right, bottom; and its lower end on the board: tangent of the
// angle to straight ahead.
struct Strip { std::array<float, 4> of; float sill; };
// The compass with the marks on it (desktop_view.hpp: from 400 pictures in play): from 17.6 to 20.8 degrees up, over all that the
// game writes over the circle, from the top: the COM with two lines of what it says (17.5 to 13.1 degrees), the time limit (14.2 to
// 12.3) and "LOWER AREA LIMIT" (12.6 to 11.2). Nothing of the cabin is there, from no place of the seat.
inline constexpr Strip compass{{.228f, .893f, .772f, .972f}, .318f};
// The gauges of up to three bosses beside each other, the top of the game's picture (desktop_view.hpp): over the compass, 3.5 degrees
// higher than they were.
inline constexpr Strip bosses{{0, 0, 1, .0981f}, .384f};
// "ACS LOAD LIMIT" and the frame that grows from it (the headset's recordings of 2026-12-24: .366 .796 .634 .843), under the circle at
// rest, which ends 5.5 degrees below, and going with it. The gauge inside of the frame is on the instruments.
inline constexpr Strip alarm{{.355f, .785f, .645f, .847f}, -.157f};
// What the game has below the circle: the arc of an attack from behind, the prompt of ACCESS with its line, and how far an access is.
// At its own place, going with the circle as well.
inline constexpr Strip under{{.355f, .713f, .645f, .784f}, -.2237f};
inline constexpr std::array strips{compass, bosses, alarm, under};
// The top of the circle's own part: the arc of an attack from ahead (.216 to .282) and "LOWER AREA LIMIT". It goes with the circle, but not behind the
// instruments. Below its lower end the next is the arc over an enemy, .3176.
inline constexpr std::array<float, 4> front{.39f, .2134f, .61f, .30f};
// The circle with its arcs, as it goes in the picture by itself (hud_sight_hold.hpp): its box, and the middle at rest. The box ends between
// the digits of the time limit, which stay (.191 to .2133), and "LOWER AREA LIMIT" (.2133 to .2486). The glow of an attack from ahead
// begins at .225, the arcs over a circle that the game holds at its highest at .223; that circle at its lowest ends at .712.
// Further to the sides only while something of the circle is there (sides() below): a lesson lists its steps on the left, .19 and more to the
// end of the letters and .30 to the end of the ground under them, from .538 down.
inline constexpr std::array<float, 4> circle{.302f, .2134f, .698f, .713f};
inline constexpr float circleRest = 517.24f / 1080;
// The two halves of the frame of the target assist with the circle at rest (arcs .2398 to .2852 and .7141 to .7617, .1736 to .7847). They reach
// between what is to be read there: the end of the AP's digits (.250, from .785 down) and of the longest second line of the COM. What of them
// is over and under the circle's box are four parts of their own, and go only while the frame is there.
inline constexpr std::array<std::array<float, 4>, 2> frame{{{.2365f, .168f, .290f, .786f}, {.710f, .168f, .7655f, .786f}}};
// How far the circle's part reaches to the left and to the right. The circle that the game has beside its rest, from `least` to `most` over the last
// pictures, shares of the width, goes whole (166 of 1920 to each side), and so does the frame while it is there, with the arcs that fly out to it and
// back. Until 42n both were cut at .302 and .698, and what was cut off stayed behind (BACKLOG 153).
[[nodiscard]] inline std::array<float, 2> sides(float least, float most, bool framed) noexcept {
    const float l = framed ? frame[0][0] + std::clamp(least, -.06f, .06f) : 1, r = framed ? frame[1][2] + std::clamp(most, -.06f, .06f) : 0;
    return {std::max(.17f, std::min({circle[0], l, .4f + least})), std::min(.83f, std::max({circle[2], r, .6f + most}))};
}
// Over the edge of the instruments a strip under the circle is lifted until all of it is seen. How far from its place, radians. `over`: what
// else stands on the edge.
[[nodiscard]] inline float lift(Vec home, hudaim::Look at = {}, const Strip& strip = alarm, float over = 0) noexcept {
    return std::max(at.up, hudaim::horizon(home, at.side) + .5f * hudaim::kDegree + over - std::atan(strip.sill));
}
// The marks on the edge, that point down to a circle behind the instruments: a ladder that goes with the aim, a quarter as fast, so that it
// moves as soon as the pilot begins to come back; and the nearer the circle is, the lower it is.
struct Ladder {
    static constexpr float rung = 1.05f * hudaim::kDegree, pace = .25f, whole = 40 * hudaim::kDegree;
    float show{}, tall{}, first{};      // how much of it is seen; its height, and the height of the lowest rung over the edge, radians
    explicit Ladder(const hudaim::Spot& s) noexcept {
        show = hudaim::smooth((s.below + 1 * hudaim::kDegree) / (4 * hudaim::kDegree));
        tall = rung * (1.2f + 2 * std::clamp(s.below / whole, 0.f, 1.f));
        const float at = s.at.up * pace / rung;
        first = (at - std::floor(at)) * rung;
    }
    [[nodiscard]] float seen(float high) const noexcept { return show * hudaim::smooth(high / (.4f * rung)) * hudaim::smooth((tall + .4f * rung - high) / (.4f * rung)); }
    [[nodiscard]] float room() const noexcept { return show * (tall + .9f * rung); }
};
// What is under the circle, and the warning, with the circle there: over the instruments, and over the ladder. With the circle out of sight
// the warning is lifted as far as the other, or they would lie on each other there.
// Over both what warns of an attack from ahead.
struct Lifts { float under{}, alarm{}, front{}; };
[[nodiscard]] inline Lifts lifts(Vec home, const hudaim::Spot& s) noexcept {
    const Ladder l(s);
    const float low = lift(home, s.at, under, l.room()), own = lift(home, s.at, alarm, l.room());
    const float warn = own + (low - own) * l.show, high = std::atan(alarm.sill + (alarm.of[3] - alarm.of[1]) * .7875f), foot_ = std::atan((1 - 2 * front[3]) * .39375f);
    return {low, warn, std::max(s.at.up, low + high + .4f * hudaim::kDegree - foot_)};
}
// The lower edge of a page of the game: 14.5 degrees. It hangs two metres ahead.
inline constexpr float foot = -.2586f;

struct Board { XrPosef pose{}; XrExtent2Df size{}; };
// The same board further away from the recentred head (two metres behind `panel`), as large as before for the eye.
[[nodiscard]] inline Board away(const XrPosef& panel, Board b, float metres = kFar) noexcept {
    const Vec head = plus(panel.position, rotate(panel.orientation, {0, 0, 2}));
    const Vec to = minus(b.pose.position, head);
    const float ahead = dot(to, rotate(panel.orientation, {0, 0, -1})), k = ahead > .1f ? metres / ahead : 1.f;
    b.pose.position = plus(head, scale(to, k));
    b.size = {b.size.width * k, b.size.height * k};
    return b;
}
// The same board, turned up about the recentred head until its lower edge is at the foot.
[[nodiscard]] inline Board raised(const XrPosef& panel, Board b) noexcept {
    const Vec head = plus(panel.position, rotate(panel.orientation, {0, 0, 2}));
    const Vec to = rotate(inverse(panel.orientation), minus(b.pose.position, head));    // x right, y up, z back
    if (!(to.z < -.1f)) return b;
    const float up = std::atan(foot) - std::atan((to.y - .5f * b.size.height) / -to.z);
    if (!(up > 0)) return b;
    const Rot p = panel.orientation;
    const float s = std::sin(.5f * up), c = std::cos(.5f * up);
    b.pose.position = plus(head, rotate(p, rotate({s, 0, 0, c}, to)));
    b.pose.orientation = {p.x * c + p.w * s, p.y * c + p.z * s, p.z * c - p.y * s, p.w * c - p.x * s};      // p * (s, 0, 0, c)
    return b;
}

struct Vertex { float clip[4], uv[2], show{1}; };
// An eye: a place, three axes and the tangents of its edges.
struct Lens {
    Vec at{}, right{}, up{}, ahead{};
    float l{}, r{}, u{}, d{};
    [[nodiscard]] Vertex see(Vec p, float s, float t) const noexcept {
        const Vec to = minus(p, at);
        const float x = dot(to, right), y = dot(to, up), w = dot(to, ahead);
        return {{(2 * x - (r + l) * w) / (r - l), (2 * y - (u + d) * w) / (u - d), .5f * w, w}, {s, t}};
    }
};
[[nodiscard]] inline Lens inRoom(const Eye& e) noexcept {     // XR metres
    const auto& q = e.view.pose.orientation;
    return {e.view.pose.position, rotate(q, {1, 0, 0}), rotate(q, {0, 1, 0}), rotate(q, {0, 0, -1}), e.l, e.r, e.u, e.d};
}
// Two triangles of a cell whose corners are a b (upper) and c d.
inline Vertex* cell(Vertex* out, const Vertex& a, const Vertex& b, const Vertex& c, const Vertex& d) noexcept {
    for (const auto* v : {&a, &b, &c, &c, &b, &d}) *out++ = *v;
    return out;
}

class Glass {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots = 3;            // the blitter's ring
    static constexpr int across = 48;           // cells of the compass, which gives way to the circle
    static constexpr UINT marks = 11, most = 6 * (12 + across) + 12 * marks;
    static constexpr size_t holesMost = std::tuple_size_v<decltype(PanelMask::source)> + strips.size() - 1 + 1 + 2 * frame.size();  // two strips are one hole
    struct Constants { float hole[holesMost][4]; int holes, gamma; };
public:
    // The HUD over black and over white, as the capture leaves them: render targets of one size and format.
    struct Picture { ID3D12Resource *black{}, *white{}; DXGI_FORMAT format{}; uint32_t width{}, height{}; bool gamma{}; };
    // The device's part. False: not to be had, and the HUD stays a layer.
    [[nodiscard]] bool prepare(ID3D12Device* dev, DXGI_FORMAT target) {
        if (pipeline) return device == dev && format == target;
        if (broken || !dev) return false;
        broken = true;
        device = dev;
        format = target;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param[0].DescriptorTable = {1, &range};
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = sizeof(Constants) / 4;
        param[0].ShaderVisibility = param[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC smooth{};
        smooth.Filter = D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        smooth.AddressU = smooth.AddressV = smooth.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        smooth.MaxLOD = D3D12_FLOAT32_MAX;
        smooth.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC desc{2, param, 1, &smooth, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        Ptr<ID3DBlob> sig, vs, ps;
        D3D12_DESCRIPTOR_HEAP_DESC all{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 2 * slots, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC b{};
        b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width = sizeof(Vertex) * most * slots;
        b.Height = b.DepthOrArraySize = b.MipLevels = 1;
        b.SampleDesc.Count = 1;
        b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_RANGE none{};
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr)) ||
            FAILED(dev->CreateDescriptorHeap(&all, IID_PPV_ARGS(&heap))) ||
            FAILED(dev->CreateCommittedResource(&up, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&vertices))) ||
            FAILED(vertices->Map(0, &none, reinterpret_cast<void**>(&mapped)))) return false;
        step = dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        const D3D12_INPUT_ELEMENT_DESC in[]{{"P", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
                                            {"T", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.InputLayout = {in, 2};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = target;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        auto& c = p.BlendState.RenderTarget[0];
        c.BlendEnable = TRUE;
        c.SrcBlend = c.SrcBlendAlpha = D3D12_BLEND_ONE;     // premultiplied, as the layer was
        c.DestBlend = c.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        c.BlendOp = c.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        c.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        broken = FAILED(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline)));
        return !broken;
    }
    // One eye of this pair, before its copy is recorded. `where`: the board. `split`: the instruments show their gauges.
    // `picture` and `eye` have to stay until then. `ring`: where the AC aims; without it the circle is in the middle.
    void aim(const Pair& pair, const Eye& e, const Board& where, const Picture& picture, unsigned w, unsigned h, bool split, const hudaim::Spot& ring = {}) noexcept {
        ui = picture;
        view = {0, 0, float(w), float(h), 0, 1};
        const auto s = HudStage::of(picture.width, picture.height);
        const float pw = float(picture.width), ph = float(picture.height);
        now = {};
        now.gamma = picture.gamma;
        const auto leave = [&](float l, float t, float r, float b) {
            auto& to = now.hole[now.holes++];
            to[0] = l; to[1] = t; to[2] = r; to[3] = b;
        };
        if (split) {
            PanelMask mask;
            mask.prepare(picture.width, picture.height);
            for (const auto& r : mask.boxes) leave(r.left / pw, r.top / ph, r.right / pw, r.bottom / ph);
        }
        gauges = now.holes;
        using Box = std::array<float, 4>;
        const auto box = [&](const Box& o) { return Box{(s.left + o[0] * s.width) / pw, (s.top + o[1] * s.height) / ph, (s.left + o[2] * s.width) / pw, (s.top + o[3] * s.height) / ph}; };
        static_assert(under.of[0] == alarm.of[0] && under.of[2] == alarm.of[2] && alarm.of[1] - under.of[3] < .002f);
        for (const Box& o : {compass.of, bosses.of, Box{under.of[0], under.of[1], alarm.of[2], alarm.of[3]}}) { const auto b = box(o); leave(b[0], b[1], b[2], b[3]); }
        // Without a way to go it stays a part of the board, to the last pixel.
        const bool goes = hudaim::size(ring.at) > 0;
        // Where the game has had the circle in the last pictures: this one may be a frame or two behind what it tells. And the frame of the target assist,
        // which takes a moment to go when the assist is off.
        const auto told = hudaim::assist();
        if (pair.time != toldAt) {
            const bool on = toldAt && std::abs(double(pair.time - toldAt)) < 1e8;
            for (size_t i = last.size(); --i;) last[i] = on ? last[i - 1] : told;
            last[0] = told;
            toldAt = pair.time;
            if (told.on) framedAt = pair.time;
        }
        const bool framed = framedAt && std::abs(double(pair.time - framedAt)) < 4e8;
        const auto [least, most_] = std::minmax({last[0].x, last[1].x, last[2].x});
        const auto wide_ = sides(least / 1920, most_ / 1920, framed);
        const Box round = box({wide_[0], circle[1], wide_[1], circle[3]});
        if (goes) leave(round[0], round[1], round[2], round[3]);
        std::array<Box, 2 * frame.size()> part{};
        int parts = 0;
        if (goes && framed) {
            const float x0 = std::clamp(least / 1920, -.06f, .06f), x1 = std::clamp(most_ / 1920, -.06f, .06f);
            const auto [high, low_] = std::minmax({last[0].y, last[1].y, last[2].y});
            const float y0 = std::clamp(high / 1080, -.1f, .1f), y1 = std::clamp(low_ / 1080, -.1f, .1f);
            for (const auto& o : frame) for (const bool low : {false, true}) {
                const Box p{o[0] + x0, low ? circle[3] : std::max(bosses.of[3], o[1] + y0), o[2] + x1, low ? o[3] + y1 : circle[1]};
                if (p[3] - p[1] < .002f) continue;
                const auto b = part[parts++] = box(p);
                leave(b[0], b[1], b[2], b[3]);
            }
        }
        const Lens room = inRoom(e);
        const XrPosef board = pair.board();
        const Rot cabin = board.orientation;
        const Vec head = plus(board.position, rotate(cabin, {0, 0, 2}));
        const Vec c = rotate(inverse(cabin), minus(where.pose.position, head));     // right, up, back
        const float out = std::max(.1f, -c.z), wide = .5f * where.size.width / out, tall = .5f * where.size.height / out, mx = c.x / out, my = c.y / out;
        const auto tx = [&](float u) { return mx + (2 * u - 1) * wide; };
        const auto ty = [&](float v) { return my + (1 - 2 * v) * tall; };
        // A point of the board by its tangents, after the turn of the part that it belongs to.
        const auto at = [&](float x, float y, hudaim::Look l) { return plus(head, rotate(cabin, hudaim::turned(l, {x * out, y * out, -out}))); };
        Vertex* to = all.data();
        const auto piece = [&](const Box& b, float drop, hudaim::Look l) {
            const float x0 = tx(b[0]), x1 = tx(b[2]), y0 = ty(b[1]) + drop, y1 = ty(b[3]) + drop;
            to = cell(to, room.see(at(x0, y0, l), b[0], b[1]), room.see(at(x1, y0, l), b[2], b[1]), room.see(at(x0, y1, l), b[0], b[3]), room.see(at(x1, y1, l), b[2], b[3]));
        };
        piece({0, 0, 1, 1}, 0, {});
        const auto lifted = lifts(pair.home, ring);
        if (goes && lifted.front > ring.at.up) {
            const Box f = box(front);
            piece({round[0], f[3], round[2], round[3]}, 0, ring.at);
            piece({round[0], round[1], f[0], f[3]}, 0, ring.at);
            piece({f[2], round[1], round[2], f[3]}, 0, ring.at);
            piece(f, 0, {ring.at.side, lifted.front});
        } else if (goes) piece(round, 0, ring.at);
        for (int i = 0; i < parts; ++i) piece(part[i], 0, ring.at);
        const Box warn = box(alarm.of), tape = box(compass.of), top = box(bosses.of), low = box(under.of);
        piece(top, bosses.sill - ty(top[3]), {});
        piece(low, under.sill - ty(low[3]), {ring.at.side, lifted.under});
        piece(warn, alarm.sill - ty(warn[3]), {ring.at.side, lifted.alarm});
        // The compass, and none of it where the circle is.
        const float rest = std::atan(ty((s.top + circleRest * s.height) / ph)), drop = compass.sill - ty(tape[3]);
        const auto corner = [&](int i, int j) {
            const float u = tape[0] + (tape[2] - tape[0]) * i / across, v = tape[1 + 2 * j], x = tx(u), y = ty(v) + drop;
            Vertex p = room.see(at(x, y, {}), u, v);
            const hudaim::Look to_{std::atan(x), std::atan(y / std::sqrt(1 + x * x))};
            p.show = hudaim::smooth((hudaim::size(hudaim::between({ring.at.side, rest + ring.at.up}, to_)) - 7.9f * hudaim::kDegree) / (1.9f * hudaim::kDegree));
            return p;
        };
        for (int i = 0; i < across; ++i) to = cell(to, corner(i, 0), corner(i + 1, 0), corner(i, 1), corner(i + 1, 1));
        // A mark with its point at x, y (tangents), that points to dx, dy.
        const auto mark = [&](float x, float y, float dx, float dy, hudaim::Look l, float show) {
            if (!(show > 0)) return;
            const auto put = [&](float f, float w, float e_, float d) {
                Vertex p = room.see(at(x + f * dx - w * dy, y + f * dy + w * dx, l), -2 - e_, d);
                p.show = show;
                return p;
            };
            for (const float w : {-1.f, 1.f}) to = cell(to, put(markLine, 0, 0, 1), put(markLine - markBack, w * markWide, 1, 1), put(-markLine, 0, 0, -1), put(-markLine - markBack, w * markWide, 1, -1));
        };
        // Marks that point on to the aim: in the circle, where the game has it, when it stands at the end of the display and the aim is beyond,
        // more of them the further that is. And straight ahead, when the circle has gone so far that a pilot who looks ahead does not see it.
        const hudaim::Look moved{2 * wide * std::clamp(told.x, -300.f, 300.f) / 1920, -2 * tall * std::clamp(told.y, -300.f, 300.f) / 1080};
        const auto point = [&](hudaim::Look l, hudaim::Look way, hudaim::Look from_, float first, float each, const std::array<float, 3>& from, float over) {
            const float far_ = hudaim::size(way);
            if (!(far_ > from[0])) return;
            const float dx = way.side / far_, dy = way.up / far_;
            for (int k = 0; k < 3; ++k) {
                const float a = first + each * k;
                mark(from_.side + a * dx, from_.up + a * dy, dx, dy, l, hudaim::smooth((far_ - from[k]) / over));
            }
        };
        constexpr float d = hudaim::kDegree;
        const float middle = std::tan(rest);
        point(ring.at, ring.beyond, {moved.side, middle + moved.up}, 2.4f * d, 1.1f * d, {2 * d, 12 * d, 25 * d}, 2 * d);
        point({}, ring.ahead, {0, middle}, -1.1f * d, 1.1f * d, {18 * d, 32 * d, 48 * d}, 4 * d);
        const Ladder ladder(ring);
        const hudaim::Look edge{ring.at.side, hudaim::horizon(pair.home, ring.at.side) + .5f * d};
        for (int k = 0; k < 5; ++k) { const float high = ladder.first + Ladder::rung * k; mark(0, high, 0, -1, edge, ladder.seen(high)); }
        count = UINT(to - all.data());
    }
    // For Cockpit::OnDisplay.
    static void call(void* glass, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot, unsigned row) noexcept {
        static_cast<Glass*>(glass)->draw(list, rtv, slot, row);
    }
    // `row`: of MonitorSeams, the display of the core. The HUD hangs far behind it, the same for all of them.
    void draw(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot, unsigned) noexcept {
        if (slot < 0 || slot >= int(slots) || !pipeline || count < 6) return;
        std::memcpy(mapped + size_t(slot) * most, all.data(), count * sizeof(Vertex));
        auto cpu = heap->GetCPUDescriptorHandleForHeapStart();
        auto gpu = heap->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr += SIZE_T(slot) * 2 * step;
        gpu.ptr += UINT64(slot) * 2 * step;
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = ui.format;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        D3D12_RESOURCE_BARRIER to[2]{}, from[2]{};
        for (int i : {0, 1}) {
            auto* r = i ? ui.white : ui.black;
            device->CreateShaderResourceView(r, &srv, cpu);
            cpu.ptr += step;
            to[i].Transition = {r, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            from[i].Transition = {r, 0, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET};
        }
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        const D3D12_RECT whole{0, 0, LONG(view.Width), LONG(view.Height)};
        const D3D12_VERTEX_BUFFER_VIEW vb{vertices->GetGPUVirtualAddress() + UINT64(slot) * most * sizeof(Vertex), UINT(most * sizeof(Vertex)), sizeof(Vertex)};
        list->ResourceBarrier(2, to);
        list->SetDescriptorHeaps(1, heaps);
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &view);
        list->RSSetScissorRects(1, &whole);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootDescriptorTable(0, gpu);
        list->SetGraphicsRoot32BitConstants(1, sizeof(now) / 4, &now, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->IASetVertexBuffers(0, 1, &vb);
        list->DrawInstanced(6, 1, 0, 0);
        // The circle and the strips themselves are no holes.
        list->SetGraphicsRoot32BitConstants(1, 1, &gauges, UINT(offsetof(Constants, holes) / 4));
        list->DrawInstanced(count - 6, 1, 6, 0);
        list->ResourceBarrier(2, from);
    }
private:
    // A mark, tangents: half its width, how far its ends stay behind, half its line.
    static constexpr float markWide = .0157f, markBack = .0087f, markLine = .0031f;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Resource> vertices;
    Vertex* mapped{};
    ID3D12Device* device{};
    DXGI_FORMAT format{};
    UINT step{};
    bool broken{};
    Constants now{};
    Picture ui;
    D3D12_VIEWPORT view{};
    int gauges{};                               // the first holes: what the instruments show
    std::array<hudaim::Assist, 3> last{};       // what the game told with the last pictures, the newest first
    XrTime toldAt{}, framedAt{};                // and when the frame of the target assist was last there
    UINT count{};
    std::array<Vertex, most> all{};
    static constexpr char shader[] = R"(
Texture2D<float4> onBlack : register(t0);
Texture2D<float4> onWhite : register(t1);
SamplerState smooth_ : register(s0);
cbuffer Place : register(b0) { float4 hole[15]; int holes; int gamma; };
struct V { float4 pos:SV_POSITION; float2 uv:TEXCOORD0; float show:TEXCOORD1; };
V vs(float4 p:P,float3 t:T) { V o; o.pos=p; o.uv=t.xy; o.show=t.z; return o; }
// As the blitter does it for a layer (Alpha::Dual).
float4 one(float2 uv) {
    [loop] for(int i=0;i<holes;++i) if(all(uv>=hole[i].xy) && all(uv<=hole[i].zw)) return 0;
    float3 b=onBlack.SampleLevel(smooth_,uv,0).rgb;
    float3 clear=saturate(onWhite.SampleLevel(smooth_,uv,0).rgb-b);
    float a=saturate(1-min(clear.r,min(clear.g,clear.b)));
    float3 s=a>.003?saturate(b/a):0;
    if(gamma) s=lerp(pow((s+.055)/1.055,2.4),s/12.92,step(s,.04045));
    return float4(s*a,a);
}
// The picture has up to two of its pixels for one of the eye's: four places in each.
float4 ps(V i):SV_TARGET {
    float2 x=ddx(i.uv)*.25,y=ddy(i.uv)*.25,edge=max(fwidth(i.uv),1e-5);
    float4 c=(one(i.uv+x+y)+one(i.uv+x-y)+one(i.uv-x+y)+one(i.uv-x-y))*.25;
    // A mark: from -2 at its point to -3 at the ends of its line, and -1 to 1 across it. In the colour of the circle.
    if(i.uv.x<-1.5){
        float3 mark=float3(.62,.76,.78);
        if(gamma) mark=pow((mark+.055)/1.055,2.4);
        c=float4(mark,1)*(saturate((1-abs(i.uv.y))/edge.y)*saturate((3+i.uv.x)/edge.x));
    }
    c*=i.show;
    if(c.a<.002) discard;
    return c;
}
)";
    static_assert(holesMost == 15 && sizeof(Constants) / 4 + 1 <= 64);     // of a root signature
};
}  // namespace ac6::hudglass
