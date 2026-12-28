#pragma once
// Whether the headset is on somebody's head: it shows the game, also behind the menu of SteamVR (VISIBLE), and does not
// say that it has been taken off. The voice does not go by it: who puts the headset up for a drink is still talking
// (the player, 2026-12-24).
#include <openxr/openxr.h>
#include <cstdint>

namespace ac6 {
class HeadsetWorn {
public:
    enum class On:std::uint8_t{None,Off,Worn};               // None: nobody has had it on since it answered
    void state(XrSessionState s){shown=s==XR_SESSION_STATE_VISIBLE || s==XR_SESSION_STATE_FOCUSED;mark();}
    // XR_EXT_user_presence. Without it `shown` alone has to do.
    void presence(bool on){present=on;mark();}
    On on() const {return shown && present?On::Worn:ever?On::Off:On::None;}
    bool worn() const {return on()==On::Worn;}
private:
    bool shown{},present{true},ever{};
    void mark(){ever=ever || (shown && present);}
};
}  // namespace ac6
