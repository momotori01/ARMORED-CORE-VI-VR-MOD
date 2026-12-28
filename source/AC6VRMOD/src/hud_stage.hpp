#pragma once
// Where the game's HUD and menus lie in a picture of any shape. They are laid out on one size, 1920x1080; in a picture that is
// wider or higher than 16:9 that stage is as large as fits, in the middle (docs/desktop_cockpit.md: taken from how the MOD's
// own pages meet the menu, to be seen in the game yet). In the headset the picture is always 16:9 and the stage is all of it;
// on the monitor the player's own window size counts: the game's list has 16:9, 16:10 and 21:9.
#include <algorithm>
#include <cstdint>

namespace ac6 {
struct HudStage {
    float left{}, top{}, width{}, height{};   // pixels of the picture
    [[nodiscard]] static constexpr HudStage of(uint32_t w, uint32_t h) noexcept {
        const float pw = float(w), ph = float(h);
        // A few pixels off 16:9 (1366x768, a cut of 1916x1080) are no other shape.
        if (const float off = pw * 9 - ph * 16; off > ph * .125f) return {(pw - ph * 16 / 9) / 2, 0, ph * 16 / 9, ph};
        else if (off < -ph * .125f) return {0, (ph - pw * 9 / 16) / 2, pw, pw * 9 / 16};
        return {0, 0, pw, ph};
    }
};
// The same for a shader: left, top, width and height as shares of the picture.
inline constexpr char hudStageShader[] = R"hlsl(
float4 hudStage(float w,float h){
    float off=w*9-h*16;
    float2 size=off>h*.125?float2(h*16/(w*9),1):off<-h*.125?float2(1,w*9/(h*16)):float2(1,1);
    return float4(.5-.5*size,size);
}
)hlsl";
}  // namespace ac6
