#pragma once
// The ACs that this add-on has made - those of the friends, and the copies of an enemy AC - are drawn with the own one.
//
// Whatever is drawn belongs to a scene. The game picks it once, when an AC has been built (PlayerIns, table entry +0x4F8,
// 0x140B64290): the own AC gets the one of the whole world ([WorldChrMan+0xA688]), any other the one of the piece of the map
// that it stands on. An enemy goes with its piece. The AC of a friend does not: mission 2010 takes everybody 8.9 km further in
// the middle, the piece they came from is cleared away, and their ACs keep the address of its scene. The next thing that is
// built from such an AC - a weapon that is thrown away - is put into it: armoredcore6.exe+0x11CA415 on 2026-12-27, eight
// seconds after the new piece had come, and +0x12C3AB0 on 2026-12-26 are that function (0x1412C3A30).
//
// So such an AC changes over to the scene of the whole world as soon as it is there, by the game's own functions: the one
// with which that entry of the table does it (0x1410DDD60, all parts of an AC), and the one for a single model (0x1410F4D20).
// The old scene is still there then, and lets go of the parts as ever. Also after the game has built an AC anew.
//
// On the game's thread, in the update of the own AC. Read in the exe, AC6 1.09.0.0; docs/coop_game_link.md chapter 4.
#include "ac6_mem.hpp"

namespace ac6::coopscene {
namespace rva {
constexpr uint32_t PartsVtable = 0x39F8B10;                    // the parts of an AC, together
constexpr uint32_t Data = 0x4CAA000;                           // the first section after the tables of functions
constexpr mem::Signature Parts{0x10DDD60, 16, {0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57}};
constexpr mem::Signature Model{0x10F4D20, 5, {0x48, 0x8B, 0x49, 0x18, 0xE9}};
}  // namespace rva
namespace off {
constexpr uint32_t WCM_Scene = 0xA688, Chr_Scene = 0x50, Chr_Model = 0x58, Chr_Parts = 0x47F8;
constexpr uint32_t Parts_Scene = 0x18, Model_Drawn = 0x18, Drawn_Scene = 0x80;
}  // namespace off
struct Calls {
    void (*parts)(uintptr_t parts, uintptr_t scene){};
    void (*model)(uintptr_t model, uintptr_t scene, uint8_t which){};
    explicit operator bool() const noexcept { return parts && model; }
};
// Those of the running game, of this version only.
[[nodiscard]] inline Calls gameCalls(const mem::Memory& m) noexcept {
    if (!mem::supported(m) || !mem::matches(m, rva::Parts) || !mem::matches(m, rva::Model)) return {};
    return {reinterpret_cast<decltype(Calls::parts)>(m.base() + rva::Parts.rva), reinterpret_cast<decltype(Calls::model)>(m.base() + rva::Model.rva)};
}
// A scene begins with the object that the parts are hung on (0x1412C3F50). In one that is gone the game crashes on that.
[[nodiscard]] inline bool stands(const mem::Memory& m, uintptr_t scene) noexcept {
    const auto root = scene ? mem::ptr(m, scene) : 0;
    uint64_t type{};
    return root && mem::get(m, root, type) && type > m.base() && type < m.base() + rva::Data;
}
// True: it was in another scene, and has changed over. An AC that is still being built is in none, and any other
// character stays where it is. So does one whose scene is gone already: the game would let go of the parts there.
inline bool keep(const mem::Memory& m, uintptr_t chr, const Calls& game) noexcept {
    const auto wcm = mem::worldChrMan(m);
    const auto world = wcm ? mem::ptr(m, wcm + off::WCM_Scene) : 0;
    uint64_t type{};
    if (!game || !world || !chr || chr == mem::localPlayer(m) || !mem::get(m, chr, type) || type != m.base() + mem::rva::PlayerInsVtable) return false;
    const auto parts = mem::ptr(m, chr + off::Chr_Parts);
    if (!parts || !mem::get(m, parts, type) || type != m.base() + rva::PartsVtable) return false;
    const auto was = mem::ptr(m, parts + off::Parts_Scene);
    if (!was || was == world || !stands(m, was) || !stands(m, world)) return false;
    game.parts(parts, world);
    (void)mem::put(m, chr + off::Chr_Scene, uint64_t(world));  // for what the game shows again later
    const auto model = mem::ptr(m, chr + off::Chr_Model);
    const auto drawn = model ? mem::ptr(m, model + off::Model_Drawn) : 0;
    if (drawn && mem::ptr(m, drawn + off::Drawn_Scene) == was) game.model(model, world, 0);
    return true;
}
}  // namespace ac6::coopscene
