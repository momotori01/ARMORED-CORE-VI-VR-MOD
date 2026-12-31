// CPU only. A cutscene whose own AC is a copy: a synthetic address space with the PlayerIns and two copies of it on the stage.
// The seat goes into the copy, its core is hidden, and the player's own AC gets everything back. No game, hook, window or GPU.
#include "scene_copy.hpp"
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
constexpr uint32_t kShown = 0x000100A1;
constexpr int32_t kRow = 100;
struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<unsigned char>> blocks;
    mutable std::vector<uintptr_t> written;
    uintptr_t image = 0x140000000ull, next = 0x7ff4f0000000ull;
    mutable uintptr_t busy{};           // somebody else writes this word right after it was read, so many times
    mutable int turns{};
    unsigned char* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        const auto* from = at(a, n);
        if (from) std::memcpy(out, from, n);
        if (from && a == busy && turns > 0) --turns, *at(a, n) ^= 0x10;
        return from != nullptr;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        auto* to = at(a, n);
        if (!to) return false;
        std::memcpy(to, in, n);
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
        auto* to = at(a, sizeof(T));
        REQUIRE(to);
        std::memcpy(to, &v, sizeof(T));
    }
    template<class T> T get(uintptr_t a) const {
        T v{};
        REQUIRE(at(a, sizeof(T)));
        std::memcpy(&v, at(a, sizeof(T)), sizeof(T));
        return v;
    }
};
bool nearly(Vec a, Vec b, float limit = 1.e-3f) {
    const Vec d = minus(a, b);
    return finite(d) && dot(d, d) <= limit*limit;
}
bool same(const Camera& a, const Camera& b) {
    return nearly(a.right, b.right) && nearly(a.up, b.up) && nearly(a.forward, b.forward) && nearly(a.position, b.position);
}

// Model space: X left, Y up, Z back. The bones the seat asks for, on a straight chain, and a plate: fewer than eight are no skeleton of an AC.
constexpr const char* kBone[] = {"Master", "BD_Root", "Spine1", "Neck", "Head", "L_ArmJoint", "R_ArmJoint", "PM_AM_7010_120"};
constexpr int16_t kParent[] = {-1, 0, 1, 2, 3, 2, 2, 5};
constexpr Vec kAt[] = {{0, 0, 0}, {0, 7.9f, .28f}, {0, 8.15f, .29f}, {0, 10.f, .52f}, {0, 10.1f, .5f}, {1.7f, 9.7f, .8f}, {-1.74f, 9.72f, .82f}, {2.4f, 9.7f, .8f}};
constexpr unsigned kBones = 8;

struct Craft { uintptr_t set{}, model{}, core{}, arms{}, booster[2]{}; };   // displays
struct Actor { uintptr_t act{}, anim{}, model{}, root{}, holder{}; Craft craft; };

struct Stage {
    Fake m;
    uintptr_t wcm{}, player{}, ctrl{}, holder{}, owner{}, man{}, ins{}, play{}, cuts{};
    Craft own;
    Actor copy[2];

    void row(uintptr_t at, const Camera& c) {   // c: the rows as they stand in the game
        const float f[16] = {c.right.x, c.right.y, c.right.z, 0, c.up.x, c.up.y, c.up.z, 0, c.forward.x, c.forward.y, c.forward.z, 0, c.position.x, c.position.y, c.position.z, 1};
        m.set(at, f);
    }
    uintptr_t pose(Vec bow = {}) {              // every bone above Spine1 moved by `bow`
        const auto h = m.alloc(0x200), skeleton = m.alloc(0x80), parents = m.alloc(2*kBones), bones = m.alloc(16*kBones), reference = m.alloc(48*kBones),
                   local = m.alloc(48*kBones), model = m.alloc(48*kBones), flags = m.alloc(4*kBones);
        const auto put = [&](uintptr_t array, unsigned i, Vec t) {
            const float raw[12] = {t.x, t.y, t.z, 0, 0, 0, 0, 1, 1, 1, 1, 1};
            m.set(array + 48*i, raw);
        };
        for (unsigned i = 0; i < kBones; ++i) {
            const auto name = m.alloc(0x20);
            for (unsigned k = 0; kBone[i][k]; ++k) m.set(name + k, kBone[i][k]);
            m.set(bones + 16*i, uint64_t(name));
            m.set(parents + 2*i, kParent[i]);
            put(reference, i, kParent[i] < 0 ? kAt[i] : minus(kAt[i], kAt[kParent[i]]));
            put(local, i, kParent[i] < 0 ? kAt[i] : minus(kAt[i], kAt[kParent[i]]));
            put(model, i, i >= 2 ? plus(kAt[i], bow) : kAt[i]);
        }
        m.set(h, uint64_t(m.image + body::rva::PoseHolderVtable));
        const auto p = h + body::off::Holder_Pose;
        m.set(p, uint64_t(skeleton));
        m.set(p + 0x08, uint64_t(local)); m.set(p + 0x10, int32_t(kBones));
        m.set(p + 0x18, uint64_t(model)); m.set(p + 0x20, int32_t(kBones));
        m.set(p + 0x28, uint64_t(flags)); m.set(p + 0x30, int32_t(kBones));
        m.set(skeleton, uint64_t(m.image + body::rva::SkeletonVtable));
        const auto a = skeleton + body::off::Skel_Arrays;
        m.set(a, uint64_t(parents));          m.set(a + 0x08, int32_t(kBones));
        m.set(a + 0x10, uint64_t(bones));     m.set(a + 0x18, int32_t(kBones));
        m.set(a + 0x20, uint64_t(reference)); m.set(a + 0x28, int32_t(kBones));
        return h;
    }
    uintptr_t part(uintptr_t set, unsigned slot, unsigned index, const wchar_t* name) {
        auto h = m.get<uintptr_t>(set + parts::off::Set_Slots + 8*slot);
        if (!h) {
            h = m.alloc(0x90);
            m.set(set + parts::off::Set_Slots + 8*slot, h);
            m.set(h, uint64_t(m.image + parts::rva::HolderVtable));
        }
        m.set(h + parts::off::Holder_Count, int32_t(index + 1));
        const auto model = m.alloc(0x2C0), item = m.alloc(0x700), display = m.alloc(0x2C0), text = m.alloc(0x40);
        m.set(h + parts::off::Holder_Model + 8*index, model);
        m.set(model, uint64_t(m.image + parts::rva::PartModelVtable));
        m.set(model + parts::off::Model_Item, item);
        m.set(model + parts::off::Model_Display, display);
        m.set(model + parts::off::Model_Set, set);
        m.set(item, uint64_t(m.image + parts::rva::ItemVtable));
        m.set(item + parts::off::Item_Name, text);
        m.set(display, uint64_t(m.image + parts::rva::DisplayVtable));
        m.set(display + parts::off::Disp_Flags, kShown);
        m.set(display + parts::off::Disp_FadeRow, kRow);
        for (unsigned i = 0; name[i]; ++i) m.set(text + 2*i, name[i]);
        return display;
    }
    Craft craft(const wchar_t* core) {
        Craft c;
        c.model = m.alloc(0x100);
        c.set = m.alloc(0x200);
        m.set(c.set, uint64_t(m.image + parts::rva::ModelSetVtable));
        m.set(c.set + parts::off::Set_ChrModel, c.model);
        part(c.set, parts::Head, 0, L"HD_M_1080");
        c.core = part(c.set, parts::Core, 0, core);
        c.arms = part(c.set, parts::Arms, 0, L"AM_M_7010");
        part(c.set, parts::Legs, 0, L"LG_M_1010");
        for (unsigned i = 0; i < 2; ++i) c.booster[i] = part(c.set, parts::kBooster, i, L"BS_A_9999");
        return c;
    }
    // The setting is `itself`: whether the AC of the game plays this actor.
    Actor actor(const wchar_t* core, uint8_t itself, Vec bow, const Camera& at) {
        Actor a;
        a.act = m.alloc(0xA00);
        a.craft = craft(core);
        a.model = a.craft.model;
        a.anim = m.alloc(0x40);
        a.root = m.alloc(0x100);
        a.holder = pose(bow);
        const auto name = m.alloc(0x40);
        for (unsigned i = 0; u"c0000_0000"[i]; ++i) m.set(name + 2*i, u"c0000_0000"[i]);
        m.set(a.act, uint64_t(m.image + scene::rva::ActVtable));
        m.set(a.act + scene::off::Act_Name, name);
        m.set(a.act + scene::off::Act_Itself, uint64_t(m.image + scene::rva::YesNoVtable));
        m.set(a.act + scene::off::Act_Itself + 0x21, itself);
        m.set(a.act + scene::off::Act_Anim, a.anim);
        m.set(a.anim + scene::off::Anim_Pose, a.holder);
        m.set(a.act + scene::off::Act_Model, a.model);
        m.set(a.model + scene::off::Model_Root, a.root);
        m.set(a.act + scene::off::Act_Parts, a.craft.set);
        row(a.root + scene::off::Root_World, at);
        return a;
    }
    void cut(int which) { m.set(play + scene::off::Play_Count + 4, int32_t(which)); }

    // Turned by a quarter about Y, far away from the player's own AC.
    static constexpr Camera kThere{{0, 0, -1}, {0, 1, 0}, {1, 0, 0}, {4000, 25, -1800}};
    static constexpr Camera kNext{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {-900, 3, 77}};
    static constexpr Camera kHome{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}, {12, 0, 34}};
    Stage() {
        const auto image = m.image;
        m.blocks[image].assign(0x1000, 0);
        for (const auto& s : mem::kSignatures) {
            auto& b = m.blocks[image + s.rva];
            if (b.size() < 16) b.assign(16, 0);
            for (uint8_t i = 0; i < s.size; ++i) b[i] = s.bytes[i];
        }
        m.blocks[image + mem::rva::ChrCtrlVtable].assign(0x100, 0);
        m.set(image + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules, uint64_t(image + mem::rva::ChrCtrlPostModules));
        m.blocks[image + mem::rva::WorldChrMan].assign(8, 0);
        m.blocks[image + scene::rva::Remo].assign(8, 0);
        wcm = m.alloc(0xB000); player = m.alloc(0x5000); ctrl = m.alloc(0x720);
        m.set(image + mem::rva::WorldChrMan, wcm);
        m.set(wcm + mem::off::WCM_LocalPlayer, player);
        m.set(player, uint64_t(image + mem::rva::PlayerInsVtable));
        m.set(player + mem::off::Chr_ChrCtrl, ctrl);
        m.set(ctrl, uint64_t(image + mem::rva::ChrCtrlVtable));
        m.set(ctrl + mem::off::Ctrl_Owner, player);
        row(ctrl + body::off::Ctrl_ModelMatrix, kHome);
        row(ctrl + body::off::Ctrl_DrawnMatrix, kHome);
        holder = pose();
        m.set(player + body::off::Chr_PoseHolder, holder);
        const auto table = m.alloc(0x400), entry = m.alloc(0xE0), path = m.alloc(80);
        m.set(player + body::off::Chr_Parts, table);
        m.set(table, uint64_t(image + body::rva::PartsVtable));
        m.set(table + body::off::Parts_First + body::off::Parts_Stride, entry);
        m.set(entry, uint64_t(image + body::rva::PartEntryVtable));
        m.set(entry + body::off::Entry_Path, path);
        for (unsigned i = 0; u"parts:/bd_m_8070.partsbnd"[i]; ++i) m.set(path + 2*i, u"parts:/bd_m_8070.partsbnd"[i]);
        own = craft(L"BD_M_8070");
        m.set(player + parts::off::Chr_Model, own.model);
        m.set(player + parts::off::Chr_ModelSet, own.set);

        copy[0] = actor(L"BD_M_8070", 0, {}, kThere);
        copy[1] = actor(L"BD_M_8070", 0, {0, .5f, 0}, kNext);
        owner = m.alloc(0x10); man = m.alloc(0x200); ins = m.alloc(0x200); play = m.alloc(0x400); cuts = m.alloc(0x40);
        const auto head = m.alloc(0x20), node = m.alloc(0x20), box = m.alloc(0x10);
        m.set(image + scene::rva::Remo, owner);
        m.set(owner + scene::off::Remo_Man, man);
        m.set(man, uint64_t(image + scene::rva::RemoVtable));
        m.set(man + scene::off::Man_Step, int32_t(4));
        m.set(man + scene::off::Man_Flags, uint32_t(3));
        m.set(man + scene::off::Man_List, head); m.set(man + scene::off::Man_List + 8, uint64_t(1));
        m.set(head, node); m.set(node + 0x10, ins);
        m.set(ins, uint64_t(image + scene::rva::InsVtable));
        m.set(ins + scene::off::Ins_Number, int32_t(100000));
        m.set(ins + scene::off::Ins_Play, box); m.set(box + 8, play);
        m.set(play, uint64_t(image + scene::rva::PlayVtable));
        m.set(play + scene::off::Play_Cuts, cuts); m.set(play + scene::off::Play_Count, int32_t(3));
        for (int i = 0; i < 3; ++i) {           // the third one has no actor at all
            const auto one = m.alloc(0x100), acts = m.alloc(0x10);
            m.set(cuts + 8*i, one);
            m.set(one + scene::off::Cut_Number, int32_t(i));
            const auto other = m.alloc(0x40);
            m.set(acts, i < 2 ? copy[i].act : other);
            m.set(one + scene::off::Cut_Acts, acts); m.set(one + scene::off::Cut_Acts + 8, acts + 8);
        }
    }
    [[nodiscard]] bool shown(uintptr_t display) const { return m.get<uint32_t>(display + parts::off::Disp_Flags) & 1; }
    [[nodiscard]] int32_t fade(uintptr_t display) const { return m.get<int32_t>(display + parts::off::Disp_FadeRow); }
    [[nodiscard]] bool whole(const Craft& c) const {
        for (const auto d : {c.core, c.arms, c.booster[0], c.booster[1]})
            if (m.get<uint32_t>(d + parts::off::Disp_Flags) != kShown || fade(d) != kRow) return false;
        return true;
    }
};

// The reading of a copy is that of the controlled AC, had it the same pose and stood there.
void reads() {
    Stage s;
    auto& m = s.m;
    body::Reader reader;
    const auto home = reader.read(m);
    REQUIRE(home && home->model == 8070 && nearly(home->ground.position, Stage::kHome.position));
    const auto copy = scene::copyOf(m, s.copy[0].act);
    REQUIRE(copy && copy->from.actor == s.copy[0].act && copy->from.holder == s.copy[0].holder && copy->from.model == 8070 && copy->set == s.copy[0].act + scene::off::Act_Parts);
    const auto there = reader.read(m, &copy->from);
    REQUIRE(there && there->model == 8070 && !there->mission && !there->motion && there->drawn && there->player == s.player);
    REQUIRE(there->generation != home->generation && there->skeleton.holder == s.copy[0].holder);
    REQUIRE(nearly(there->ground.position, Stage::kThere.position) && same(there->ground, there->root));
    s.row(s.ctrl + body::off::Ctrl_ModelMatrix, Stage::kThere);
    s.row(s.ctrl + body::off::Ctrl_DrawnMatrix, Stage::kThere);
    const auto moved = body::Reader{}.read(m);
    REQUIRE(moved && same(moved->spine, there->spine) && same(moved->root, there->root) && nearly(moved->neck, there->neck) && nearly(moved->head, there->head) &&
            nearly(moved->left, there->left) && nearly(moved->right, there->right));
    REQUIRE(body::sample(*there, 1, 1.f));
    // The other one, bowed by half a metre, and back: every change of the skeleton is a new generation.
    const auto second = scene::copyOf(m, s.copy[1].act);
    const auto next = second ? reader.read(m, &second->from) : std::nullopt;
    REQUIRE(next && next->generation != there->generation && nearly(next->spine.position, plus(Stage::kNext.position, plus(kAt[2], {0, .5f, 0}))));
    // No PlayerIns at all: the copy is enough.
    m.set(s.wcm + mem::off::WCM_LocalPlayer, uint64_t(0));
    REQUIRE(!reader.read(m) && reader.read(m, &second->from) && reader.read(m, &second->from)->player == s.copy[1].act);
    REQUIRE(m.written.empty());
}

// What cannot be told, or whose core cannot be hidden, is no copy to sit in.
void broken() {
    const auto refuses = [](auto&& spoil) {
        Stage s;
        REQUIRE(scene::copyFits(s.m, s.copy[0].act));
        spoil(s, s.copy[0]);
        REQUIRE(!scene::copyFits(s.m, s.copy[0].act) && s.m.written.empty());
    };
    const uint64_t odd = 0x140001000ull;
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act, odd); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Itself, odd); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Itself + 0x21, uint8_t(1)); });      // the AC plays itself
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Itself + 0x21, uint8_t(7)); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Anim, uint64_t(0)); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.anim + scene::off::Anim_Pose, uint64_t(0)); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.holder, odd); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Model, uint64_t(0)); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.model + scene::off::Model_Root, uint64_t(0)); });
    refuses([&](Stage& s, Actor& a) { s.m.blocks.erase(a.root); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Parts, uint64_t(0)); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.craft.set, odd); });
    refuses([&](Stage& s, Actor& a) { s.m.set(a.craft.set + parts::off::Set_ChrModel, s.own.model); });     // another AC's
    refuses([&](Stage& s, Actor& a) { s.m.set(a.craft.set + parts::off::Set_Slots + 8*parts::Core, uint64_t(0)); });
    Stage s;
    REQUIRE(!scene::copyFits(s.m, 0) && !scene::copyFits(s.m, s.player) && !scene::copyFits(s.m, 0x1234));
}

// Which cutscenes: a copy is sat in in the story only. Out of the hangar and into the arena the game's own picture stays (the player, 2026-12-25).
void whichOnes() {
    static_assert(scene::showsOwnAc(41100010) && !scene::mayUseCopy(41100010) && scene::mayUseCopy(41100000) && scene::mayUseCopy(41100030));   // 236
    static_assert(!scene::mayUseCopy(0) && !scene::mayUseCopy(100000) && !scene::mayUseCopy(200010) && scene::mayUseCopy(250020) && scene::mayUseCopy(3200010));
    for (const int32_t n : scene::kOwnAc) {
        Stage s;
        s.m.set(s.ins + scene::off::Ins_Number, n);
        const bool optional = n != 100000 && n != 41100010 && n/100 != 2000;
        if (!scene::fromSeat(n)) continue;          // the openings, by their one value
        scene::Reader with, without;
        with.fits = &scene::copyFits;
        for (const int cut : {0, 1, 0}) {
            s.cut(cut);
            const auto r = with.read(s.m), plain = without.read(s.m);
            REQUIRE(r.known && r.cut && r.cutscene == n && r.own && r.away == !optional);
            REQUIRE(plain.known && plain.own && plain.away);
        }
        // The AC plays it itself: from the seat, whichever it is.
        for (const auto& c : s.copy) s.m.set(c.act + scene::off::Act_Itself + 0x21, uint8_t(1));
        REQUIRE(!with.read(s.m).away && !without.read(s.m).away && s.m.written.empty());
    }
}

// Cut by cut, with and without leave to sit in copies.
void cutByCut() {
    Stage s;
    auto& m = s.m;
    scene::OwnCut with, without;
    const auto away = [&] { REQUIRE(without.away(m, 100000, true)); return with.away(m, 100000, true, &scene::copyFits); };
    REQUIRE(!away() && with.copy() == s.copy[0].act);
    s.cut(1);
    REQUIRE(!away() && with.copy() == s.copy[1].act);
    s.cut(2);
    REQUIRE(away() && !with.copy());                                   // nobody there
    s.cut(0);
    REQUIRE(!away() && with.copy() == s.copy[0].act);
    // Its pose is gone for a moment: the seat rests. For longer: the ordinary view, until it is there again.
    m.set(s.copy[0].anim + scene::off::Anim_Pose, uint64_t(0));
    for (unsigned i = 0; i < scene::OwnCut::kLost; ++i) REQUIRE(!away());
    REQUIRE(away() && away());
    m.set(s.copy[0].anim + scene::off::Anim_Pose, s.copy[0].holder);
    REQUIRE(!away());
    m.set(s.copy[0].anim + scene::off::Anim_Pose, uint64_t(0));
    for (unsigned i = 0; i < scene::OwnCut::kLost; ++i) REQUIRE(!away());   // counted anew
    m.set(s.copy[0].anim + scene::off::Anim_Pose, s.copy[0].holder);
    // Built a few pictures after the cut began.
    scene::OwnCut late;
    m.set(s.copy[0].act + scene::off::Act_Parts, uint64_t(0));
    REQUIRE(late.away(m, 100000, true, &scene::copyFits) && late.away(m, 100000, true, &scene::copyFits));
    m.set(s.copy[0].act + scene::off::Act_Parts, s.copy[0].craft.set);
    REQUIRE(!late.away(m, 100000, true, &scene::copyFits));
    // The AC plays itself: no copy, with or without leave.
    m.set(s.copy[0].act + scene::off::Act_Itself + 0x21, uint8_t(1));
    scene::OwnCut real, plain;
    REQUIRE(!real.away(m, 100000, true, &scene::copyFits) && !real.copy() && !plain.away(m, 100000, true) && !plain.copy());
    // The end: the stage is taken down a moment before the view. The AC of the game is not taken for a copy then, and a copy not for the AC of the game.
    s.cut(1);
    REQUIRE(!late.away(m, 100000, true, &scene::copyFits) && late.copy() == s.copy[1].act);
    m.blocks.erase(s.copy[0].act);
    m.blocks.erase(s.copy[1].act);
    s.cut(0);
    m.set(s.man + scene::off::Man_List + 8, uint64_t(0));
    REQUIRE(!real.away(m, 100000, true, &scene::copyFits) && !real.copy() && !late.away(m, 100000, true, &scene::copyFits) && late.copy() == s.copy[1].act);
    REQUIRE(m.written.empty());
}

// Where the pilot sits, one camera write after the other, as camera.cpp asks.
void rests() {
    Stage s;
    auto& m = s.m;
    body::Reader reader;
    scene::Ride ride;
    Vec place{};
    const auto look = [&](int32_t number) {
        const auto whose = ride.look(m, number);
        REQUIRE(!whose.rests || !whose.copy);
        if (whose.rests) return false;
        const auto r = reader.read(m, whose.copy ? &whose.copy->from : nullptr);
        REQUIRE(r);
        place = r->ground.position;
        return true;
    };
    REQUIRE(look(100000) && nearly(place, Stage::kThere.position));
    // A cut without the AC, before the view has left the seat: the seat stays, it does not jump to the controlled AC.
    s.cut(2);
    for (int i = 0; i < 5; ++i) REQUIRE(!look(100000) && nearly(place, Stage::kThere.position));
    s.cut(1);
    REQUIRE(look(100000) && nearly(place, Stage::kNext.position));
    m.set(s.copy[1].anim + scene::off::Anim_Pose, uint64_t(0));
    REQUIRE(!look(100000) && nearly(place, Stage::kNext.position));
    m.set(s.copy[1].anim + scene::off::Anim_Pose, s.copy[1].holder);
    // The next cutscene, whose list is not there yet. Then it is.
    m.set(s.ins + scene::off::Ins_Number, int32_t(100001));
    m.set(s.play + scene::off::Play_Count, int32_t(0));
    REQUIRE(!look(100001) && !look(0) && nearly(place, Stage::kNext.position));
    m.set(s.play + scene::off::Play_Count, int32_t(3));
    REQUIRE(look(100001) && nearly(place, Stage::kNext.position));
    // The AC plays itself: in the controlled one.
    m.set(s.copy[0].act + scene::off::Act_Itself + 0x21, uint8_t(1));
    s.cut(0);
    REQUIRE(look(100001) && nearly(place, Stage::kHome.position) && !ride.look(m, 100001).actor);
    // The openings of a sortie are as they were: whatever cut plays, the controlled AC.
    s.cut(2);
    REQUIRE(look(200010) && nearly(place, Stage::kHome.position));
    // Nothing is known about the cutscene at all: as without copies.
    ride.reset();
    REQUIRE(!ride.look(m, 0).rests && !ride.look(m, 0).actor && m.written.empty());
}

// Whatever is hidden comes back on the AC it was hidden on, and nothing goes to a copy that may be gone.
struct Cabin {
    Stage s;
    parts::CoreSwitch mine;
    parts::FadeSwitch solid;
    scene::CopyParts theirs;
    Cabin() {
        mine.linger(3); solid.linger(3); theirs.core.linger(3); theirs.fade.linger(3);
        mine.apply(s.m, true); solid.apply(s.m, true);
        REQUIRE(!s.shown(s.own.core) && !s.shown(s.own.booster[0]) && s.shown(s.own.arms) && s.fade(s.own.arms) == 0);
    }
    bool turn(const Actor& a) { return theirs.turn(s.m, a.act + scene::off::Act_Parts); }
    bool sit(const Actor& a) {              // one camera write, as camera.cpp does it
        const bool ready = turn(a);
        mine.apply(s.m, false); solid.apply(s.m, false);
        if (ready) theirs.core.apply(s.m, true), theirs.fade.apply(s.m, true);
        return ready;
    }
    [[nodiscard]] bool hidden(const Actor& a) const { return !s.shown(a.craft.core) && !s.shown(a.craft.booster[0]) && !s.shown(a.craft.booster[1]) && s.fade(a.craft.arms) == 0; }
    [[nodiscard]] bool holds() const { return theirs.core.holding() || theirs.fade.holding() || theirs.core.away(); }
};
void switches() {
    Cabin c;
    auto& s = c.s;
    auto& m = s.m;
    REQUIRE(c.sit(s.copy[0]) && c.hidden(s.copy[0]) && s.shown(s.copy[0].craft.arms) && c.theirs.core.arms() == 7010 && !c.theirs.left());
    for (int i = 0; i < 4; ++i) REQUIRE(c.sit(s.copy[0]));
    REQUIRE(s.whole(s.own) && !c.mine.holding() && !c.solid.holding());      // after the linger the controlled AC is whole
    REQUIRE(c.hidden(s.copy[0]) && s.whole(s.copy[1].craft));
    // The next cut: at once, with no linger.
    REQUIRE(c.sit(s.copy[1]) && c.theirs.left() == true && s.whole(s.copy[0].craft) && c.hidden(s.copy[1]));
    // Its arms are put away as well, and come back.
    c.theirs.core.take(parts::CoreSwitch::OwnArms);
    REQUIRE(c.sit(s.copy[1]) && !c.theirs.left() && !s.shown(s.copy[1].craft.arms) && (c.theirs.core.away() & parts::CoreSwitch::OwnArms));
    REQUIRE(c.sit(s.copy[0]) && s.whole(s.copy[1].craft) && !s.shown(s.copy[0].craft.arms));
    c.theirs.core.take(0);
    REQUIRE(c.sit(s.copy[0]) && s.shown(s.copy[0].craft.arms));
    // Somebody writes the same word whenever it is read: tried again, for this is the only chance. Two of three tries fail.
    m.busy = s.copy[0].craft.core + parts::off::Disp_Flags;
    m.turns = 5;
    REQUIRE(c.sit(s.copy[1]) && !m.turns && s.shown(s.copy[0].craft.core) && s.shown(s.copy[0].craft.booster[0]) && s.fade(s.copy[0].craft.arms) == kRow);
    m.busy = 0;
    m.set(s.copy[0].craft.core + parts::off::Disp_Flags, kShown);
    // Seen from outside for the rest of the cutscene: everything is given back after the linger.
    for (int i = 0; i < 3; ++i) REQUIRE(!c.theirs.turn(m, 0) && c.hidden(s.copy[1]));
    for (unsigned i = 3; i < scene::CopyParts::kIdle; ++i) REQUIRE(!c.theirs.turn(m, 0));
    REQUIRE(s.whole(s.copy[1].craft) && !c.holds());
    m.written.clear();
    REQUIRE(!c.theirs.turn(m, 0) && m.written.empty());
    // Back in the controlled AC.
    c.mine.apply(m, true); c.solid.apply(m, true);
    REQUIRE(!s.shown(s.own.core) && c.mine.holding() && c.solid.holding());
    for (int i = 0; i < 4; ++i) c.mine.apply(m, false), c.solid.apply(m, false);
    REQUIRE(s.whole(s.own));
    // Not allowed (AC6VR_CORE_HIDE=0): a copy is left as it is too.
    Cabin d;
    d.theirs.core.allow(false); d.theirs.fade.allow(false);
    REQUIRE(d.sit(d.s.copy[1]) && d.s.whole(d.s.copy[1].craft));
}
// The copy of the cut before is taken down, but its old addresses can still be read: they may belong to anything. Not one byte goes there.
void gone() {
    const uint64_t odd = 0x140001000ull;
    const auto cutAfter = [](auto&& spoil) {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]) && c.hidden(s.copy[0]));
        spoil(s, s.copy[0]);
        s.m.written.clear();
        REQUIRE(c.turn(s.copy[1]) && c.theirs.left() == false && s.m.written.empty() && !c.holds() && c.hidden(s.copy[0]));
        REQUIRE(c.sit(s.copy[1]) && c.hidden(s.copy[1]) && c.hidden(s.copy[0]));
    };
    cutAfter([&](Stage& s, Actor& a) { s.m.set(a.craft.set + parts::off::Set_ChrModel, s.own.model); });       // the parts are another model's by now
    cutAfter([&](Stage& s, Actor& a) { s.m.set(a.craft.set, odd); });
    cutAfter([&](Stage& s, Actor& a) { s.m.set(a.act, odd); });
    cutAfter([&](Stage& s, Actor& a) { s.m.set(a.act + scene::off::Act_Parts, uint64_t(0)); });
    // The switches themselves look at the owner of the set as well.
    {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]));
        s.m.set(s.copy[0].craft.set + parts::off::Set_ChrModel, s.own.model);
        s.m.written.clear();
        c.theirs.core.of(s.m, 0); c.theirs.fade.of(s.m, 0);
        REQUIRE(s.m.written.empty() && !c.holds());
    }
    // The whole cutscene is off the list, everything of it can still be read. The seat rests there for some pictures more.
    {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]) && scene::stage(s.m) == s.ins);
        s.m.set(s.man + scene::off::Man_List + 8, uint64_t(0));
        s.m.written.clear();
        REQUIRE(!scene::stage(s.m) && !c.turn(s.copy[0]) && !c.holds() && !c.turn(s.copy[0]) && !c.theirs.turn(s.m, 0) && s.m.written.empty() && c.hidden(s.copy[0]));
    }
    // Another cutscene is on the list.
    {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]));
        const auto next = s.m.alloc(0x200);
        s.m.set(s.m.get<uintptr_t>(s.m.get<uintptr_t>(s.man + scene::off::Man_List)) + 0x10, next);
        REQUIRE(!scene::stage(s.m));                                        // not of its class
        s.m.set(next, uint64_t(s.m.image + scene::rva::InsVtable));
        s.m.written.clear();
        REQUIRE(scene::stage(s.m) == next && c.turn(s.copy[1]) && !c.theirs.left() && !c.holds() && s.m.written.empty() && c.hidden(s.copy[0]));
    }
    // It does not stand while it is seen from outside, and never does again: forgotten.
    {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]));
        s.m.set(s.copy[0].act, odd);        // the switches alone would not see that: the set and its model still belong together
        s.m.written.clear();
        for (unsigned i = 0; i < scene::CopyParts::kIdle; ++i) REQUIRE(!c.theirs.turn(s.m, 0));
        REQUIRE(!c.holds() && s.m.written.empty());
        s.m.set(s.copy[0].act, uint64_t(s.m.image + scene::rva::ActVtable));
        REQUIRE(!c.theirs.turn(s.m, 0) && s.m.written.empty());
    }
    // Torn for one write while the pilot sits in it: nothing is written, nothing forgotten.
    {
        Cabin c;
        auto& s = c.s;
        REQUIRE(c.sit(s.copy[0]));
        s.m.set(s.copy[0].anim + scene::off::Anim_Pose, uint64_t(0));
        s.m.written.clear();
        REQUIRE(!c.turn(s.copy[0]) && s.m.written.empty() && c.holds());
        s.m.set(s.copy[0].anim + scene::off::Anim_Pose, s.copy[0].holder);
        REQUIRE(c.sit(s.copy[0]) && c.sit(s.copy[1]) && s.whole(s.copy[0].craft));
    }
}
}  // namespace

int main() {
    try {
        reads();
        broken();
        cutByCut();
        whichOnes();
        rests();
        switches();
        gone();
        std::puts("scene copy: ok");
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "scene copy: %s\n", e.what());
        return 1;
    }
}
