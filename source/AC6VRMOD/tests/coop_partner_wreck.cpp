// What the AC of another pilot is asked for while that pilot is shot down or staggered, and the wreck of a pilot who is
// not heard (coop_partner_wreck.hpp). No game.
#include "coop_partner_wreck.hpp"
#include <cstdio>
#include <cstdlib>
#undef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"wreck line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6::cooppartner;
constexpr int32_t kMission=9100;
Place place(int32_t ap){Place p;p.ap=ap;p.full=9000;p.mission=kMission;return p;}
Intent pushed(){Intent i;i.move={0,0,-1,0};i.turn={1,0,0,0};i.request={0x100,2,0,0,0x20};return i;}
bool same(const Intent& a,const Intent& b){return a.move==b.move && a.turn==b.turn && a.request==b.request;}

void requests(){
    const auto i=pushed();
    CHECK(same(allowed(i,place(9000)),i) && same(allowed(i,place(2)),i));
    CHECK(same(allowed(i,place(1)),Intent{}) && same(allowed(i,place(0)),Intent{}));   // a wreck asks for nothing
    CHECK(same(allowed(i,std::nullopt),i));                    // nothing shown: Playback gives nothing then anyway
    auto thrown=place(5000);thrown.strain.full=1;CHECK(thrown.sane() && stunned(thrown) && same(allowed(i,thrown),Intent{}));
    auto after=place(5000);after.strain.stagger=1.5f;CHECK(!stunned(after) && same(allowed(i,after),i));  // the second half: it moves again
    CHECK(wrecked(place(1)) && !wrecked(place(2)) && !stunned(place(1)));
}
void silence(){
    const std::optional<Place> none,up=place(4500),down=place(1);
    CHECK(lies(none,down,kMission) && !lies(none,up,kMission) && !lies(none,none,kMission));
    CHECK(!lies(down,down,kMission) && !lies(up,down,kMission)); // something is shown: that counts
    CHECK(!lies(none,down,kMission+1));                         // a wreck of another mission is not here
}
void window(){
    WreckWindow never;CHECK(!never.at(true,5000) && !never.at(true,50000));
    WreckWindow w;w.ms={3000,9000};
    CHECK(!w.at(false,1000) && !w.at(true,10000) && !w.at(true,12999));  // counted from the moment the AC is there
    CHECK(w.at(true,13000) && w.at(true,18999) && !w.at(true,19000));
    CHECK(!w.at(false,19500) && !w.at(true,20000) && w.at(true,23000));  // a new AC after a load: once more
    WreckWindow first;first.ms={0,100};CHECK(first.at(true,0) && first.at(true,99));
}
}  // namespace

int main(){
    requests();silence();window();
    std::puts("wreck: no requests for a wreck or a thrown AC, the wreck of a silent pilot, the window of the one-PC run ok");
    return 0;
}
