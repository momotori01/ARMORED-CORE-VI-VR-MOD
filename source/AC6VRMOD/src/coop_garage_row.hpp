#pragma once
#include "coop_menu_prep.hpp"

namespace ac6 {
// Local routing model only. No controller API, save access or packet handling.
// Supply the stock selection *before* this overlay. Previous means the nearest
// enabled item above the gap, not necessarily NEST. Never infer it from a name.
class CoopGarageRow {
public:
    enum class Native { Unknown, Design, Previous, Operation };
    enum class Key { Neutral, Up, Down, Accept, Back, Other };
    enum class Route { NativeMenu, Consumed, CoopMenu };
    enum class Paint { Hidden, Idle, Selected, Entry };
    struct Sample {
        std::uint64_t session{}, frame{};
        Native row{};
        bool verifiedRootPair{}, slotClear{}, modEnabled{}, foreground{};
        // True only if this input can be consumed before the original menu.
        // Observing it after dispatch cannot establish ownership.
        bool exclusive{};
        // Optional current predicted display time from the local flat XR frame.
        // Zero disables painting, with no effect on routing.
        std::int64_t xrTime{};
        bool operator==(const Sample&) const=default;
        bool garageTarget() const {
            return verifiedRootPair && slotClear &&
                   (row==Native::Operation || row==Native::Previous || row==Native::Design);
        }
    };
    struct Result { Route route; Paint paint; };
    explicit CoopGarageRow(CoopPrep& target) : prep(target) {}
    Result update(const Sample& sample, Key level) {
        using Page=CoopMenu::Page;
        const auto& menu=prep.ui();
        const bool held=level!=Key::Neutral;
        const bool fresh=sample.session && sample.frame &&
            (sample.session>session || (sample.session==session && sample.frame>last));
        const bool same=sample.session==session && sample.row==anchor;
        if(fresh) {session=sample.session; last=sample.frame;}
        const bool valid=fresh && sample.garageTarget() &&
            sample.modEnabled && sample.foreground && sample.exclusive;
        const bool owned=selected || inEntry;
        if(!valid || (owned && !same) ||
           (inEntry ? menu.page()!=Page::Entry || prep.origin()!=CoopPrep::Origin::Garage :
                      !prep.enabled(CoopMenu::Action::Coop))) {
            if(inEntry && menu.page()==Page::Entry && prep.origin()==CoopPrep::Origin::Garage)
                prep.backToOrigin();
            selected=inEntry=false;
            capture=held && (capture || owned);
            down=held;
            return {capture ? Route::Consumed :
                (menu.page()==Page::Main ? Route::NativeMenu : Route::CoopMenu),Paint::Hidden};
        }
        anchor=sample.row;
        if(!held) {down=capture=false; return view(Route::NativeMenu);}
        if(down) return view(capture ? Route::Consumed : Route::NativeMenu);
        down=true;
        if(inEntry) {
            if(level!=Key::Back) return view(Route::CoopMenu);
            prep.backToOrigin();
            inEntry=false;
            selected=true;
        } else if(selected) {
            // Crossing the gap can pass the current edge through exactly once.
            // Returning to the anchor needs no stock input.
            if(level==Key::Up || level==Key::Down || level==Key::Back) {
                selected=false;
                if(towardGap(level)) {
                    capture=true;
                    return view(Route::NativeMenu);
                }
            } else if(level==Key::Accept && prep.open(CoopPrep::Origin::Garage,sample.modEnabled)) {
                selected=false;
                inEntry=true;
            }
        } else if(towardGap(level)) selected=true;
        else return view(Route::NativeMenu);
        capture=true;
        return view(Route::Consumed);
    }
private:
    CoopPrep& prep;
    std::uint64_t session{},last{};
    Native anchor{};
    bool selected{},inEntry{},down{},capture{};
    bool towardGap(Key key) const {
        return (anchor==Native::Operation && key==Key::Up) ||
               (anchor==Native::Previous && key==Key::Down);
    }
    Result view(Route route) const {
        if(route==Route::NativeMenu && selected) route=Route::Consumed;
        if(route==Route::NativeMenu && inEntry) route=Route::CoopMenu;
        return {route,inEntry ? Paint::Entry : selected ? Paint::Selected : Paint::Idle};
    }
};
} // namespace ac6
