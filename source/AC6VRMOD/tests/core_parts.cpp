// CPU only. A synthetic address space laid out like AC6 1.09: WorldChrMan,
// PlayerIns, the part model set, holders, part models and display entities.
// No game, hook, window or GPU.
#include "ac6_parts.hpp"
#include "own_head.hpp"
#include "own_parts.hpp"
#include <cstdio>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
using parts::Step;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
constexpr uint32_t kShown = 0x000100A1;  // value read from the game for every part
constexpr int32_t kAssembled = 100;      // fade row exe+0x10E80F1 gives an assembled AC (100 or 101)
constexpr int32_t kGarage = 120;         // fade row exe+0x17CA968 writes every frame in the garage

struct Fake final : mem::Memory {
    mutable std::map<uintptr_t, std::vector<unsigned char>> blocks;
    mutable std::vector<std::pair<uintptr_t, size_t>> written;
    mutable unsigned reads = 0;
    uintptr_t image = 0x140000000ull, next = 0x7ff4f0000000ull;
    bool refuse = false;
    // Another thread: the word at stir changes right after it has been read.
    mutable uintptr_t stir = 0;
    mutable uint32_t stirred = 0;

    unsigned char* at(uintptr_t a, size_t n) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return nullptr;
        --it;
        return a + n <= it->first + it->second.size() ? it->second.data() + (a - it->first) : nullptr;
    }
    bool read(uintptr_t a, void* out, size_t n) const noexcept override {
        ++reads;
        const auto* from = at(a, n);
        if (from) std::memcpy(out, from, n);
        if (from && a == stir && n == 4) { std::memcpy(at(a, n), &stirred, 4); stir = 0; }
        return from != nullptr;
    }
    bool write(uintptr_t a, const void* in, size_t n) const noexcept override {
        auto* to = refuse ? nullptr : at(a, n);
        if (!to) return false;
        std::memcpy(to, in, n);
        written.push_back({a, n});
        return true;
    }
    uintptr_t base() const noexcept override { return image; }
    // Start of the block an address lies in, or 0.
    uintptr_t blockOf(uintptr_t a) const {
        auto it = blocks.upper_bound(a);
        if (it == blocks.begin()) return 0;
        --it;
        return a < it->first + it->second.size() ? it->first : 0;
    }

    void map(uintptr_t a, size_t n) { blocks[a].assign(n, 0); }
    uintptr_t alloc(size_t n) {
        const auto a = next;
        map(a, n);
        next += (n + 0x1fff) & ~size_t(0xfff);  // an unmapped page between blocks
        return a;
    }
    template<class T> void set(uintptr_t a, const T& v) {
        auto* to = at(a, sizeof(T));
        REQUIRE(to);
        std::memcpy(to, &v, sizeof(T));
    }
    template<class T> T get(uintptr_t a) const {
        T v{};
        const auto* from = at(a, sizeof(T));
        REQUIRE(from);
        std::memcpy(&v, from, sizeof(T));
        return v;
    }
};

// One AC as the game lays it out. Every field can be damaged afterwards.
struct Craft {
    uintptr_t player{}, chrModel{}, set{};
    struct Piece { uintptr_t holder{}, model{}, item{}, display{}, text{}; } piece[parts::kSlots]{};
};

void supportedImage(Fake& f) {
    f.map(f.image, 0x1000);
    for (const auto& s : mem::kSignatures) {
        f.map(f.image + s.rva, 16);
        for (uint8_t i = 0; i < s.size; ++i) f.set(f.image + s.rva + i, s.bytes[i]);
    }
    f.map(f.image + mem::rva::ChrCtrlVtable, 0x100);
    f.set<uint64_t>(f.image + mem::rva::ChrCtrlVtable + mem::off::Ctrl_VtPostModules,
                    f.image + mem::rva::ChrCtrlPostModules);
    f.map(f.image + mem::rva::WorldChrMan, 8);
}
// A model with its display entity in place `index` of a holder.
void fit(Fake& f, uintptr_t set, Craft::Piece& p, unsigned index, const wchar_t* name, uint32_t flags, int32_t row) {
    p.model = f.alloc(0x2C0);
    f.alloc(0x40 * (1 + index));  // the item is a separate allocation, not always the next one
    p.item = f.alloc(0x700);
    p.display = f.alloc(0x2C0);
    p.text = f.alloc(0x40);
    f.set<uint64_t>(p.holder + parts::off::Holder_Model + 8 * index, p.model);
    f.set<uint64_t>(p.model, f.image + parts::rva::PartModelVtable);
    f.set<uint64_t>(p.model + parts::off::Model_Item, p.item);
    f.set<uint64_t>(p.model + parts::off::Model_Display, p.display);
    f.set<uint64_t>(p.model + parts::off::Model_Set, set);
    f.set<uint64_t>(p.item, f.image + parts::rva::ItemVtable);
    f.set<uint64_t>(p.item + parts::off::Item_Name, p.text);
    f.set<uint64_t>(p.display, f.image + parts::rva::DisplayVtable);
    f.set<uint32_t>(p.display + parts::off::Disp_Flags, flags);
    f.set<uint32_t>(p.display + parts::off::Disp_Flags + 4, 1);
    f.set<int32_t>(p.display + parts::off::Disp_FadeRow, row);
    for (unsigned i = 0; name[i]; ++i) f.set<wchar_t>(p.text + 2 * i, name[i]);
}
Craft::Piece equip(Fake& f, uintptr_t set, unsigned slot, const wchar_t* name, uint32_t flags = kShown,
                   int32_t row = kAssembled) {
    Craft::Piece p;
    p.holder = f.alloc(0x90);
    f.set<uint64_t>(set + parts::off::Set_Slots + 8 * slot, p.holder);
    f.set<uint64_t>(p.holder, f.image + parts::rva::HolderVtable);
    f.set<int32_t>(p.holder + parts::off::Holder_Count, 1);
    fit(f, set, p, 0, name, flags, row);
    return p;
}
// One more model in a holder that already has some (the booster has two).
Craft::Piece another(Fake& f, uintptr_t set, const Craft::Piece& first, const wchar_t* name, int32_t row = kAssembled) {
    Craft::Piece p;
    p.holder = first.holder;
    const auto count = f.get<int32_t>(p.holder + parts::off::Holder_Count);
    fit(f, set, p, static_cast<unsigned>(count), name, kShown, row);
    f.set<int32_t>(p.holder + parts::off::Holder_Count, count + 1);
    return p;
}
// LOADER 4 as measured in the garage.
Craft craft(Fake& f) {
    Craft c;
    const auto world = f.alloc(0xB000);
    c.player = f.alloc(0x5000);
    c.chrModel = f.alloc(0x100);
    c.set = f.alloc(0x200);
    f.set<uint64_t>(f.image + mem::rva::WorldChrMan, world);
    f.set<uint64_t>(world + mem::off::WCM_LocalPlayer, c.player);
    f.set<uint64_t>(c.player, f.image + mem::rva::PlayerInsVtable);
    f.set<uint64_t>(c.player + parts::off::Chr_Model, c.chrModel);
    f.set<uint64_t>(c.player + parts::off::Chr_ModelSet, c.set);
    f.set<uint64_t>(c.set, f.image + parts::rva::ModelSetVtable);
    f.set<uint64_t>(c.set + parts::off::Set_ChrModel, c.chrModel);
    const std::pair<unsigned, const wchar_t*> fitted[] = {
        {0, L"HD_M_1080"}, {1, L"BD_M_8070"}, {2, L"AM_M_7010"}, {3, L"LG_M_3310"}, {4, L"WP_A_9900"},
        {5, L"WP_L_1820"}, {6, L"WP_L_4320"}, {9, L"WP_R_1820"}, {10, L"WP_R_4320"},
        {13, L"WP_L_8955"}, {14, L"WP_R_8955"}, {21, L"BS_A_9999"}};
    for (const auto& [slot, name] : fitted) c.piece[slot] = equip(f, c.set, slot, name);
    return c;
}
struct World {
    Fake f;
    Craft c;
    parts::CoreSwitch hide;
    // The core alone. The booster and the head that go with it have their own tests below.
    World() {
        supportedImage(f);
        c = craft(f);
        f.set<uint64_t>(c.set + parts::off::Set_Slots + 8 * parts::kBooster, 0);
        c.piece[parts::kBooster] = {};
    }
    uint32_t flags(unsigned slot) const { return f.get<uint32_t>(c.piece[slot].display + parts::off::Disp_Flags); }
    uintptr_t flagsAt(unsigned slot) const { return c.piece[slot].display + parts::off::Disp_Flags; }
    // Nothing but the core's flag word may ever be written.
    void onlyCoreWritten(size_t count) const {
        REQUIRE(f.written.size() == count);
        for (const auto& [a, n] : f.written) REQUIRE(a == flagsAt(parts::Core) && n == 4);
    }
    void othersUntouched() const {
        for (unsigned s = 0; s < parts::kSlots; ++s)
            if (s != parts::Core && c.piece[s].display) {
                REQUIRE(flags(s) == kShown);
                REQUIRE(f.get<uint32_t>(c.piece[s].display + parts::off::Disp_Flags + 4) == 1);
            }
    }
};

// The same AC for the near-camera fade rows.
struct Fading {
    Fake f;
    Craft c;
    parts::FadeSwitch fade;
    Fading() { supportedImage(f); c = craft(f); }
    static constexpr unsigned kFitted = 12;  // craft(): the core and 11 others
    uintptr_t rowAt(unsigned slot) const { return c.piece[slot].display + parts::off::Disp_FadeRow; }
    int32_t row(unsigned slot) const { return f.get<int32_t>(rowAt(slot)); }
    static int32_t row(const Fake& f, const Craft::Piece& p) { return f.get<int32_t>(p.display + parts::off::Disp_FadeRow); }
    uint8_t changed(unsigned slot) const { return f.get<uint8_t>(c.piece[slot].display + parts::off::Disp_Changed); }
    void game(unsigned slot, int32_t row) { f.set<int32_t>(rowAt(slot), row); }  // exe+0x12C6060
    void vanish() { f.set<uint64_t>(f.get<uint64_t>(f.image + mem::rva::WorldChrMan) + mem::off::WCM_LocalPlayer, 0); }
    template<class F> void each(F&& visit) const {
        for (unsigned s = 0; s < parts::kSlots; ++s)
            if (c.piece[s].display) visit(s);
    }
    // Nothing but the row and the changed byte of display entities may be
    // written, and never the core's unless the test asks for it.
    void onlyRowsWritten(size_t count, bool core = false) const {
        REQUIRE(f.written.size() == count);
        for (const auto& [a, n] : f.written) {
            const auto block = f.blockOf(a);
            REQUIRE(block && f.get<uint64_t>(block) == f.image + parts::rva::DisplayVtable);
            REQUIRE((a == block + parts::off::Disp_FadeRow && n == 4) || (a == block + parts::off::Disp_Changed && n == 1));
            REQUIRE(core || block != c.piece[parts::Core].display);
        }
        each([&](unsigned s) { REQUIRE(f.get<uint32_t>(c.piece[s].display + parts::off::Disp_Flags) == kShown); });
    }
};

void resolves() {
    World w;
    REQUIRE(mem::supported(w.f));
    const auto set = parts::modelSet(w.f, mem::localPlayer(w.f));
    REQUIRE(set == w.c.set);
    const auto core = parts::core(w.f, w.c.player);
    REQUIRE(core && core->model == w.c.piece[1].model && core->display == w.c.piece[1].display);
    REQUIRE(core->flags == kShown && core->drawn());
    REQUIRE(std::wstring(core->name) == L"BD_M_8070");
    REQUIRE(std::wstring(parts::frame(w.f, set, parts::Head)->name) == L"HD_M_1080");
    REQUIRE(std::wstring(parts::frame(w.f, set, parts::Arms)->name) == L"AM_M_7010");
    REQUIRE(std::wstring(parts::frame(w.f, set, parts::Legs)->name) == L"LG_M_3310");
    Fake whole;
    supportedImage(whole);
    const auto fitted = craft(whole);
    REQUIRE(std::wstring(parts::part(whole, fitted.set, parts::kBooster)->name) == L"BS_A_9999");
    REQUIRE(!parts::part(w.f, set, 7));            // empty slot
    REQUIRE(!parts::part(w.f, set, parts::kSlots)); // outside the table
    REQUIRE(!parts::part(w.f, 0, 1));
    const auto arms = parts::slotModels(w.f, set, parts::Arms);
    REQUIRE(arms.state == parts::SlotModels::known && arms.count == 1 && arms.model[0].ok);
    REQUIRE(arms.model[0].display == w.c.piece[2].display && arms.model[0].row == kAssembled);
    REQUIRE(parts::slotModels(w.f, set, 7).state == parts::SlotModels::empty);
    REQUIRE(parts::slotModels(w.f, set, parts::kSlots).state == parts::SlotModels::unknown);
    REQUIRE(parts::slotModels(w.f, 0, 2).state == parts::SlotModels::unknown);
    REQUIRE(parts::fadeRow(kAssembled) && parts::fadeRow(kGarage) && parts::fadeRow(1));
    REQUIRE(!parts::fadeRow(0) && !parts::fadeRow(-1) && !parts::fadeRow(0x10000));
    REQUIRE(w.f.written.empty());
}
void hidesAndRestoresOnlyTheCoreBit() {
    World w;
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.reads == 0);  // the ordinary camera costs nothing
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    REQUIRE(w.flags(parts::Core) == 0x000100A0);
    REQUIRE(w.f.get<uint32_t>(w.flagsAt(parts::Core) + 4) == 1);  // +0x24 keeps the shadow
    REQUIRE(w.hide.holding());
    w.onlyCoreWritten(1);
    w.othersUntouched();
    for (int i = 0; i < 100; ++i) REQUIRE(w.hide.apply(w.f, true) == Step::held);
    w.onlyCoreWritten(1);  // one write per transition, not per frame
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.flags(parts::Core) == kShown);
    REQUIRE(!w.hide.holding());
    w.onlyCoreWritten(2);
    w.othersUntouched();
    const auto before = w.f.reads;
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.reads == before);
    REQUIRE(w.hide.counts().hidden == 1 && w.hide.counts().restored == 1);
}
void keepsOtherFlagBits() {
    World w;
    w.f.set<uint32_t>(w.flagsAt(parts::Core), 0x000300E3);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    REQUIRE(w.flags(parts::Core) == 0x000300E2);
    w.f.set<uint32_t>(w.flagsAt(parts::Core), 0x00010022);  // the game changed other bits meanwhile
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.flags(parts::Core) == 0x00010023);
}
// The value changes between our look and our write: no write, and the next
// camera write finishes the job.
void neverWritesOverAnotherThread() {
    World w;
    w.f.stir = w.flagsAt(parts::Core);
    w.f.stirred = 0x000300A1;
    REQUIRE(w.hide.apply(w.f, true) == Step::unresolved && w.f.written.empty() && !w.hide.holding());
    REQUIRE(w.flags(parts::Core) == 0x000300A1);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.flags(parts::Core) == 0x000300A0);
    w.f.stir = w.flagsAt(parts::Core);
    w.f.stirred = 0x000100A0;
    REQUIRE(w.hide.apply(w.f, false) == Step::unresolved && w.hide.holding());  // must not stay hidden
    w.onlyCoreWritten(1);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && w.flags(parts::Core) == 0x000100A1);

    Fading v;
    v.f.stir = v.rowAt(parts::Arms);
    v.f.stirred = static_cast<uint32_t>(kGarage);
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden && v.row(parts::Arms) == kGarage);
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden && v.row(parts::Arms) == parts::kNoFade);
    v.f.stir = v.rowAt(parts::Arms);
    v.f.stirred = 101;                                   // chosen by the game as the seat ends
    static_cast<void>(v.fade.apply(v.f, false));
    REQUIRE(v.row(parts::Arms) == 101 && v.fade.held() == 1);
    static_cast<void>(v.fade.apply(v.f, false));
    REQUIRE(v.row(parts::Arms) == 101 && !v.fade.holding());

    // The real thing, on our own memory.
    alignas(4) uint32_t word = 5;
    const auto at = reinterpret_cast<uintptr_t>(&word);
    REQUIRE(parts::change(mem::process(), at, 4, 7) == parts::Change::moved && word == 5);
    REQUIRE(parts::change(mem::process(), at, 5, 7) == parts::Change::done && word == 7);
    REQUIRE(parts::change(mem::process(), at + 1, 7, 8) == parts::Change::refused && word == 7);
    REQUIRE(parts::change(mem::process(), 0x10008, 0, 1) == parts::Change::refused);
    REQUIRE(parts::detail::guardedSwap(0x10008, 0, 1) == parts::Change::refused);
    static const uint32_t fixed = 3;                     // the image is never written
    REQUIRE(parts::change(mem::process(), reinterpret_cast<uintptr_t>(&fixed), 3, 4) == parts::Change::refused);
}
void readsWhichArmsAreOn() {
    World w;
    static_cast<void>(w.hide.apply(w.f, false));
    REQUIRE(w.hide.arms() == 0 && w.hide.head() == 0 && w.hide.legs() == 0);
    static_cast<void>(w.hide.apply(w.f, true));
    REQUIRE(w.hide.arms() == 7010 && w.hide.head() == 1080);
    w.c.piece[parts::Head] = equip(w.f, w.c.set, parts::Head, L"HD_M_1400");
    static_cast<void>(w.hide.apply(w.f, true));
    REQUIRE(w.hide.arms() == 7010 && w.hide.head() == 1400);
    w.c.piece[parts::Arms] = equip(w.f, w.c.set, parts::Arms, L"AM_M_2010");  // the garage
    static_cast<void>(w.hide.apply(w.f, true));
    REQUIRE(w.hide.arms() == 2010);
    w.f.set<uint64_t>(w.c.set + parts::off::Set_Slots + 8 * parts::Arms, 0);   // between two arms
    static_cast<void>(w.hide.apply(w.f, true));
    REQUIRE(w.hide.arms() == 2010);
    REQUIRE(parts::number(L"AM_M_701\0\0\0\0\0\0\0") == 0 && parts::number(L"AM_M_7010x\0\0\0\0\0") == 0);
}
void findsTheHoldersOfTheShoulderWeapons() {
    using Own = parts::CoreSwitch;
    const auto look = [](World& w, int times = 32) { for (int i = 0; i < times; ++i) static_cast<void>(w.hide.apply(w.f, true)); return w.hide.holders(); };
    World w;
    static_cast<void>(w.hide.apply(w.f, false));
    REQUIRE(w.hide.holders() == 0);                                          // not from outside
    REQUIRE(look(w, 1) == 3);                                                // both, at the first look
    w.f.set<uint64_t>(w.c.set + parts::off::Set_Slots + 8 * 13, 0);          // the left weapon is off
    REQUIRE(look(w, 16) == 3 && look(w) == 2);                               // believed the second time
    w.c.piece[13] = equip(w.f, w.c.set, 13, L"WP_L_8950");                   // a weapon of the hand on the shoulder
    REQUIRE(look(w) == 3);
    w.f.set<uint32_t>(w.flagsAt(14), 0x000100A0);                            // the game does not show the right one
    REQUIRE(look(w) == 1);
    w.f.set<uint32_t>(w.flagsAt(14), kShown);
    w.hide.take(Own::OwnWeapons);                                            // hidden by us: still there
    REQUIRE(look(w) == 3 && !(w.flags(13) & 1) && !(w.flags(14) & 1));
    w.hide.take(0);
    REQUIRE(look(w) == 3 && (w.flags(13) & 1) && (w.flags(14) & 1));
    w.c.piece[13] = equip(w.f, w.c.set, 13, L"WP_L_8010");                   // a weapon that hangs by nothing of the kind
    w.c.piece[14] = equip(w.f, w.c.set, 14, L"BS_R_8955");
    REQUIRE(look(w) == 0);
}
void reassertsWhenTheGameShowsItAgain() {
    World w;
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    w.f.set<uint32_t>(w.flagsAt(parts::Core), kShown);
    REQUIRE(w.hide.apply(w.f, true) == Step::reasserted);
    REQUIRE(w.flags(parts::Core) == 0x000100A0);
    REQUIRE(w.hide.apply(w.f, true) == Step::held);
    // Shown by the game before our own restore: nothing left to write.
    w.f.set<uint32_t>(w.flagsAt(parts::Core), kShown);
    const auto writes = w.f.written.size();
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.f.written.size() == writes && !w.hide.holding());
}
void neverWritesAReplacedEntity() {
    World w;
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    const auto old = w.c.piece[1];
    // The garage swaps the core: a new model and display entity in slot 1.
    w.c.piece[1] = equip(w.f, w.c.set, 1, L"BD_M_1010");
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    REQUIRE(w.hide.counts().released == 1);
    REQUIRE(w.flags(parts::Core) == 0x000100A0);
    REQUIRE(w.f.get<uint32_t>(old.display + parts::off::Disp_Flags) == 0x000100A0);  // left as it was
    REQUIRE(w.f.written.size() == 2 && w.f.written[1].first == w.flagsAt(parts::Core));
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.flags(parts::Core) == kShown);

    // Replaced while hidden, then the cockpit view ends: forgotten, no write.
    World v;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    v.c.piece[1] = equip(v.f, v.c.set, 1, L"BD_M_1010");
    REQUIRE(v.hide.apply(v.f, false) == Step::released);
    REQUIRE(v.f.written.size() == 1 && v.flags(parts::Core) == kShown && !v.hide.holding());
}
void forgetsAVanishedPlayer() {
    World w;
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    w.f.set<uint64_t>(w.f.get<uint64_t>(w.f.image + mem::rva::WorldChrMan) + mem::off::WCM_LocalPlayer, 0);
    REQUIRE(w.hide.apply(w.f, true) == Step::unresolved);
    REQUIRE(!w.hide.holding() && w.f.written.size() == 1);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);

}
// The player exists but its core cannot be read for a while (seen on the game
// for the head during a mission): nothing is written and nothing is forgotten,
// so the core still comes back.
void keepsHoldingThroughAnUnreadableCore() {
    using namespace parts;
    World w;
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    const auto name = w.c.piece[1].item + off::Item_Name;
    const auto text = w.f.get<uint64_t>(name);
    w.f.set<uint64_t>(name, 0);
    REQUIRE(w.hide.apply(w.f, true) == Step::unresolved);
    REQUIRE(w.hide.apply(w.f, false) == Step::unresolved);
    REQUIRE(w.hide.holding() && w.f.written.size() == 1 && w.flags(Core) == 0x000100A0);
    w.f.set<uint64_t>(name, text);
    REQUIRE(w.hide.apply(w.f, true) == Step::held);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.flags(Core) == kShown && !w.hide.holding());
    w.onlyCoreWritten(2);

    // Readable again, but as another entity: forgotten instead.
    World v;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    v.f.set<uint64_t>(v.c.piece[1].model, v.f.image + rva::DisplayVtable);
    REQUIRE(v.hide.apply(v.f, false) == Step::unresolved);
    REQUIRE(v.hide.holding());
    v.c.piece[1] = equip(v.f, v.c.set, 1, L"BD_M_1010");
    REQUIRE(v.hide.apply(v.f, false) == Step::released);
    REQUIRE(!v.hide.holding() && v.f.written.size() == 1);
}
void leavesWhatTheGameHides() {
    World w;
    w.f.set<uint32_t>(w.flagsAt(parts::Core), 0x000100A0);  // hidden by the game
    REQUIRE(w.hide.apply(w.f, true) == Step::foreign);
    REQUIRE(!w.hide.holding());
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.written.empty() && w.flags(parts::Core) == 0x000100A0);

    // The game hides the whole AC while we hold the core: do not show a lone core.
    World v;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    for (const unsigned s : {0u, 2u, 3u}) v.f.set<uint32_t>(v.flagsAt(s), 0x000100A0);
    REQUIRE(v.hide.apply(v.f, false) == Step::yielded);
    REQUIRE(v.f.written.size() == 1 && v.flags(parts::Core) == 0x000100A0 && !v.hide.holding());

    // Only one sibling hidden (a destroyed part): the core still comes back.
    World u;
    REQUIRE(u.hide.apply(u.f, true) == Step::hidden);
    u.f.set<uint32_t>(u.flagsAt(parts::Arms), 0x000100A0);
    REQUIRE(u.hide.apply(u.f, false) == Step::restored);
    REQUIRE(u.flags(parts::Core) == kShown);

    // The head cannot be read: arms and legs decide.
    World t;
    REQUIRE(t.hide.apply(t.f, true) == Step::hidden);
    t.f.set<uint64_t>(t.c.piece[0].item + parts::off::Item_Name, 0);
    for (const unsigned s : {2u, 3u}) t.f.set<uint32_t>(t.flagsAt(s), 0x000100A0);
    REQUIRE(t.hide.apply(t.f, false) == Step::yielded);
    REQUIRE(t.f.written.size() == 1);
    // The arms cannot be read: no conclusion, the core comes back.
    World s;
    REQUIRE(s.hide.apply(s.f, true) == Step::hidden);
    s.f.set<uint64_t>(s.c.piece[2].item + parts::off::Item_Name, 0);
    for (const unsigned i : {0u, 3u}) s.f.set<uint32_t>(s.flagsAt(i), 0x000100A0);
    REQUIRE(s.hide.apply(s.f, false) == Step::restored);
    REQUIRE(s.flags(parts::Core) == kShown);
}
// Seen on the game 2026-12-22: the item (0x700 bytes) is allocated right after
// its model and mostly lands at model+0x2D0, but on some launches it does not,
// for any part. The core must be found and given back all the same.
void findsTheItemWhereverItWasAllocated() {
    using namespace parts;
    for (const bool next : {true, false}) {
        World w;
        auto& core = w.c.piece[Core];
        const auto body = w.f.alloc(0x2D0 + 0x700);    // the model with its item right behind it
        for (uint32_t o = 0; o < 0x2C0; o += 8) w.f.set<uint64_t>(body + o, w.f.get<uint64_t>(core.model + o));
        const auto item = next ? body + 0x2D0 : core.item;
        if (next) {
            w.f.set<uint64_t>(item, w.f.image + rva::ItemVtable);
            w.f.set<uint64_t>(item + off::Item_Name, core.text);
        }
        w.f.set<uint64_t>(body + off::Model_Item, item);
        w.f.set<uint64_t>(core.holder + off::Holder_Model, body);
        const auto found = parts::core(w.f, w.c.player);
        REQUIRE(found && found->model == body && std::wstring(found->name) == L"BD_M_8070");
        REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
        REQUIRE(w.flags(Core) == 0x000100A0);
        REQUIRE(w.hide.apply(w.f, false) == Step::restored);
        REQUIRE(w.flags(Core) == kShown);
        w.onlyCoreWritten(2);
    }
}
void refusesAnyBrokenLink() {
    using namespace parts;
    struct Damage { const char* what; void (*apply)(World&); };
    const Damage cases[] = {
        {"player vtable", [](World& w) { w.f.set<uint64_t>(w.c.player, w.f.image + 0x1234560); }},
        {"set pointer", [](World& w) { w.f.set<uint64_t>(w.c.player + off::Chr_ModelSet, 0); }},
        {"set vtable", [](World& w) { w.f.set<uint64_t>(w.c.set, w.f.image + rva::HolderVtable); }},
        {"set owner", [](World& w) { w.f.set<uint64_t>(w.c.set + off::Set_ChrModel, w.c.player); }},
        {"empty slot", [](World& w) { w.f.set<uint64_t>(w.c.set + off::Set_Slots + 8, 0); }},
        {"odd holder", [](World& w) { w.f.set<uint64_t>(w.c.set + off::Set_Slots + 8, w.c.piece[1].holder + 1); }},
        {"holder vtable", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].holder, w.f.image + rva::PartModelVtable); }},
        {"model vtable", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model, w.f.image + rva::DisplayVtable); }},
        {"model back pointer", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model + off::Model_Set, w.c.chrModel); }},
        {"no item", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model + off::Model_Item, 0); }},
        {"item pointer", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model + off::Model_Item, w.c.piece[1].display); }},
        {"another part's item", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model + off::Model_Item, w.c.piece[2].item); }},
        {"item vtable", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].item, w.f.image + rva::ModelSetVtable); }},
        {"display pointer", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].model + off::Model_Display, 0x7ff4ffff0000ull); }},
        {"display vtable", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].display, w.f.image + rva::ItemVtable); }},
        {"name pointer", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].item + off::Item_Name, 0); }},
        {"arms in the core slot", [](World& w) { w.f.set<uint64_t>(w.c.set + off::Set_Slots + 8, w.c.piece[2].holder); }},
        {"lower case name", [](World& w) { w.f.set<wchar_t>(w.c.piece[1].text, L'b'); }},
        {"odd name pointer", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].item + off::Item_Name, w.c.piece[1].text + 1); }},
        {"unmapped name", [](World& w) { w.f.set<uint64_t>(w.c.piece[1].item + off::Item_Name, 0x7ff4ffff0000ull); }},
    };
    for (const auto& d : cases) {
        World w;
        d.apply(w);
        if (w.hide.apply(w.f, true) != Step::unresolved || w.hide.holding() || !w.f.written.empty())
            throw std::runtime_error(std::string("wrote or held with a damaged ") + d.what);
        REQUIRE(w.hide.apply(w.f, false) == Step::idle);
        for (unsigned s = 0; s < kSlots; ++s)
            if (w.c.piece[s].display) REQUIRE(w.flags(s) == kShown);
    }
}
void doesNothingOnAnotherBuild() {
    World w;
    w.f.set<uint8_t>(w.f.image + mem::rva::SetTurnToMove, 0x90);
    REQUIRE(w.hide.apply(w.f, true) == Step::unsupported);
    REQUIRE(w.hide.apply(w.f, true) == Step::unsupported);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.written.empty() && w.flags(parts::Core) == kShown);
}
void obeysTheSwitchAndFailedWrites() {
    World w;
    w.hide.allow(false);
    REQUIRE(w.hide.apply(w.f, true) == Step::idle);
    REQUIRE(w.f.reads == 0 && w.f.written.empty());
    w.hide.allow(true);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    w.hide.allow(false);  // turned off while hidden: the next camera write restores
    REQUIRE(w.hide.apply(w.f, true) == Step::restored);
    REQUIRE(w.flags(parts::Core) == kShown && !w.hide.holding());

    World v;
    v.f.refuse = true;
    REQUIRE(v.hide.apply(v.f, true) == Step::refused);
    REQUIRE(!v.hide.holding() && v.flags(parts::Core) == kShown);
    v.f.refuse = false;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    v.f.refuse = true;
    REQUIRE(v.hide.apply(v.f, false) == Step::refused);
    REQUIRE(!v.hide.holding());  // never retried on an address that refused
}
void lingersAcrossMissedWrites() {
    World w;
    w.hide.linger(2);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    REQUIRE(w.hide.apply(w.f, false) == Step::held);
    REQUIRE(w.hide.apply(w.f, false) == Step::held);
    REQUIRE(w.hide.apply(w.f, true) == Step::held);   // the seat came back: counted afresh
    REQUIRE(w.hide.apply(w.f, false) == Step::held);
    REQUIRE(w.hide.apply(w.f, false) == Step::held);
    w.onlyCoreWritten(1);
    REQUIRE(w.flags(parts::Core) == 0x000100A0);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    REQUIRE(w.flags(parts::Core) == kShown);
    w.onlyCoreWritten(2);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    // Switched off: no waiting.
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    w.hide.allow(false);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored);
    // A replaced core is dropped at once as well.
    w.hide.allow(true);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    w.c.piece[1] = equip(w.f, w.c.set, 1, L"BD_M_1010");
    REQUIRE(w.hide.apply(w.f, false) == Step::released);
    REQUIRE(w.flags(parts::Core) == kShown && !w.hide.holding());
}
void shortAndLongNames() {
    World w;
    const auto set = w.c.set;
    w.c.piece[1] = equip(w.f, set, 1, L"BD_");
    REQUIRE(std::wstring(parts::core(w.f, w.c.player)->name) == L"BD_");
    w.c.piece[1] = equip(w.f, set, 1, L"BD_M_8070_LONGER_THAN_THE_BUFFER");
    const auto core = parts::core(w.f, w.c.player);
    REQUIRE(core && std::wstring(core->name) == L"BD_M_8070_LONGE");
    // Text that ends at the end of its page: the readable part still counts.
    auto p = equip(w.f, set, 1, L"");
    const auto page = w.f.alloc(0x1000);
    const auto tail = page + 0x1000 - 8;
    for (unsigned i = 0; i < 4; ++i) w.f.set<wchar_t>(tail + 2 * i, L"BD_M"[i]);
    w.f.set<uint64_t>(p.item + parts::off::Item_Name, tail);
    const auto cut = parts::core(w.f, w.c.player);
    REQUIRE(cut && std::wstring(cut->name) == L"BD_M");
}

void fadeStopsAndRestoresEveryPartButTheCore() {
    using namespace parts;
    Fading w;
    w.game(Arms, 101);  // every part gets back the row it had
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.reads == 0);  // the ordinary camera costs nothing
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    w.each([&](unsigned s) {
        REQUIRE(w.row(s) == (s == Core ? kAssembled : kNoFade));
        REQUIRE(w.changed(s) == (s == Core ? 0 : 1));  // as the game's setter leaves it
    });
    REQUIRE(w.fade.holding() && w.fade.held() == Fading::kFitted - 1);
    w.onlyRowsWritten(2 * (Fading::kFitted - 1));
    for (int i = 0; i < 100; ++i) REQUIRE(w.fade.apply(w.f, true) == Step::held);
    w.onlyRowsWritten(2 * (Fading::kFitted - 1));  // writes per change, not per frame
    w.each([&](unsigned s) { w.f.set<uint8_t>(w.c.piece[s].display + off::Disp_Changed, 0); });
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    w.each([&](unsigned s) {
        REQUIRE(w.row(s) == (s == Arms ? 101 : kAssembled));
        REQUIRE(w.changed(s) == (s == Core ? 0 : 1));
    });
    REQUIRE(!w.fade.holding());
    w.onlyRowsWritten(4 * (Fading::kFitted - 1));
    const auto before = w.f.reads;
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);
    REQUIRE(w.f.reads == before);
    REQUIRE(w.fade.counts().hidden == Fading::kFitted - 1 && w.fade.counts().restored == Fading::kFitted - 1);
    REQUIRE(w.fade.counts().reasserted == 0 && w.fade.counts().released == 0 && w.fade.counts().refused == 0);
}
void fadeCoversEveryModelOfAHolder() {
    using namespace parts;
    Fading w;
    const auto half = another(w.f, w.c.set, w.c.piece[21], L"BS_A_9999", 101);
    const auto booster = slotModels(w.f, w.c.set, 21);
    REQUIRE(booster.count == 2 && booster.model[1].ok && booster.model[1].display == half.display);
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    REQUIRE(w.row(21) == kNoFade && Fading::row(w.f, half) == kNoFade && w.fade.held() == Fading::kFitted);
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(w.row(21) == kAssembled && Fading::row(w.f, half) == 101);
    w.onlyRowsWritten(4 * Fading::kFitted);

    // A count no holder can have: that slot is left alone, the others are not.
    for (const int32_t count : {17, -1}) {
        Fading v;
        v.f.set<int32_t>(v.c.piece[21].holder + off::Holder_Count, count);
        REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
        REQUIRE(v.row(21) == kAssembled && v.row(Arms) == kNoFade && v.fade.held() == Fading::kFitted - 2);
    }
    // A holder without models.
    Fading u;
    u.f.set<int32_t>(u.c.piece[21].holder + off::Holder_Count, 0);
    REQUIRE(u.fade.apply(u.f, true) == Step::hidden);
    REQUIRE(u.row(21) == kAssembled && u.fade.held() == Fading::kFitted - 2);
}
void fadeStopsAgainWhenTheGameSetsARow() {
    using namespace parts;
    Fading w;
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    w.game(Arms, kGarage);  // the garage does this every frame
    REQUIRE(w.fade.apply(w.f, true) == Step::reasserted);
    REQUIRE(w.row(Arms) == kNoFade && w.fade.counts().reasserted == 1);
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(w.row(Arms) == kGarage && w.row(Legs) == kAssembled);  // the game's latest wish
    w.onlyRowsWritten(4 * (Fading::kFitted - 1) + 2);

    // Set by the game before our own restore: nothing to write for that part.
    Fading v;
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
    v.game(Legs, kGarage);
    const auto writes = v.f.written.size();
    REQUIRE(v.fade.apply(v.f, false) == Step::restored);
    REQUIRE(v.row(Legs) == kGarage && v.row(Arms) == kAssembled && !v.fade.holding());
    REQUIRE(v.f.written.size() == writes + 2 * (Fading::kFitted - 2));
    for (size_t i = writes; i < v.f.written.size(); ++i) REQUIRE(v.f.blockOf(v.f.written[i].first) != v.c.piece[Legs].display);
}
void fadeLeavesRowsItDidNotSet() {
    using namespace parts;
    Fading w;
    w.each([&](unsigned s) { w.game(s, kNoFade); });  // the game does not fade them
    REQUIRE(w.fade.apply(w.f, true) == Step::foreign);
    REQUIRE(!w.fade.holding() && w.f.written.empty());
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);

    // The model's own row (-1) and values that are no table row stay as they are.
    Fading v;
    v.game(Head, -1);
    v.game(Legs, kNoFade);
    v.game(4, 0x12345678);
    v.game(5, -7);
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
    REQUIRE(v.row(Head) == -1 && v.row(Legs) == kNoFade && v.row(4) == 0x12345678 && v.row(5) == -7);
    REQUIRE(v.fade.held() == Fading::kFitted - 5);
    // A stopped part the game gives such a value belongs to the game again.
    v.game(Arms, -1);
    const auto writes = v.f.written.size();
    REQUIRE(v.fade.apply(v.f, true) == Step::held);
    REQUIRE(v.fade.counts().released == 1 && v.fade.held() == Fading::kFitted - 6 && v.f.written.size() == writes);
    REQUIRE(v.fade.apply(v.f, false) == Step::restored);
    REQUIRE(v.row(Arms) == -1 && v.row(Head) == -1 && v.row(Legs) == kNoFade && v.row(6) == kAssembled);
    v.onlyRowsWritten(writes + 2 * (Fading::kFitted - 6));
}
void fadeNeverWritesAReplacedOrRemovedPart() {
    using namespace parts;
    Fading w;
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    // New legs in slot 3: a new model and display entity.
    const auto old = w.c.piece[Legs];
    w.c.piece[Legs] = equip(w.f, w.c.set, Legs, L"LG_M_1010", kShown, 101);
    auto writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    REQUIRE(w.fade.counts().released == 1 && w.row(Legs) == kNoFade && w.fade.held() == Fading::kFitted - 1);
    REQUIRE(w.f.written.size() == writes + 2);
    // A purged weapon: the slot is empty.
    const auto purged = w.c.piece[5];
    w.f.set<uint64_t>(w.c.set + off::Set_Slots + 8 * 5, 0);
    writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.fade.counts().released == 2 && w.fade.held() == Fading::kFitted - 2 && w.f.written.size() == writes);
    // The booster loses its second half.
    Fading v;
    const auto half = another(v.f, v.c.set, v.c.piece[21], L"BS_A_9999");
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
    v.f.set<int32_t>(v.c.piece[21].holder + off::Holder_Count, 1);
    REQUIRE(v.fade.apply(v.f, false) == Step::restored);
    REQUIRE(Fading::row(v.f, half) == kNoFade && v.row(21) == kAssembled && v.fade.counts().released == 1);

    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(w.row(Legs) == 101 && w.row(Arms) == kAssembled && !w.fade.holding());
    // What is no longer the player's was left exactly as it was.
    REQUIRE(Fading::row(w.f, old) == kNoFade && Fading::row(w.f, purged) == kNoFade);
    for (size_t i = writes; i < w.f.written.size(); ++i) {
        const auto block = w.f.blockOf(w.f.written[i].first);
        REQUIRE(block != old.display && block != purged.display);
    }
    // Replaced while stopped, then the cockpit view ends: forgotten, no write.
    Fading u;
    u.fade.slots(uint32_t{1} << Arms);
    REQUIRE(u.fade.apply(u.f, true) == Step::hidden);
    u.c.piece[Arms] = equip(u.f, u.c.set, Arms, L"AM_M_1010");
    REQUIRE(u.fade.apply(u.f, false) == Step::released);
    REQUIRE(u.f.written.size() == 2 && u.row(Arms) == kAssembled && !u.fade.holding());
}
void fadeForgetsAVanishedPlayer() {
    Fading w;
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    const auto writes = w.f.written.size();
    w.vanish();
    REQUIRE(w.fade.apply(w.f, true) == Step::unresolved);
    REQUIRE(!w.fade.holding() && w.f.written.size() == writes && w.fade.counts().released == 1);
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);

    Fading v;
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
    v.vanish();
    REQUIRE(v.fade.apply(v.f, false) == Step::released);
    REQUIRE(!v.fade.holding() && v.f.written.size() == writes);
    REQUIRE(v.fade.apply(v.f, false) == Step::idle);
}
// A part that cannot be read for a while is neither written nor forgotten, so
// its row still comes back.
void fadeKeepsWhatItCannotIdentify() {
    using namespace parts;
    Fading w;
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    const auto model = w.c.piece[Arms].model;
    w.f.set<uint64_t>(model, w.f.image + rva::DisplayVtable);
    auto writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.f.written.size() == writes);
    REQUIRE(w.fade.apply(w.f, false) == Step::unresolved);
    REQUIRE(w.fade.held() == 1 && w.row(Arms) == kNoFade && w.row(Legs) == kAssembled);
    writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, false) == Step::unresolved);
    REQUIRE(w.f.written.size() == writes);
    w.f.set<uint64_t>(model, w.f.image + rva::PartModelVtable);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(w.row(Arms) == kAssembled && !w.fade.holding());

    // Every link of one part, damaged while its fade is stopped.
    struct Damage { const char* what; void (*apply)(Fading&); };
    const Damage cases[] = {
        {"slot pointer", [](Fading& f) { f.f.set<uint64_t>(f.c.set + off::Set_Slots + 8 * Arms, 0x7ff4ffff0001ull); }},
        {"holder vtable", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].holder, f.f.image + rva::PartModelVtable); }},
        {"model pointer", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].holder + off::Holder_Model, 0); }},
        {"model back pointer", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].model + off::Model_Set, f.c.chrModel); }},
        {"item pointer", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].model + off::Model_Item, f.c.piece[Arms].display); }},
        {"item vtable", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].item, f.f.image + rva::ModelSetVtable); }},
        {"display pointer", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].model + off::Model_Display, 0x7ff4ffff0000ull); }},
        {"display vtable", [](Fading& f) { f.f.set<uint64_t>(f.c.piece[Arms].display, f.f.image + rva::ItemVtable); }},
    };
    for (const auto& d : cases) {
        Fading f;
        f.fade.slots(uint32_t{1} << Arms);
        REQUIRE(f.fade.apply(f.f, true) == Step::hidden);
        d.apply(f);
        if (f.fade.apply(f.f, true) != Step::held || f.fade.apply(f.f, false) != Step::unresolved ||
            f.fade.held() != 1 || f.f.written.size() != 2)
            throw std::runtime_error(std::string("wrote or forgot with a damaged ") + d.what);
        // And never stopped in the first place.
        Fading g;
        g.fade.slots(uint32_t{1} << Arms);
        d.apply(g);
        if (g.fade.apply(g.f, true) != Step::unresolved || g.fade.holding() || !g.f.written.empty())
            throw std::runtime_error(std::string("stopped a fade with a damaged ") + d.what);
    }
    // The whole set unreadable: everything kept, nothing written.
    for (int which = 0; which < 3; ++which) {
        Fading v;
        REQUIRE(v.fade.apply(v.f, true) == Step::hidden);
        const auto count = v.f.written.size();
        const uintptr_t at[] = {v.c.set, v.c.set + off::Set_ChrModel, v.c.player + off::Chr_ModelSet};
        const auto good = v.f.get<uint64_t>(at[which]);
        v.f.set<uint64_t>(at[which], v.f.image + rva::HolderVtable);
        REQUIRE(v.fade.apply(v.f, true) == Step::unresolved);
        REQUIRE(v.fade.apply(v.f, false) == Step::unresolved);
        REQUIRE(v.fade.held() == Fading::kFitted - 1 && v.f.written.size() == count);
        v.f.set<uint64_t>(at[which], good);
        REQUIRE(v.fade.apply(v.f, false) == Step::restored);
        v.each([&](unsigned s) { REQUIRE(v.row(s) == kAssembled); });
    }
}
void fadeObeysSlotsSwitchBuildAndFailedWrites() {
    using namespace parts;
    Fading arms;
    arms.fade.slots(uint32_t{1} << Arms);
    REQUIRE(arms.fade.apply(arms.f, true) == Step::hidden);
    REQUIRE(arms.fade.held() == 1 && arms.row(Arms) == kNoFade);
    arms.each([&](unsigned s) { REQUIRE(s == Arms || arms.row(s) == kAssembled); });
    REQUIRE(arms.fade.apply(arms.f, false) == Step::restored);
    arms.onlyRowsWritten(4);

    Fading all;  // the core too, when asked for
    all.fade.slots(~uint32_t{0});
    REQUIRE(all.fade.apply(all.f, true) == Step::hidden);
    REQUIRE(all.row(Core) == kNoFade && all.fade.held() == Fading::kFitted);
    all.onlyRowsWritten(2 * Fading::kFitted, true);

    Fading none;
    none.fade.slots(0);
    REQUIRE(none.fade.apply(none.f, true) == Step::unresolved);
    REQUIRE(none.f.written.empty());

    Fading off_;
    off_.fade.allow(false);
    REQUIRE(off_.fade.apply(off_.f, true) == Step::idle);
    REQUIRE(off_.f.reads == 0 && off_.f.written.empty());
    off_.fade.allow(true);
    off_.fade.linger(5);
    REQUIRE(off_.fade.apply(off_.f, true) == Step::hidden);
    off_.fade.allow(false);  // turned off while stopped: the next camera write restores, no waiting
    REQUIRE(off_.fade.apply(off_.f, true) == Step::restored);
    REQUIRE(off_.row(Arms) == kAssembled && !off_.fade.holding());

    Fading other;
    other.f.set<uint8_t>(other.f.image + mem::rva::SetTurnToMove, 0x90);
    REQUIRE(other.fade.apply(other.f, true) == Step::unsupported);
    REQUIRE(other.fade.apply(other.f, false) == Step::idle);
    REQUIRE(other.f.written.empty() && other.row(Arms) == kAssembled);

    Fading r;
    r.f.refuse = true;
    REQUIRE(r.fade.apply(r.f, true) == Step::refused);
    REQUIRE(!r.fade.holding() && r.row(Arms) == kAssembled && r.fade.counts().refused == Fading::kFitted - 1);
    r.f.refuse = false;
    REQUIRE(r.fade.apply(r.f, true) == Step::hidden);
    r.f.refuse = true;
    REQUIRE(r.fade.apply(r.f, false) == Step::refused);
    REQUIRE(!r.fade.holding());  // never retried on an address that refused
    REQUIRE(r.fade.apply(r.f, false) == Step::idle);
}
void fadeLingersAcrossMissedWrites() {
    using namespace parts;
    Fading w;
    w.fade.linger(2);
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    const auto writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, false) == Step::held);
    REQUIRE(w.fade.apply(w.f, false) == Step::held);
    REQUIRE(w.fade.apply(w.f, true) == Step::held);  // the seat came back: counted afresh
    REQUIRE(w.fade.apply(w.f, false) == Step::held);
    REQUIRE(w.fade.apply(w.f, false) == Step::held);
    REQUIRE(w.f.written.size() == writes && w.row(Arms) == kNoFade);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(w.row(Arms) == kAssembled);
    REQUIRE(w.fade.apply(w.f, false) == Step::idle);
    // A vanished player is dropped at once.
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    w.vanish();
    REQUIRE(w.fade.apply(w.f, false) == Step::released);
    REQUIRE(!w.fade.holding());
}
void fadeStopsAtItsCapacity() {
    using namespace parts;
    Fading w;
    std::vector<Craft::Piece> all;
    for (unsigned s = 0; s < kSlots; ++s) {
        if (!w.c.piece[s].display) w.c.piece[s] = equip(w.f, w.c.set, s, L"WP_X_0000");
        all.push_back(w.c.piece[s]);
        all.push_back(another(w.f, w.c.set, w.c.piece[s], L"WP_X_0001"));
    }
    const auto stopped = [&] {
        unsigned n = 0;
        for (const auto& p : all) n += Fading::row(w.f, p) == kNoFade;
        return n;
    };
    REQUIRE(all.size() == 64 && stopped() == 0);
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    REQUIRE(w.fade.held() == FadeSwitch::kParts && stopped() == FadeSwitch::kParts);
    const auto writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.f.written.size() == writes);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(stopped() == 0 && !w.fade.holding());
    REQUIRE(w.row(Core) == kAssembled && w.changed(Core) == 0);
}
// Both switches on one AC, as the add-on runs them.
// The booster hangs from the core: two halves in slot 21, hidden and given
// back with it.
struct Rear {
    Fake f;
    Craft c;
    Craft::Piece second;
    parts::CoreSwitch hide;
    Rear() {
        supportedImage(f);
        c = craft(f);
        second = another(f, c.set, c.piece[parts::kBooster], L"BS_A_9999");
    }
    const Craft::Piece& half(unsigned i) const { return i ? second : c.piece[parts::kBooster]; }
    uint32_t flags(const Craft::Piece& p) const { return f.get<uint32_t>(p.display + parts::off::Disp_Flags); }
    void put(const Craft::Piece& p, uint32_t v) { f.set<uint32_t>(p.display + parts::off::Disp_Flags, v); }
    bool drawn(unsigned i) const { return flags(half(i)) & 1; }
    void vanish() { f.set<uint64_t>(f.get<uint64_t>(f.image + mem::rva::WorldChrMan) + mem::off::WCM_LocalPlayer, 0); }
    void othersUntouched() const {
        for (unsigned s = 0; s < parts::kSlots; ++s)
            if (s != parts::Core && s != parts::kBooster && c.piece[s].display) REQUIRE(flags(c.piece[s]) == kShown);
        for (const auto& [a, n] : f.written) {
            bool ours = a == c.piece[parts::Core].display + parts::off::Disp_Flags;
            for (unsigned i = 0; i < 2; ++i) ours = ours || a == half(i).display + parts::off::Disp_Flags;
            REQUIRE(ours && n == 4);
        }
    }
};
void boosterGoesWithTheCore() {
    Rear w;
    REQUIRE(w.hide.apply(w.f, false) == Step::idle && w.f.written.empty());
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.hide.boosters() == 2);
    REQUIRE(w.flags(w.half(0)) == 0x000100A0 && w.flags(w.half(1)) == 0x000100A0);
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.f.written.size() == 3);
    // The game shows one half again: hidden again, still one entry a half.
    w.put(w.half(1), kShown);
    REQUIRE(w.hide.apply(w.f, true) == Step::held && !w.drawn(1) && w.hide.boosters() == 2);
    REQUIRE(w.f.written.size() == 4);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && w.hide.boosters() == 0);
    REQUIRE(w.flags(w.half(0)) == kShown && w.flags(w.half(1)) == kShown && w.f.written.size() == 7);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle && w.f.written.size() == 7);
    w.othersUntouched();
    // A missed write or two does not flash the booster either.
    Rear v;
    v.hide.linger(2);
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    for (int i = 0; i < 2; ++i) REQUIRE(v.hide.apply(v.f, false) == Step::held && !v.drawn(0) && !v.drawn(1));
    REQUIRE(v.hide.apply(v.f, false) == Step::restored && v.drawn(0) && v.drawn(1));
    // Switched off while hidden.
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    v.hide.allow(false);
    REQUIRE(v.hide.apply(v.f, true) == Step::restored && v.drawn(0) && v.drawn(1));
}
void boosterRefittedOrGone() {
    // Another booster while the core is hidden: the old halves are forgotten,
    // the new one is hidden and is the only one given back.
    Rear w;
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
    const auto old0 = w.half(0), old1 = w.half(1);
    const auto fresh = equip(w.f, w.c.set, parts::kBooster, L"BS_M_1010");
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.hide.boosters() == 1);
    REQUIRE(w.flags(fresh) == 0x000100A0 && w.f.written.size() == 4);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && w.flags(fresh) == kShown);
    REQUIRE(w.flags(old0) == 0x000100A0 && w.flags(old1) == 0x000100A0 && w.f.written.size() == 6);
    // The slot is emptied, then the player goes.
    Rear v;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    v.f.set<uint64_t>(v.c.set + parts::off::Set_Slots + 8 * parts::kBooster, 0);
    REQUIRE(v.hide.apply(v.f, true) == Step::held && v.hide.boosters() == 0);
    Rear u;
    REQUIRE(u.hide.apply(u.f, true) == Step::hidden);
    const auto count = u.f.written.size();
    u.vanish();
    REQUIRE(u.hide.apply(u.f, false) == Step::released && u.hide.boosters() == 0 && u.f.written.size() == count);
}
void boosterDoubtMeansNoWrite() {
    // Hidden by the game before us: not ours to give back.
    Rear w;
    w.put(w.half(0), 0x000100A0);
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.hide.boosters() == 1);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && !w.drawn(0) && w.drawn(1));
    // The game hides the whole AC meanwhile: no lone booster.
    Rear v;
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    for (const unsigned s : {0u, 2u, 3u}) v.put(v.c.piece[s], 0x000100A0);
    REQUIRE(v.hide.apply(v.f, false) == Step::yielded && !v.drawn(0) && !v.drawn(1) && v.hide.boosters() == 0);
    REQUIRE(v.f.written.size() == 3);
    // Not a booster in that slot.
    Rear u;
    u.f.set<wchar_t>(u.half(0).text, L'W');
    REQUIRE(u.hide.apply(u.f, true) == Step::hidden && u.hide.boosters() == 0 && u.drawn(0) && u.drawn(1));
    // The slot cannot be read when the core comes back: given back later.
    Rear t;
    REQUIRE(t.hide.apply(t.f, true) == Step::hidden);
    t.f.set<uint64_t>(t.half(0).holder, 0);
    REQUIRE(t.hide.apply(t.f, false) == Step::restored && t.hide.boosters() == 2 && !t.drawn(0));
    REQUIRE(t.hide.apply(t.f, false) == Step::idle && t.f.written.size() == 4);
    t.f.set<uint64_t>(t.half(0).holder, t.f.image + parts::rva::HolderVtable);
    REQUIRE(t.hide.apply(t.f, false) == Step::idle && t.hide.boosters() == 0 && t.drawn(0) && t.drawn(1));
    // One half cannot be read: the other one is still handled.
    Rear s;
    s.f.set<uint64_t>(s.half(1).display, 0);
    REQUIRE(s.hide.apply(s.f, true) == Step::hidden && s.hide.boosters() == 1 && !s.drawn(0) && s.drawn(1));
    REQUIRE(s.hide.apply(s.f, false) == Step::restored && s.drawn(0));
    // Refused writes: nothing is claimed, and a refused address is not retried,
    // the same as the core, so the two still go together.
    Rear q;
    q.f.refuse = true;
    REQUIRE(q.hide.apply(q.f, true) == Step::refused && q.hide.boosters() == 0);
    q.f.refuse = false;
    REQUIRE(q.hide.apply(q.f, true) == Step::hidden && q.hide.boosters() == 2);
    q.f.refuse = true;
    REQUIRE(q.hide.apply(q.f, false) == Step::refused && q.hide.boosters() == 0);
    q.f.refuse = false;
    REQUIRE(q.hide.apply(q.f, false) == Step::idle && !q.drawn(0) && !q.drawn(1) && q.f.written.size() == 3);
    // The core stays: so does the booster.
    Rear r;
    r.put(r.c.piece[parts::Core], 0x000100A0);
    REQUIRE(r.hide.apply(r.f, true) == Step::foreign && r.f.written.empty() && r.drawn(0));
}
// The head goes out of the pilot's picture with the core and comes back with it.
void theSettingReadsOneOnly() {
    static_assert(ownhead::parse(L"1", 1) && !ownhead::parse(L"0", 1) && !ownhead::parse(L"", 0) && !ownhead::parse(L"11", 2) && !ownhead::parse(L"2", 1) && !ownhead::parse(L"1", 5));
    REQUIRE(!ownhead::hidden());
    ownhead::choose(true);
    REQUIRE(ownhead::hidden());
    ownhead::choose(false);
    REQUIRE(!ownhead::hidden());
}
void headGoesWithTheCore() {
    using parts::Head;
    struct Seat : World {
        Seat() { hide.take(parts::CoreSwitch::OwnHead); }
        void othersUntouched() const {
            for (unsigned s = 0; s < parts::kSlots; ++s)
                if (s != parts::Core && s != Head && c.piece[s].display) REQUIRE(flags(s) == kShown);
            for (const auto& [a, n] : f.written) REQUIRE((a == flagsAt(parts::Core) || a == flagsAt(Head)) && n == 4);
        }
    };
    Seat w;
    REQUIRE(w.hide.apply(w.f, false) == Step::idle && w.f.written.empty() && !w.hide.headless());
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.hide.headless() && w.flags(Head) == 0x000100A0);
    REQUIRE(w.hide.head() == 1080);                                   // still read while it is hidden
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.f.written.size() == 2);
    w.f.set<uint32_t>(w.flagsAt(Head), kShown);                       // the game shows it again
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.flags(Head) == 0x000100A0 && w.f.written.size() == 3);
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && !w.hide.headless() && w.flags(Head) == kShown);
    REQUIRE(w.flags(parts::Core) == kShown && w.hide.apply(w.f, false) == Step::idle && w.f.written.size() == 5);
    w.othersUntouched();
    // As long as the core: a missed write does not flash it, switching off gives it back at once.
    Seat v;
    v.hide.linger(2);
    REQUIRE(v.hide.apply(v.f, true) == Step::hidden);
    for (int i = 0; i < 2; ++i) REQUIRE(v.hide.apply(v.f, false) == Step::held && v.flags(Head) == 0x000100A0);
    v.hide.allow(false);
    REQUIRE(v.hide.apply(v.f, true) == Step::restored && v.flags(Head) == kShown && !v.hide.headless());
    // Another head while hidden: the old entity is forgotten, the new one is taken and given back.
    Seat x;
    REQUIRE(x.hide.apply(x.f, true) == Step::hidden);
    const auto old = x.flagsAt(Head);
    x.c.piece[Head] = equip(x.f, x.c.set, Head, L"HD_M_1400");
    REQUIRE(x.hide.apply(x.f, true) == Step::held && x.flags(Head) == 0x000100A0 && x.hide.head() == 1400);
    REQUIRE(x.hide.apply(x.f, false) == Step::restored && x.flags(Head) == kShown && x.f.get<uint32_t>(old) == 0x000100A0);
    // The AC goes: nothing is written any more.
    Seat y;
    REQUIRE(y.hide.apply(y.f, true) == Step::hidden);
    y.f.set<uint64_t>(y.f.get<uint64_t>(y.f.image + mem::rva::WorldChrMan) + mem::off::WCM_LocalPlayer, 0);
    REQUIRE(y.hide.apply(y.f, false) == Step::released && !y.hide.headless() && y.f.written.size() == 2);
    // The game takes the whole AC away meanwhile (arms and legs): neither core nor head is put back alone.
    Seat z;
    REQUIRE(z.hide.apply(z.f, true) == Step::hidden);
    for (const unsigned s : {2u, 3u}) z.f.set<uint32_t>(z.flagsAt(s), 0x000100A0);
    REQUIRE(z.hide.apply(z.f, false) == Step::yielded && z.flags(Head) == 0x000100A0 && !z.hide.headless());
    REQUIRE(z.f.written.size() == 2);
    // Not a head in that slot, a head that the game has hidden itself, and the option.
    Seat n;
    n.f.set<wchar_t>(n.c.piece[Head].text, L'W');
    REQUIRE(n.hide.apply(n.f, true) == Step::hidden && !n.hide.headless() && n.flags(Head) == kShown);
    Seat g;
    g.f.set<uint32_t>(g.flagsAt(Head), 0x000100A0);
    REQUIRE(g.hide.apply(g.f, true) == Step::hidden && !g.hide.headless());
    REQUIRE(g.hide.apply(g.f, false) == Step::restored && g.flags(Head) == 0x000100A0);
    World o;  // nobody asked for it: the head stays
    REQUIRE(o.hide.apply(o.f, true) == Step::hidden && !o.hide.headless() && o.flags(Head) == kShown);
    // Changed during a sortie: with the next write, both ways, and the core does not move.
    for (int i = 0; i < 2; ++i) {
        o.hide.take(parts::CoreSwitch::OwnHead);
        REQUIRE(o.hide.apply(o.f, true) == Step::held && o.hide.headless() && o.flags(Head) == 0x000100A0);
        o.hide.take(0);
        REQUIRE(o.hide.apply(o.f, true) == Step::held && !o.hide.headless() && o.flags(Head) == kShown);
        REQUIRE(o.flags(parts::Core) == 0x000100A0);
    }
    REQUIRE(o.f.written.size() == 5 && o.hide.apply(o.f, false) == Step::restored && o.flags(Head) == kShown);
}
// OWN ARMS, OWN LEGS, OWN WEAPONS: as the head, each for itself.
struct Bare : World {
    static constexpr uint32_t kAway = 0x000100A0;
    static constexpr unsigned kWeapon[] = {4, 5, 6, 9, 10, 13, 14};
    using Own = parts::CoreSwitch;
    [[nodiscard]] bool gone(unsigned s) const { return flags(s) == kAway; }
    [[nodiscard]] bool weapons(bool away) const {
        for (const unsigned s : kWeapon) if (gone(s) != away) return false;
        return true;
    }
};
void armsLegsAndWeaponsGoWithTheCore() {
    using parts::Arms; using parts::Legs; using parts::Head;
    using Own = parts::CoreSwitch;
    Bare w;
    w.hide.take(Own::OwnArms);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle && w.f.written.empty() && w.hide.away() == 0);  // not from outside
    REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.gone(Arms) && !w.gone(Legs) && !w.gone(Head) && w.weapons(false));
    REQUIRE(w.hide.away() == Own::OwnArms && w.hide.arms() == 7010);                                // still read while hidden
    w.hide.take(Own::OwnLegs | Own::OwnWeapons);                                                    // changed in the seat
    REQUIRE(w.hide.apply(w.f, true) == Step::held && !w.gone(Arms) && w.gone(Legs) && w.weapons(true));
    REQUIRE(w.hide.away() == (Own::OwnLegs | Own::OwnWeapons));
    const auto count = w.f.written.size();
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.f.written.size() == count);                  // held without a write
    w.f.set<uint32_t>(w.flagsAt(9), kShown);                                                        // a weapon taken into the other hand
    REQUIRE(w.hide.apply(w.f, true) == Step::held && w.weapons(true));
    REQUIRE(w.hide.apply(w.f, false) == Step::restored && w.hide.away() == 0 && w.weapons(false));
    for (const unsigned s : {0u, 1u, 2u, 3u}) REQUIRE(w.flags(s) == kShown);
    REQUIRE(w.hide.apply(w.f, false) == Step::idle);
    // A weapon that is dropped, and one that the game itself does not show.
    Bare p;
    p.hide.take(Own::OwnWeapons);
    p.f.set<uint32_t>(p.flagsAt(6), Bare::kAway);
    REQUIRE(p.hide.apply(p.f, true) == Step::hidden && p.weapons(true));
    const auto old = p.flagsAt(10);
    p.f.set<uint64_t>(p.c.set + parts::off::Set_Slots + 8 * 10, 0);
    const auto before = p.f.written.size();
    REQUIRE(p.hide.apply(p.f, true) == Step::held && p.f.written.size() == before);
    REQUIRE(p.hide.apply(p.f, false) == Step::restored && p.f.get<uint32_t>(old) == Bare::kAway);   // not ours any more
    REQUIRE(p.gone(6) && !p.gone(5) && !p.gone(14) && p.hide.away() == 0);
    // Something else in a weapon's slot.
    Bare n;
    n.hide.take(Own::OwnWeapons);
    n.f.set<wchar_t>(n.c.piece[5].text, L'X');
    REQUIRE(n.hide.apply(n.f, true) == Step::hidden && !n.gone(5) && n.gone(9));
}
void anAcPutAwayWholeComesBack() {
    using parts::Arms; using parts::Legs; using parts::Head;
    using Own = parts::CoreSwitch;
    constexpr unsigned all = Own::OwnHead | Own::OwnArms | Own::OwnLegs | Own::OwnWeapons;
    // Everything is put away by the pilot: leaving the seat gives all of it back.
    for (unsigned take = 0; take <= all; ++take) {
        Bare w;
        w.hide.take(take);
        REQUIRE(w.hide.apply(w.f, true) == Step::hidden && w.hide.away() == take);
        REQUIRE(w.hide.apply(w.f, false) == Step::restored && w.hide.away() == 0 && w.weapons(false));
        for (const unsigned s : {0u, 1u, 2u, 3u}) REQUIRE(w.flags(s) == kShown);
        // And one after another in the seat, each alone.
        REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
        for (const unsigned left : {all, unsigned(Own::OwnHead), 0u}) {
            w.hide.take(left);
            REQUIRE(w.hide.apply(w.f, true) == Step::held && w.hide.away() == left);
        }
    }
    // The game hides the whole AC: hands off, whatever of it is ours, as long as one part tells.
    for (unsigned take = 0; take <= all; ++take) {
        if ((take & 7u) == 7u) continue;
        Bare w;
        w.hide.take(take);
        REQUIRE(w.hide.apply(w.f, true) == Step::hidden);
        for (const unsigned s : {0u, 2u, 3u}) w.f.set<uint32_t>(w.flagsAt(s), Bare::kAway);
        const auto count = w.f.written.size();
        REQUIRE(w.hide.apply(w.f, false) == Step::yielded && w.f.written.size() == count && w.hide.away() == 0);
        for (const unsigned s : {0u, 1u, 2u, 3u}) REQUIRE(w.gone(s));
    }
}
void coreAndFadeDoNotMeet() {
    using namespace parts;
    Fading w;
    CoreSwitch hide;
    REQUIRE(hide.apply(w.f, true) == Step::hidden);
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    const auto coreFlags = w.c.piece[Core].display + off::Disp_Flags;
    REQUIRE(w.f.get<uint32_t>(coreFlags) == 0x000100A0 && w.row(Core) == kAssembled);
    REQUIRE(w.f.get<uint32_t>(w.c.piece[Arms].display + off::Disp_Flags) == kShown && w.row(Arms) == kNoFade);
    REQUIRE(hide.apply(w.f, true) == Step::held && w.fade.apply(w.f, true) == Step::held);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    REQUIRE(hide.apply(w.f, false) == Step::restored);
    w.each([&](unsigned s) {
        REQUIRE(w.row(s) == kAssembled);
        REQUIRE(w.f.get<uint32_t>(w.c.piece[s].display + off::Disp_Flags) == kShown);
    });
}
void namesTheWornPartsOnce() {
    World w;
    ownparts::Watch watch;
    REQUIRE(!watch.look(1000, w.f));                       // read once: not settled yet
    REQUIRE(!watch.look(1500, w.f));                       // too early to look again
    REQUIRE(watch.look(3000, w.f));
    REQUIRE(watch.list() == "HD_M_1080 BD_M_8070 AM_M_7010 LG_M_3310 WP_A_9900 WP_L_1820 WP_L_4320 WP_R_1820 "
                            "WP_R_4320 WP_L_8955 WP_R_8955");
    REQUIRE(!watch.look(5000, w.f) && !watch.look(7000, w.f));
    // Other arms. In between the slot is empty, and that list is never told.
    const auto slot = w.c.set + parts::off::Set_Slots + 8 * parts::Arms;
    const auto old = w.f.get<uint64_t>(slot);
    w.f.set<uint64_t>(slot, 0);
    REQUIRE(!watch.look(9000, w.f));
    equip(w.f, w.c.set, parts::Arms, L"AM_M_8030");
    REQUIRE(!watch.look(11000, w.f));
    REQUIRE(watch.look(13000, w.f));
    REQUIRE(watch.list().find("AM_M_8030") != std::string::npos && watch.list().find("AM_M_7010") == std::string::npos);
    w.f.set<uint64_t>(slot, old);
    REQUIRE(!watch.look(15000, w.f) && watch.look(17000, w.f));
    // Without an AC nothing is told, and the same AC afterwards is no news.
    const auto world = w.f.get<uint64_t>(w.f.image + mem::rva::WorldChrMan);
    w.f.set<uint64_t>(world + mem::off::WCM_LocalPlayer, 0);
    REQUIRE(!watch.look(19000, w.f) && !watch.look(21000, w.f));
    w.f.set<uint64_t>(world + mem::off::WCM_LocalPlayer, w.c.player);
    REQUIRE(!watch.look(23000, w.f) && !watch.look(25000, w.f));
    REQUIRE(w.f.written.empty());                          // reads only
}
// Some parts get a row of ours instead of none (arm_clear.hpp), from one frame to the next, and the game gets its own back from either.
void fadeGivesARowOfOurOwn() {
    using namespace parts;
    constexpr int32_t mine = 120;
    const uint32_t some = 1u << Arms | 1u << 21;
    Fading w;
    const auto as = [&](int32_t arms, int32_t others) {
        w.each([&](unsigned s) { REQUIRE(w.row(s) == (s == Core ? kAssembled : some >> s & 1 ? arms : others)); });
    };
    w.fade.own(some, mine);
    REQUIRE(w.fade.apply(w.f, false) == Step::idle && w.f.written.empty());
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden);
    as(kNoFade, kNoFade);
    w.each([&](unsigned s) { w.f.set<uint8_t>(w.c.piece[s].display + off::Disp_Changed, 0); });
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    as(mine, kNoFade);
    w.each([&](unsigned s) { REQUIRE(w.changed(s) == (some >> s & 1)); });
    auto writes = w.f.written.size();
    REQUIRE(w.fade.apply(w.f, true) == Step::held && w.f.written.size() == writes);  // writes per change
    w.fade.own(0, mine);
    REQUIRE(w.fade.apply(w.f, true) == Step::held && w.f.written.size() == writes + 4);
    as(kNoFade, kNoFade);
    // The game sets a row: it comes back as ours at once, and the game gets its last one.
    w.fade.own(some, mine);
    REQUIRE(w.fade.apply(w.f, true) == Step::held);
    w.game(Arms, 101);
    REQUIRE(w.fade.apply(w.f, true) == Step::reasserted);
    as(mine, kNoFade);
    // Left in the middle of it.
    REQUIRE(w.fade.apply(w.f, false) == Step::restored);
    w.each([&](unsigned s) { REQUIRE(w.row(s) == (s == Arms ? 101 : kAssembled)); });
    REQUIRE(!w.fade.holding());
    // The game itself has stopped a part meanwhile: it stays so.
    REQUIRE(w.fade.apply(w.f, true) == Step::hidden && w.fade.apply(w.f, true) == Step::held);
    w.game(Arms, kNoFade);
    REQUIRE(w.fade.apply(w.f, true) == Step::held && w.row(Arms) == kNoFade);
    REQUIRE(w.fade.apply(w.f, false) == Step::restored && w.row(Arms) == kNoFade && w.row(Legs) == kAssembled);
    // A row that is none.
    Fading v;
    v.fade.own(some, -3);
    REQUIRE(v.fade.apply(v.f, true) == Step::hidden && v.fade.apply(v.f, true) == Step::held && v.row(Arms) == kNoFade);
}

// OWN ARMS: HIDE takes the arms and all weapons away by the camera bit, a blow leaves out what of them is near by the row of the fade
// (arm_clear.hpp). Two words of the same models: whatever the order, neither undoes the other, and outside the seat all is as the game had it.
void armsPutAwayInABlow() {
    using Own = parts::CoreSwitch;
    constexpr int32_t mine = 120;
    constexpr uint32_t close = ~(1u << parts::Head | 1u << parts::Core | 1u << parts::Legs);
    constexpr unsigned both = Own::OwnArms | Own::OwnWeapons;
    // Four pictures: 1 = the arms are put away, 2 = in a blow. Every way from any to any other, and out of the seat from the last.
    for (unsigned from = 0; from < 4; ++from) for (unsigned by = 0; by < 4; ++by) for (unsigned to = 0; to < 4; ++to) {
        Bare w;
        parts::FadeSwitch fade;
        const auto row = [&](unsigned s) { return w.f.get<int32_t>(w.c.piece[s].display + parts::off::Disp_FadeRow); };
        std::array<int32_t, parts::kSlots> had{};
        for (unsigned s = 0; s < parts::kSlots; ++s) if (w.c.piece[s].display) had[s] = row(s);
        const auto frame = [&](unsigned state) {
            w.hide.take(state & 1 ? both : 0u);
            (void)w.hide.apply(w.f, true);
            fade.own(state & 2 ? close : 0u, mine);
            (void)fade.apply(w.f, true);
        };
        for (const unsigned state : {from, by, to}) {
            for (int i = 0; i < 3; ++i) frame(state);       // the first one only takes the parts over
            const bool away = state & 1, blow = state & 2;
            REQUIRE(w.gone(parts::Arms) == away && w.weapons(away) && w.hide.away() == (away ? both : 0u));
            REQUIRE(!w.gone(parts::Head) && !w.gone(parts::Legs) && w.gone(parts::Core));
            for (unsigned s = 0; s < parts::kSlots; ++s)
                if (w.c.piece[s].display && s != parts::Core) REQUIRE(row(s) == (blow && (close >> s & 1) ? mine : parts::kNoFade));
            const auto writes = w.f.written.size();
            frame(state);
            REQUIRE(w.f.written.size() == writes);          // they do not write against each other
        }
        (void)w.hide.apply(w.f, false);
        (void)fade.apply(w.f, false);
        REQUIRE(w.hide.away() == 0 && w.weapons(false));
        for (unsigned s = 0; s < parts::kSlots; ++s)
            if (w.c.piece[s].display) REQUIRE(row(s) == had[s] && w.flags(s) == kShown);
    }
}

}  // namespace

int main() try {
    namesTheWornPartsOnce();
    resolves();
    hidesAndRestoresOnlyTheCoreBit();
    keepsOtherFlagBits();
    neverWritesOverAnotherThread();
    readsWhichArmsAreOn();
    findsTheHoldersOfTheShoulderWeapons();
    reassertsWhenTheGameShowsItAgain();
    neverWritesAReplacedEntity();
    forgetsAVanishedPlayer();
    keepsHoldingThroughAnUnreadableCore();
    leavesWhatTheGameHides();
    findsTheItemWhereverItWasAllocated();
    refusesAnyBrokenLink();
    doesNothingOnAnotherBuild();
    obeysTheSwitchAndFailedWrites();
    lingersAcrossMissedWrites();
    shortAndLongNames();
    boosterGoesWithTheCore();
    boosterRefittedOrGone();
    boosterDoubtMeansNoWrite();
    headGoesWithTheCore();
    theSettingReadsOneOnly();
    armsLegsAndWeaponsGoWithTheCore();
    anAcPutAwayWholeComesBack();
    fadeStopsAndRestoresEveryPartButTheCore();
    fadeCoversEveryModelOfAHolder();
    fadeStopsAgainWhenTheGameSetsARow();
    fadeLeavesRowsItDidNotSet();
    fadeNeverWritesAReplacedOrRemovedPart();
    fadeForgetsAVanishedPlayer();
    fadeKeepsWhatItCannotIdentify();
    fadeObeysSlotsSwitchBuildAndFailedWrites();
    fadeLingersAcrossMissedWrites();
    fadeStopsAtItsCapacity();    fadeGivesARowOfOurOwn();
    armsPutAwayInABlow();
    coreAndFadeDoNotMeet();
    std::puts("core_parts ok");
    return 0;
} catch (const std::exception& e) {
    std::fprintf(stderr, "core_parts FAILED: %s\n", e.what());
    return 1;
}
