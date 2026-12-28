// CPU exercise of the real addon call site. The two opaque buffer identities
// are never dereferenced. No D3D, OpenXR, Steam, device or window startup.
#include "coop_garage_present.hpp"
#include "coop_garage_test_peer.hpp"
namespace {
using Present=GaragePresent;
void Trial::draw(){}
struct Report final : Present::Source {
    Present::Observation value{};
    bool valid=true;
    bool observed(Present::Observation& out) const noexcept override {out=value;return valid;}
};
struct Menu {ID3D12Resource* backBuffer;};
struct Screen {
    unsigned calls{};
    bool submission=true;
    const int* accepted{};
    void submittedSeat(const int* pair){accepted=pair;}
    std::optional<Link::Ink> ink;
    bool finish(const int* pair,const Menu* menu,const GaragePass* pass=nullptr){
        ++calls;
        ink.reset();
        if(pass){
            REQUIRE(!pair && menu && menu->backBuffer==pass->source);
            ink=pass->owner.garageInk(pass->observed,pass->observed.xrTime,
                                      pass->nativeHighlightSuppressed,pass->panelClear);
            REQUIRE(ink);
        }
        return pair && submission;
    }
};
}
int main(){
    Trial pilot(false);
    Report report;
    Screen screen;
    int stereo=1;
    const int* flat=nullptr;
    Menu menu{reinterpret_cast<ID3D12Resource*>(&screen)};
    Present::open(&screen,1);
    REQUIRE(!Present::finish(screen,flat,&menu) && !screen.ink);
    {
        Present owner(pilot.ui,report);
        Present duplicate(pilot.ui,report);
        auto& v=report.value;
        auto& s=pilot.sample;
        std::int64_t time=100;
        auto prepare=[&](K key,bool suppressed=false,bool panel=false){
            Present::open(&screen,++time);
            REQUIRE(owner.requested()==time && !duplicate.requested());
            s.xrTime=owner.requested();
            pilot.key(key);
            v.before=v.after={s,1,s.frame,menu.backBuffer,s.row,true,true,false};
            v.draws={s.session,s.frame,1,menu.backBuffer,{{
                {91,536.8,.0000450189291,.000747008773,30},
                {98,498.25,422,78.05,6},
                {312,537.275,.00610426115,.00094692345,6},
                {277.5,537.3,.00524890143,.000945397245,30},
                {153,522.8,.05,.05,54},{92,750,.05,.05,432}
            }},true};
            v.suppressed=suppressed;v.panelClear=panel;
        };
        auto check=[&](bool visible){
            auto before=screen.calls;
            REQUIRE(!Present::finish(screen,flat,&menu));
            REQUIRE(screen.calls==before+1 && !owner.requested() && bool(screen.ink)==visible);
        };
        prepare(K::Neutral);check(false);
        prepare(K::Neutral);check(true);
        REQUIRE(!screen.ink->selected);
        check(false); // consumed ticket
        for(unsigned fault=0;fault<10;++fault){
            prepare(K::Neutral);check(false);
            prepare(K::Neutral);
            switch(fault){
                case 0: v.after.transition=true;break;
                case 1: v.before.sample.exclusive=v.after.sample.exclusive=false;break;
                case 2: v.draws.unique=false;break;
                case 3: ++v.draws.frame;break;
                case 4: v.draws.source=reinterpret_cast<ID3D12Resource*>(&report);break;
                case 5: ++v.before.sample.xrTime;++v.after.sample.xrTime;break;
                case 6: v.draws.points[4].indices=48;break;
                case 7: v.before.sample.slotClear=v.after.sample.slotClear=false;break;
                case 8: report.valid=false;break;
                case 9: Present::open(nullptr,0);break;
            }
            check(false);
            report.valid=true;
        }
        prepare(K::Neutral);check(false);
        prepare(K::Up);check(false); // stock highlight still present
        prepare(K::Neutral,true);check(false);
        prepare(K::Neutral,true);check(true);
        REQUIRE(screen.ink->selected && !screen.ink->guest);
        prepare(K::Neutral,true);
        REQUIRE(Present::finish(screen,&stereo,&menu) && !screen.ink && screen.accepted==&stereo);
        screen.submission=false;
        REQUIRE(!Present::finish(screen,&stereo,&menu) && !screen.accepted);
        screen.submission=true;
        pilot.key(K::Back);
        pilot.key(K::Neutral);
        pilot.openRow();
        pilot.join();
        REQUIRE(pilot.host.publish() && pilot.receive()==Event::View);
        prepare(K::Neutral,true,true);check(false);
        prepare(K::Neutral,true,false);check(false);
        prepare(K::Neutral,true,true);check(false);
        prepare(K::Neutral,true,true);check(true);
        REQUIRE(screen.ink->guest && !screen.ink->enabled);
    }
    REQUIRE(!Present::finish(screen,flat,&menu) && !screen.ink);
    std::puts("PASS garage present: exact XR ticket, idle/selected/Ready, 10 rejected observations, stereo and detach");
}
