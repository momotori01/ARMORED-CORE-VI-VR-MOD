// CPU only. The arms of the controlled AC on a synthetic address space that holds a made-up
// skeleton in three poses: both arms hanging, the left one stretched out, both of them
// (tools/arm_bones.py). Where this PC has bones and poses read from the game, the same is
// tested on those too (gameSample). They are the game's data and never part of this source.
#include "ac6_arms.hpp"
#include "arm_trace_solo.hpp"
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
namespace at = ac6::armtrace;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
#include "ac6_arms_bones.hpp"
// What is under test now: the made-up skeleton, its poses and their angles (left, right).
std::vector<Row> kBones(std::begin(kMadeBones), std::end(kMadeBones));
unsigned kCount = unsigned(kBones.size());
std::array<std::array<at::Angles, 2>, 3> kAngles{{{kMadeAngles[0][0], kMadeAngles[0][1]}, {kMadeAngles[1][0], kMadeAngles[1][1]}, {kMadeAngles[2][0], kMadeAngles[2][1]}}};
constexpr const char* kHelpers[] = {"UpArmTwist", "UpArmEX_A", "UpArmEX_B", "ClavicleEX_A", "ClavicleEX_B", "Elbow"};
constexpr int64_t kFrame = 11'111'111;  // 90 Hz

struct Fake final : mem::Memory {
    std::map<uintptr_t, std::vector<unsigned char>> blocks;
    uintptr_t image = 0x140000000ull, next = 0x7ff4f0000000ull;
    mutable std::vector<uintptr_t> written;
    bool readOnly{};
    unsigned char* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        if (a + n > it->first + it->second.size()) return nullptr;
        return const_cast<unsigned char*>(it->second.data()) + (a - it->first);
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto p = at(a, n);
        if (p) std::memcpy(out, p, n);
        return p != nullptr;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        const auto p = readOnly ? nullptr : at(a, n);
        if (!p) return false;
        std::memcpy(p, in, n);
        written.push_back(a);
        return true;
    }
    uintptr_t base() const noexcept override { return image; }
    uintptr_t alloc(size_t n) {
        const auto a = next;
        blocks[a].assign(n, 0);
        next += (n + 0x1fff) & ~size_t(0xfff);
        return a;
    }
    template<class T> void set(uintptr_t a, const T& v) {
        const auto p = at(a, sizeof(T));
        REQUIRE(p);
        std::memcpy(p, &v, sizeof(T));
    }
    template<class T> T get(uintptr_t a) const {
        T v{};
        REQUIRE(read(a, &v, sizeof(T)));
        return v;
    }
};
struct World {
    Fake m;
    uintptr_t wcm, player, holder, models, skeleton, local, bones, parents, reference;
    int64_t now = 1'000'000'000;
    unsigned synced{};
    arms::Mailbox box;
    arms::Driver driver;

    void image(const mem::Signature& s) {
        auto& block = m.blocks[m.image + s.rva];
        if (block.size() < s.size) block.assign(s.size, 0);
        std::memcpy(block.data(), s.bytes.data(), s.size);
    }
    uintptr_t makeSkeleton(const char* missing = nullptr) {
        const auto sk = m.alloc(0x80), names = m.alloc(kCount*32), table = m.alloc(kCount*16),
                   up = m.alloc(kCount*2), ref = m.alloc(kCount*48);
        for (unsigned i = 0; i < kCount; ++i) {
            const std::string name = missing && std::strcmp(missing, kBones[i].name) == 0 ? "Other" : kBones[i].name;
            for (size_t k = 0; k < name.size(); ++k) m.set(names + 32*i + k, name[k]);
            m.set(table + 16*i, uint64_t(names + 32*i) | 1);
            m.set(up + 2*i, int16_t(kBones[i].parent));
            put(ref, i, kBones[i].reference);
        }
        m.set(sk, m.image + body::rva::SkeletonVtable);
        unsigned at = body::off::Skel_Arrays;
        for (const auto a : {up, table, ref}) {
            m.set(sk + at, uint64_t(a));
            m.set(sk + at + 8, int32_t(kCount));
            at += 16;
        }
        bones = table; parents = up; reference = ref;
        return sk;
    }
    void put(uintptr_t array, unsigned i, Rot q) {
        const float t[12]{0, 0, .1f, 0, q.x, q.y, q.z, q.w, 1, 1, 1, 1};
        m.set(array + 48*i, t);
    }
    Rot rotation(unsigned i) const { return m.get<Rot>(local + 48*i + 16); }
    static unsigned index(const char* name) {
        for (unsigned i = 0; i < kCount; ++i) if (std::strcmp(kBones[i].name, name) == 0) return i;
        REQUIRE(false);
        return 0;
    }
    World(const char* missing = nullptr) {
        for (const auto& s : mem::kSignatures) image(s);
        for (const auto& s : arms::kSignatures) image(s);
        m.blocks[m.image + mem::rva::WorldChrMan].assign(8, 0);
        m.blocks[m.image + arms::rva::PartModelsVtable].assign(64, 0);
        m.set(m.image + arms::rva::PartModelsVtable + arms::off::Models_VtPose, m.image + arms::rva::PartModelsPose);
        wcm = m.alloc(0xB000); player = m.alloc(0x5000); holder = m.alloc(0x100); models = m.alloc(0x300);
        local = m.alloc(kCount*48);
        skeleton = makeSkeleton(missing);
        m.set(m.image + mem::rva::WorldChrMan, wcm);
        m.set(wcm + mem::off::WCM_LocalPlayer, player);
        m.set(player, m.image + mem::rva::PlayerInsVtable);
        m.set(player + body::off::Chr_PoseHolder, holder);
        m.set(player + arms::off::Chr_PartModels, models);
        m.set(holder, m.image + body::rva::PoseHolderVtable);
        m.set(holder + 0x78, skeleton);
        m.set(holder + 0x80, local);
        m.set(holder + 0x88, int32_t(kCount));
        m.set(holder + 0x78 + 0x39, uint8_t{1});
    }
    // The game's animation for this frame, then the hooked call.
    void frame(unsigned pose = 0, int64_t dt = kFrame) {
        for (unsigned i = 0; i < kCount; ++i) put(local, i, kBones[i].pose[pose]);
        m.written.clear();
        now += dt;
        driver.update(m, models, holder, box, now, [&](uintptr_t p) { REQUIRE(p == holder + 0x78); ++synced; });
    }
    // The angles that are in the local pose now.
    std::optional<at::Angles> arm(unsigned side) const {
        Rot q{0, 0, 0, 1};
        const auto upper = index(side ? "R_UpperArm" : "L_UpperArm"), spine = index("Spine1");
        std::vector<unsigned> chain;
        for (int i = int(upper); i != int(spine); i = kBones[i].parent) chain.push_back(unsigned(i));
        for (int i = int(spine); i >= 0; i = kBones[i].parent) q = body::mul(kBones[i].reference, q);
        for (auto it = chain.rbegin(); it != chain.rend(); ++it) q = body::mul(q, rotation(*it));
        return arms::anglesOf(q, rotation(index(side ? "R_ForeArm" : "L_ForeArm")), side);
    }
    void order(unsigned driven, at::Angles left, at::Angles right) {
        box.put(arms::Order{box.look().generation, now, driven, {left, right}});
    }
};
bool close(const at::Angles& a, const at::Angles& b, float tolerance = .002f) {
    for (unsigned i = 0; i < 4; ++i) if (!(std::abs(a[i] - b[i]) < tolerance)) return false;
    return true;
}
bool same(Rot a, Rot b, float tolerance = .001f) { return arms::between(a, b) < tolerance; }

void angles() {
    for (unsigned side = 0; side < 2; ++side)
        for (float o = -1.2f; o < 2.f; o += .4f) for (float f = -1.4f; f < 2.f; f += .4f)
            for (float t = -1.4f; t < 1.5f; t += .35f) for (float b : {0.f, .3f, 1.5f, 2.6f}) {
                const at::Angles in{o, f, t, b};
                const Rot upper = arms::upperArm(in, side), fore = arms::forearm(in);
                const auto out = arms::anglesOf(upper, fore, side);
                if (out && !close(*out, in)) std::fprintf(stderr, "side %u in %.3f %.3f %.3f %.3f out %.3f %.3f %.3f %.3f\n", side,
                    double(o), double(f), double(t), double(b), double((*out)[0]), double((*out)[1]), double((*out)[2]), double((*out)[3]));
                REQUIRE(out && close(*out, in));
                // The pilot's arm uses directions only, with the same meaning.
                const auto d = at::directions(in);
                const Vec x = rotate(upper, {1, 0, 0}), y = rotate(body::mul(upper, fore), {1, 0, 0});
                const float s = side ? -1.f : 1.f;
                REQUIRE(std::abs(d.upper.x - s*x.x) + std::abs(d.upper.y - x.y) + std::abs(d.upper.z + x.z) < .001f);
                REQUIRE(std::abs(d.fore.x - s*y.x) + std::abs(d.fore.y - y.y) + std::abs(d.fore.z + y.z) < .001f);
                const auto back = at::anglesOf(d, in);
                REQUIRE(back && close(*back, in, .01f));
            }
}
void stock() {
    World w;
    REQUIRE(arms::hookable(w.m));
    for (unsigned pose = 0; pose < 3; ++pose) {
        w.frame(pose);
        const auto seen = w.box.look();
        REQUIRE(seen.player == w.player && seen.generation == 1 && seen.valid[0] && seen.valid[1]);
        for (unsigned i = 0; i < 2; ++i) REQUIRE(close(seen.stock[i], kAngles[pose][i]));
        REQUIRE(w.m.written.empty());  // nobody asked: the game's pose stays as it is
        const auto rigs = seen.rigs();
        REQUIRE(rigs[0].valid() && rigs[1].valid() && rigs[0].binding != rigs[1].binding);
    }
    REQUIRE(!w.synced);
    w.m.set(w.holder + 0x78 + 0x39, uint8_t{0});
    w.frame();
    REQUIRE(w.synced == 1);
    w.m.set(w.m.image + arms::rva::PartModelsPose + 3, uint8_t{0});
    REQUIRE(!arms::hookable(w.m));
}
void drive() {
    World w;
    w.frame();
    const at::Angles wave = arms::degrees(20, 80, -20, 100), rest = w.box.look().stock[0];
    const auto hand = World::index("L_Hand");
    // Taking over: starts at the stock pose, no jump, ends at the wanted pose.
    auto last = rest;
    int frames = 0;
    for (; frames < 200 && w.box.look().weight[0] < 1; ++frames) {
        w.order(1, wave, {});
        w.frame();
        const auto a = w.arm(0);
        REQUIRE(a);
        float moved = arms::between(arms::upperArm(*a, 0), arms::upperArm(last, 0));
        REQUIRE(moved < arms::kHandOver*kFrame*1.e-9f*1.6f);
        last = *a;
        REQUIRE(close(*w.arm(1), kAngles[0][1]));  // the other arm is the game's
    }
    REQUIRE(frames > 20 && close(last, wave));
    REQUIRE(w.m.written.size() == 3 + 8);  // three joints, eight helper bones
    // Straight wrist: the hand on the forearm as in the reference pose.
    Rot on{0, 0, 0, 1}, bind{0, 0, 0, 1};
    for (auto i = hand; i != World::index("L_ForeArm"); i = unsigned(kBones[i].parent)) {
        on = body::mul(w.rotation(i), on);
        bind = body::mul(kBones[i].reference, bind);
    }
    REQUIRE(same(on, bind));
    // What hangs on the hand (fingers, weapon) is untouched, and so is every bone that is not of this arm.
    unsigned held = 0;
    for (unsigned i = 0; i < kCount; ++i) {
        const bool onHand = kBones[i].parent == int(hand);
        held += onHand;
        if (onHand || std::strncmp(kBones[i].name, "L_", 2) != 0) REQUIRE(same(w.rotation(i), kBones[i].pose[0], 1.e-6f));
    }
    REQUIRE(held > 0);
    // Any stock animation below stays hidden while the arm is driven.
    for (unsigned pose : {1u, 2u, 0u}) {
        w.order(1, wave, {});
        w.frame(pose);
        REQUIRE(close(*w.arm(0), wave) && close(*w.arm(1), kAngles[pose][1]));
    }
    // Switched off: back to the live animation without a jump, then no writes at all.
    int back = 0;
    last = wave;
    for (; back < 300 && w.box.look().weight[0] > 0; ++back) {
        w.order(0, {}, {});
        w.frame();
        const auto a = w.arm(0);
        REQUIRE(a && arms::between(arms::upperArm(*a, 0), arms::upperArm(last, 0)) < arms::kHandOver*kFrame*1.e-9f*1.6f);
        last = *a;
    }
    REQUIRE(back > 20 && back < 250 && close(last, rest));
    w.frame();
    REQUIRE(w.m.written.empty() && same(w.rotation(hand), kBones[hand].pose[0]));
}
// The helper bones carry the skin: they have to go with the arm as in the game's own poses.
void helpers(bool made = true) {
    const float degree = at::pi/180, limit = (made ? .1f : 2.5f)*degree;  // the animations keep to the rule about that well
    for (unsigned pose = 0; pose < 3; ++pose) for (unsigned side = 0; side < 2; ++side) {
        const std::string prefix = side ? "R_" : "L_";
        World w;
        w.frame(pose);
        auto drive = [&](const at::Angles& a) {
            for (int i = 0; i < 300; ++i) { w.order(1u << side, side ? at::Angles{} : a, side ? a : at::Angles{}); w.frame(pose); }
            REQUIRE(w.box.look().weight[side] == 1);
        };
        // The angles the game shows anyway: its own helper pose comes out again.
        drive(kAngles[pose][side]);
        for (const char* n : kHelpers) {
            const auto i = World::index((prefix + n).c_str());
            REQUIRE(same(w.rotation(i), kBones[i].pose[pose], limit));
        }
        // Somewhere else: the twist bone points along the arm, the armour links stay between
        // the shoulder and the arm, and the elbow piece takes half of the bend.
        const at::Angles wave = arms::degrees(20, 80, -20, 100);
        drive(wave);
        // tools/arm_bones.py worked out on its own way where they have to be now.
        if (made) for (unsigned k = 0; k < std::size(kHelpers); ++k)
            REQUIRE(same(w.rotation(World::index((prefix + kHelpers[k]).c_str())), kMadeMoved[pose][side][k], limit));
        for (const char* n : {"ForeArmTwist", "HandTwist"}) {  // at rest on a straight wrist
            const auto i = World::index((prefix + n).c_str());
            REQUIRE(same(w.rotation(i), kBones[i].reference));
        }
        const auto twist = w.rotation(World::index((prefix + "UpArmTwist").c_str()));
        REQUIRE(rotate(twist, {1, 0, 0}).x > .9999f);
        const auto e = World::index((prefix + "Elbow").c_str()), f = World::index((prefix + "ForeArm").c_str());
        const float bend = arms::between(kBones[f].reference, w.rotation(f)), half = arms::between(kBones[e].reference, w.rotation(e));
        REQUIRE(std::abs(half - bend/2) < .002f);
        auto seen = [&](const char* n) {  // turn away from the reference, from the arm joint
            const auto i = World::index((prefix + n).c_str()), u = World::index((prefix + "UpperArm").c_str());
            const auto r = World::index(side ? "Root_R_UpperArm" : "Root_L_UpperArm");
            const Rot arm = body::mul(w.rotation(r), w.rotation(u)), rest = body::mul(kBones[r].reference, kBones[u].reference);
            return kBones[i].parent == int(u) ? body::mul(body::mul(arm, w.rotation(i)), inverse(body::mul(rest, kBones[i].reference)))
                                              : body::mul(w.rotation(i), inverse(kBones[i].reference));
        };
        const Rot t = seen("UpArmTwist"), a = seen("UpArmEX_A"), b = seen("UpArmEX_B"), ca = seen("ClavicleEX_A"), cb = seen("ClavicleEX_B");
        const float whole = arms::between(a, t)*2;
        REQUIRE(whole > 40*degree && whole < arms::kArmour + .01f);
        REQUIRE(std::abs(arms::between(b, t) - whole*.75f) < .01f && std::abs(arms::between(ca, {0, 0, 0, 1}) - whole/2) < .01f &&
                std::abs(arms::between(cb, {0, 0, 0, 1}) - whole/4) < .01f);
        // An AC without one of them still gets its arm moved, and the others keep the stock pose.
        World other((prefix + "UpArmEX_B").c_str());
        other.frame(pose);
        for (int i = 0; i < 300; ++i) { other.order(1u << side, wave, wave); other.frame(pose); }
        REQUIRE(close(*other.arm(side), wave) && other.m.written.size() == 3);
    }
}
void guards() {
    // Present stops: the arm goes back although the last order still says "driven".
    World w;
    w.frame();
    for (int i = 0; i < 200; ++i) { w.order(3, arms::kHigh, arms::kHigh); w.frame(); }
    REQUIRE(w.box.look().weight[0] == 1 && w.box.look().weight[1] == 1);
    for (int i = 0; i < 300; ++i) w.frame();
    REQUIRE(w.box.look().weight[0] == 0 && w.m.written.empty());
    // An order for another skeleton, an angle that is no number.
    w.order(3, arms::kHigh, arms::kHigh);
    auto order = w.box.take();
    ++order.generation;
    w.box.put(order);
    w.frame();
    REQUIRE(w.m.written.empty());
    w.order(1, {NAN, 0, 0, 0}, {});
    w.frame();
    REQUIRE(w.m.written.empty());
    // Another AC comes through the same function.
    const auto updates = w.driver.counters.updates.load();
    const auto other = w.m.alloc(0x100);
    w.driver.update(w.m, w.models, other, w.box, ++w.now, [](uintptr_t) {});
    w.driver.update(w.m, other, w.holder, w.box, ++w.now, [](uintptr_t) {});
    REQUIRE(w.driver.counters.updates.load() == updates);
    // A pose that is not a rotation, memory that refuses the write.
    w.order(3, arms::kHigh, arms::kHigh);
    for (unsigned i = 0; i < kCount; ++i) w.put(w.local, i, {0, 0, 0, 0});
    w.driver.update(w.m, w.models, w.holder, w.box, w.now += kFrame, [](uintptr_t) {});
    REQUIRE(w.m.written.empty() && !w.box.look().valid[0] && !w.box.look().rigs()[0].valid());
    w.m.readOnly = true;
    w.order(3, arms::kHigh, arms::kHigh);
    w.frame();
    REQUIRE(w.m.written.empty() && w.driver.counters.failed.load() > 0);
    w.m.readOnly = false;
    // A new skeleton (another AC assembly, a respawn) gets a new binding and starts from stock.
    w.order(3, arms::kHigh, arms::kHigh);
    w.m.set(w.holder + 0x78, w.makeSkeleton());
    w.frame();
    REQUIRE(w.box.look().generation == 2 && w.m.written.empty());
    // One arm with unknown bones: only the other one is offered and driven.
    World half("R_ForeArm");
    half.frame();
    auto rigs = half.box.look().rigs();
    REQUIRE(rigs[0].valid() && !rigs[1].valid());
    for (int i = 0; i < 200; ++i) { half.order(3, arms::kHigh, arms::kHigh); half.frame(); }
    REQUIRE(close(*half.arm(0), arms::kHigh) && half.m.written.size() == 3 + 8);
    World none("Spine1");
    for (int i = 0; i < 5; ++i) none.frame();
    REQUIRE(!none.box.look().generation && none.driver.counters.unresolved.load() == 1);
    // Another skeleton at the same address, one that fits: found within a second or so, not never.
    const auto spine = uintptr_t(none.m.get<uint64_t>(none.bones + 16*World::index("Spine1"))) & ~uintptr_t(1);
    for (size_t k = 0; k < 7; ++k) none.m.set(spine + k, "Spine1"[k]);
    for (int i = 0; i < 5; ++i) none.frame();
    REQUIRE(!none.box.look().generation && none.driver.counters.unresolved.load() == 1);
    none.frame(0, arms::kAgain);
    REQUIRE(none.box.look().generation == 1 && none.driver.counters.resolved.load() == 1);
}
// The whole way without XR: switch -> the wait -> pose -> bones, in solo play.
struct Surface {
    at::Time t{};
    at::Session session{};
    unsigned selected{};
    at::Trace filter;
    at::Frame pose{};
    at::Angles target = arms::degrees(20, 60, -10, 90);
    bool lost{};
    void updateArmTrace(const at::Session& next) {
        if (!next.current(t) || !session.matches(next)) { selected = 0; filter.reset(); }
        session = next;
    }
    unsigned traceMask() const { return selected; }
    std::optional<at::Frame> traceOutput(at::Time when) const {
        return session.current(when) ? std::optional(pose) : std::nullopt;
    }
    void track() {
        at::Trace::Targets targets{};
        if (!lost) for (auto& v : targets) v = target;
        pose = filter.update(t, selected, session.rigs(), targets);
    }
};
void solo() {
    World w;
    at::Exchange channel;
    at::Solo solo(channel);
    Surface view;
    at::Solo::Game game{w.player, true, true};
    bool pad = true;
    auto pair = [&] {
        view.t = w.now;
        const auto ticket = channel.begin(view, view.t, [] { return true; });
        view.track();
        channel.finish(view, ticket, pad);
        w.box.put(solo.order(w.now));
        solo.prepare();
        channel.request(w.now + kFrame);
        const bool staged = solo.stage(w.now + kFrame, game, w.box.look());
        w.frame();
        return staged;
    };
    w.frame();
    pair();
    REQUIRE(pair());
    REQUIRE(pair() && view.session.current(view.t));
    for (int i = 0; i < 50; ++i) { pair(); REQUIRE(w.m.written.empty()); }  // switches off
    view.selected = 1;
    const auto start = w.now;
    while (w.m.written.empty()) { pair(); REQUIRE(w.now - start < 500'000'000); }
    REQUIRE(w.now - start >= at::delay && w.now - start < at::delay + 5*kFrame);
    for (int i = 0; i < 300; ++i) pair();
    REQUIRE(view.selected == 1 && close(*w.arm(0), view.target, .01f) && close(*w.arm(1), kAngles[0][1]));
    // Beyond the range of the AC: stops at its limit, as far as a stock pose goes with all four.
    view.target = {1.5f, 3.f, 1.5f, 3.f};
    for (int i = 0; i < 400; ++i) pair();
    REQUIRE(close(*w.arm(0), arms::stockLike(arms::kHigh), .01f) && !close(arms::stockLike(arms::kHigh), arms::kHigh, .1f));
    // Tracking lost: the arm is the game's again, the switch and the held weapons stay.
    view.lost = true;
    for (int i = 0; i < 300; ++i) pair();
    REQUIRE(view.selected == 1 && view.pose.noncombat() && w.m.written.empty());
    view.lost = false;
    for (int i = 0; i < 300; ++i) pair();
    REQUIRE(!w.m.written.empty());
    // No pad accepted: nothing proves that the weapons are held, so no arm either.
    pad = false;
    for (int i = 0; i < 300; ++i) pair();
    REQUIRE(w.m.written.empty());
    pad = true;
    auto on = [&] {
        for (int i = 0; i < 4; ++i) pair();
        view.selected = 2;
        for (int i = 0; i < 200; ++i) pair();
        return view.selected == 2 && !w.m.written.empty();
    };
    REQUIRE(on());
    // The sortie ends, or the weapons move to other pad inputs: switch off, arm back.
    for (bool* flag : {&game.control, &game.weaponsKnown}) {
        *flag = false;
        for (int i = 0; i < 300; ++i) pair();
        REQUIRE(!view.selected && w.m.written.empty());
        *flag = true;
        REQUIRE(on());
    }
    // A co-op sortie takes the channel over, solo play gets it back afterwards.
    const auto coop = channel.claim();
    for (int i = 0; i < 300; ++i) { REQUIRE(!pair()); REQUIRE(channel.owns(coop)); }
    REQUIRE(!view.selected && w.m.written.empty());
    channel.retire(coop);
    REQUIRE(on());
    // A new AC under the same switch needs a fresh toggle.
    w.m.set(w.holder + 0x78, w.makeSkeleton());
    for (int i = 0; i < 3; ++i) pair();
    REQUIRE(!view.selected);
}
// The skeleton and the poses of the game itself, if this PC has them: build/game-samples/ac6_arms.txt beside or above this source.
bool gameSample() {
    namespace fs = std::filesystem;
    std::error_code error;
    std::ifstream file;
    for (const fs::path& start : {fs::absolute(fs::path(reinterpret_cast<const char8_t*>(__FILE__)), error), fs::current_path(error)/"here"})
        for (auto d = start.parent_path(); !file.is_open(); d = d.parent_path()) {
            if (fs::is_regular_file(d/"build/game-samples/ac6_arms.txt", error)) file.open(d/"build/game-samples/ac6_arms.txt");
            if (d == d.parent_path()) break;
        }
    if (!file.is_open()) return false;
    static std::deque<std::string> names;
    std::vector<Row> bones;
    unsigned arms = 0;
    for (std::string line; std::getline(file, line);) {
        std::istringstream in(line);
        std::string kind;
        if (!(in >> kind) || kind[0] == '#') continue;
        if (kind == "bone") {
            Row row{};
            in >> names.emplace_back() >> row.parent;
            for (Rot* q : {&row.reference, &row.pose[0], &row.pose[1], &row.pose[2]}) in >> q->x >> q->y >> q->z >> q->w;
            row.name = names.back().c_str();
            bones.push_back(row);
        } else {
            unsigned pose = 9, side = 9;
            in >> pose >> side;
            REQUIRE(kind == "angles" && pose < 3 && side < 2);
            for (float& v : kAngles[pose][side]) in >> v;
            ++arms;
        }
        REQUIRE(!in.fail());
    }
    REQUIRE(bones.size() > 40 && arms == 6);
    kBones = std::move(bones);
    kCount = unsigned(kBones.size());
    return true;
}
}  // namespace

// The range of the stock animations, and what the four angles allow each other in it.
void range() {
    using arms::degrees, arms::stockLike;
    const auto inside = [](const at::Angles& a) {
        for (unsigned k = 0; k < 4; ++k) if (!(a[k] >= arms::kLow[k] - 1.e-5f && a[k] <= arms::kHigh[k] + 1.e-5f)) return false;
        return true;
    };
    // Poses the files hold for ten frames and more: the arm may take them as they are (a206, a204, a208, a205, a207; the stand of three
    // kinds of legs; aiming low and drawn back in the recording).
    for (const auto& a : {degrees(60, 35, -48, 31), degrees(45, 53, -24, 23), degrees(0, 72, 18, 31), degrees(11, 68, 20, 29), degrees(6, 80, 14, 18),
                          degrees(20, -11, -8, 65), degrees(30, -13, -7, 75), degrees(45, 10, -6, 75), degrees(25, -60, -20, 105)})
        REQUIRE(inside(a) && close(stockLike(a), a));
    // Far back with a straight elbow: no stock pose does that. The elbow bends, and the direction of the arm stays.
    const auto back = stockLike(degrees(60, -72, 20, 18));
    REQUIRE(close(back, degrees(45, -72, 0, 85)));
    // Never out of the range, and no jump anywhere.
    const auto grid = [&](unsigned k, int i) { return arms::kLow[k] + (arms::kHigh[k] - arms::kLow[k])*float(i)/8; };
    for (int i = 0; i < 9*9*9*9; ++i) {
        const at::Angles a{grid(0, i % 9), grid(1, i/9 % 9), grid(2, i/81 % 9), grid(3, i/729)};
        const auto s = stockLike(a);
        REQUIRE(inside(s));
        for (unsigned k = 0; k < 4; ++k) {
            auto b = a;
            b[k] = std::min(b[k] + .01f, arms::kHigh[k]);
            const auto n = stockLike(b);
            for (unsigned j = 0; j < 4; ++j) REQUIRE(std::abs(n[j] - s[j]) < .04f);
        }
    }
    // The trace takes the arm there and nowhere else.
    World w;
    w.frame();
    const auto rigs = w.box.look().rigs();
    at::Trace trace;
    at::Frame f;
    for (int i = 0; i < 900; ++i)
        f = trace.update(1'000'000'000 + at::Time(i)*11'111'111, 3, rigs, {degrees(170, -160, 90, 0), degrees(60, 35, -48, 31)});
    REQUIRE(f.driven == 3 && close(f.arm[0], back, .01f) && close(f.arm[1], degrees(60, 35, -48, 31), .01f));
}

int main() {
    const char* where = "the made-up skeleton";
    try {
        angles();
        range();
        stock();
        drive();
        helpers();
        guards();
        solo();
        if (gameSample()) {
            where = "the skeleton of the game";
            stock();
            drive();
            helpers(false);
            guards();
            solo();
            std::puts("ac6_arms: the skeleton and three poses of the game as well");
        } else std::puts("ac6_arms: SKIPPED the skeleton of the game, build/game-samples/ac6_arms.txt is not here");
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ac6_arms, on %s: %s\n", where, e.what());
        return 1;
    }
    std::puts("ac6_arms OK: angles, stock pose, hand-over both ways, guards, solo switch to bones");
}
