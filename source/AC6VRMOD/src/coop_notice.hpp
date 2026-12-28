#pragma once
// One line that the co-op has to tell the pilot in a mission: the host is gone, and what comes of it. This header needs
// no other one.
//
//   co-op    set() in every frame, empty when there is nothing to tell.
//   cabin    view() once per pair of eyes: `text` on the front monitor, whatever else it shows. Another `number` is
//            another thing to tell (a sound, if there is one); the seconds in the text do not change it.
// In the game's own view the co-op puts the line into the HUD itself (view_notice.hpp).
#include <cstdint>
#include <mutex>
#include <string>

namespace ac6::coopnotice {
struct View {
    std::wstring text;       // in the language of the game: may be Japanese. Empty: nothing
    uint32_t number{};
};
class Board {
public:
    void set(const View& v) { const std::scoped_lock hold(lock); if (now.text != v.text || now.number != v.number) now = v; }
    [[nodiscard]] View view() const { const std::scoped_lock hold(lock); return now; }
private:
    mutable std::mutex lock;
    View now;
};
inline Board& board() { static Board b; return b; }
}  // namespace ac6::coopnotice
