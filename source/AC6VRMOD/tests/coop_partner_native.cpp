// coop_partner_native.hpp on the fake game of coop_foes_game.hpp.
#include "coop_partner_game.hpp"

namespace {
void parts(){
    World w;
    CHECK(cp::Parts::own(w)==mine && w.row()==stock);
    auto bad=mine;bad.id[Slot::Core]=50000000;CHECK(!bad.valid());
    bad=mine;bad.id[Slot::LeftArm]=0;CHECK(!bad.valid());
    bad=mine;bad.id[Slot::LeftArm]=bad.id[Slot::Expansion]=bad.id[Slot::Booster]=-1;CHECK(bad.valid()); // bare hands, a tank
    cp::Dress d;
    CHECK(!d.wear(w,cp::Parts{}) && w.row()==stock && d.wear(w,mine) && w.row()==mine && w.worn()==mine && w.named()==-1 && !d.wear(w,mine));
    d.undo(w);CHECK(w.row()==stock && !d.worn() && w.named()==cp::kBody.chara);
    d.undo(w);CHECK(w.row()==stock && w.named()==cp::kBody.chara);
    w.refuse=World::rowAt()+cp::Dress::kDesign;CHECK(!d.wear(w,mine) && w.row()==stock && !d.worn());   // the game would not look at the parts
    w.refuse=0;w.poke<int32_t>(World::rowAt()+cp::Dress::kDesign,7);CHECK(!d.wear(w,mine) && w.row()==stock && w.named()==7);
    w.poke<int32_t>(World::rowAt()+cp::Dress::kDesign,cp::kBody.chara);
    w.refuse=World::rowAt()+cp::Parts::kRow[Slot::Legs]; // a write fails half way
    CHECK(!d.wear(w,mine) && w.row()==stock && !d.worn() && w.named()==cp::kBody.chara);
    w.refuse=0;w.poke<int32_t>(World::rowAt()+cp::Parts::kRow[Slot::Head],1);
    CHECK(!d.wear(w,mine)); // not the row this was made for
    w.poke<int32_t>(World::own+cp::Parts::kOwn[Slot::Head],0);CHECK(!cp::Parts::own(w));
}
void paint(){
    World w;
    const uintptr_t c=0x7FF4F1000000;w.ac(c,5,cp::rva::AiControllerVt);
    const auto his=colours(3);
    CHECK(cp::Paint::own(w)==colours(9) && w.painted(c)==factory && his.known(w) && his.put(w,c) && w.painted(c)==his && his.put(w,c));
    // Never the own data, also when an AC should share it; no data at all; none that can be read.
    CHECK(!his.put(w,World::me) && !his.put(w,0) && !his.put(w,0x123400000000));
    w.poke<uint64_t>(c+cp::off::Chr_Pilot,World::own);CHECK(!his.put(w,c) && cp::Paint::own(w)==colours(9));
    w.poke<uint64_t>(c+cp::off::Chr_Pilot,0);CHECK(!his.put(w,c));w.poke<uint64_t>(c+cp::off::Chr_Pilot,World::pilotOf(c));
    // What stands there is not colours: not touched.
    auto other=factory;other.raw[5]=0x7F;w.paint(c,other);CHECK(!his.put(w,c) && w.painted(c)==other);w.paint(c,factory);
    // Rows that this game does not have, in the first and in the last block.
    for(const size_t at:{size_t(0x20),size_t(0x2B),size_t(5),size_t(0x2C),his.kSize-his.kBlock+0x20,his.kSize-his.kBlock+4}){auto bad=his;bad.raw[at]=0xFE;CHECK(!bad.known(w));}
    w.poke<uint64_t>(w.base()+cp::rva::GameDataMan,0);CHECK(!cp::Paint::own(w) && !his.put(w,c) && w.painted(c)==factory);
}
void puppet(){
    World w;
    const uintptr_t c=0x7FF4F1000000;
    w.ac(c,5,cp::rva::AiControllerVt);
    auto& b=*w.bodies.at(c);
    cp::Puppet p;
    CHECK(!p.attach(w,World::me,reset) && !p.attach(w,c,nullptr) && !p.attached()); // the own AC has another controller
    CHECK(p.attach(w,c,reset) && p.attached() && World::real(b.controller.data())!=w.base()+cp::rva::AiControllerVt);
    const auto* table=reinterpret_cast<const uint64_t*>(World::real(b.controller.data()));
    for(uint32_t i=0;i<cp::off::Vt_Size/8;++i) CHECK((table[i]==0x9001+i)==(i!=cp::off::Vt_Update/8));
    CHECK(table[-1]==0x9000 && !p.attach(w,c,reset));
    resets=0;
    w.think(c);CHECK(resets==1 && p.updates()==1 && cp::intent(w,c)->move[2]==0);
    cp::Intent i;i.move={0,0,-1,0};i.turn={1,0,0,0};i.request={4,0,0,0,1};
    p.ask(i);
    CHECK(cp::intent(w,c)->request[0]==0); // only in the game's update
    w.think(c);
    const auto got=cp::intent(w,c);CHECK(got && got->move==i.move && got->turn==i.turn && got->request==i.request);
    i.move[0]=std::nanf("");p.ask(i);w.think(c);CHECK(cp::intent(w,c)->move[0]==0); // from the network: not taken
    b.request[0x10]=0;p.repeat(World::me);w.bodies.at(World::me)->request[0x31]=0x10;w.think(c);CHECK(cp::intent(w,c)->request[4]==0x1000);
    w.bodies.at(World::me)->request[0x31]=0;w.think(c);CHECK(cp::intent(w,c)->request[4]==0);p.repeat(0);
    p.release(w);CHECK(World::real(b.controller.data())==w.base()+cp::rva::AiControllerVt && !p.attached());
    // Left to its map: the game still updates it for a while. What it asked for last is over.
    i.move={0,0,-1,0};i.turn={1,0,0,0};i.request={4,0,0,0,1};
    CHECK(p.attach(w,c,reset));p.ask(i);w.think(c);CHECK(cp::intent(w,c)->request==i.request);
    p.forget();CHECK(!p.attached());resets=0;w.think(c);
    CHECK(resets==1 && cp::intent(w,c)->move==cp::Intent{}.move && cp::intent(w,c)->turn==cp::Intent{}.turn && cp::intent(w,c)->request==cp::Intent{}.request);
    // The same puppet drives the next one meanwhile; and the first again, which is then no longer left.
    const uintptr_t d=0x7FF4F2000000;w.ac(d,5,cp::rva::AiControllerVt);
    CHECK(p.attach(w,d,reset));p.ask(i);w.think(d);w.bodies.at(c)->request[0x10]=9;w.think(c);
    CHECK(cp::intent(w,d)->request==i.request && cp::intent(w,c)->request==cp::Intent{}.request);
    p.release(w);cp::Puppet q;World::real(b.controller.data())=w.base()+cp::rva::AiControllerVt;
    CHECK(q.attach(w,c,reset));q.ask(i);w.think(c);CHECK(cp::intent(w,c)->request==i.request);
    // What has to call the game comes after the update, with none of the locks held. A feed that fails is nothing worse.
    bool called=false;q.follow([&]{q.afterwards([&]{q.ask({});called=true;});return i;});
    w.think(c);CHECK(called && cp::intent(w,c)->request==i.request);
    q.follow([]()->cp::Intent{throw std::bad_alloc{};});w.think(c);q.release(w);
}
// What the game's own controllers leave behind: the move three times, what is pressed, and the mark of an update.
void presses(){
    World w;
    const uintptr_t c=0x7FF4F1000000;
    w.ac(c,5,cp::rva::AiControllerVt);
    w.block(c+0x90000,0x100);w.poke<uint64_t>(c+0x50000+cp::off::Ctrl_Steps,c+0x90000);
    auto& b=*w.bodies.at(c);
    auto* q=reinterpret_cast<uint64_t*>(b.request.data());                     // now 2, before 7, pressed 12, let go 17
    auto* kept=reinterpret_cast<uint64_t*>(b.request.data()+cp::off::Req_Kept);
    static cp::Puppet p;
    cp::Intent i;i.move={0,0,-1,0};i.request={0x21,0,0x40,0,0};i.press={0,0,0x40,0,0};
    // Without the game's function: as before, and nothing is kept.
    CHECK(!cp::Puppet::gameEnds(w) && p.attach(w,c,reset));p.ask(i);w.think(c);
    CHECK(q[2]==0x21 && !q[12] && !q[14] && !kept[2] && w.peek<uint8_t>(c+0x90000+cp::off::Steps_Updated)==1);
    for(const auto to:cp::off::Ctl_MoveToo) CHECK(w.peek<decltype(i.move)>(reinterpret_cast<uintptr_t>(b.controller.data())+to)==i.move);
    p.release(w);
    cp::Puppet::ends().store(requestEnds);
    CHECK(p.attach(w,c,reset));
    const auto turn=[&](cp::Intent want){                                       // one update: the reset of the game hands on, and empties what is kept
        std::copy_n(q+2,5,q+7);std::fill_n(q+2,5,0);std::fill_n(kept,5,0);
        p.ask(want);w.think(c);
        const auto got=cp::intent(w,c);CHECK(got && got->request==want.request);
        return *got;
    };
    (void)turn({});ended=0;
    auto got=turn(i);CHECK(ended==1 && endedSeconds==1/60.f && q[12]==0x21 && q[14]==0x40 && got.press==(std::array<uint64_t,5>{0x21,0,0x40,0,0}));
    // Held: what the pilot's own game counts as pressed again is, the other is only down.
    got=turn(i);CHECK(q[2]==0x21 && !q[12] && q[14]==0x40 && got.press==i.press);
    auto down=i;down.press={};got=turn(down);CHECK(!q[14] && got.press==down.press && got.request==i.request);
    // Pressed too early, and let go since: kept, and not down.
    cp::Intent early;early.press={0,0,0,8,0};got=turn(early);
    CHECK(!q[15] && kept[3]==8 && got.press==early.press && q[17]==0x21 && q[19]==0x40);
    got=turn({});CHECK(!kept[3] && got.press==cp::Intent{}.press && !q[17]);
    // The part is no longer there while the game still updates the AC: nothing of the game is called with it.
    World::real(b.request.data())=0;ended=0;w.think(c);CHECK(!ended);World::real(b.request.data())=w.base()+cp::rva::RequestVt;
    // Left to its map: it presses and lets go of nothing, and the game's function is not called for it any more.
    (void)turn(i);p.forget();std::copy_n(q+2,5,q+7);std::fill_n(q+2,5,0);std::fill_n(kept,5,0);ended=0;w.think(c);
    CHECK(!ended && !q[2] && !kept[2] && std::all_of(q+12,q+22,[](uint64_t v){return !v;}));
    q[2]=9;World::real(b.request.data())=0;w.think(c);CHECK(q[2]==9);           // and that part is gone, too
    cp::Puppet::ends().store(nullptr);
}
void mirror(){
    World w;
    w.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{100,5,50});
    static cp::Mirror m{reset};
    using State=cp::Mirror::State;
    uint64_t now=1000;
    uintptr_t c=0;
    bool worn=false;
    auto run=[&](uint64_t ms,bool playing,uint64_t map){
        State s{};
        for(const auto end=now+ms;now<end;now+=16){
            s=m.step(w,now,playing,map);
            worn|=w.worn()==mine;
            w.update();
            if(w.count==1 && !c){c=Game::first;w.ac(c,5,cp::rva::AiControllerVt);}
        }
        return s;
    };
    CHECK(run(5000,false,1)==State::Waiting && run(2900,true,1)==State::Waiting && !w.count && !worn);
    CHECK(run(1200,true,1)==State::Settling && worn && w.row()==mine && w.count==1 && w.peek<int32_t>(c+cf::off::Chr_Side)==0 && w.peek<cf::Team>(c+cf::off::Chr_Team)==cf::Team::Host);
    CHECK(w.peek<mem::Vec3>(c+0x30000+mem::off::Phys_Position).x==94);
    CHECK(run(2000,true,1)==State::Mirroring && w.row()==stock && w.named()==cp::kBody.chara && w.count==1);
    // What the own pilot asks for is what the other AC asks for.
    auto& own=*w.bodies.at(World::me);
    reinterpret_cast<float*>(own.controller.data()+0x10)[2]=-1.f;own.request[0x10]=0x20;
    CHECK(run(16,true,1)==State::Mirroring);w.think(c);
    CHECK(cp::intent(w,c)->move[2]==-1.f && cp::intent(w,c)->request[0]==0x20 && m.updates()==1);
    CHECK(run(16,false,1)==State::Mirroring);w.think(c);
    CHECK(cp::intent(w,c)->move[2]==0 && cp::intent(w,c)->request[0]==0); // a scene or the pause menu
    CHECK(run(500,true,2)==State::Waiting && w.row()==stock);

    World stuck;stuck.stuck=true;
    static cp::Mirror n{reset};
    State s{};
    for(uint64_t t=1000;t<30000;t+=16){s=n.step(stuck,t,true,1);stuck.update();}
    CHECK(s==State::Stopped && stuck.row()==stock && !stuck.count);
}
}
int main(){
    parts();paint();puppet();presses();mirror();
    std::puts("native partner: parts, requests, mirror ok");
}
