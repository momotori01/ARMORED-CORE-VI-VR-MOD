// CPU only. The scene reading on a synthetic address space, and the decisions made from it.
#include "ac6_scene.hpp"
#include "scene_view.hpp"
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
struct Fake final : mem::Memory {
    std::map<uintptr_t, std::vector<unsigned char>> blocks;
    uintptr_t image = 0x140000000ull, next = 0x7ff4f0000000ull;
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return false;
        --it;
        if (a + n > it->first + it->second.size()) return false;
        std::memcpy(out, it->second.data() + (a - it->first), n);
        return true;
    }
    bool write(uintptr_t, const void*, size_t) const noexcept override {
        ++writes;
        return false;
    }
    uintptr_t base() const noexcept override { return image; }
    mutable int writes{};
    uintptr_t alloc(size_t n) {
        const auto at = next;
        blocks[at].assign(n, 0);
        next += (n + 0x1fff) & ~size_t(0xfff);
        return at;
    }
    template<class T> void set(uintptr_t a, const T& v) {
        auto it = blocks.upper_bound(a);
        REQUIRE(it != blocks.begin());
        --it;
        REQUIRE(a + sizeof(T) <= it->first + it->second.size());
        std::memcpy(it->second.data() + (a - it->first), &v, sizeof(T));
    }
};
struct World {
    Fake m;
    uintptr_t remo, man, wcm, chr, ctrl, pad, base, table, data, menu;
    World() {
        const auto image = m.image;
        for (const auto& s : mem::kSignatures) {
            auto& block = m.blocks[image + s.rva];
            if (block.size() < s.size) block.assign(s.size, 0);
            std::memcpy(block.data(), s.bytes.data(), s.size);
        }
        for (const auto rva : {scene::rva::Remo, scene::rva::Menu, mem::rva::WorldChrMan}) m.blocks[image + rva].assign(8, 0);
        remo = m.alloc(0x10); man = m.alloc(0x200); wcm = m.alloc(0xB000); chr = m.alloc(0x400);
        ctrl = m.alloc(0x700); pad = m.alloc(0x400); base = m.alloc(0x400); table = m.alloc(0x200);
        data = m.alloc(0x300); menu = m.alloc(0x100);
        m.set(image + scene::rva::Menu, menu);
        m.set(menu, image + scene::rva::MenuVtable);
        m.set(image + scene::rva::Remo, remo);
        m.set(remo + 8, man);
        m.set(man, image + scene::rva::RemoVtable);
        m.set(man + 0x40, int32_t{1});
        m.set(image + mem::rva::WorldChrMan, wcm);
        m.set(wcm + mem::off::WCM_LocalPlayer, chr);
        m.set(chr, image + mem::rva::PlayerInsVtable);
        m.set(chr + mem::off::Chr_ChrCtrl, ctrl);
        m.set(chr + mem::off::Chr_Modules, table);
        m.set(ctrl, image + mem::rva::ChrCtrlVtable);
        m.set(ctrl + mem::off::Ctrl_Owner, chr);
        m.set(ctrl + mem::off::Ctrl_MoveCtrl, pad);
        m.set(pad, image + mem::rva::PadCtlVtable);
        m.set(pad + mem::off::Ctl_Owner, chr);
        m.set(base, image + mem::rva::BaseCtlVtable);
        m.set(base + mem::off::Ctl_Owner, chr);
        m.set(table, data);
        m.set(data, image + scene::rva::DataVtable);
        m.set(data + scene::off::Data_Ap, int32_t{9000});
    }
};

// The cuts of one cutscene: with the own AC or not, only the first scene of the list, nothing broken moves the answer.
void cuts() {
    World w;
    auto& m = w.m;
    const auto image = m.image;
    const auto node = m.alloc(0x40), first = m.alloc(0x40), one = m.alloc(0x200), box = m.alloc(0x40), play = m.alloc(0x400), list = m.alloc(0x40);
    const auto name = [&](const char16_t* text) {
        const auto at = m.alloc(0x60) + 4;              // as in the files: aligned to 4, not to 8
        for (int i = 0; text[i]; ++i) m.set(at + 2*i, text[i]);
        return at;
    };
    const auto act = [&](uintptr_t vtable, const char16_t* text) {
        const auto at = m.alloc(0x400);
        m.set(at, vtable);
        m.set(at + 0xB0, name(text));
        m.set(at + 0x3A8, image + scene::rva::YesNoVtable);
        m.set(at + 0x3C8, uint8_t{0});
        m.set(at + 0x3C9, uint8_t{1});                  // the character of the game plays it
        return at;
    };
    const auto cut = [&](int32_t n, std::vector<uintptr_t> acts) {
        const auto at = m.alloc(0x100), a = m.alloc(0x40);
        for (size_t i = 0; i < acts.size(); ++i) m.set(a + 8*i, acts[i]);
        m.set(at + 0x20, a);
        m.set(at + 0x28, a + 8*acts.size());
        m.set(at + 0x68, n);
        m.set(list + 8*n, at);
        return at;
    };
    const auto person = image + scene::rva::ActVtable, camera = image + 0x3A20000;
    const auto me = act(person, u"c0000_0000"), foe = act(person, u"c0000_0010"), eye = act(camera, u"c0000_0000");
    cut(0, {eye, foe});
    cut(1, {eye, foe, me});
    const auto third = cut(2, {eye});
    m.set(w.man + 0x40, int32_t{4});
    m.set(w.man + 0x150, uint32_t{3});
    m.set(w.man + 0xB0, node);
    m.set(w.man + 0xB8, uint64_t{1});
    m.set(node, first);
    m.set(first + 0x10, one);
    m.set(one, image + scene::rva::InsVtable);
    m.set(one + 0xB8, int32_t{10000020});
    m.set(one + 0xC0, box);
    m.set(box + 8, play);
    m.set(play, image + scene::rva::PlayVtable);
    m.set(play + 0x260, list);
    m.set(play + 0x278, int32_t{3});
    const auto at = [&](int32_t n) {m.set(play + 0x27C, n);};
    scene::Reader reader;
    at(-1);                                             // not begun: the one it begins with
    REQUIRE(reader.read(m).own && reader.read(m).away);
    at(0);
    REQUIRE(reader.read(m).away);
    at(1);
    REQUIRE(!reader.read(m).away && reader.read(m).own);
    at(2);
    REQUIRE(reader.read(m).away);
    at(3);                                              // no such cut: as it was
    REQUIRE(reader.read(m).away);
    at(1);
    REQUIRE(!reader.read(m).away);
    m.set(third + 0x68, int32_t{7});                    // another cut than the list says
    at(2);
    REQUIRE(!reader.read(m).away);
    m.set(third + 0x68, int32_t{2});
    REQUIRE(reader.read(m).away);                       // readable a frame later
    m.set(one + 0xB8, int32_t{0});                      // the number of the cutscene cannot be read for a moment
    REQUIRE(reader.read(m).away);
    m.set(one + 0xB8, int32_t{10000020});
    REQUIRE(reader.read(m).away);
    m.set(w.man + 0xB8, uint64_t{0});                   // the end: off the list, the camera still its own
    m.set(w.man + 0x14C, int32_t{10000020});
    REQUIRE(reader.read(m).away);
    m.set(w.man + 0xB8, uint64_t{1});
    const auto end = mem::getOr(m, third + 0x28, uintptr_t{0});
    m.set(third + 0x28, uintptr_t{0});
    REQUIRE(reader.read(m).away);                       // known already, not looked through again
    REQUIRE(scene::Reader{}.read(m).away);              // for a new one it is unreadable: no seat, whoever plays there
    m.set(one + 0xB8, int32_t{10100000});               // a cutscene without the AC
    REQUIRE(!reader.read(m).own && !reader.read(m).away);
    m.set(one + 0xB8, int32_t{10000020});
    m.set(one, uintptr_t{0x1234});
    REQUIRE(reader.read(m).own && reader.read(m).away);
    m.set(one, image + scene::rva::InsVtable);
    m.set(third + 0x28, end);
    REQUIRE(reader.read(m).away);
    m.set(w.man + 0x150, uint32_t{0});                  // over
    REQUIRE(!reader.read(m).away);
    cut(2, {eye, me});                                  // the next one, at the same address and in the cut of the same number
    m.set(w.man + 0x150, uint32_t{3});
    REQUIRE(reader.read(m).own && !reader.read(m).away);
    cut(2, {eye, foe});
    REQUIRE(!reader.read(m).away);                      // looked through already
    m.set(one + 0xB8, int32_t{10100010});               // another one right behind it
    REQUIRE(reader.read(m).away && !m.writes);

    // copies(): the cutscene plays with a copy of the AC, the one that the seat reads stands where it was.
    const auto copies = act(person, u"c0000_0000");
    m.set(copies + 0x3C9, uint8_t{0});
    cut(0, {eye, copies});
    cut(1, {eye, me});
    cut(2, {eye, copies});
    m.set(one + 0xB8, int32_t{100000});                 // the hangar
    at(0);
    REQUIRE(reader.read(m).own && reader.read(m).away && scene::Reader{}.read(m).away);
    m.set(copies + 0x3C8, uint8_t{1});                  // the value it was made with is not the one that counts
    REQUIRE(reader.read(m).away && scene::Reader{}.read(m).away);
    m.set(copies + 0x3C8, uint8_t{0});
    at(1);
    REQUIRE(!reader.read(m).away);
    m.set(me + 0x3C9, uint8_t{0});                      // once it was the AC itself, it is for the whole cut
    REQUIRE(!reader.read(m).away && scene::Reader{}.read(m).away);
    m.set(me + 0x3C9, uint8_t{1});
    at(2);
    REQUIRE(reader.read(m).away);
    m.set(copies + 0x3C9, uint8_t{1});                  // its settings are read from the file a moment after it is there
    REQUIRE(!reader.read(m).away);
    at(0);                                              // each of these is no answer, and no answer is no seat
    m.set(copies + 0x3A8, image + scene::rva::ActVtable);
    REQUIRE(reader.read(m).away);
    m.set(copies + 0x3A8, image + scene::rva::YesNoVtable);
    REQUIRE(!reader.read(m).away);
    for (const uint8_t odd : {uint8_t{2}, uint8_t{255}}) {
        m.set(copies + 0x3C9, odd);
        REQUIRE(scene::Reader{}.read(m).away);
    }
    m.set(copies + 0x3C9, uint8_t{1});
    REQUIRE(!scene::Reader{}.read(m).away);
    m.set(w.man + 0xB8, uint64_t{0});                   // the end of one that was seen from the seat: still from there
    m.set(w.man + 0x14C, int32_t{100000});
    REQUIRE(!reader.read(m).away && scene::Reader{}.read(m).away && !m.writes);
}

// What that makes of a whole cutscene: with a copy in it, the game's own picture from its first frame to its last.
void copied() {
    scene::Director d;
    scene::Reading r;
    r.known = r.control = r.placed = r.own = r.scene = r.cut = true;
    r.mission = 2010;
    uint64_t ms = 1000;
    for (const int number : {100000, 10000020, 230000, 200010}) {
        r.cutscene = number;
        r.away = number != 200010;
        int on{}, rides{};
        for (int i = 0; i < 90; ++i) {
            const auto s = d.step(r, ms += 11, {.ride = true});
            on += s.cinema == scene::Edge::on;
            rides += s.riding;
            REQUIRE(!(s.riding && r.away));
        }
        REQUIRE(on == (number == 100000) && rides == (r.away ? 0 : 90));     // on once, and it stays on until a seat is there
    }
}

void reading() {
    World w;
    scene::Reader reader;
    auto r = reader.read(w.m);
    REQUIRE(r.known && !r.cut && !r.loading && !r.paused && r.control && r.ap == 9000);
    // Bit 0 alone is the prologue: the game's own camera still draws.
    w.m.set(w.man + 0x40, int32_t{2});
    w.m.set(w.man + 0x150, uint32_t{1});
    REQUIRE(scene::remo(w.m)->active() && !reader.read(w.m).cut && reader.read(w.m).scene);
    w.m.set(w.man + 0x40, int32_t{4});
    w.m.set(w.man + 0x150, uint32_t{3});
    REQUIRE(reader.read(w.m).cut);
    // Which cutscene: from the list of those in play, else the one before. Anything broken is "no number", not "unknown".
    REQUIRE(!reader.read(w.m).cutscene && !reader.read(w.m).own);
    {
        const auto node = w.m.alloc(0x40), first = w.m.alloc(0x40), one = w.m.alloc(0x200);
        w.m.set(w.man + 0xB0, node);
        w.m.set(node, first);
        w.m.set(first + 0x10, one);
        w.m.set(one + 0xB8, int32_t{10000020});
        w.m.set(w.man + 0x14C, int32_t{200010});
        REQUIRE(reader.read(w.m).cutscene == 200010 && reader.read(w.m).own);
        w.m.set(w.man + 0xB8, uint64_t{1});
        REQUIRE(reader.read(w.m).cutscene == 10000020 && reader.read(w.m).own);
        w.m.set(one + 0xB8, int32_t{10100000});
        REQUIRE(reader.read(w.m).cutscene == 10100000 && !reader.read(w.m).own);
        for (const int32_t n : {-1, 200000000}) {
            w.m.set(one + 0xB8, n);
            REQUIRE(reader.read(w.m).known && !reader.read(w.m).cutscene && !reader.read(w.m).own);
        }
        for (const uintptr_t broken : {uintptr_t{0}, uintptr_t{0x1111111111111111}, uintptr_t{0x7ff000000000}}) {
            w.m.set(first + 0x10, broken);
            REQUIRE(reader.read(w.m).known && reader.read(w.m).cut && !reader.read(w.m).cutscene);
        }
        w.m.set(w.man + 0xB0, uintptr_t{0});
        w.m.set(w.man + 0xB8, uint64_t{0});
        w.m.set(w.man + 0x14C, int32_t{-1});
    }
    REQUIRE(std::is_sorted(scene::kOwnAc.begin(), scene::kOwnAc.end()) && !scene::showsOwnAc(0));
    // The arrival for a sortie: from the seat by the one value. The others as before.
    for (const int32_t n : {200000, 200010, 200011, 200012}) REQUIRE(scene::fromSeat(n, true) && !scene::fromSeat(n, false) && scene::fromSeat(n) == scene::kOpeningsFromSeat);
    for (const int32_t n : {0, 200001, 9999999}) REQUIRE(!scene::fromSeat(n, true) && !scene::fromSeat(n, false));
    for (const int32_t n : {100000, 3200010, 10000020, 41000010, 50500000}) REQUIRE(scene::fromSeat(n, true) && scene::fromSeat(n, false));
    w.m.set(w.man + 0x150, uint32_t{0x7c});  // other bits
    REQUIRE(!reader.read(w.m).cut && !scene::remo(w.m)->active() && !scene::remo(w.m)->number);
    // The pause menu, its sub pages, and a menu manager that is not one.
    for (const uint32_t v : {7u, 1u}) {
        w.m.set(w.menu + 0x70, v);
        REQUIRE(reader.read(w.m).paused);
    }
    w.m.set(w.menu, uintptr_t{0x1234});
    REQUIRE(reader.read(w.m).known && !reader.read(w.m).paused);
    w.m.set(w.menu, w.m.image + scene::rva::MenuVtable);
    w.m.set(w.menu + 0x70, uint32_t{0});
    REQUIRE(!reader.read(w.m).paused);
    // The garage AC: there, but not driven.
    w.m.set(w.ctrl + mem::off::Ctrl_MoveCtrl, w.base);
    r = reader.read(w.m);
    REQUIRE(r.known && !r.control && !r.loading);
    w.m.set(w.ctrl + mem::off::Ctrl_MoveCtrl, w.pad);
    // Its AP: unreadable or nonsense is no AP, not an unknown scene.
    for (const int32_t ap : {0, -5, 20000000}) {
        w.m.set(w.data + scene::off::Data_Ap, ap);
        r = reader.read(w.m);
        REQUIRE(r.known && r.control && !r.ap);
    }
    w.m.set(w.data + scene::off::Data_Ap, int32_t{9000});
    w.m.set(w.data, uintptr_t{0x1234});
    REQUIRE(reader.read(w.m).known && !reader.read(w.m).ap);
    // No AC: a map is on its way.
    w.m.set(w.wcm + mem::off::WCM_LocalPlayer, uintptr_t{0});
    r = reader.read(w.m);
    REQUIRE(r.known && r.loading && !r.control);
    w.m.set(w.m.image + mem::rva::WorldChrMan, uintptr_t{0});  // the title, and between two maps
    r = reader.read(w.m);
    REQUIRE(r.known && r.loading && !r.control && !r.ap);
    // The number of the mission: from the first map on.
    REQUIRE(!reader.read(w.m).mission && !reader.read(w.m).game);
    const auto gameMan = w.m.alloc(0x1000);
    w.m.blocks[w.m.image + start::rva::GameMan].assign(8, 0);
    w.m.set(w.m.image + start::rva::GameMan, gameMan);
    w.m.set(gameMan + start::off::Mission, int32_t{-1});
    REQUIRE(!reader.read(w.m).mission && reader.read(w.m).game && reader.read(w.m).game->mission == -1);
    w.m.set(gameMan + start::off::Mission, int32_t{2020});
    w.m.set(gameMan + start::off::Request, int32_t{2030});
    REQUIRE(reader.read(w.m).mission == 2020 && reader.read(w.m).game->request == 2030);
    // Back from AC TEST the number stays 9100: the map tells the garage. What the game says is kept for the log.
    w.m.set(gameMan + start::off::Mission, int32_t{9100});
    w.m.set(w.m.image + mem::rva::WorldChrMan, w.wcm);
    w.m.set(w.wcm + scene::off::World_Map, scene::kGarageMap);
    REQUIRE(reader.read(w.m).mission == 9100);    // no AC there: the map is not a place yet
    w.m.set(w.wcm + mem::off::WCM_LocalPlayer, w.chr);
    REQUIRE(reader.read(w.m).mission == start::garage && reader.read(w.m).game->mission == 9100);
    for (const uint32_t map : {0x5A0000u, ~0u}) {
        w.m.set(w.wcm + scene::off::World_Map, map);
        REQUIRE(reader.read(w.m).mission == 9100 && reader.read(w.m).placed == (map != ~0u));
    }
    REQUIRE(w.m.writes == 0);
}
// The films: only one of the story's own, only while it plays, and nothing that is merely unreadable.
struct Cinema : World {
    uintptr_t movie, one, letters;
    Cinema() {
        m.blocks[m.image + scene::rva::Movie].assign(8, 0);
        movie = m.alloc(0x170); one = m.alloc(0x180); letters = m.alloc(0x100);
        m.set(m.image + scene::rva::Movie, movie);
        m.set(movie, m.image + scene::rva::MovieVtable);
        m.set(movie + scene::off::Movie_Film, one);
        m.set(one, m.image + scene::rva::FilmVtable);
        m.set(one + scene::off::Film_Busy, uint8_t{1});
        m.set(one + scene::off::Film_Step, int32_t{6});
        name(u"movie:/s10_00_0020_cut0010_00.bk2");
    }
    void name(std::u16string_view text) {
        const auto at = one + scene::off::Film_Name;
        const bool inside = text.size() < 8;
        if (!inside) m.set(at + 0x08, letters);
        for (size_t i = 0; i < text.size(); ++i) m.set((inside ? at + 0x08 : letters) + i*2, text[i]);
        m.set(at + 0x18, uint64_t{text.size()});
        m.set(at + 0x20, uint64_t{inside ? 7 : text.size() | 7});
    }
};
void films() {
    using scene::storyFilm;
    REQUIRE(storyFilm(u"movie:/s10_10_0000_cut0070_00.bk2") && storyFilm(u"movie:/2k/s50_40_0010.bk2") && storyFilm(u"s20_20_0070"));
    REQUIRE(!storyFilm(u"movie:/7000.bk2") && !storyFilm(u"movie:/80010100.bk2") && !storyFilm(u"movie:/menu_monitor_noise.bk2"));
    REQUIRE(!storyFilm(u"") && !storyFilm(u"s1") && !storyFilm(u"movie:/dummyMovie.bk2") && !storyFilm(u"/s10_00/7000.bk2"));
    // The overlay of every sortie's opening: the scene behind it is real. Only a test run counts it.
    REQUIRE(!storyFilm(u"movie:/s00_20_0000_cut0010_00.bk2") && storyFilm(u"movie:/s00_20_0000_cut0010_00.bk2", true));
    REQUIRE(!storyFilm(u"movie:/7000.bk2", true));
    // Two cutscenes play a full film named by a number alone. Only while the cutscene draws the picture.
    REQUIRE(storyFilm(u"movie:/2080.bk2", false, true) && storyFilm(u"1210", false, true) && !storyFilm(u"movie:/2080.bk2"));
    REQUIRE(!storyFilm(u"movie:/s00_20_0011_cut0010_00.bk2", false, true) && !storyFilm(u"movie:/menu_monitor_noise.bk2", false, true));
    REQUIRE(!storyFilm(u"", false, true) && !storyFilm(u"movie:/.bk2", false, true) && !storyFilm(u"movie:/20a0.bk2", false, true));
    Cinema w;
    const auto film = [&] { return scene::film(w.m); };
    w.name(u"movie:/s00_20_0000_cut0010_00.bk2");
    scene::Reader trial;
    REQUIRE(!trial.read(w.m).film);
    trial.sharedFilms = true;
    REQUIRE(trial.read(w.m).film);
    w.name(u"movie:/s10_00_0020_cut0010_00.bk2");
    REQUIRE(film() && scene::Reader{}.read(w.m).film);
    for (const auto text : {u"movie:/7000.bk2", u"movie:/menu_monitor_noise.bk2", u"7.bk2"}) {
        w.name(text);
        REQUIRE(!film());
    }
    // The help's film in a tutorial window: not the story's, and the gauges below the window are to be known as hidden.
    w.name(u"movie:/7000.bk2");
    REQUIRE(scene::Reader{}.read(w.m).guide && !scene::Reader{}.read(w.m).film);
    w.name(u"movie:/menu_monitor_noise.bk2");
    REQUIRE(!scene::Reader{}.read(w.m).guide);
    {
        scene::Director d;
        scene::Reading shut;
        shut.known = shut.control = true;
        auto open = shut;
        open.guide = true;
        REQUIRE(d.step(open, 1000).window && d.step(shut, 1200).window && !d.step(shut, 1260).window);
        REQUIRE(d.step(open, 1300).window && !d.step({}, 1310).window);
    }
    w.name(u"movie:/1210.bk2");
    REQUIRE(!scene::Reader{}.read(w.m).film);
    w.m.set(w.man + 0x150, uint32_t{3});
    REQUIRE(scene::Reader{}.read(w.m).film && !scene::Reader{}.read(w.m).guide);
    w.m.set(w.man + 0x150, uint32_t{1});    // its lead-in: the game's own camera
    REQUIRE(!scene::Reader{}.read(w.m).film);
    w.m.set(w.man + 0x150, uint32_t{0});
    w.name(u"s10_00");              // short names lie inside the string itself
    REQUIRE(film());
    w.name(u"movie:/a/folder/much/longer/than/the/window/of/the/reader/s20_00_0000_cut0010_00.bk2");
    REQUIRE(film());
    for (const int32_t step : {-1, 0, 4, 8, 9}) {
        w.m.set(w.one + scene::off::Film_Step, step);
        REQUIRE(!film());
    }
    w.m.set(w.one + scene::off::Film_Step, int32_t{5});
    REQUIRE(film());
    w.m.set(w.one + scene::off::Film_Busy, uint8_t{0});
    REQUIRE(!film());
    // Broken values: no film, and the rest of the reading stands.
    const auto broken = [](auto&& damage) {
        Cinema c;
        damage(c);
        const auto r = scene::Reader{}.read(c.m);
        return r.known && !r.film;
    };
    REQUIRE(broken([](Cinema& c) { c.m.set(c.m.image + scene::rva::Movie, uintptr_t{0}); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.movie, uintptr_t{0x1234}); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.movie + scene::off::Movie_Film, uintptr_t{0}); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.one, uintptr_t{0x1234}); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.one + scene::off::Film_Name + 0x08, uintptr_t{0x7ff000000000}); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.one + scene::off::Film_Name + 0x18, uint64_t{1} << 40); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.one + scene::off::Film_Name + 0x20, uint64_t{1} << 40); }));
    REQUIRE(broken([](Cinema& c) { c.m.set(c.one + scene::off::Film_Name + 0x18, uint64_t{0}); }));
    REQUIRE(w.m.writes == 0);
    World none;                     // the pointer itself cannot be read
    REQUIRE(scene::Reader{}.read(none.m).known && !scene::Reader{}.read(none.m).film);
}
void unknown() {
    const auto read = [](World& w) { scene::Reader reader; return reader.read(w.m).known; };
    { World w; REQUIRE(read(w)); }
    { World w; w.m.set(w.m.image + mem::kSignatures[0].rva, uint8_t{0x90}); REQUIRE(!read(w)); }
    { World w; w.m.set(w.m.image + scene::rva::Remo, uintptr_t{0}); REQUIRE(!read(w)); }
    { World w; w.m.set(w.remo + 8, uintptr_t{0x1111111111111111}); REQUIRE(!read(w)); }
    { World w; w.m.set(w.remo + 8, uintptr_t{0x7ff000000000}); REQUIRE(!read(w)); }  // unmapped
    { World w; w.m.set(w.man, w.m.image + 0x1000); REQUIRE(!read(w)); }
    { World w; w.m.set(w.man + 0x40, int32_t{77}); REQUIRE(!read(w)); }
    { World w; w.m.set(w.m.image + mem::rva::WorldChrMan, uintptr_t{0x1111}); REQUIRE(!read(w)); }
}

using scene::Director;
using scene::Edge;
using scene::Reading;
// Runs `frames` of 90 Hz and counts what was asked for.
struct Play {
    Director d;
    Director::Config c;
    uint64_t ms = 1000;
    int on{}, off{}, sortie{}, play{}, riding{}, opening{};
    bool now{};
    void run(const Reading& r, int frames, int step = 11) {
        for (int i = 0; i < frames; ++i) {
            ms += step;
            const auto s = d.step(r, ms, c);
            on += s.cinema == Edge::on;
            off += s.cinema == Edge::off;
            sortie += s.sortie;
            play += s.play;
            REQUIRE(!s.play || (!s.riding && !d.inCinema()));
            riding += now = s.riding;
            opening += s.opening;
            REQUIRE(s.riding || !s.opening);
            REQUIRE(!(s.riding && d.inCinema()));
        }
    }
};
constexpr Reading garage{true, false, false, false, false, false, {}};
constexpr Reading loading{true, false, false, true, false, false, {}};
constexpr Reading mission{true, false, false, false, false, true, 9000};
constexpr Reading leadIn{true, true, false, false, false, true, 9000};
constexpr Reading cutscene{true, true, true, false, false, true, 9000};
constexpr Reading pausing{true, false, false, false, true, true, 9000};

void cinema() {
    Play p;
    p.run(mission, 100);
    REQUIRE(p.on == 0 && p.off == 0 && p.sortie == 0 && p.play == 100);  // attached in mid-mission
    p.run(cutscene, 1);
    REQUIRE(p.on == 1);  // on the first frame of the cut
    p.run(cutscene, 500);
    // One cut to the next: no flash of the cabin in between.
    p.run(mission, 8);
    p.run(cutscene, 50);
    REQUIRE(p.on == 1 && p.off == 0);
    p.run(mission, 30);
    REQUIRE(p.on == 1 && p.off == 1 && !p.d.inCinema());
    // Lost while on: ends after a second. Lost while off: nothing.
    p.run(cutscene, 10);
    p.run({}, 80);
    REQUIRE(p.on == 2 && p.off == 1);
    p.run({}, 20);
    REQUIRE(p.off == 2);
    p.run({}, 500);
    REQUIRE(p.on == 2 && p.off == 2 && p.sortie == 0);
    // In hand only while it is: from the end of the cut on, and not while nobody knows.
    REQUIRE(p.play > 100 && p.play <= 100 + 30);
}
// "Cutscenes: from the cockpit where possible". One choice per cutscene.
void riding() {
    static_assert(scene::garage == start::garage);
    const auto cut = [](int number, bool own) { auto r = cutscene; r.cutscene = number; r.own = own; return r; };
    const auto ride = [](Play& p) { p.c.ride = true; };
    const Reading mine = cut(10000020, true), other = cut(10100000, false);
    {   // Off: the cinema as before, whoever is in it.
        Play p;
        p.run(mission, 10);
        p.run(mine, 100);
        REQUIRE(p.on == 1 && p.riding == 0);
    }
    Play p;
    ride(p);
    p.run(mission, 10);
    p.run(leadIn, 30);
    REQUIRE(p.on == 0 && p.riding == 0);
    p.run(mine, 100);
    REQUIRE(p.on == 0 && p.riding == 100 && p.now && !p.d.inCinema());
    p.run(mission, 8);                      // between two cuts
    p.run(mine, 50);
    REQUIRE(p.riding == 158 && p.on == 0);
    p.run(cut(0, false), 5);                // its number cannot be read for a moment
    REQUIRE(p.riding == 163 && p.on == 0);
    p.c.ride = false;                       // the setting changes in the middle: from the next one on
    p.run(mine, 5);
    REQUIRE(p.riding == 168 && p.on == 0);
    p.c.ride = true;
    p.run(mission, 30);
    REQUIRE(!p.now && p.on == 0 && p.off == 0);
    // Without the own AC: cinema. Straight on into one with it, and back.
    p.run(other, 50);
    REQUIRE(p.on == 1 && !p.now);
    p.run(mine, 50);
    REQUIRE(p.on == 1 && p.off == 1 && p.now);
    p.run(other, 50);
    REQUIRE(p.on == 2 && p.off == 1 && !p.now);
    p.run(mission, 30);
    REQUIRE(p.off == 2 && !p.now);
    // A number that comes late changes nothing in this one, but the next is told apart.
    p.run(cut(0, false), 3);
    p.run(mine, 50);
    REQUIRE(p.on == 3 && !p.now && p.d.inCinema());
    p.run(cut(10100010, true), 5);
    REQUIRE(p.off == 3 && p.now && !p.opening);
    p.run({}, 80);                          // lost: ends after a second
    REQUIRE(p.now);
    p.run({}, 20);
    REQUIRE(!p.now && p.off == 3);
    // A film in the middle leaves the choice alone, a hit during it is none.
    auto film = mine;
    film.film = true;
    film.ap = 5000;
    p.run(mine, 10);
    p.run(film, 100);
    REQUIRE(p.now);
    {   // The pilot changes to the normal view in the middle: the cinema at once, and it stays for this cutscene.
        Play q;
        ride(q);
        q.run(mission, 10);
        q.run(mine, 20);
        REQUIRE(q.now && q.on == 0);
        q.c.cabin = false;
        q.run(mine, 20);
        REQUIRE(!q.now && q.on == 1 && q.off == 0 && q.riding == 20);
        q.c.cabin = true;
        q.run(mine, 20);
        REQUIRE(!q.now && q.on == 1 && q.off == 0);
        q.run(mission, 30);
        REQUIRE(q.off == 1);
        q.run(mine, 20);
        REQUIRE(q.now && q.on == 1);
    }
    {   // A cut without the AC is the game's own picture, the next one with it is seen from the seat again.
        auto gone = mine;
        gone.away = true;
        Play q;
        ride(q);
        q.run(mission, 10);
        q.run(gone, 40);                    // before it comes in for the first time
        REQUIRE(q.on == 1 && !q.now);
        q.run(mine, 40);
        REQUIRE(q.on == 1 && q.off == 1 && q.now && q.riding == 40);
        q.run(gone, 40);
        REQUIRE(q.on == 2 && q.off == 1 && !q.now && q.d.inCinema());
        q.c.ride = false;                   // the setting is for the next cutscene, not for the next cut
        q.run(mine, 40);
        REQUIRE(q.on == 2 && q.off == 2 && q.now);
        q.run(gone, 40);
        q.c.cabin = false;                  // the normal view: no seat any more in this cutscene
        q.run(gone, 10);
        q.c.cabin = true;
        q.run(mine, 40);
        REQUIRE(q.on == 3 && q.off == 2 && !q.now);
        q.run(mission, 30);
        REQUIRE(q.off == 3 && !q.now);
        Play off;                           // without the setting nothing of it
        off.run(mission, 10);
        off.run(gone, 20);
        off.run(mine, 20);
        REQUIRE(off.on == 1 && off.off == 0 && off.riding == 0);
    }
    {   // The first thing of a sortie: the cabin is told before the ride, and once.
        Play q;
        ride(q);
        q.run(loading, 100);
        q.run(mine, 100);
        REQUIRE(q.sortie == 1 && q.now && q.on == 0);
        q.run(mission, 100);
        REQUIRE(q.sortie == 1 && q.play > 80 && q.play < 100);
        // Not in the garage: its AC is not out yet.
        q.run(loading, 100);
        auto hangar = mine;
        hangar.mission = scene::garage;
        hangar.control = false;
        q.run(hangar, 100);
        REQUIRE(q.sortie == 1 && q.now);
    }
}
// Nothing is drawn around the seat: the game's own picture, once and to the end of the stretch (236, the log of 2026-12-31).
void bare() {
    constexpr int kBare = int(scene::Stage::kBare);
    const auto cut = [](int number, bool away = false, unsigned bare = 0) { auto r = cutscene; r.cutscene = number; r.own = true; r.away = away; r.bare = bare; return r; };
    // `n` pictures without a thing, the first of them the one after `from`
    const auto empty = [](Play& p, Reading r, int n, unsigned from = 0) { for (int i = 1; i <= n; ++i) { r.bare = from + unsigned(i); p.run(r, 1); } };
    const auto ride = [](Play& p) { p.c.ride = true; p.run(mission, 10); };
    {   // Things for 3 s, then none for 20 s, a few again: one change, and no way back in the cuts that follow at once.
        Play p;
        ride(p);
        p.run(cut(30000000), 215);
        REQUIRE(p.now && p.on == 0 && p.riding == 215);
        empty(p, cut(30000000), kBare - 1);
        REQUIRE(p.now && p.on == 0);
        empty(p, cut(30000000), 1447, kBare - 1);
        REQUIRE(!p.now && p.on == 1 && p.off == 0 && p.riding == 215 + kBare - 1 && p.d.inCinema());
        p.run(cut(30000000), 700);
        REQUIRE(!p.now && p.on == 1 && p.off == 0);
        p.run(cut(30000000, true), 400);    // without the AC
        REQUIRE(!p.now && p.on == 1 && p.off == 0);
        p.run(cut(30000000), 100);          // and with it again: a stretch of its own
        REQUIRE(p.now && p.on == 1 && p.off == 1);
        p.run(mission, 30);
        p.run(cut(30000010), 100);          // the next cutscene begins anew
        REQUIRE(p.now && p.on == 1 && p.off == 1);
    }
    {   // 30000040: the game's picture has been empty for 7 s when a cut with the AC begins, as empty. Not one picture from the seat.
        // Then a cut without the AC, and one with the hall around the AC: from the seat, all of it.
        Play p;
        ride(p);
        p.run(cut(30000040, true), 2000);
        empty(p, cut(30000040, true), 658);
        empty(p, cut(30000040), 550, 658);
        REQUIRE(p.on == 1 && p.off == 0 && p.riding == 0);
        empty(p, cut(30000040, true), 200, 1208);
        p.run(cut(30000040, true), 600);
        p.run(cut(30000040), 1300);
        REQUIRE(p.on == 1 && p.off == 1 && p.riding == 1300);
    }
    {   // Out of an empty picture into a cut with a stage: from the seat with its first picture.
        Play p;
        ride(p);
        empty(p, cut(41100000, true), 100);
        empty(p, cut(41100000), 2, 100);
        REQUIRE(!p.now && p.riding == 0);
        p.run(cut(41100000), 500);
        REQUIRE(p.now && p.riding == 500 && p.on == 1 && p.off == 1);
    }
    {   // What stretches with a stage had: up to 13 empty pictures, at their beginning and in between.
        Play p;
        ride(p);
        for (int i = 0; i < 20; ++i) {
            empty(p, cut(30000020), 13);
            p.run(cut(30000020), 60);
        }
        REQUIRE(p.on == 0 && p.riding == 20 * 73);
    }
    {   // The count stands still (no picture is drawn twice any more): it says nothing.
        Play p;
        ride(p);
        p.run(cut(30000020, false, 500), 500);
        REQUIRE(p.on == 0 && p.riding == 500);
    }
    {   // The arrival for a sortie is from the seat whatever is around, and without the setting nothing changes.
        Play p;
        p.run(mission, 10);
        empty(p, cut(200010), 400);
        REQUIRE(p.on == 0 && p.opening == 400);
        Play off;
        off.run(mission, 10);
        empty(off, cut(30000000), 400);
        off.run(cut(30000000), 100);
        REQUIRE(off.on == 1 && off.off == 0 && off.riding == 0);
    }
    {   // It is told for the log while it holds, and only then.
        Director d;
        uint64_t ms = 1000;
        int told{};
        for (unsigned i = 0; i < 100; ++i) d.step(cut(30000000, false, i), ms += 11, {.ride = true}), told += d.bare();
        REQUIRE(told == 100 - kBare);
        d.step(cut(30000000, true, 100), ms += 11, {.ride = true});
        REQUIRE(!d.bare());
    }
}
// The seconds before every sortie show the own AC from outside, in both eyes ("before the cockpit I see the whole AC", the headset of
// 2026-12-24): from the seat, whatever is chosen for the cutscenes of the story.
void arrival() {
    const auto cut = [](int number, bool own = true) { auto r = cutscene; r.cutscene = number; r.own = own; return r; };
    static_assert(scene::opening(200000) && scene::opening(200010) && scene::opening(200012));
    static_assert(!scene::opening(0) && !scene::opening(100000) && !scene::opening(199999) && !scene::opening(200100) && !scene::opening(210000) &&
                  !scene::opening(3600050) && !scene::opening(20200010) && !scene::opening(50400010));
    // The two sorties of that log (16:18:36 and 16:55:18), its Scene lines in ms. Nothing is chosen in the settings.
    for (const auto& [load, wait, lead, scene_] : {std::array{998, 1056, 347, 5141}, std::array{956, 1035, 330, 5110}}) {
        Play p;
        const auto ms = [&](const Reading& r, int n) { p.run(r, n / 11); };
        ms(garage, 2000);
        ms(loading, load);
        ms(mission, wait);
        REQUIRE(p.sortie == 1 && !p.now);
        ms(leadIn, lead);
        ms(cut(200010), scene_);
        REQUIRE(p.on == 0 && p.now && p.riding == scene_ / 11 && p.opening == p.riding && !p.d.inCinema());
        ms(mission, 110);                   // still from the seat: no picture from behind the AC in between
        REQUIRE(p.now && p.on == 0);
        ms(mission, 3000);
        REQUIRE(!p.now && p.on == 0 && p.off == 0 && p.sortie == 1 && p.play > 0);
    }
    for (const int number : {200011, 200012}) {
        Play p;
        p.run(loading, 100);
        p.run(cut(number), 500);
        REQUIRE(p.on == 0 && p.opening == 500 && p.sortie == 1);
    }
    for (const int number : {100000, 3600050, 50400010}) {      // the story, and the way there: the cinema as before
        Play p;
        p.run(mission, 10);
        p.run(cut(number), 100);
        REQUIRE(p.on == 1 && !p.riding && !p.opening);
        p.run(cut(200010), 100);            // straight on into the opening
        REQUIRE(p.on == 1 && p.off == 1 && p.opening == 100);
        p.run(cut(number), 100);            // and out of it
        REQUIRE(p.on == 2 && p.off == 1 && p.opening == 100 && !p.now);
        p.c.ride = true;                    // chosen: from the seat, but no opening
        p.run(mission, 30);
        p.run(cut(number), 100);
        if (number == 100000) REQUIRE(p.on == 3 && p.riding == 100 && p.opening == 100); // garage launch stays on screen
        else REQUIRE(p.on == 2 && p.riding == 200 && p.opening == 100);
    }
    {   // Each shot of it, also one that the AC is not in. Its number a moment late or lost: from there on.
        Play p;
        auto gone = cut(200010);
        gone.away = true;
        p.run(gone, 40);
        p.run(cut(200010), 40);
        p.run(cut(0, false), 5);
        p.run(gone, 40);
        REQUIRE(p.on == 0 && p.opening == 125);
        Play late;
        late.run(cut(0, false), 2);
        REQUIRE(late.on == 1);
        late.run(cut(200010), 50);
        REQUIRE(late.on == 1 && late.off == 1 && late.opening == 50);
    }
    {   // On a monitor, and in the normal view: the game's own picture.
        Play monitor, plain;
        monitor.c.open = false;
        plain.c.cabin = false;
        for (Play* p : {&monitor, &plain}) {
            p->run(loading, 100);
            p->run(cut(200010), 100);
            REQUIRE(p->on == 1 && !p->riding && p->sortie == 0);
            p->run(mission, 100);
            REQUIRE(p->off == 1 && p->sortie == 1);
        }
        Play change;                        // to the normal view in the middle: the cinema, and it stays
        change.run(cut(200010), 20);
        change.c.cabin = false;
        change.run(cut(200010), 20);
        change.c.cabin = true;
        change.run(cut(200010), 20);
        REQUIRE(change.on == 1 && change.off == 0 && change.riding == 20 && change.opening == 20);
    }
}
void sortie() {
    {
        Play p;
        p.run(garage, 100);
        p.run(loading, 300);
        p.run(garage, 60);  // the AC is there, not yet handed over
        REQUIRE(p.sortie == 0 && p.play == 0);
        p.run(mission, 1);
        REQUIRE(p.sortie == 1 && p.play == 1);
        p.run(mission, 4500);
        REQUIRE(p.sortie == 1 && p.play == 4501);
        p.run(pausing, 5000);                   // the buttons are the menu's
        REQUIRE(p.play == 4501);
        p.run(mission, 1000);
        REQUIRE(p.sortie == 1 && p.play == 5501);
        // The next map asks again.
        p.run(loading, 10);
        p.run(garage, 100);
        REQUIRE(p.play == 5501 && p.sortie == 1);
        p.run(loading, 10);
        p.run(mission, 5);
        REQUIRE(p.sortie == 2 && p.play == 5506);
    }
    {
        // Ten minutes in the dark, and hit a hundred times: the same step all along, nothing in it that a cabin could start by.
        Play p;
        p.run(loading, 10);
        p.run(mission, 1);
        Reading shot = mission;
        for (int n = 0; n < 100; ++n) {
            shot.ap = *shot.ap - 85;
            for (int k = 0; k < 546; ++k) {
                const auto s = p.d.step(shot, p.ms += 11, p.c);
                REQUIRE(s.play && !s.sortie && s.cold && !s.riding && !s.opening && !s.window && s.cinema == Edge::none);
            }
        }
        static_assert(sizeof(scene::Step) == 7);    // a new field: is it a reason to start the cabin? (BACKLOG 161)
    }
    {
        // The mission opens with a scene: cold cabin when the scene gives way.
        Play p;
        p.run(loading, 10);
        p.run(cutscene, 900);
        REQUIRE(p.on == 1 && p.sortie == 0);
        p.run(mission, 5);
        REQUIRE(p.sortie == 0 && p.off == 0);
        p.run(mission, 20);
        REQUIRE(p.sortie == 1 && p.off == 1 && p.play > 0);
        p.run(loading, 10);
        p.run(mission, 6000);
        REQUIRE(p.sortie == 2);
    }
    {
        Play p;
        p.run(loading, 5);
        p.run(mission, 100, 1000);
        REQUIRE(p.sortie == 1 && p.play == 100);
        // Reading lost in the middle: nothing starts by itself, and no press counts.
        p.run({}, 5000);
        REQUIRE(p.sortie == 1 && p.play == 100 && p.on == 0 && p.off == 0);
    }
}
scene::Sight unnumbered(const Reading& r) {
    scene::Sight s;
    static_cast<Reading&>(s) = r;
    return s;
}
// `asked`: the mission the game was asked for, as it stands for 0.4 s of a change. `saved`: the last checkpoint's.
scene::Sight with(const Reading& r, int mission, bool film = false, int asked = -1, int saved = -1) {
    auto s = unnumbered(r);
    s.mission = mission;
    s.game = start::Game{mission, asked, saved, saved < 0 ? -1 : 10000000};
    s.film = film;
    return s;
}
// The first picture in the eyes may be the mission's, when a button was pressed before the garage's.
void firstLook() {
    Reading r;
    REQUIRE(scene::awaitsGarageView(r));   // nothing can be read: as before
    r.mission = 7920;
    REQUIRE(scene::awaitsGarageView(r));
    r.known = true;
    REQUIRE(!scene::awaitsGarageView(r));
    r.mission = 9100;                      // AC TEST
    REQUIRE(!scene::awaitsGarageView(r));
    r.mission = scene::garage;
    REQUIRE(scene::awaitsGarageView(r));
    r.scene = r.cut = true;                // the scene of the departure: the number is still the garage's
    REQUIRE(!scene::awaitsGarageView(r));
    r.scene = r.cut = false;
    r.mission.reset();                     // the title
    REQUIRE(scene::awaitsGarageView(r));
}

// Cold from the garage, running when the fight goes on.
void starts() {
    scene::Follower f;
    // Our own lines, so that a change of the built-in table (docs/mission_start.md) does not reach this test.
    const auto table = start::parse("2020 cold\n2030 cold\n9100 cold\n9200 running\n");
    uint64_t ms = 1000;
    int cold = 0, running = 0;
    const auto run = [&](const scene::Sight& r, int frames) {
        for (int i = 0; i < frames; ++i) {
            const auto s = f.step(r, ms += 11, table);
            if (s.sortie) ++(s.cold ? cold : running);
        }
    };
    run(with(loading, 9001), 10);
    run(with(garage, 9001), 100);
    run(with(garage, 2020), 60);     // the number changes before the garage goes
    run(with(loading, 2020), 200);
    REQUIRE(cold == 0 && running == 0);
    run(with(mission, 2020), 100);
    REQUIRE(cold == 1 && running == 0 && f.last.why == start::Why::file);
    run(with(loading, 2020), 200);   // the next area: nobody asked for the mission
    run(with(mission, 2020), 100);
    REQUIRE(cold == 1 && running == 1 && f.last.why == start::Why::midway);
    run(with(loading, 2020, false, 2020), 40);        // again from the beginning: asked for, and no checkpoint is left
    run(with(loading, 2020), 100);
    run(with(mission, 2020), 100);
    REQUIRE(cold == 2 && running == 1 && f.last.why == start::Why::file);
    run(with(mission, 2020, false, 2020, 2020), 40);  // from the checkpoint: asked for as well
    run(with(loading, 2020, false, -1, 2020), 100);
    run(with(mission, 2020, false, -1, 2020), 100);
    REQUIRE(cold == 2 && running == 2 && f.last.why == start::Why::midway);
    run(with(loading, 9001), 200);
    run(with(garage, 9001), 100);
    run(with(loading, 9100), 60);
    run(with(mission, 9100), 100);
    REQUIRE(cold == 3 && running == 2);
    run(with(loading, 9001), 60);
    run(with(garage, 9001), 100);
    run(with(loading, 9200), 60);
    run(with(mission, 9200), 100);
    REQUIRE(cold == 3 && running == 3 && f.last.why == start::Why::file);
    // The garage with the number of the last sortie still in the game: the next mission starts from the garage all the same.
    auto stale = with(garage, 9001);
    stale.game->mission = 9200;
    run(with(loading, 9200, false, 9001), 60);
    run(stale, 100);
    run(with(garage, 2020), 30);
    run(with(loading, 2020, false, 2020), 60);
    run(with(mission, 2020), 100);
    REQUIRE(cold == 4 && running == 3 && f.last.why == start::Why::file);
    // The number cannot be read: as before this table, in the dark.
    run(unnumbered(loading), 60);
    run(unnumbered(mission), 100);
    REQUIRE(cold == 5 && running == 3 && f.last.why == start::Why::unknown);
    // A film over the first moments: the sortie waits for its end.
    run(with(loading, 9001), 60);
    run(with(garage, 9001), 60);
    run(with(loading, 2030), 60);
    run(with(mission, 2030, true), 300);
    REQUIRE(cold == 5);
    run(with(mission, 2030), 5);
    REQUIRE(cold == 6 && running == 3);
}

using scene::Panel;
// The presents around it: a camera that is steady or not, and stereo as addon.cpp decides it.
struct Eyes {
    scene::Switcher s;
    scene::View v;
    uint64_t ms = 1000;
    unsigned steady{}, stereo{}, flat{}, changes{};
    bool permit{true}, armed{};
    std::optional<scene::Place> camera;
    void run(const Reading& r, int frames, bool even = true) {
        for (int i = 0; i < frames; ++i) {
            ms += 11;
            steady = even ? std::min(steady + 1, 360u) : 0;
            v = s.step(r, permit, armed, ms, camera);
            const bool now = permit && v.flat == Panel::none && steady >= v.calm;
            changes += now != armed;
            armed = now;
            ++(armed ? stereo : flat);
        }
    }
    void press(const Reading& r) {   // F8 off and on
        permit = false;
        run(r, 10);
        permit = true;
        run(r, 1);
    }
};
void views() {
    const Reading hangar = with(garage, 9001), leaving = with(garage, 2020), load = with(loading, 2020);
    const Reading fight = with(mission, 2020);
    Reading opening = with(cutscene, 2020), film = with(cutscene, 2020, true);
    opening.own = film.own = true;      // the AC is in it: after the film the world comes back
    Eyes e;
    // The permit is there from the launcher on: the title, then the garage with its menu on the panel, however long.
    e.run(with(loading, -1), 1000, false);
    e.run(hangar, 3000);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::garage && !e.v.keepSeat);
    // The sortie: no key. Flat while loading even if a camera stays steady.
    e.run(leaving, 60);
    e.run(load, 20);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load && !e.v.keepSeat);
    e.run(load, 300);
    e.run(fight, 1, false);
    REQUIRE(e.v.flat == Panel::load && e.v.calm == 45);   // a quarter of a second more: a scene may follow at once
    e.run(fight, 44);
    REQUIRE(e.v.flat == Panel::none);
    REQUIRE(!e.armed);
    e.run(fight, 1);
    REQUIRE(e.armed && !e.v.keepSeat);                    // the first picture in the eyes: forward is where the pilot looks
    e.run(fight, 1);
    REQUIRE(e.v.keepSeat);
    // The opening scene in the cinema frame, a film inside it on the panel, and back.
    e.changes = 0;
    e.run(opening, 200);
    REQUIRE(e.armed && e.changes == 0);
    e.run(film, 300);
    REQUIRE(!e.armed && e.v.flat == Panel::film && e.changes == 1);
    e.run(opening, 10);              // the next film may follow
    e.run(film, 100);
    e.run(opening, 10);
    REQUIRE(e.changes == 1);
    e.run(opening, 60);
    REQUIRE(e.armed && e.changes == 2);
    e.run(fight, 1000);
    REQUIRE(e.armed && e.changes == 2);
    // One bad reading is no load, and an uneven camera costs half a second, not five.
    e.run(load, 3);
    e.run({}, 5);
    e.run(fight, 10);
    REQUIRE(e.changes == 2);
    e.run(fight, 1, false);
    e.run(fight, 45);
    REQUIRE(e.armed && e.changes == 4);
    // A scene in the middle: one present with all its cameras, two more, and the picture is there again.
    e.changes = 0;
    e.run(opening, 1, false);
    e.run(opening, 2);
    REQUIRE(!e.armed && e.v.flat == Panel::none);
    e.run(opening, 1);
    REQUIRE(e.armed && e.changes == 2);
    e.run(fight, 100);                                    // and its end stops nothing, however short it was
    REQUIRE(e.armed && e.changes == 2);
    // Shot down, or the result: no control, and an uneven camera costs no more than in the fight.
    auto over = fight;
    over.control = false;
    e.run(over, 1, false);
    e.run(over, 44);
    REQUIRE(!e.armed && e.v.flat == Panel::none);
    e.run(over, 1);
    REQUIRE(e.armed && e.changes == 4);
    // Home: the garage's menus on the panel, however long, and the next sortie again in stereo.
    e.run(with(loading, 9001), 200);
    e.run(hangar, 2000);
    REQUIRE(!e.armed && e.v.flat == Panel::garage);
    e.run(leaving, 60);
    REQUIRE(!e.armed && e.v.flat == Panel::garage);   // the number runs ahead: no flash of the hangar
    e.stereo = 0;
    e.run(load, 200);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);   // and none before the load counts as one
    e.run(fight, 50);
    REQUIRE(e.armed);
    // Back in the garage F8 brings the hangar in stereo, forward where the pilot looks now.
    e.run(with(loading, 9001), 200);
    e.run(hangar, 100);
    e.permit = false;
    e.run(hangar, 400);
    REQUIRE(!e.armed && e.v.flat == Panel::none && !e.v.keepSeat);
    e.permit = true;
    e.run(hangar, 1);
    REQUIRE(e.armed && !e.v.keepSeat);
    e.run(hangar, 500);
    REQUIRE(e.armed);
    // The first F8 only in the garage: VR is on, the menu stays on the panel. The next one shows the hangar.
    Eyes menu;
    menu.permit = false;
    menu.camera = scene::Place{-17.476f, 3.308f, 12.525f};
    menu.run(hangar, 400);
    menu.permit = true;
    menu.run(hangar, 400);
    REQUIRE(menu.stereo == 0 && menu.v.flat == Panel::garage);
    menu.press(hangar);
    REQUIRE(menu.armed);
    // Opening a page of the menu moves the garage's camera: the panel, from there to the mission.
    menu.camera = scene::Place{-17.461f, 3.370f, 12.414f};
    menu.run(hangar, 400);
    REQUIRE(menu.armed);
    menu.camera = scene::Place{-6.f, 2.5f, 4.f};
    menu.run(hangar, 1);
    REQUIRE(!menu.armed && menu.v.flat == Panel::garage);
    menu.camera = scene::Place{-17.476f, 3.308f, 12.525f};   // and back to the first page: still the menu
    menu.run(hangar, 1000);
    REQUIRE(!menu.armed);
    menu.run(leaving, 60);
    menu.run(load, 100, false);
    menu.camera = scene::Place{};
    menu.run(fight, 45);
    REQUIRE(menu.armed && menu.v.keepSeat);
    for (int i = 0; i < 100; ++i) {                          // a mission may move the camera as it likes
        menu.camera->x += 5;
        menu.run(fight, 1);
    }
    REQUIRE(menu.armed);
    // F8 off holds against everything.
    e.permit = false;
    e.stereo = 0;
    for (const Reading& r : {hangar, load, fight, opening, film, fight}) e.run(r, 500);
    REQUIRE(e.stereo == 0);
    e.permit = true;
    e.run(fight, 1);
    REQUIRE(e.armed);
    // F8 off and on during a film: the pilot wants stereo. The film after the next scene is on the panel again.
    e.run(film, 400);
    REQUIRE(!e.armed);
    e.press(film);
    e.run(film, 5);
    REQUIRE(e.armed && e.v.flat == Panel::none);
    e.run(opening, 100);
    e.run(film, 5);
    REQUIRE(!e.armed && e.v.flat == Panel::film);
    // The reading is lost, or the number of the mission is: the rule there was before.
    e.run({}, 100);
    REQUIRE(e.v.flat == Panel::none && e.v.calm == 360);
    Eyes old;
    old.run({}, 359);
    REQUIRE(!old.armed);
    old.run({}, 1);
    REQUIRE(old.armed);
    old.run(garage, 500);
    REQUIRE(old.armed && old.v.calm == 360);
    old.run(mission, 500);
    REQUIRE(old.armed && old.v.calm == 45);
}
// The AC TEST of 2026-12-22 21:48 (seconds in the log): how much of the opening scene is in stereo.
void opening() {
    const auto share = [](unsigned wait) {
        Eyes e;
        e.run(with(garage, 9001), 400);
        e.run(with(loading, 9100), 65, false);    // 16.55 .. 17.26
        const Reading in = with(mission, 9100), cut = with(cutscene, 9100);
        unsigned seen = 0;
        const int before = 165, length = 473;     // 17.26 .. 19.08 .. 24.28
        for (int i = 0; i < before + length; ++i) {
            e.run(i < before ? in : cut, 1);
            seen += i >= before && e.v.flat == Panel::none && e.steady >= wait;
        }
        return double(seen) / length;
    };
    REQUIRE(share(45) == 1.0);
    REQUIRE(share(360) < 0.65);
}
// Mission 7920 of 2026-12-23 09:55 (41w): a steady camera behind the loading picture, the AC handed over 0.14 s
// before its opening scene, whose first picture moves the camera. The cockpit showed up for those 0.14 s.
void handover() {
    Eyes e;
    e.run(with(garage, 9001), 400);
    e.run(with(loading, 7920), 100, false);
    e.run(with(loading, 7920), 500);
    e.stereo = 0;
    e.run(with(leadIn, 7920), 13);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);
    // Its camera is said to run two or three presents before its first own picture: nothing of that is shown.
    e.run(with(cutscene, 7920), 3);
    e.run(with(cutscene, 7920), 1, false);
    e.run(with(cutscene, 7920), 4);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);
    e.run(with(cutscene, 7920), 1);
    REQUIRE(e.armed);
    e.changes = 0;
    e.run(with(cutscene, 7920), 300);
    REQUIRE(e.changes == 0);
    // The longest wait of the runs of 42a: 0.47 s from the end of the load to the scene's camera (2030).
    e.run(with(loading, 2030), 500);
    e.stereo = 0;
    e.run(with(mission, 2030), 4);
    e.run(with(leadIn, 2030), 40);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);
    e.run(with(cutscene, 2030), 7, false);                // a slow start: as soon as the camera is even
    e.run(with(cutscene, 2030), 2);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::none);
    e.run(with(cutscene, 2030), 1);
    REQUIRE(e.armed);
    // A scene that never gets a camera of its own: the cockpit after a second.
    e.run(with(loading, 2030), 500);
    e.run(with(leadIn, 2030), 88);
    REQUIRE(!e.armed);
    e.run(with(leadIn, 2030), 5);
    REQUIRE(e.armed);
    // Without a scene the cockpit is there after that quarter of a second.
    e.run(with(loading, 7920), 500);
    e.run(with(mission, 7920), 22);
    REQUIRE(!e.armed);
    e.run(with(mission, 7920), 2);
    REQUIRE(e.armed);
    // F8 pressed on while loading: stereo at once, and the end of the load takes nothing away.
    e.run(with(loading, 7920), 500);
    e.press(with(loading, 7920));
    REQUIRE(e.armed);
    e.changes = 0;
    e.run(with(mission, 7920), 200);
    REQUIRE(e.armed && e.changes == 0);
}
// Mission 2010 of 2026-12-23 05:47 (41u): the AC stood in no map for 4.6 s, in a sky without ground, behind the
// loading picture. Then the map, 3000 AP less, a film, a scene.
void smuggling() {
    Reading sky = with(mission, 2010), land = with(mission, 2010), lead = with(leadIn, 2010), cut = with(cutscene, 2010);
    sky.placed = false;
    sky.ap = 9080;
    land.ap = lead.ap = cut.ap = 6080;
    cut.own = true;             // the AC is in it (10_00_0020)
    Reading film = cut;
    film.film = true;
    Eyes e;
    e.run(with(garage, 9001), 400);
    e.run(with(loading, 2010), 130, false);
    e.stereo = 0;
    e.run(sky, 420);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);
    // Home again: the garage's AC has no map for a second either, and no stereo.
    Eyes home;
    Reading late = with(garage, 9100), back = with(garage, 9001);
    late.placed = false;
    home.run(with(mission, 9100), 400);
    REQUIRE(home.armed);
    home.run(with(loading, 9100), 80);
    home.stereo = 0;
    home.run(late, 90);
    home.run(back, 1000);
    REQUIRE(home.stereo == 0 && home.v.flat == Panel::garage);
    e.run(lead, 50);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::load);
    e.run(cut, 12);
    REQUIRE(e.armed);
    e.stereo = 0;
    e.run(film, 8700);
    REQUIRE(e.stereo == 0 && e.v.flat == Panel::film);
    e.run(cut, 100);
    REQUIRE(e.armed);
    e.run(land, 100);
    REQUIRE(e.armed);
    // An AC that never gets a map: stereo after half a minute.
    e.run(with(loading, 2010), 100);
    e.run(sky, 2600);
    REQUIRE(!e.armed);
    e.run(sky, 200);
    REQUIRE(e.armed);
    // The cabin: dark before the pilot sees it, and it stays so. Over the sky without ground there is nothing to press for yet.
    Play p;
    p.run(loading, 100);
    p.run(sky, 420);
    REQUIRE(p.sortie == 1 && p.play == 0);
    p.run(land, 5);
    REQUIRE(p.play == 5);
    p.run(lead, 50);
    p.run(film, 8700);
    p.run(cut, 3800);
    p.run(land, 3000);
    REQUIRE(p.play > 2900 && p.sortie == 1);
    // The same without a scene in between.
    Play q;
    q.run(loading, 100);
    q.run(sky, 420);
    q.run(land, 1000);
    REQUIRE(q.sortie == 1 && q.play == 1000);
}
// The AC TEST of 2026-12-22 18:15 (docs/body_camera.md), in ms at about 10 a second.
void recorded() {
    Play p;
    const auto ms = [&](const Reading& r, int n) { p.run(r, n/11); };
    ms(loading, 41000);  // title
    ms(garage, 31000);
    ms(loading, 700);
    ms(mission, 11);     // the AC is handed over behind the loading picture: dark from here on
    REQUIRE(p.sortie == 1);
    ms(mission, 1390);
    ms(leadIn, 440);
    REQUIRE(p.on == 0);
    ms(cutscene, 5160);
    REQUIRE(p.on == 1 && p.off == 0);
    ms(mission, 4840);
    REQUIRE(p.off == 1);
    ms(pausing, 31400);  // the pause menu
    ms(mission, 12800);
    ms(pausing, 3100);
    REQUIRE(p.play > 18500/11 && p.play < 19500/11);  // 19 s of play so far
    ms(mission, 41400);    // the recording ends after 10 s of this
    REQUIRE(p.sortie == 1 && p.on == 1 && p.off == 1);
}
// When the seat may follow the aim: not once the AC is shot down or moved by the game, and one bad look changes nothing.
void hands() {
    scene::Hands h;
    scene::Reading r;
    REQUIRE(h.step(r, 1000));  // nothing known: as ever
    r.known = r.control = true;
    r.ap = 8900;
    REQUIRE(h.step(r, 1011));
    r.ap.reset();              // one unreadable frame
    REQUIRE(h.step(r, 1022));
    r.ap = 8900;
    REQUIRE(h.step(r, 1033));
    r.ap.reset();              // no AP left: ac6_scene.hpp gives none then
    REQUIRE(h.step(r, 2000) && h.step(r, 2149) && !h.step(r, 2150) && !h.step(r, 9000));
    r.ap = 8900;               // the same mission again
    REQUIRE(h.step(r, 9011));
    r.control = false;         // the game moves it
    REQUIRE(h.step(r, 9022) && !h.step(r, 9200));
    r.known = false;
    REQUIRE(h.step(r, 9211));
    r.known = r.control = true;
    r.ap = 1;                  // the last point: still flown
    REQUIRE(h.step(r, 9222) && h.step(r, 20000));
    REQUIRE(h.step(r, 20011, true) && h.step(r, 20160, true) && !h.step(r, 20161, true) && !h.step(r, 50000, true));  // down in a co-op sortie
    r.known = false;           // and unreadable meanwhile
    REQUIRE(!h.step(r, 50011, true));
    r.known = true;
    r.ap = 4000;               // up again
    REQUIRE(h.step(r, 50022));
}
}  // namespace

// Two endings are a film and nothing else: what follows it in the same cutscene is black (2180 and 6010, 2 and 1.5 s).
void reel() {
    const Reading fight = with(mission, 2180), film = with(cutscene, 2180, true), black = with(cutscene, 2180);
    Eyes e;
    e.run(fight, 400);
    REQUIRE(e.armed);
    e.changes = 0;
    e.run(film, 900);
    e.run(black, 90);
    e.run({}, 1);       // one unreadable frame is nothing
    e.run(black, 90);
    REQUIRE(!e.armed && e.changes == 1 && e.v.flat == Panel::film);
    e.run(with(loading, 2180), 200);
    REQUIRE(e.changes == 1 && e.v.flat == Panel::load);
    // The scene is over and the fight goes on: a quarter of a second, as after any film.
    e.run(fight, 400);
    REQUIRE(e.armed && e.changes == 2);
    e.run(film, 100);
    e.run(black, 100);
    e.run(fight, 20);
    REQUIRE(e.v.flat == Panel::film && e.changes == 3);
    e.run(fight, 45);
    REQUIRE(e.armed && e.changes == 4);
    // A scene without a film is not touched by it.
    e.run(black, 200);
    REQUIRE(e.armed && e.changes == 4);
    // One with the AC right behind a film is seen.
    auto next = black;
    next.own = true;
    e.run(film, 100);
    e.run(next, 60);
    REQUIRE(e.armed && e.changes == 6);
}

int main() {
    try {
        reading();
        cuts();
        copied();
        unknown();
        cinema();
        riding();
        bare();
        arrival();
        sortie();
        recorded();
        films();
        firstLook();
        starts();
        views();
        reel();
        opening();
        handover();
        smuggling();
        hands();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ac6_scene failure: %s\n", e.what());
        return 1;
    }
    std::puts("ac6_scene ok");
    return 0;
}
