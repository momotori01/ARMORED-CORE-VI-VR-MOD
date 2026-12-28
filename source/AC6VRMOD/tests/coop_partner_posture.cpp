// coop_partner_posture.hpp on the fake game of coop_foes_game.hpp.
#include "coop_partner_game.hpp"
#include "coop_partner_posture.hpp"

namespace {
const uintptr_t c=0x7FF4F1000000;
// The boost part and the part with the lock type override of the character at `a`.
void parts(World& w,uintptr_t a){
    w.block(a+0x7A000,0x100);w.poke<uint64_t>(a+0x10000+mem::off::Mod_Boost,a+0x7A000);
    w.poke<int32_t>(a+0x7A000+cp::off::Boost_Mode,1);
    w.block(a+0x100000,0x3C470);w.poke<uint64_t>(a+0x10000+mem::off::Mod_AimTurn,a+0x100000);
    w.poke<uint64_t>(a+0x100000,w.base()+cp::rva::AimTurnVt);
    w.poke<uint64_t>(a+mem::off::Chr_LockTarget,mem::kNoHandle);
}
int32_t kind(const World& w,uintptr_t a){return w.peek<int32_t>(a+0x100000+mem::off::AimTurn_LockTypeOverride);}

void boost(){
    World w;
    w.ac(c,5,cp::rva::AiControllerVt);
    CHECK(!cp::boostOn(w,c) && !cp::boostOn(w,0));            // no boost part
    parts(w,c);
    const uintptr_t b=c+0x7A000;
    CHECK(cp::boostOn(w,c)==std::optional(false));
    w.poke<uint8_t>(b+cp::off::Boost_On,1);CHECK(cp::boostOn(w,c)==std::optional(true));
    for(const int32_t mode:{0,2,3}){w.poke(b+cp::off::Boost_Mode,mode);CHECK(cp::boostOn(w,c)==std::optional(true));}
    // Not the values the instructions leave there.
    w.poke<int32_t>(b+cp::off::Boost_Mode,4);CHECK(!cp::boostOn(w,c));
    w.poke<int32_t>(b+cp::off::Boost_Mode,-1);CHECK(!cp::boostOn(w,c));
    w.poke<int32_t>(b+cp::off::Boost_Mode,0);w.poke<uint8_t>(b+cp::off::Boost_Bytes+4,2);CHECK(!cp::boostOn(w,c));

    cp::Intent i;
    i.request={0x180,0,0,0,0x2000};
    auto on=i;cp::carryBoost(on,true);
    CHECK((on.request==std::array<uint64_t,5>{0x181,0,0,0,0x2000}) && on.move==i.move && on.turn==i.turn);
    auto again=on;cp::carryBoost(again,true);CHECK(again.request==on.request);
    auto key=i;key.press={0x181,2,0,0,0};cp::carryBoost(key,true);CHECK((key.press==std::array<uint64_t,5>{0x180,2,0,0,0}));   // the key turns it on and off here
    key.press[0]=1;cp::carryBoost(key,std::nullopt);CHECK(key.press[0]==1);
    auto ended=on;cp::carryBoost(ended,false);CHECK(ended.request==i.request);
    auto unknown=on;cp::carryBoost(unknown,std::nullopt);CHECK(unknown.request==on.request);
    unknown=i;cp::carryBoost(unknown,std::nullopt);CHECK(unknown.request==i.request);
}

void stance(){
    World w;
    w.ac(c,5,cp::rva::AiControllerVt);
    cp::Stance s;
    CHECK(!s.step(w,c,true) && !s.step(w,0,true));            // no such part
    parts(w,c);parts(w,World::me);
    // The own side: the value of ac6_strafe.hpp, somebody else's value, the game's own lock that cannot be read here.
    CHECK(!cp::Stance::ownFixed(w,World::me) && !cp::Stance::ownFixed(w,0));
    w.poke<int32_t>(World::me+0x100000+mem::off::AimTurn_LockTypeOverride,2);CHECK(cp::Stance::ownFixed(w,World::me)==std::optional(true));
    w.poke<int32_t>(World::me+0x100000+mem::off::AimTurn_LockTypeOverride,4);CHECK(!cp::Stance::ownFixed(w,World::me));
    // The other pilot's AC: fixed, not fixed with and without a target, not told.
    CHECK(s.step(w,c,true) && kind(w,c)==2);
    CHECK(s.step(w,c,true) && kind(w,c)==2);
    CHECK(s.step(w,c,false) && kind(w,c)==0);
    w.poke<uint64_t>(c+mem::off::Chr_LockTarget,0x1234);
    CHECK(s.step(w,c,false) && kind(w,c)==1);
    CHECK(s.step(w,c,true) && kind(w,c)==2);
    CHECK(s.step(w,c,std::nullopt) && kind(w,c)==0);
    CHECK(s.step(w,c,std::nullopt) && kind(w,c)==0);
    // A value that is not ours stays, also one that looks like ours after we have taken ours back.
    w.poke<int32_t>(c+0x100000+mem::off::AimTurn_LockTypeOverride,2);
    CHECK(!s.step(w,c,false) && kind(w,c)==2 && !s.step(w,c,std::nullopt) && kind(w,c)==2);
    w.poke<int32_t>(c+0x100000+mem::off::AimTurn_LockTypeOverride,0);
    CHECK(s.step(w,c,true) && kind(w,c)==2);
    w.poke<int32_t>(c+0x100000+mem::off::AimTurn_LockTypeOverride,3);  // the game or somebody has changed it
    CHECK(!s.step(w,c,true) && kind(w,c)==3);
    w.poke<int32_t>(c+0x100000+mem::off::AimTurn_LockTypeOverride,0);
    // A write that fails; another part at that place; a new map.
    w.refuse=c+0x100000+mem::off::AimTurn_LockTypeOverride;CHECK(!s.step(w,c,true) && kind(w,c)==0);w.refuse=0;
    CHECK(s.step(w,c,true) && kind(w,c)==2);
    w.poke<uint64_t>(c+0x100000,w.base()+mem::rva::TurnVtable);CHECK(!s.step(w,c,false) && kind(w,c)==2);
    w.poke<uint64_t>(c+0x100000,w.base()+cp::rva::AimTurnVt);
    s.forget();CHECK(!s.step(w,c,false) && kind(w,c)==2);     // no longer known as ours
}
}  // namespace

int main(){
    (void)&reset;(void)resets;                               // of the shared fake, not used here
    boost();
    stance();
    return 0;
}
