#pragma once
// The windows in which the game explains itself in the middle of a mission, shut while friends are in it (AC6 1.09.0.0).
// Evidence: docs/coop_game_link.md chapter 6b.
//
// Such a window stops the world of the PC it opens on, and only there: for the others that AC stands still, and for its own
// pilot all of theirs do. In the first sortie of three PCs one of them stood for 46 s (2026-12-26, BACKLOG 200).
//
// Before one opens the game asks exe+0x1287730 whether it may. The row of the window can name an event flag, and as long as that
// is off the answer is no. None of the rows names one. So the rows of the windows get the number of a flag that does not exist,
// and their 0 back when nobody else is in the mission. A window refused in this way does not count as seen: it comes in the next
// sortie alone. No mission waits for one to be closed. The lines at the side of the picture are rows of the same table, stop
// nothing and stay. Values of a table in memory, nothing of the executable.
#include "coop_foes_native.hpp"
#include <cstring>

namespace ac6::coopguide {
namespace off {
    constexpr uint32_t File_Rows = 0x0A, File_Type = 0x10, File_Table = 0x40;   // uint16; int64: where the name of the type is
    constexpr uint32_t Row_Kind = 0, Row_Flag = 0x28;          // int16: from 100 on a window (0x1415CF7A0); uint32: 0 = none
}
inline constexpr uint32_t kTable = 167;                        // TutorialParam in the repository
inline constexpr char kType[] = "TUTORIAL_PARAM_ST";
inline constexpr int16_t kWindow = 100;
inline constexpr uint32_t kNever = 0x7FFFFFFF;                 // its group is in no mission: exe+0x0B07CF0 answers 0
inline constexpr uint16_t kMostRows = 1000;

// Present thread, once per frame.
class ShutWindows {
public:
    // `friends`: somebody else is in this mission. How many windows cannot open now.
    unsigned step(const mem::Memory& m, bool friends) noexcept {
        const auto file = coopfoes::paramFile(m, kTable);
        if (!file) return shut;                                // not there for a moment: what was written waits with it
        if (friends && of != file) {                           // once per table: one of another kind stays one
            of = file;
            shut = change(m, file, 0, kNever);
        } else if (!friends && of) {
            if (of == file) (void)change(m, file, kNever, 0);  // else it is gone, with what was in it
            of = 0;
            shut = 0;
        }
        return shut;
    }
private:
    // The windows whose flag is `from`, or `to` already.
    static unsigned change(const mem::Memory& m, uintptr_t file, uint32_t from, uint32_t to) noexcept {
        uint16_t count{};
        int64_t name{};
        char type[sizeof(kType)]{};
        if (!mem::get(m, file + off::File_Rows, count) || !count || count > kMostRows || !mem::get(m, file + off::File_Type, name) ||
            name <= 0 || name > kFar || !m.read(file + uintptr_t(name), type, sizeof type) || std::memcmp(type, kType, sizeof type)) return 0;
        unsigned n = 0;
        for (uint16_t i = 0; i < count; ++i) {
            int64_t at{};
            int16_t kind{};
            uint32_t flag{};
            if (!mem::get(m, file + off::File_Table + i * 24ull + 8, at) || at <= 0 || at > kFar) continue;
            const auto row = file + uintptr_t(at);
            if (!mem::get(m, row + off::Row_Kind, kind) || kind < kWindow || !mem::get(m, row + off::Row_Flag, flag)) continue;
            n += flag == to || (flag == from && mem::put(m, row + off::Row_Flag, to));
        }
        return n;
    }
    static constexpr int64_t kFar = 0x100000;                  // the whole table has 14,536 bytes
    uintptr_t of{};                                            // the table that is shut
    unsigned shut{};
};
}  // namespace ac6::coopguide
