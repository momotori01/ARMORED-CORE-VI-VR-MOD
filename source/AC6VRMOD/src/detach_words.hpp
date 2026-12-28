#pragma once
// What the centre display says about LEVER DETACH (BACKLOG 160): the words of LeverDetach::Say, in the form of every other setting
// (option_words.hpp). An instruction stays until it has been done. The first one has what changes under the hands below it, all at once
// (190): who has to wait for a line does not know that there is one. The boost itself goes the other way, to the lower button at the left,
// and jump stays where it was, so it is the quick boost that is named and not the boosters.
#include "lever_detach.hpp"
#include <array>
#include <string_view>

namespace ac6::detachwords {
inline constexpr float reads=8;     // seconds from the key for the lines about the hands: both sticks are off in two
struct Line {
    std::wstring_view code;
    std::array<std::wstring_view,3> what;   // one, or all three
    bool operator==(const Line&) const=default;
};
// `missing`: 1 left, 2 right.
[[nodiscard]] constexpr Line line(LeverDetach::Say say,unsigned missing,bool ja) noexcept {
    using S=LeverDetach::Say;
    constexpr std::wstring_view on=L"LEVER DETACH",off=L"LEVER DETACH - OFF";
    const std::wstring_view boost=ja?L"クイックブーストは右操縦桿へ":L"QUICK BOOST / RIGHT",grip=ja?L"肩装備をグリップ操作に移行":L"SHOULDER WEAPON / GRIP";
    switch(say){
    case S::Take: return {on,{missing==1?ja?L"左の操縦桿を握ってください":L"GRIP LEFT LEVER":missing==2?ja?L"右の操縦桿を握ってください":L"GRIP RIGHT LEVER":
                              ja?L"操縦桿を取り外してください":L"GRIP LEVERS TO DETACH",boost,grip}};
    case S::Taken: return {on,{ja?L"分離完了":L"DETACHED",boost,grip}};
    case S::Return: return {off,{missing==1?ja?L"左の操縦桿を戻してください":L"RETURN LEFT LEVER":missing==2?ja?L"右の操縦桿を戻してください":L"RETURN RIGHT LEVER":
                                 ja?L"操縦桿を基部へ戻してください":L"RETURN LEVERS TO BASE"}};
    case S::Locked: return {off,{ja?L"固定完了":L"LOCKED"}};
    default: return {};             // Off: said as any other setting that is off
    }
}
// Once for each pair of pictures. True: what stands there is another line now. `away`: both sticks are on the gloves.
struct Teller {
    LeverDetach::Say said{};
    XrTime begun{};                 // the key was pushed
    Line now{};
    bool step(LeverDetach::Say say,unsigned missing,bool away,XrTime time,bool ja){
        using S=LeverDetach::Say;
        const auto on=[](S s){return s==S::Take || s==S::Taken;};
        if(on(say) && !on(said)) begun=time;
        if(say==S::None && said==S::Taken && away && time>=begun && double(time-begun)*1e-9<reads) say=S::Taken;
        said=say;
        const auto next=line(say,missing,ja);
        if(next==now) return false;
        now=next;
        return true;
    }
};
}  // namespace ac6::detachwords
