// The name and the AP above the friends' ACs (src/friend_tags.hpp): the board, the place in the world, and what the squadron says.
#include "coop_squadron.hpp"
#include "friend_tags.hpp"
#include "coop_fire_game.hpp"

namespace {
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const mem::Memory&,downed::Burst){return true;}
void board(){
    friendtags::Board b;
    CHECK(b.all()==friendtags::Tags{});
    friendtags::Tags t{};t[1]={0x1000,7,std::wstring(80,L'\u8AAD'),4000,9000,false,false};b.put(t);
    CHECK(b.all()[1].name.size()==32 && b.all()[1].ap==4000 && !b.all()[0].chr && !b.all()[2].chr);
    b.put({});CHECK(b.all()==friendtags::Tags{});
}
// One pilot flies with us in the fake game. Its packets say 9000, 100 and 0 AP, then nothing.
void flying(){
    static FireWorld w;static allylock::Board allies;static cp::Squadron s{w,reset,clockNow,burst};
    s.arms(1,allies,glance,w.tables);s.onGameThread();
    const std::array<cp::Squadron::Pilot,1> pilot{{{22,mine}}};CHECK(s.begin(pilot));
    int32_t ap=9000;uint8_t walk=0,wait=255;bool talks=true;unsigned known=0;cp::Recorder other;
    const auto run=[&](uint64_t ms){
        for(const auto end=ticks+ms;ticks<end;){
            ticks+=11;s.step(true,1,9100);s.work();w.update();
            for(;known<w.count;++known){const auto c=Game::first+known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);w.fit(c);w.poke<int32_t>(c+0x20000+revive::off::Data_MaxHp,9000);}
            if(const auto c=s.character(22)) w.think(c);
            other.add(uint32_t(ticks),{});
            cp::Place p{};p.at={60,5,50};p.ap=ap;p.full=9000;p.mission=9100;p.stance=walk;p.standby=wait;
            if(const auto b=other.packet(p);b && talks) CHECK(s.hear(22,*b));
        }
    };
    const auto none=s.signs();for(const auto& a:none) CHECK(!a.id && !a.chr);
    run(9000);
    const auto sign=[&]{const auto all=s.signs();CHECK(!all[1].id && !all[2].id);return all[0];};
    auto a=sign();CHECK(a.id==22 && a.chr==s.character(22) && a.chr && a.handle==w.handle(a.chr) && a.ap==9000 && a.full==9000 && !a.down && !a.silent);
    friendtags::Tag t{a.chr,a.handle,L"22",a.ap,a.full,a.down,a.silent};
    const auto at=friendtags::foot(w,t);CHECK(at && std::hypot(at->x-60,at->y-5,at->z-50)<.5f);
    ap=100;run(100);CHECK(sign().ap==100 && !sign().down);ap=0;run(100);CHECK(sign().down && sign().reboot==-1);
    // How far the reboot of the wreck is, from its owner; nothing for who is up.
    wait=0;run(100);CHECK(sign().reboot==0);wait=63;run(100);CHECK(sign().reboot==63);wait=100;run(100);CHECK(sign().reboot==100);
    ap=4500;run(100);CHECK(!sign().down && sign().ap==4500 && sign().reboot==-1);wait=255;
    // How that pilot walks: as with the fixed lock, freely, not told; a wreck and a silence give it back to the game.
    const auto part=sign().chr+0x100000;
    w.block(part,0x3C470);w.poke<uint64_t>(sign().chr+0x10000+mem::off::Mod_AimTurn,part);w.poke<uint64_t>(part,w.base()+cp::rva::AimTurnVt);
    const auto kind=[&]{return w.peek<int32_t>(part+mem::off::AimTurn_LockTypeOverride);};
    // Restarted, it lies there for Rest::kLies more, as long as its own pilot sees nothing: whatever that pilot asks for, it
    // is given back to the game. Then it walks as told.
    const auto lying=uint64_t(coopdown::Rest::kLies*1000);
    walk=2;run(lying-500);CHECK(kind()==0 && !sign().down);run(700);CHECK(kind()==2);walk=0;run(200);
    CHECK(kind()==0);walk=2;run(200);CHECK(kind()==2);walk=1;run(200);CHECK(kind()==0);walk=2;run(200);CHECK(kind()==2);
    ap=0;run(200);CHECK(kind()==0);ap=4500;run(lying-300);CHECK(kind()==0);run(700);CHECK(kind()==2);walk=0;run(200);CHECK(kind()==0);walk=2;run(200);CHECK(kind()==2);
    talks=false;run(1500);CHECK(sign().silent && sign().ap==4500 && kind()==0);          // a film or a bad line
    run(20000);CHECK(!sign().id);talks=true;run(100);CHECK(sign().id==22 && !sign().silent);
    // Another character at that address, or none: there is nothing to draw on.
    auto old=t;old.handle^=1;CHECK(!friendtags::foot(w,old));old=t;old.chr=0;CHECK(!friendtags::foot(w,old));CHECK(!friendtags::foot(w,friendtags::Tag{}));
    s.end();CHECK(!s.signs()[0].id);
}
// All begin at one spot: there is no AC of that pilot here until the two are apart (Squadron::kTouch), and still it is said where
// it is, what it is called and how it does. This PC counts from an origin of its own.
void beside(){
    namespace o=ac6::origin;
    static FireWorld w;static cp::Squadron s{w,reset,clockNow,burst};s.onGameThread();
    const std::array<cp::Squadron::Pilot,1> pilot{{{22,mine}}};CHECK(s.begin(pilot));
    std::array<float,3> at{};int32_t ap=9000;int32_t there=9100;cp::Recorder other;unsigned known=0;
    const auto me=[&]{const auto p=w.peek<mem::Vec3>(World::me+0x30000+mem::off::Phys_Position);return std::array<float,3>{p.x,p.y,p.z};};
    const auto run=[&](uint64_t ms){
        for(const auto end=ticks+ms;ticks<end;){
            ticks+=11;s.step(true,1,9100);s.work();w.update();
            for(;known<w.count;++known){const auto c=Game::first+known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);w.fit(c);w.poke<int32_t>(c+0x20000+revive::off::Data_MaxHp,9000);}
            if(const auto c=s.character(22)) w.think(c);
            other.add(uint32_t(ticks),{});
            cp::Place p{};p.at=at;p.ap=ap;p.full=9000;p.mission=there;if(const auto b=other.packet(p)) CHECK(s.hear(22,*b));
        }
    };
    const auto tag=[&]{const auto a=s.signs()[0];return friendtags::Tag{a.chr,a.handle,L"22",a.ap,a.full,a.down,a.silent,a.reboot,a.id!=0,a.at};};
    const auto apart=[&](const friendtags::Tag& t){const auto f=friendtags::foot(w,t);CHECK(f);return std::hypot(f->x-at[0],f->y-at[1],f->z-at[2]);};
    at=me();at[0]+=3;run(9000);auto t=tag();
    CHECK(!s.character(22) && !t.chr && !t.handle && t.heard && t.ap==9000 && t.full==9000 && !t.down && !t.silent && apart(t)<.05f);
    at[2]+=4;run(1000);t=tag();CHECK(!t.chr && apart(t)<.05f);
    // Not in this mission, or not known: nobody.
    there=2030;run(1000);CHECK(!tag().heard && !friendtags::foot(w,tag()));there=9100;run(1000);CHECK(tag().heard);
    auto odd=tag();odd.at[1]=NAN;CHECK(!friendtags::foot(w,odd));odd=tag();odd.heard=false;CHECK(!friendtags::foot(w,odd));
    // Apart: from now on it is its AC that counts, wherever its owner says it is.
    at[0]+=20;run(9000);t=tag();CHECK(t.chr && t.chr==s.character(22) && t.heard);CHECK(apart(t)<.5f);t.at={};CHECK(apart(t)<.5f);
    // The origin of this PC: what is told is on the map, what is drawn is where the game has it.
    constexpr uintptr_t area=0x7FF910000000,world=0x7FF920000000,blocks=0x7FF930000000,info=0x7FF940000000;constexpr uint32_t block=30u<<16;
    const auto field=w.base()+o::rva::Field;w.block(field,8);w.block(area,0x2C0);w.block(world,0x43D8);w.block(blocks,o::off::kBlockSize);w.block(info,0x100);
    w.poke(field,area);w.poke(area+o::off::Field_World,world);w.poke(area+o::off::Field_Block,block);w.poke(world+o::off::World_Count,int32_t(1));w.poke(world+o::off::World_Blocks,blocks);
    w.poke(blocks+o::off::Block_Info,info);w.poke(info+o::off::Info_Number,block);w.poke(info+o::off::Info_Loaded,uint8_t(1));w.poke(info+o::off::Info_Origin,mem::Vec3{-256,0,512});
    friendtags::Tag away{};away.heard=true;away.at={300,5,-500};const auto f=friendtags::foot(w,away);CHECK(f && std::hypot(f->x-44,f->y-5,f->z-12)<.01f);
    s.end();CHECK(!tag().heard);
}
}  // namespace

// The two new bytes of the packet, and values that no PC of ours sends.
void bytes(){
    cp::Place p{};p.full=9000;p.ap=1;p.stance=2;p.standby=40;CHECK(p.sane());
    cp::Recorder r;r.add(1000,{});const auto b=r.packet(p);CHECK(b.has_value());
    const auto back=cp::motion::decode(*b);CHECK(back && back->place==p);
    for(int k=0;k<4;++k){auto q=p;if(k==0) q.stance=3;if(k==1) q.standby=101;if(k==2) q.hands[1]=32;if(k==3) q.standby=255;CHECK(q.sane()==(k==3));}
}
int main(){
    board();flying();beside();bytes();
    std::puts("friend tags: name, AP, down, silent, the place in the world, another character at the address ok");
    return 0;
}
