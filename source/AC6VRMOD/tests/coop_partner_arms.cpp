// The traced arms of a pilot on that pilot's AC on another PC: from the own mailbox through packets to the bones.
// The skeleton, its real poses and the angle reader are those of the test of the own arms.
#define main own_arms_main
#include "ac6_arms.cpp"
#undef main
#include "coop_partner_stream.hpp"
namespace cp = ac6::cooppartner;

namespace {
// Two PCs. `here`: the pilot's own AC. `there`: the AC that shows this pilot on the other PC, where another AC is the controlled one.
struct Two {
    World here, there;
    uintptr_t me{};
    cp::PartnerArms partner;
    cp::Recorder out;
    cp::Playback in;
    uint64_t ms = 1000;
    bool talk = true;
    Two() {
        me = there.m.alloc(0x5000);
        there.m.set(me, there.m.image + mem::rva::PlayerInsVtable);
        there.m.set(there.wcm + mem::off::WCM_LocalPlayer, me);
    }
    // One picture on both PCs, the line takes 30 ms.
    void frame(unsigned driven, const at::Angles& left, const at::Angles& right, unsigned pose = 0) {
        here.order(driven, left, right);
        here.frame(pose);
        out.add(uint32_t(ms), {});
        cp::Place p{{1, 2, 3}, 0, 9000, 11510, 9100};
        p.arms = cp::Arms::own(here.box, here.now);
        REQUIRE(p.sane());
        if (const auto bytes = out.packet(p); bytes && talk) {
            REQUIRE(bytes->size() <= cp::motion::kMost);
            line.push_back({ms + 30, *bytes});
        }
        while (!line.empty() && line.front().first <= ms) { REQUIRE(in.receive(line.front().second, ms)); line.pop_front(); }
        const auto s = in.step(ms);
        for (unsigned i = 0; i < kCount; ++i) there.put(there.local, i, kBones[i].pose[pose]);
        there.m.written.clear();
        there.now += kFrame;
        partner.show(there.player, s.place ? s.place->arms : cp::Arms{}, there.now);
        const auto sync = [](uintptr_t) {};
        REQUIRE(!partner.pose(there.m, there.models + 8, there.holder, there.now, sync));  // the parts of another AC
        REQUIRE(partner.pose(there.m, there.models, there.holder, there.now, sync));
        ms += 11;
    }
    std::deque<std::pair<uint64_t, std::vector<uint8_t>>> line;
};
void across() {
    Two t;
    for (int i = 0; i < 20; ++i) t.frame(0, {}, {});
    REQUIRE(t.there.m.written.empty() && t.partner.look().valid[0] && t.partner.look().valid[1]);  // nobody traces: the game's pose
    const at::Angles wave = arms::degrees(20, 80, -20, 100), side = arms::degrees(28, 20, 0, 40);
    float worst = 0;
    auto last = *t.there.arm(0);
    for (int i = 0; i < 340; ++i) {
        t.frame(3, wave, side, i < 200 ? 0u : i < 270 ? 1u : 2u);  // another animation once the arms are ours
        if (i == 199) REQUIRE(t.partner.look().weight[0] == 1 && t.partner.look().weight[1] == 1);
        const auto a = *t.there.arm(0);
        const float step = arms::between(arms::upperArm(a, 0), arms::upperArm(last, 0));
        if (step > .1f) std::fprintf(stderr, "frame %d: a step of %.3f\n", i, double(step));
        worst = std::max(worst, step);
        last = a;
    }
    REQUIRE(worst < arms::kHandOver*kFrame*1.e-9f*1.6f);  // no jump, neither while they take over nor under another animation
    for (unsigned i = 0; i < 2; ++i) REQUIRE(close(*t.there.arm(i), *t.here.arm(i)) && close(*t.there.arm(i), i ? side : wave));
    // Moving: the same movement, 0.03 s and the buffer later, without steps. The second as fast as an AC's arm goes since 118.
    for (const float rate : {.03f, .075f}) {
    std::vector<float> made, shown;
    for (int i = 0; i < 400; ++i) {
        const float lift = 40 + 50*std::sin(float(i)*rate);
        t.frame(3, arms::degrees(20, lift, -20, 100), side);
        made.push_back((*t.here.arm(0))[1]);
        shown.push_back((*t.there.arm(0))[1]);
    }
    float best = 9;
    int late = 0;
    for (int d = 0; d < 20; ++d) {
        float most = 0;
        for (int i = 60; i < 400; ++i) most = std::max(most, std::abs(shown[size_t(i)] - made[size_t(i - d)]));
        if (most < best) { best = most; late = d; }
    }
    float jump = 0, own = 0;
    for (size_t i = 61; i < 400; ++i) { jump = std::max(jump, std::abs(shown[i] - shown[i - 1])); own = std::max(own, std::abs(made[i] - made[i - 1])); }
    std::fprintf(stderr, "partner arms: up to %.0f deg/s, %d ms late, at most %.2f degrees off then, the longest step %.2f of the own %.2f degrees\n",
                 double(own*180/at::pi/(kFrame*1.e-9f)), late*11, double(best*180/at::pi), double(jump*180/at::pi), double(own*180/at::pi));
    REQUIRE(best < (rate < .05f ? .035f : .06f) && late*11 <= 140 && jump < own*1.25f);
    }
    // One arm off: that one goes back to the animation, the other stays.
    for (int i = 0; i < 200; ++i) t.frame(2, {}, side, 1);
    REQUIRE(close(*t.there.arm(0), kAngles[1][0]) && close(*t.there.arm(1), side));
    // The line is dead: both go back to the animation, softly, and nothing is written any more.
    t.talk = false;
    for (int i = 0; i < 300; ++i) t.frame(3, wave, side);
    REQUIRE(t.there.m.written.empty() && close(*t.there.arm(1), kAngles[0][1]));
    t.talk = true;
    for (int i = 0; i < 300; ++i) t.frame(3, wave, side);
    REQUIRE(close(*t.there.arm(0), wave));
    // The AC is gone with its map.
    t.partner.forget();
    REQUIRE(!t.partner.pose(t.there.m, t.there.models, t.there.holder, t.there.now, [](uintptr_t) {}));
}
void numbers() {
    arms::Order o{4, 1, 3, {arms::degrees(20, 80, -20, 100), arms::degrees(10, -30, 5, 60)}};
    const auto a = cp::Arms::of(o);
    REQUIRE(a.sane() && a.driven == 3 && close(a.side(0), o.arm[0], .0001f) && close(a.side(1), o.arm[1], .0001f));
    REQUIRE(cp::Arms{}.sane() && cp::Arms::of(arms::Order{4, 1, 0, o.arm}) == cp::Arms{});
    auto wide = a; wide.angle[1] = 30000; REQUIRE(!wide.sane());
    auto third = a; third.driven = 7; REQUIRE(!third.sane());
    auto left = a; left.driven = 1; REQUIRE(!left.sane());  // numbers of an arm that is not traced
    o.arm[1][2] = NAN; REQUIRE(cp::Arms::of(o).driven == 1 && cp::Arms::of(o).sane());
    // Old, or for another skeleton: not sent.
    arms::Mailbox box;
    box.put(arms::Seen{0, 4});
    o.stamp = 1'000'000'000;
    box.put(o);
    REQUIRE(cp::Arms::own(box, o.stamp + 1000).driven == 1 && !cp::Arms::own(box, o.stamp + arms::kStale).driven);
    box.put(arms::Seen{0, 5});
    REQUIRE(!cp::Arms::own(box, o.stamp + 1000).driven);
}
}  // namespace

int main() {
    try {
        numbers();
        across();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "partner arms: %s\n", e.what());
        return 1;
    }
    std::puts("partner arms: packets, the same pose, movement, one arm, silence and a new map ok");
}
