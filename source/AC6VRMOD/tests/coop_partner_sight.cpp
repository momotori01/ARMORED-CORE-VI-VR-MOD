// The byte that makes the aim point of an AC count (coop_partner_sight.hpp), on the fake game, and its way in a packet.
#include "coop_foes_game.hpp"
#include "coop_partner_sight.hpp"
#include "coop_partner_stream.hpp"

namespace {
namespace cp = cooppartner;
uint8_t byteOf(const Game& g, uintptr_t c) { return g.peek<uint8_t>(c + cp::off::Chr_PointCounts); }

void freeAim() {
    Game g;
    const auto ac = g.spawn(0, 0, 0, 9000, {10, 3, -2}, 10200000);
    const auto ctrl = ac + 0xE0000, pad = ac + 0xF0000;
    g.block(ctrl, 0x800); g.block(pad, 0x400);
    g.poke(ac + mem::off::Chr_ChrCtrl, ctrl);
    g.poke(ctrl, g.base() + mem::rva::ChrCtrlVtable);
    g.poke(ctrl + mem::off::Ctrl_Owner, ac);
    g.poke(ctrl + mem::off::Ctrl_MoveCtrl, pad);
    g.poke(pad, g.base() + mem::rva::PadCtlVtable);
    g.poke(pad + mem::off::Ctl_Owner, ac);
    g.poke(ac + mem::off::Chr_LockTarget, mem::kNoHandle);
    const auto p = pad + mem::off::Ctl_AimPoint;
    g.poke(p, cp::Float3{310, -7, 40});
    std::optional<cp::Aim> aim;
    CHECK(cp::outgoingSight(g, ac, aim) == 0 && !aim);
    aim.emplace();
    const auto writes = g.writes;
    CHECK(cp::outgoingSight(g, ac, aim) == 1 && aim->point == (cp::Float3{300, -10, 42}));
    CHECK(g.writes == writes && byteOf(g, ac) == 0 && aim->sane());
    // The same point relative to the other actor on a different PC.
    const auto other = g.spawn(0, 0, 0, 9000, {-150, 2, 8}, 10200000);
    CHECK(cp::aimAt(g, other, *aim, {}));
    CHECK(g.peek<cp::Float3>(other + cp::off::Chr_AimPoint) == (cp::Float3{150, -8, 50}));
    aim = cp::Aim{};
    aim->at = cp::Aim::At::Pilot;
    CHECK(cp::outgoingSight(g, ac, aim) == 0);
    aim->at = cp::Aim::At::Thing;
    CHECK(cp::outgoingSight(g, ac, aim) == 0);
    aim->at = cp::Aim::At::Ahead;
    aim->hasShot = 1;
    CHECK(cp::outgoingSight(g, ac, aim) == 0);
    aim->hasShot = 0; aim->hasFlag = 1;
    CHECK(cp::outgoingSight(g, ac, aim) == 0);
    aim->hasFlag = 0;
    g.poke<uint64_t>(ac + mem::off::Chr_LockTarget, 42);
    CHECK(cp::outgoingSight(g, ac, aim) == 0);
    g.poke<uint64_t>(ac + mem::off::Chr_LockTarget, 0);
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 1);
    CHECK(cp::outgoingSight(g, ac, aim) == 1 && aim->point == cp::Float3{});
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 0);
    for (auto invalid : {cp::Float3{10,3,-2}, cp::Float3{NAN,1,2}, cp::Float3{200000,0,0}}) {
        g.poke(p, invalid);
        CHECK(cp::outgoingSight(g, ac, aim) == 0 && aim->point == cp::Float3{});
    }
    g.poke(p, cp::Float3{310, -7, 40});
    g.poke(pad + mem::off::Ctl_Owner, other);
    CHECK(cp::outgoingSight(g, ac, aim) == 0 && aim->point == cp::Float3{});
}

void bytes() {
    Game g;
    const auto ac = g.spawn(0, 0, 0, 9000, {0, 0, 60}, 10200000), foe = g.spawn(30200000, 30200000, 3020, 470, {0, 0, 80});
    CHECK(cp::pointCounts(g, ac) == uint8_t{0} && !cp::pointCounts(g, foe) && !cp::pointCounts(g, 0) && !cp::pointCounts(g, 0x1234));
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 7);
    CHECK(!cp::pointCounts(g, ac));
    cp::Sight s;
    // A value that is none of the two, or no AC: nothing is written.
    auto writes = g.writes;
    CHECK(!s.step(g, ac, true) && !s.step(g, foe, true) && !s.step(g, 0, true) && g.writes == writes && byteOf(g, ac) == 7);
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 0);
    // Not known: nothing is written either.
    CHECK(s.step(g, ac, {}) && g.writes == writes && byteOf(g, ac) == 0);
    // As its owner has it, written only when it is another value.
    CHECK(s.step(g, ac, true) && byteOf(g, ac) == 1 && g.writes == writes + 1);
    CHECK(s.step(g, ac, true) && g.writes == writes + 1);
    CHECK(s.step(g, ac, false) && byteOf(g, ac) == 0 && s.step(g, ac, true) && byteOf(g, ac) == 1);
    // The game wrote it over: ours again in the next update.
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 0);
    CHECK(s.step(g, ac, true) && byteOf(g, ac) == 1);
    // A wreck or a silence: what the game had before the first write, once.
    writes = g.writes;
    CHECK(s.step(g, ac, {}) && byteOf(g, ac) == 0 && g.writes == writes + 1 && s.step(g, ac, {}) && g.writes == writes + 1);
    // An AC that had it set by the game keeps that afterwards.
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 1);
    CHECK(s.step(g, ac, false) && byteOf(g, ac) == 0 && s.step(g, ac, {}) && byteOf(g, ac) == 1);
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 0);
    // Gone with its map: nothing is written to whatever is there now, and a new AC at that address starts anew.
    CHECK(s.step(g, ac, true) && byteOf(g, ac) == 1);
    s.forget();
    writes = g.writes;
    CHECK(s.step(g, ac, {}) && g.writes == writes && byteOf(g, ac) == 1);
    CHECK(s.step(g, ac, false) && s.step(g, ac, {}) && byteOf(g, ac) == 1);
    // The write is refused: said, and tried again.
    g.poke<uint8_t>(ac + cp::off::Chr_PointCounts, 0);
    g.refuse = ac + cp::off::Chr_PointCounts;
    CHECK(!s.step(g, ac, true) && byteOf(g, ac) == 0);
    g.refuse = 0;
    CHECK(s.step(g, ac, true) && byteOf(g, ac) == 1 && s.step(g, ac, {}) && byteOf(g, ac) == 0);
}

// In the packet: 0, 1 or 255 = not known; anything else, and anything in the bytes that are kept free, is no packet.
void packet() {
    cp::Place p;
    p.full = 9000; p.ap = 9000; p.mission = 9100;
    CHECK(p.counts == 255 && p.sane());
    for (const uint8_t v : {uint8_t{0}, uint8_t{1}, uint8_t{255}}) {
        p.counts = v;
        cp::Recorder r;
        r.add(100, {});
        const auto b = r.packet(p);
        CHECK(b && b->size() < cp::motion::kMost && (*b)[0] == 5);
        const auto back = cp::motion::decode(*b);
        CHECK(back && back->place == p && back->place.counts == v);
        auto old = *b; old[0] = 4;
        CHECK(!cp::motion::decode(old));
    }
    p.counts = 2; CHECK(!p.sane());
    p.counts = 1; p.none[3] = 1; CHECK(!p.sane());
    // A full packet still fits one datagram.
    p = {}; p.full = 9000; p.mission = 9100;
    cp::Recorder r;
    for (uint32_t i = 0; i < 400; ++i) { cp::Intent n; n.move = {float(i % 2), 0, -1, 0}; n.turn = {0, float(i % 3), 0, 0}; for (auto& w : n.request) w = 0x100ull + i; r.add(100 + i * 3, n); }
    const auto b = r.packet(p);
    CHECK(b && b->size() <= cp::motion::kMost && cp::motion::decode(*b));
}
}  // namespace

int main() {
    freeAim(); bytes(); packet();
    std::puts("sight: the byte follows its owner's, goes back to the game's, is written to nothing else; version 5 of the packet ok");
    return 0;
}
