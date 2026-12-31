#pragma once
// The VR settings in the pause menu (AC6仕様.txt 29, 87, 114; docs/pause_menu.md): which rows there are, what they say, and how a
// changed value is kept. How they are worked is in pause_menu.hpp, the picture in pause_menu_layer.hpp.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "body_size.hpp"
#include "boot_sound.hpp"
#include "light_level.hpp"
#include "own_head.hpp"
#include "view_choice.hpp"

namespace ac6::options {
// The three of the voice are for whoever does not reach the switch, the button and the knob of the cockpit.
enum Row : int { View, Voice, Volume, Body, Head, Toggle, StickPitch, StickTurn, Filter, Startup, Light, Cutscenes, Steady, HeadBob, Arms, Legs, NearArms, Mute, BodySize, PitchLock, AllyTag, StickDetach, SenseLeft, SenseRight, SeeThrough, Count };
// The groups of VR MENU, each a page of its own, and the rows in the order they are shown. The launcher has the same groups and order.
enum Group : int { Handling, OwnAc, Picture, Talk, Groups };
inline constexpr std::array<Row, Count> kOrder{Steady, NearArms, HeadBob, PitchLock, Filter, Toggle, StickPitch, StickTurn, SenseLeft, SenseRight, StickDetach, Startup, Body, BodySize, Head, Arms, Legs, View, AllyTag, SeeThrough, Cutscenes, Light, Voice, Mute, Volume};
[[nodiscard]] constexpr Group group(int row) {
    switch (row) {
    case Body: case BodySize: case Head: case Arms: case Legs: return OwnAc;
    case View: case AllyTag: case SeeThrough: case Cutscenes: case Light: return Picture;
    case Voice: case Mute: case Volume: return Talk;
    default: return Handling;
    }
}
// Those of view_choice.hpp. Whether a row can be there at all: what is not made yet is neither here nor on a button.
[[nodiscard]] constexpr std::optional<viewchoice::Which> choiceOf(int row) {
    switch (row) {
    case Steady: return viewchoice::Steady;
    case HeadBob: return viewchoice::HeadBob;
    case Arms: return viewchoice::HideArms;
    case Legs: return viewchoice::HideLegs;
    case NearArms: return viewchoice::NearArms;
    case BodySize: return viewchoice::BodySize;
    case PitchLock: return viewchoice::PitchLock;
    case AllyTag: return viewchoice::AllyTag;
    case StickDetach: return viewchoice::StickDetach;
    case SenseLeft: return viewchoice::SenseLeft;
    case SenseRight: return viewchoice::SenseRight;
    case SeeThrough: return viewchoice::SeeThrough;
    default: return {};
    }
}
// AC6VR.exe looks for the same row marker in this build.
inline constexpr bool kCutscenesRow = true;
#define AC6VR_CUTSCENES_TOLD "Settings: the row CUTSCENES is there"
[[nodiscard]] constexpr bool madeRow(int row) { const auto w = choiceOf(row); return (!w || viewchoice::made(*w)) && (row != Cutscenes || kCutscenesRow); }
// The value of a row that nobody has changed. The launcher has the same ones (tools/Launcher.cs, Kinds).
[[nodiscard]] constexpr int first(int row) {
    if (const auto w = choiceOf(row)) return viewchoice::kAll[size_t(*w)].first;
    return row == Filter || row == Startup || row == Body || row == Cutscenes ? 1 : row == Light ? light::Standard : 0;
}
struct Set {
    std::array<uint8_t, Count> on{};  // 0 or 1; Light: light_level.hpp; Volume: percent
    std::array<bool, Count> there{};  // a row that can do nothing in this picture is not shown
    std::array<bool, Count> grey{};   // shown, but it cannot be changed now
    bool operator==(const Set&) const = default;
};
inline constexpr int kVolumeStep = 5;
// "170 cm": the steps of the size of the body, from its own table.
inline constexpr int kSizes = int(bodysize::kCm.size());
inline constexpr auto kSizeText = [] {
    std::array<std::array<wchar_t, 6>, size_t(kSizes)> a{};
    for (size_t i = 0; i < a.size(); ++i) {
        const int v = bodysize::kCm[i];
        a[i] = {wchar_t(L'0' + v / 100), wchar_t(L'0' + v / 10 % 10), wchar_t(L'0' + v % 10), L' ', L'c', L'm'};
    }
    return a;
}();
static_assert(viewchoice::kAll[size_t(viewchoice::BodySize)].most == kSizes - 1 && viewchoice::kAll[size_t(viewchoice::BodySize)].first == bodysize::kFirst);
using Values = std::array<std::wstring_view, 8>;
inline constexpr Values kSizeWords = [] {
    Values v{};
    for (size_t i = 0; i < kSizeText.size(); ++i) v[i] = {kSizeText[i].data(), kSizeText[i].size()};
    return v;
}();
struct Words { std::wstring_view name; Values at{}; std::wstring_view help; };  // a text for each value
// The Stabilizer (143) in the order in which it is shown: off, low, medium, high. The numbers are kept in the player's file, and 1 and 2 are older than low.
inline constexpr std::array<int, 4> kSteadyOrder{0, 3, 1, 2};
static_assert(viewchoice::kAll[size_t(viewchoice::Steady)].most == int(kSteadyOrder.size()) - 1 && viewchoice::kAll[size_t(viewchoice::Steady)].first == 1);
[[nodiscard]] constexpr int steadyAt(int value) {
    for (size_t i = 0; i < kSteadyOrder.size(); ++i) if (kSteadyOrder[i] == value) return int(i);
    return 0;
}
// The value one step to the right (or the left) gives a row. Two values: the other one, whichever way.
[[nodiscard]] constexpr int following(int row, int value, bool up = true) {
    if (row == Volume) return up ? value + kVolumeStep > 100 ? 100 : value + kVolumeStep : value < kVolumeStep ? 0 : value - kVolumeStep;
    if (row == Steady) return kSteadyOrder[size_t(steadyAt(value) + (up ? 1 : 3)) % kSteadyOrder.size()];
    if (row == HeadBob) return (value + (up ? 1 : 3)) % 4;
    if (row == SenseLeft || row == SenseRight) return viewchoice::valueOf((viewchoice::stageOf(value) + (up ? 1 : 3)) % 4);
    if (row == BodySize) return (value + (up ? 1 : kSizes - 1)) % kSizes;
    return row == Light ? value == light::Light ? light::Standard : light::Light : !value;
}
[[nodiscard]] constexpr Words words(int row, bool ja, bool grey = false) {
    switch (row) {
    case View: return ja ? Words{L"画面", {L"コクピット", L"通常画面"}, L"コクピット：座席から操縦する。　通常画面：ゲーム本来の視点と表示。"}
                         : Words{L"View", {L"Cockpit", L"Normal view"}, L"Cockpit: from the seat of your AC. Normal view: the game's own camera and HUD."};
    case Voice: return grey ? ja ? Words{L"自分の声", {L"切", L"入"}, L"協力プレイ中に使用できる。"} : Words{L"Your own voice", {L"Off", L"On"}, L"For co-op play."}
                          : ja ? Words{L"自分の声", {L"切", L"入"}, L"自分の声だけの入・切。切でも味方の声は聞こえる。コクピットの COM と同じ。"}
                               : Words{L"Your own voice", {L"Off", L"On"}, L"Only your own voice. Off: you still hear your allies. The same as COM in the cockpit."};
    case Mute: return grey ? ja ? Words{L"味方の声のミュート", {L"切", L"入"}, L"協力プレイ中に使用できる。"} : Words{L"Mute allies", {L"Off", L"On"}, L"For co-op play."}
                         : ja ? Words{L"味方の声のミュート", {L"切", L"入"}, L"味方の声だけを止める。自分の声は届く。コクピットの MUTE と同じ。"}
                              : Words{L"Mute allies", {L"Off", L"On"}, L"Silences the voices of your allies. They still hear you. The same as MUTE in the cockpit."};
    case Volume: return grey ? ja ? Words{L"味方の音量", {}, L"協力プレイ中に使用できる。"} : Words{L"Voice volume", {}, L"For co-op play."}
                           : ja ? Words{L"味方の音量", {}, L"味方の声の大きさ。コクピットの VOL と同じ。"}
                                : Words{L"Voice volume", {}, L"How loud the voices of your allies are. The same as VOL in the cockpit."};
    case Body: return ja ? Words{L"パイロット", {L"手だけ", L"全身"}, L"コクピットに表示する自分の体。　手だけ：手袋のみ。　全身：着座した体も表示する。"}
                         : Words{L"Pilot", {L"Hands only", L"Full body"}, L"Hands only: just the gloves. Full body: the seated pilot too."};
    case BodySize: return ja ? Words{L"体格", kSizeWords, L"操縦席の自分の体と手の大きさ。自分の身長に合わせる。目の高さは変わらない。"}
                             : Words{L"Body size", kSizeWords, L"Your own body and hands in the cockpit: choose your height. Your eyes stay where they are."};
    // 0 shows it (own_head.hpp).
    case Head: return ja ? Words{L"自機の頭部", {L"表示", L"非表示"}, L"コクピットから見える自機の頭部。　表示：見上げると顎が視界に入る。　非表示：自分の視界からのみ消す。"}
                         : Words{L"Your AC's head", {L"Show", L"Hide"}, L"Show: its chin is in sight when you look up. Hide: gone from your own view only."};
    case Arms: return ja ? Words{L"自機の腕部と武器", {L"表示", L"非表示"}, L"自機の腕部と、手と肩の武器。　非表示：自分の視界からのみ消す。弾と発射の光は見える。"}
                         : Words{L"Your AC's arms, weapons", {L"Show", L"Hide"}, L"Hide: gone from your own view only. Shots and muzzle flashes stay."};
    case Legs: return ja ? Words{L"自機の脚部", {L"表示", L"非表示"}, L"コクピットから見える自機の脚部。　非表示：自分の視界からのみ消す。"}
                         : Words{L"Your AC's legs", {L"Show", L"Hide"}, L"Hide: gone from your own view only."};
    // 1 leaves the near part out (arm_clear.hpp).
    case NearArms: return ja ? Words{L"近接時の腕", {L"そのまま", L"近い所だけ消す"}, L"近接攻撃とキックの間、目の前に来る自機の腕の扱い。　スタビライザーがオフの時は、何も変わらない。"}
                             : Words{L"Arms in melee", {L"Shown whole", L"Hide near part"}, L"Your AC's arms close to your eyes in melee attacks and kicks. Does nothing while Stabilizer is off."};
    // By their numbers, not in the order in which they are shown (kSteadyOrder).
    case Steady: return ja ? Words{L"スタビライザー", {L"オフ", L"中", L"大", L"小"}, L"自機の動作、被弾、ダウンで操縦席が振られるのを抑える。　小：最大 30 度。　中：最大 20 度。　大：振れを無効。"}
                           : Words{L"Stabilizer", {L"Off", L"Medium", L"High", L"Low"}, L"Keeps your AC's moves, hits and falls from swinging the seat. Low: up to 30°. Medium: up to 20°. High: no swing."};
    case HeadBob: return ja ? Words{L"コクピット振動緩和", {L"オフ", L"10 cm", L"20 cm", L"40 cm"}, L"座席が動いて、機体の揺れを吸収する幅。　オフ：機体と一緒に揺れる。　広いほど揺れが小さい。"}
                            : Words{L"Cockpit vibration damping", {L"Off", L"10 cm", L"20 cm", L"40 cm"}, L"How far the seat may move to take up the AC's shaking. Off: it shakes with the AC. Larger is calmer."};
    // The lever PITCH LOCK of the cockpit: the same value (pitch_lever.hpp).
    case PitchLock: return ja ? Words{L"ピッチロック", {L"切", L"入"}, L"酔い対策。　入：コクピットが傾いても、視点は水平のまま。　切：視点もコクピットと一緒に傾く。"}
                              : Words{L"Pitch lock", {L"Off", L"On"}, L"Against motion sickness. On: your view stays level while the cockpit tilts with your AC. Off: it tilts with the cockpit."};
    case Toggle: return ja ? Words{L"操縦桿の握り", {L"握っている間", L"握るたびに入切"}, L"握っている間：離すと手も離れる。　握るたびに入切：次に握るまで離れない。"}
                           : Words{L"Control stick grip", {L"Hold", L"Toggle"}, L"Hold: while you squeeze. Toggle: squeeze once to hold, again to let go."};
    case StickPitch: return ja ? Words{L"右の操縦桿の上下", {L"反転（引くと上）", L"標準（押すと上）"}, L"右の操縦桿を前後に倒した時の、視点の向き。　反転：後ろに倒すと上を向く。　標準：前に倒すと上を向く。"}
                               : Words{L"Right control stick: pitch", {L"Inverted (pull up)", L"Standard (push up)"}, L"Inverted: tilt it back to look up. Standard: tilt it forward to look up."};
    case StickTurn: return ja ? Words{L"旋回の操作", {L"操縦桿を倒す", L"操縦桿をひねる"}, L"右の操縦桿での旋回。　倒す：倒した側へ。　ひねる：ひねった側へ。左右には倒れなくなる。"}
                              : Words{L"Turn input", {L"Tilt stick", L"Twist stick"}, L"Tilt: lean the right control stick to the side. Twist: turn it around its own axis; it no longer leans."};
    // The levers SENS before the sticks: the same values (sense_switches.hpp). By their numbers here, not in the order in which they are shown (viewchoice::stageOf).
    case SenseLeft: case SenseRight: {
        const bool left = row == SenseLeft;
        return ja ? Words{left ? L"左の操縦桿の感度" : L"右の操縦桿の感度", {L"2", L"3", L"4（高）", L"1（低）"},
                          left ? L"高いほど、少し倒すだけで速く動く。　低いほど、止まる範囲が広い。　左の操縦桿の手前の SENS と同じ設定。"
                               : L"高いほど、少し倒すだけで速く向く。　4 は、動き始めも早い。　右の操縦桿の手前の SENS と同じ設定。"}
                  : Words{left ? L"Left control stick: sensitivity" : L"Right control stick: sensitivity", {L"2", L"3", L"4 (high)", L"1 (low)"},
                          left ? L"High: a small tilt is fast. Low: you tilt more, and the middle where your AC stops is wider. Same as SENS before the stick."
                               : L"High: a small tilt turns fast. At 4 the view also starts to turn sooner. Same as SENS before the stick."};
    }
    // The key ALLY TAG of the cockpit: the same value (aux_switches.hpp).
    case AllyTag: return ja ? Words{L"僚機の名前", {L"オフ", L"オン"}, L"オン：僚機の名前と AP を機体の上に表示。　右の操作盤の ALLY TAG と同じ設定。"}
                            : Words{L"Ally tag", {L"Off", L"On"}, L"On: your allies' names and AP above their ACs. The same as the key ALLY TAG on the right console."};
    // The button DISPLAY of the cockpit: the same value (display_switch.hpp).
    case SeeThrough: return ja ? Words{L"正面モニターの透過", {L"通常", L"透過"}, L"透過：正面モニターの字の後ろに、外の景色が透けて見える。　モニターの下の DISPLAY と同じ設定。"}
                               : Words{L"Centre display", {L"Normal", L"See-through"}, L"See-through: the view outside shows through behind its readouts. The same as the button DISPLAY below it."};
    // The key LEVER DETACH of the cockpit: the same value.
    case StickDetach: return ja ? Words{L"操縦桿分離モード", {L"オフ", L"オン"}, L"オン：握った操縦桿が基部から外れ、手に付く。　移動と照準はスティック、GRIP で肩武器、右の A でジャンプ、B でクイックブースト。"}
                                : Words{L"Lever detach", {L"Off", L"On"}, L"On: control sticks you grip come off. Thumbsticks move and aim, GRIP: shoulder weapons, right A: jump, B: quick boost."};
    case Filter: return ja ? Words{L"カメラの揺れ", {L"そのまま", L"減らす"}, L"機体のカメラの細かい揺れの扱い。頭の動きは、どちらでもそのまま映像に反映する。"}
                           : Words{L"Camera shake", {L"Unchanged", L"Reduced"}, L"The small shaking of the AC's camera. Your head always moves the view directly."};
    case Startup: return ja ? Words{L"出撃ごとの起動操作", {L"切", L"入"}, L"入：電源の落ちた状態で始まる出撃では、手動で起動する。　次の出撃から適用する。"}
                            : Words{L"Manual start-up", {L"Off", L"On"}, L"On: you switch the dark cockpit on by hand. Applies from the next sortie."};
    // Off = 0 is for measurements only and says the same as 1.
    case Light: return ja ? Words{L"視野の端を粗く描く", {L"切", L"切", L"入"}, L"視野の端だけを粗く描き、負荷を下げる。目だけで端を見ると、粗さが見える場合がある。"}
                          : Words{L"Coarser edges of the view", {L"Off", L"Off", L"On"}, L"Reduces the load. You may notice it if you look at the edge without turning your head."};
    case Cutscenes: return ja ? Words{L"カットシーンの表示", {L"通常の視点", L"コクピット"}, L"自機が映る場面を操縦席から見る。格納庫からの出撃時は通常の視点。次の演出から適用。"}
                              : Words{L"Cutscenes", {L"Original camera", L"Cockpit"}, L"Use the cockpit when your AC appears, except at garage launch. Applies from the next cutscene."};
    default: return {};
    }
}

// What Head and the settings of view_choice.hpp are now. Cheap: a few numbers that any thread may read.
inline void fill(Set& s) noexcept {
    s.on[Head] = ownhead::hidden();
    for (const auto row : kOrder) if (const auto w = choiceOf(row)) s.on[size_t(row)] = uint8_t(viewchoice::get(*w));
}
// Whether it is another value than the first one.
[[nodiscard]] constexpr bool changed(const Set& s, int row) noexcept { return madeRow(row) && s.on[size_t(row)] != first(row); }
// And its lamp: STB and DMP are lit unless they are off, whichever step it is (the words of the user, BACKLOG 143); the others while they are changed.
[[nodiscard]] constexpr bool lampOn(const Set& s, int row) noexcept { return row == Steady || row == HeadBob ? madeRow(row) && s.on[size_t(row)] != 0 : changed(s, row); }
// The nine buttons at the right (BACKLOG 78), from the upper left: eight settings, and the last puts these eight back. A button of what
// is not made yet does nothing.
inline constexpr std::array<Row, 8> kPad{StickPitch, StickTurn, Steady, HeadBob, Head, Arms, Legs, NearArms};
inline constexpr int kPadReset = 8;
inline constexpr int kPadDetach = 10;  // and LEVER DETACH over that
inline constexpr int kPadTag = 9;      // not one of them, and not put back by the last: ALLY TAG above them (aux_switches.hpp)
[[nodiscard]] constexpr unsigned lamps(const Set& s) noexcept {      // one bit a button
    unsigned lit = 0;
    for (size_t k = 0; k < kPad.size(); ++k) if (lampOn(s, kPad[k])) lit |= 1u << k;
    return lit;
}
// On the instrument panel for three seconds: the letters on the button, the name, the value, how many values there are and which one it is.
struct Told { std::wstring_view code, what, value; int count{}, at{}; explicit operator bool() const { return !what.empty(); } };
[[nodiscard]] constexpr Told told(int row, int value, bool ja) {
    const auto say = [&](std::wstring_view code, std::wstring_view what, std::wstring_view a, std::wstring_view b, std::wstring_view c = {}) {
        return value < 0 || value > (c.empty() ? 1 : 2) ? Told{} : Told{code, what, value == 0 ? a : value == 1 ? b : c, c.empty() ? 2 : 3, value};
    };
    const auto part = [&](std::wstring_view code, std::wstring_view what) { return ja ? say(code, what, L"表示", L"非表示") : say(code, what, L"Shown", L"Hidden"); };
    switch (row) {
    case StickPitch: return ja ? say(L"INV", L"上下操作", L"反転", L"標準") : say(L"INV", L"Pitch", L"Inverted", L"Standard");
    case StickTurn: return ja ? say(L"TRN", L"旋回操作", L"倒す", L"ひねる") : say(L"TRN", L"Turn", L"Tilt", L"Twist");
    case Steady: {
        if (value < 0 || value >= int(kSteadyOrder.size())) return {};
        const auto w = words(Steady, ja);
        return {L"STB", w.name, w.at[size_t(value)], int(kSteadyOrder.size()), steadyAt(value)};
    }
    case HeadBob: {
        if (value < 0 || value > viewchoice::kAll[size_t(viewchoice::HeadBob)].most) return {};
        const auto w = words(HeadBob, ja);
        return {L"DMP", ja ? w.name : L"Vibration damping", w.at[size_t(value)], viewchoice::kAll[size_t(viewchoice::HeadBob)].most + 1, value};
    }
    case Head: return part(L"HED", ja ? L"頭部" : L"Head");
    case Arms: return part(L"ARM", ja ? L"腕部・武器" : L"Arms/weapons");
    case Legs: return part(L"LEG", ja ? L"脚部" : L"Legs");
    case NearArms: return ja ? say(L"CQC", L"近接時の腕", L"そのまま", L"近い所だけ消す") : say(L"CQC", L"Melee arms", L"Whole", L"Near off");
    case AllyTag: return ja ? say(L"ALLY TAG", L"僚機の名前", L"オフ", L"オン") : say(L"ALLY TAG", L"Ally tag", L"Off", L"On");
    case SeeThrough: return ja ? say(L"DISPLAY", L"正面モニター", L"通常", L"透過") : say(L"DISPLAY", L"Centre display", L"Normal", L"See-through");
    case StickDetach: return ja ? say(L"LEVER DETACH", L"操縦桿分離モード", L"オフ", L"オン") : say(L"LEVER DETACH", L"Lever detach", L"Off", L"On");
    case SenseLeft: case SenseRight: {
        if (value < 0 || value > 3) return {};
        const auto w = words(row, ja);
        return {L"SENS", ja ? w.name : row == SenseLeft ? L"Left stick" : L"Right stick", w.at[size_t(value)], 4, viewchoice::stageOf(value)};
    }
    case PitchLock: return ja ? say(L"PIT", L"ピッチロック", L"切", L"入") : say(L"PIT", L"Pitch lock", L"Off", L"On");
    default: return {};
    }
}
// The knob VOL, in tenths, while a finger turns it.
[[nodiscard]] constexpr Told toldVolume(int tenth, bool ja) {
    constexpr std::array<std::wstring_view, 11> at{L"0 %", L"10 %", L"20 %", L"30 %", L"40 %", L"50 %", L"60 %", L"70 %", L"80 %", L"90 %", L"100 %"};
    return {L"VOL", ja ? L"味方の音量" : L"Voice volume", at[size_t(tenth < 0 ? 0 : tenth > 10 ? 10 : tenth)]};
}
[[nodiscard]] constexpr Told toldReset(bool ja) { return ja ? Told{L"RST", L"全部", L"初めの値"} : Told{L"RST", L"All", L"Default"}; }

// The names of settings that are gone stay, so that a file of an earlier version can be read.
// AC6VR.cockpit.ini is the launcher's file: lines NAME=0 or NAME=1 (LIGHT up to 2, BOOT_SOUND up to 5), every name once. One line is
// replaced here, everything else stays, also a line NAME=digit that a later launcher writes. Anything else in it: left alone.
inline constexpr std::array<const char*, 36> kNames{"BODY", "STARTUP", "FILTER", "GAUGES", "TOGGLE", "SHARPEN", "AIM_FOLLOW", "SPLIT", "HITS", "CUTSCENES", light::kName, boot::kName,
                                                   "VIEW", "DISPLAY", "MIRROR", "STICK_PITCH", "STICK_TURN", "HIDE_HEAD", "STEADY", "HEAD_BOB", "HIDE_ARMS", "HIDE_LEGS", "HIDE_WEAPONS", "NEAR_ARMS", "BODY_SIZE", "PITCH_LOCK",
                                                   "STICK_SWAP", "STICK_DETACH", "ALLY_TAG", "SENSE_LEFT", "SENSE_RIGHT", "SEE_THROUGH", "MASTER_VOL", "VOICE_MUTE", "VOICE_VOL", "VOICE_VOL_LOW"};   // the last four: panel_memory.hpp
inline constexpr size_t kPanelNames = size_t(std::ranges::find(kNames, std::string_view("MASTER_VOL")) - kNames.begin());
[[nodiscard]] constexpr int most(std::string_view name) { return name == "BODY_SIZE" ? kSizes - 1 : name == light::kName ? light::Count - 1 : name == boot::kName ? boot::kCount - 1 : name == "STEADY" || name == "HEAD_BOB" || name.starts_with("SENSE_") ? 3 : name == "MIRROR" || name == "MASTER_VOL" ? 2 : name.starts_with("VOICE_VOL") ? 9 : 1; }
// What the left panel of the cabin keeps, no rows of any page (panel_memory.hpp): the lever of the volume, 0 down to 2 up; MUTE; VOL in two digits.
enum Panel : int { PanelLever = 100, PanelMute, PanelTens, PanelOnes };
// nullptr: the row is for this session only.
[[nodiscard]] constexpr const char* name(int row) {
    if (row >= PanelLever && row <= PanelOnes) return kNames[kPanelNames + size_t(row - PanelLever)];
    if (const auto w = choiceOf(row)) return viewchoice::kAll[size_t(*w)].name;
    return row == View ? "VIEW" : row == Body ? "BODY" : row == Head ? "HIDE_HEAD" : row == Toggle ? "TOGGLE" : row == StickPitch ? "STICK_PITCH" : row == StickTurn ? "STICK_TURN" : row == Filter ? "FILTER" : row == Startup ? "STARTUP" : row == Cutscenes ? "CUTSCENES" :
           row == Light ? light::kName : nullptr;
}
// Written only once chosen, so that a better first value of a later version still counts: those with more values, and the newer ones.
[[nodiscard]] constexpr bool chosenOnly(std::string_view name) {
    return most(name) > 1 || name == "CUTSCENES" || name == "VIEW" || name == "DISPLAY" || name == "MIRROR" || name == "NEAR_ARMS" || name == "PITCH_LOCK" || name == "ALLY_TAG" || name == "SEE_THROUGH" || name == "VOICE_MUTE" || name.starts_with("HIDE_") || name.starts_with("STICK_");
}
// `now` gives the value a name has in this session, for a file that does not exist yet.
template <class Now>
[[nodiscard]] std::optional<std::string> edited(std::optional<std::string> text, std::string_view key, int value, Now&& now) {
    std::array<int, kNames.size()> at;
    at.fill(-1);
    std::vector<std::string_view> later;
    if (text) {
        for (std::string_view s = *text; !s.empty();) {
            const auto end = s.find('\n');
            auto line = s.substr(0, end);
            s = end == s.npos ? std::string_view{} : s.substr(end + 1);
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.empty()) continue;
            const auto sign = line.find('=');
            const auto n = line.substr(0, sign);
            if (sign == line.npos || !sign || line.size() != sign + 2 || line.back() < '0' || line.back() > '9' ||
                n.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != n.npos) return {};
            size_t k = 0;
            while (k < kNames.size() && n != kNames[k]) ++k;
            if (k == kNames.size()) {
                for (const auto l : later) if (l.substr(0, l.find('=')) == n) return {};
                later.push_back(line);
                continue;
            }
            if (at[k] >= 0 || line.back() > '0' + most(n)) return {};
            at[k] = line.back() - '0';
        }
    }
    std::string out;
    for (size_t k = 0; k < kNames.size(); ++k) {
        int v = at[k];
        if (kNames[k] == key) v = value;
        // A name an older launcher did not write: leave it out, the launcher has its own default.
        else if (v < 0) { if (text || chosenOnly(kNames[k])) continue; v = now(kNames[k]) ? 1 : 0; }
        out += std::string(kNames[k]) + '=' + char('0' + v) + "\r\n";
    }
    for (const auto l : later) (out += l) += "\r\n";
    return out;
}
template <class Now>
[[nodiscard]] bool keep(const std::filesystem::path& file, std::string_view key, int value, Now&& now) {
    std::error_code e;
    if (file.empty()) return false;
    std::optional<std::string> text;
    if (std::filesystem::exists(file, e)) {
        if (std::filesystem::file_size(file, e) > 1024 || e) return false;
        std::ifstream in(file, std::ios::binary);
        text.emplace(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (!in) return false;
    } else if (e) return false;
    const auto next = edited(std::move(text), key, value, now);
    if (!next) return false;
    auto temp = file;
    temp += L".new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << *next;
        if (!out.flush()) { out.close(); std::filesystem::remove(temp, e); return false; }
    }
    std::filesystem::rename(temp, file, e);
    if (!e) return true;
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
}
// The same by a thread of the system, one after the other in the order they were changed: a button is also pressed in a fight, and no
// frame waits for the disk. `said` hears of each, on that thread.
class Later {
public:
    struct One { std::filesystem::path file; int row{}, value{}; bool pad{}; };
    using Said = void (*)(const One&, bool kept);
    using Now = bool (*)(std::string_view);
    Later(Said said, Now now) : said_(said), now_(now) {}
    void add(One one) {
        const std::lock_guard hold(guard_);
        // Of the same row only the last one counts.
        const auto same = std::find_if(todo_.begin(), todo_.end(), [&](const One& o) { return o.row == one.row && o.file == one.file; });
        if (same != todo_.end()) *same = std::move(one);
        else todo_.push_back(std::move(one));
        if (!busy_) busy_ = TrySubmitThreadpoolCallback([](PTP_CALLBACK_INSTANCE, void* me) { static_cast<Later*>(me)->work(); }, this, nullptr);
    }
    [[nodiscard]] bool idle() { const std::lock_guard hold(guard_); return !busy_ && todo_.empty(); }
private:
    void work() {
        for (;;) {
            One one;
            {
                const std::lock_guard hold(guard_);
                if (todo_.empty()) { busy_ = false; return; }
                one = std::move(todo_.front());
                todo_.erase(todo_.begin());
            }
            const auto key = name(one.row);
            said_(one, key && keep(one.file, key, one.value, now_));
        }
    }
    Said said_;
    Now now_;
    std::mutex guard_;
    std::vector<One> todo_;
    bool busy_{};
};
}  // namespace ac6::options
