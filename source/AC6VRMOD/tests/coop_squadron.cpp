// The other pilots' ACs on the fake game: made with their parts, driven by their packets, gone with the map.
#include "coop_squadron.hpp"
#include "coop_partner_game.hpp"
#include <set>
#include <thread>

namespace {
constexpr uint64_t kNews=0x20;
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
int bursts=0;
// The game's function: never called with a lock held that the update of an AC takes. Another thread gets it at once.
bool burst(const mem::Memory&,downed::Burst){
    ++bursts;
    static cp::Puppet other;
    std::atomic<bool> through{};
    std::thread look([&]{other.ask({});through=true;});
    for(int i=0;i<2000 && !through;++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    if(!through){std::fprintf(stderr,"a burst with a lock held\n");std::_Exit(1);}
    look.join();return true;
}
cp::Parts variant(int n){auto p=mine;p.id[Slot::Head]+=n*100;return p;}

// Another PC: only what it sends.
struct Friend {
    uint64_t id;cp::Parts parts;cp::Place place;cp::Recorder out;
    uint64_t next{},pressed{};
    std::vector<std::pair<uint64_t,std::vector<uint8_t>>> mail;
    void run(cp::Squadron& s,bool sends=true){
        cp::Intent i;i.move={0,0,-1,0};i.request[0]=0x100;
        if(++next%23==0 && sends){i.request[4]=kNews;++pressed;}
        if(sends){
            out.add(uint32_t(ticks),i);
            if(auto p=out.packet(place)) mail.push_back({ticks+30,std::move(*p)});
        }
        std::erase_if(mail,[&](auto& m){if(m.first>ticks) return false;CHECK(s.hear(id,m.second));return true;});
    }
};
struct Sortie {
    World w;
    cp::Squadron s{w,reset,clockNow,burst};
    std::vector<Friend> friends;
    std::map<uintptr_t,uint64_t> design;     // when the game gives a new AC its own colours, and does not ask
    std::map<uintptr_t,cp::Parts> made;      // the row at the moment each AC was created
    std::map<uintptr_t,std::pair<uint64_t,uint64_t>> seen; // presses that an AC was told, its last request
    cp::Playback receiver;uint64_t farPressed{},farLast{},ownPressed{};
    unsigned known{};uint64_t map=1;int32_t mission=9100;bool playing=true,talk=true,away=false;
    std::set<uintptr_t> stopped;uint64_t never{};
    Sortie(){
        w.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{100,5,50});
        w.poke(World::me+0x30000+mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
        w.block(World::me+0x20000,0x400);w.poke<uint64_t>(World::me+0x10000+mem::off::Mod_Data,World::me+0x20000);
        w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,9000);w.poke<int32_t>(World::me+0x20000+revive::off::Data_MaxHp,11510);
    }
    void run(uint64_t ms){
        for(const auto end=ticks+ms;ticks<end;ticks+=11){
            for(auto& f:friends) f.run(s,talk);
            s.step(playing,map,mission);
            w.update();
            for(;known<w.count;++known){const auto c=Game::first+known*0x100000ull;w.ac(c,5,cp::rva::AiControllerVt);made[c]=w.worn();design[c]=ticks+700;}
            std::erase_if(design,[&](const auto& d){if(d.second>ticks) return false;w.paint(d.first,factory);return true;});
            // The game: the own AC first, then the others that are driven.
            auto& own=*w.bodies.at(World::me);
            const bool press=ticks/11%17==0 && playing;ownPressed+=press;World::real(own.request.data()+cp::off::Req_Now+8)=press?kNews:0;
            for(auto& f:friends) if(const auto c=s.character(f.id)){
                if(stopped.contains(c) || f.id==never || std::find(w.removed.begin(),w.removed.end(),c)!=w.removed.end()) continue; // the game leaves it out, for good
                // Far away it is updated in every 30th frame, but for those that it has been given in full.
                if(const auto full=w.peek<int32_t>(c+cp::off::Chr_EveryUpdate);full>0) w.poke<int32_t>(c+cp::off::Chr_EveryUpdate,full-1); else if(away && ticks/11%30) continue;
                w.think(c);
                const auto now=cp::intent(w,c)->request[4];auto& [n,last]=seen[c];n+=now && !last;CHECK(!(now && last));last=now;
            }
            if(auto p=s.packet()) CHECK(receiver.receive(*p,ticks));
            const auto r=receiver.step(ticks).intent.request[1];farPressed+=r && !farLast;CHECK(!(r && farLast));farLast=r;
        }
    }
};
mem::Vec3 at(const World& w,uintptr_t c){return w.peek<mem::Vec3>(c+0x30000+mem::off::Phys_Position);}
int32_t ap(const World& w,uintptr_t c){return w.peek<int32_t>(c+0x20000+revive::off::Data_Hp);}

void whole(){
    static Sortie g;
    auto& s=g.s;
    const cp::Squadron::Pilot a{11,variant(1)},b{22,variant(2)},c{33,variant(3)};
    using Pilots=std::vector<cp::Squadron::Pilot>;
    CHECK(!s.begin(Pilots{}) && !s.begin(Pilots{a,b,c,{44,mine}}) && !s.begin(Pilots{a,a}) && !s.begin(Pilots{{0,mine}}) && !s.begin(Pilots{{5,{}}}));
    g.run(4000);CHECK(!g.w.count && !g.farPressed); // no squad: nothing is made, nothing is sent
    CHECK(s.begin(Pilots{a,b,c}));
    g.friends={{11,a.parts,{{200,6,-30},0,400,470,9100},{},{},{},{}},{22,b.parts,{{-50,7,10},0,470,470,9100},{},{},{},{}},{33,c.parts,{{0,8,90},0,470,470,9100},{},{},{},{}}};
    CHECK(!s.hear(44,std::vector<uint8_t>{1,2,3}) && !s.hear(11,std::vector<uint8_t>{1,2,3}));
    g.run(2800);CHECK(!g.w.count);
    g.run(9000);CHECK(g.w.count==3 && g.w.row()==stock);
    for(const auto& f:g.friends){
        const auto x=s.character(f.id);CHECK(x && g.made.at(x)==f.parts && g.w.peek<int32_t>(x+cf::off::Chr_Side)==0);
        CHECK(at(g.w,x).x==f.place.at[0] && at(g.w,x).z==f.place.at[2] && *s.drift(f.id)<.03f); // set down from one metre above, then led there
    }
    CHECK(ap(g.w,s.character(11))==400 && ap(g.w,s.character(22))==470);
    // Colours: none are known yet, then two come. A friend paints it over; numbers of another game; the game paints it over.
    using Coat=cp::Squadron::Coat;const auto wears=[&](uint64_t id){return g.w.painted(s.character(id));};
    CHECK(wears(11)==factory && s.painted(11)==Coat::None && s.painted(44)==Coat::None);
    s.paint(11,colours(1));s.paint(33,colours(3));s.paint(44,colours(4));CHECK(s.painted(11)==Coat::New);g.run(600);
    CHECK(wears(11)==colours(1) && wears(22)==factory && wears(33)==colours(3) && s.painted(11)==Coat::Worn && s.painted(22)==Coat::None);
    s.paint(33,colours(5));g.run(600);CHECK(wears(33)==colours(5) && wears(11)==colours(1));
    auto odd=colours(6);odd.raw[0x21]=9;s.paint(33,odd);g.run(1200);CHECK(wears(33)==colours(5) && s.painted(33)==Coat::Refused);
    s.paint(33,colours(3));g.w.paint(s.character(11),factory);g.run(600);CHECK(wears(33)==colours(3) && wears(11)==colours(1) && s.painted(33)==Coat::Worn);
    CHECK(cp::Paint::own(g.w)==colours(9));
    // Every press of every pilot reaches that pilot's AC here once, and every press of ours is sent once, also with three puppets.
    g.seen.clear();std::array<uint64_t,3> from{g.friends[0].pressed,g.friends[1].pressed,g.friends[2].pressed};
    const auto ours=g.ownPressed,sent=g.farPressed;
    g.away=true;g.run(20000);
    for(const auto& f:g.friends) CHECK(g.w.peek<int32_t>(s.character(f.id)+cp::off::Chr_EveryUpdate)==2);   // 3 with each update of ours, one used up
    g.w.poke<int32_t>(s.character(11)+cp::off::Chr_EveryUpdate,40);g.run(110);CHECK(g.w.peek<int32_t>(s.character(11)+cp::off::Chr_EveryUpdate)==30);g.away=false;   // the game's own wish is longer
    for(size_t i=0;i<3;++i) CHECK(std::llabs(int64_t(g.seen.at(s.character(g.friends[i].id)).first)-int64_t(g.friends[i].pressed-from[i]))<=1);
    CHECK(std::llabs(int64_t(g.farPressed-sent)-int64_t(g.ownPressed-ours))<=1 && g.ownPressed-ours>100);
    // It does not walk here, so only the correction moves it: gently, and at once after a jump. Off: not at all.
    const auto led=s.character(11);auto before=at(g.w,led);
    g.friends[0].place.at[0]+=2;g.run(150);CHECK(at(g.w,led).x>before.x+.1f && at(g.w,led).x<before.x+1.2f);
    g.run(2500);CHECK(std::abs(at(g.w,led).x-before.x-2)<.03f);
    const int jumps=g.w.taken;                                  // little by little: nothing for the physics to look at anew
    g.friends[0].place.at[0]+=1;g.run(1500);CHECK(g.w.taken==jumps && std::abs(at(g.w,led).x-before.x-3)<.03f);
    g.friends[0].place.at[2]-=80;g.run(200);CHECK(std::abs(at(g.w,led).z-before.z+80)<.03f && g.w.taken==jumps+1 && cp2::taken(g.w,led));
    // However far: a film may take a friend to the other end of the map. All at once, and back.
    for(const float far_:{9000.f,-15000.f}){before=at(g.w,led);g.friends[0].place.at[0]+=far_;g.run(200);CHECK(std::abs(at(g.w,led).x-before.x-far_)<.03f);}
    g.friends[0].place.at[0]+=6000;g.run(200);CHECK(!s.report(11)->unplaced);
    // A place without the marks is gone at the next step, in the copy (fit-foes-1) and in the present one (fit-foes-2).
    before=at(g.w,led);for(const auto o:{mem::off::Phys_Position,cp2::off::Now}) g.w.poke(led+0x30000+o,mem::Vec3{1,2,3});g.w.update();CHECK(at(g.w,led).x==before.x);
    CHECK(cp2::shift(g.w,led,{.05f,0,0},false) && !cp2::taken(g.w,led) && !g.w.peek<uint8_t>(led+0x30000+cp2::off::Jumped));g.w.update();CHECK(std::abs(at(g.w,led).x-before.x-.05f)<.001f && cp2::taken(g.w,led));
    // The heading is its owner's: also from a stand, the short way round, and not when the game asks for a turn itself.
    CHECK(std::abs(*s.turned(11))<.03f);
    g.friends[0].place.yaw=3;g.run(900);CHECK(std::abs(*cp2::heading(g.w,led)-3)<.03f && std::abs(*s.turned(11))<.03f);
    g.friends[0].place.yaw=-3;g.run(300);CHECK(std::abs(std::remainder(*cp2::heading(g.w,led)+3,6.2831853f))<.03f);
    const auto turn=led+0x78000;g.w.poke<uint8_t>(turn+mem::off::Turn_RequestOn,1);g.w.poke(turn+mem::off::Turn_Request+4,1.f);
    CHECK(!cp2::face(g.w,led,2) && g.w.peek<float>(turn+mem::off::Turn_Request+4)==1);g.run(900);CHECK(std::abs(*s.turned(11))<.03f);
    CHECK(!cp2::shift(g.w,led,{NAN,0,0},false) && !cp2::shift(g.w,led,{1.1e6f,0,0},true) && !cp2::shift(g.w,led,{0,-1.1e6f,0},true) && !cp2::shift(g.w,0,{1,0,0},false) && !cp2::face(g.w,led,NAN));
    s.steers(false);before=at(g.w,led);g.friends[0].place.at[1]+=3;g.run(1500);CHECK(at(g.w,led).y==before.y && std::abs(*s.drift(11)-3)<.05f);s.steers(true);
    // Shot down at its owner's: AP 1 and the bit here, smoke; up again with half.
    g.friends[1].place.ap=1;g.run(400);CHECK(ap(g.w,s.character(22))==1 && bursts>0 && (g.w.peek<uint8_t>(s.character(22)+0x20000+revive::off::Data_Flags)&1));
    // The wreck does nothing its pilot asks for, the others go on.
    CHECK(cp::intent(g.w,s.character(22))->request[0]==0 && cp::intent(g.w,s.character(22))->move[2]==0 && cp::intent(g.w,s.character(11))->request[0]==0x100);
    // Nothing is heard of anybody: the wreck stays one and smokes on, and is not repaired by the silence.
    {const int smoke=bursts;g.talk=false;g.run(2500);CHECK(bursts>smoke && ap(g.w,s.character(22))==1 && cp::intent(g.w,s.character(22))->request[0]==0);g.talk=true;g.run(400);}
    CHECK(ap(g.w,s.character(22))==1 && cp::intent(g.w,s.character(22))->request[0]==0 && cp::intent(g.w,s.character(11))->request[0]==0x100);
    // Restarted at its owner's: half of the AP at once, but it lies as long as it does there, whatever is pressed.
    g.friends[1].place.ap=235;g.run(400);CHECK(ap(g.w,s.character(22))==235 && cp::intent(g.w,s.character(22))->request[0]==0);
    g.run(1800);CHECK(cp::intent(g.w,s.character(22))->request[0]==0 && cp::intent(g.w,s.character(11))->request[0]==0x100);
    g.run(1000);CHECK(ap(g.w,s.character(22))==235 && cp::intent(g.w,s.character(22))->request[0]==0x100);
    {const auto counts=[&](uint64_t id){return g.w.peek<uint8_t>(s.character(id)+cp::off::Chr_PointCounts);};
     CHECK(!counts(11) && !counts(22));g.friends[0].place.counts=1;g.friends[1].place.counts=1;g.run(400);CHECK(counts(11)==1 && counts(22)==1 && !counts(33));
     g.friends[1].place.ap=1;g.run(400);CHECK(counts(11)==1 && !counts(22));g.friends[1].place.ap=235;g.run(3200);CHECK(counts(22)==1);
     g.friends[0].place.counts=0;g.friends[1].place.counts=255;g.run(400);CHECK(!counts(11) && !counts(22));}
    CHECK(cp::intent(g.w,s.character(22))->request[0]==0x100);
    // Thrown by a full strain gauge at its owner's: it asks for nothing until that is over.
    g.friends[0].place.strain.full=1;g.run(400);CHECK(cp::intent(g.w,s.character(11))->request[0]==0 && cp::intent(g.w,s.character(33))->request[0]==0x100);
    g.friends[0].place.strain.full=0;g.run(400);CHECK(cp::intent(g.w,s.character(11))->request[0]==0x100);
    // Something that begins the reaction is there, but these ACs are of the own team: nothing is asked for.
    {static int begins=0;s.staggers([](const mem::Memory&,uintptr_t,uint64_t,float,float){++begins;return true;});
     g.friends[0].place.strain.full=1;g.run(400);g.friends[0].place.strain.full=0;g.run(400);CHECK(!begins && !s.staggered());s.staggers(nullptr);}
    // A film or the pause menu: all stand, nothing is sent.
    g.playing=false;g.run(300);const auto quiet=g.farPressed;g.run(1000);
    for(const auto& f:g.friends) CHECK(cp::intent(g.w,s.character(f.id))->request[0]==0 && cp::intent(g.w,s.character(f.id))->move[2]==0);
    CHECK(g.farPressed==quiet);g.playing=true;g.run(500);
    CHECK(cp::intent(g.w,s.character(11))->request[0]==0x100 && g.w.count==3);
    // A film of a minute on every PC: no moments come, only the news of the mission. All of them stay with us, and go 20 s
    // after the last word of any kind. An old word brings nobody back.
    g.playing=g.talk=false;
    for(int i=0;i<120;++i){for(const auto& f:g.friends) s.news(f.id,100,false);g.run(500);CHECK(s.company()==3 && s.friends().up==3 && s.here(22) && s.report(22)->stage!=cp::Squadron::Stage::silent);}
    g.run(18000);CHECK(s.company()==3);g.run(2500);CHECK(!s.company() && !s.friends().up && !s.here(22));
    s.news(22,25000,false);s.news(44,0,false);CHECK(!s.company());s.news(22,0,false);CHECK(s.company()==1 && s.here(22) && !s.here(11));
    g.playing=g.talk=true;g.run(1500);CHECK(s.company()==3 && cp::intent(g.w,s.character(11))->request[0]==0x100 && g.w.count==3);
    // Who can help. While its moments come they alone say it, and who is home does not count, though it is with us for a while.
    const auto tell=[&](std::optional<uint64_t> aloft,bool home){for(const auto& f:g.friends) s.news(f.id,aloft,home);return s.friends().up;};
    CHECK(tell(100,false)==3 && tell({},false)==3 && tell({},true)==0 && s.company()==3 && tell(100,false)==3);
    std::vector<int32_t> stood;for(auto& f:g.friends){stood.push_back(f.place.ap);f.place.ap=1;}
    g.run(1500);CHECK(tell(100,false)==0 && s.company()==3);
    // A film begins while all of them lie there: one of them may be up again, and nobody knows before it is over. Not without
    // their news, and not when these say that it is over.
    g.talk=false;g.run(700);CHECK(tell(100,false)==0);g.run(700);CHECK(tell(100,false)==3 && tell(5100,false)==0 && tell(4900,false)==3 && tell({},false)==0 && tell({},true)==0);
    g.talk=true;g.run(300);CHECK(tell(100,false)==0);
    for(size_t i=0;i<stood.size();++i) g.friends[i].place.ap=stood[i];
    g.run(4000);CHECK(tell(100,false)==3 && s.company()==3);
    // One pilot is gone. The others go on.
    s.lost(22);s.news(22,0,false);CHECK(!s.here(22));CHECK(!s.hear(22,std::vector<uint8_t>{1}));g.friends.erase(g.friends.begin()+1);g.run(300);
    const auto left=s.character(22);g.w.think(left);CHECK(cp::intent(g.w,left)->request[0]==0 && cp::intent(g.w,s.character(33))->request[0]==0x100);
    // Its AC goes off the map a few seconds later, with nothing of ours in it, and the others keep theirs.
    unsigned clean=0;
    g.w.removing=[&](uintptr_t c){clean+=World::real(g.w.bodies.at(c)->controller.data())==g.w.base()+cp::rva::AiControllerVt;};
    g.run(4000);CHECK(s.character(22)==left && g.w.removed.empty());
    g.run(2000);CHECK(!s.character(22) && g.w.removed==std::vector<uintptr_t>{left} && clean==1 && s.character(11) && s.character(33) && g.w.count==3);
    CHECK(cp::intent(g.w,s.character(33))->request[0]==0x100 && !s.failed(11) && g.w.row()==stock);
    g.run(3000);CHECK(g.w.removed.size()==1);g.w.removing={};
    // A checkpoint: another map, the two who are there are made again.
    g.map=2;g.run(50);CHECK(!s.character(11) && !s.character(33) && s.painted(11)==Coat::New);
    g.run(9000);CHECK(wears(11)==colours(1) && wears(33)==colours(3) && s.painted(11)==Coat::Worn);
    CHECK(g.w.count==5 && s.character(11) && s.character(33) && !s.character(22) && g.w.row()==stock);
    // Nobody is heard: they stand.
    g.talk=false;g.run(1000);CHECK(cp::intent(g.w,s.character(11))->request[0]==0);
    s.end();g.friends.clear();g.run(9000);CHECK(g.w.count==5 && !s.character(11) && s.painted(11)==Coat::None);
    // Again, with a pilot who is not heard at first, then is in the garage, then comes into the mission.
    g.talk=true;CHECK(s.begin(Pilots{c}));g.map=3;g.run(7000);CHECK(g.w.count==5);
    // It is in a film since before this PC came: its news say that it flies here, and not one moment of it has come. With us, and up, but nowhere yet.
    const auto unmet=[&]{
        CHECK(!s.company() && !s.friends().up);
        s.news(33,100,false);CHECK(s.company()==1 && s.friends().up==1 && !s.friends().nearest && !s.here(33) && !s.signs()[0].id);
        s.news(33,5100,false);CHECK(!s.company() && !s.friends().up);s.news(33,{},true);CHECK(!s.company() && !s.friends().up);s.news(33,{},false);
    };
    unmet();
    g.friends={{33,c.parts,{{0,8,90},0,470,470,9001},{},{},{},{}}};g.run(9000);CHECK(g.w.count==5 && !s.character(33));unmet();
    g.friends[0].place.mission=9100;g.run(4000);CHECK(g.w.count==6 && s.character(33) && at(g.w,s.character(33)).z==90);
    CHECK(cp::intent(g.w,s.character(33))->request[0]==0x100 && wears(33)==factory);
    g.friends[0].place.mission=9001;g.run(400);CHECK(cp::intent(g.w,s.character(33))->request[0]==0); // and leaves
    s.end();g.friends.clear();g.run(100);
}
// The game works on one enemy for eight seconds, longer than 300 updates: the friend's AC comes after it.
void crowded(){
    static Sortie g;
    cf::Creator foes;g.w.slow=true;
    CHECK(foes.request(g.w,cf::Kind{3020,30201010,30200200},{},ticks) && g.s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)}}));
    g.friends={{11,variant(1),{{200,6,-30},0,400,470,9100},{},{},{},{}}};
    g.run(11000);CHECK(!g.w.count && !g.s.failed(11) && g.w.row()==stock);
    g.w.slow=false;g.run(200);CHECK(g.w.count==1);
    const auto foe=foes.poll(g.w,ticks);g.run(4000);
    CHECK(foe && g.w.count==2 && g.s.character(11) && g.s.character(11)!=foe && !g.s.failed(11));
    g.s.end();
}
// All begin the mission at one spot. Nobody is made inside the own AC; the one who stands elsewhere does not wait for the others.
void together(){
    static Sortie g;using Stage=cp::Squadron::Stage;auto& s=g.s;
    CHECK(s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)},{22,variant(2)},{33,variant(3)}}));
    g.friends={{11,variant(1),{{100,5,50},0,400,470,9100},{},{},{},{}},{22,variant(2),{{100,5,50},0,470,470,9100},{},{},{},{}},{33,variant(3),{{0,8,90},0,470,470,9100},{},{},{},{}}};
    g.run(12000);CHECK(g.w.count==1 && s.character(33) && !s.character(11) && !s.character(22) && !s.failed(11) && !s.failed(22) && g.w.row()==stock);
    CHECK(s.report(11)->stage==Stage::close && s.report(22)->stage==Stage::close && s.report(33)->stage==Stage::here && !std::strcmp(cp::Squadron::name(Stage::close),"close"));
    // They fly with us all the same: the world does not stop for a menu, and they can help.
    CHECK(s.company()==3 && s.friends().up==3);
    // One goes: not yet at 8 m, whichever way, and then it is there.
    g.friends[0].place.at={100,13,50};g.run(3000);CHECK(!s.character(11));
    g.friends[0].place.at={100,5,40};g.run(5000);CHECK(s.character(11) && g.w.count==2 && std::abs(at(g.w,s.character(11)).z-40)<.03f && s.report(11)->stage==Stage::here && !s.character(22));
    // Now we go: the other one stays behind and is there. Who comes near afterwards stays.
    g.w.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{100,5,80});g.run(5000);CHECK(s.character(22) && g.w.count==3 && std::abs(at(g.w,s.character(22)).z-50)<.03f);
    g.friends[1].place.at={100,5,78};g.run(3000);CHECK(s.character(22) && s.report(22)->stage==Stage::here && g.w.removed.empty());
    // A checkpoint: all at one spot again.
    for(auto& f:g.friends) f.place.at={100,5,80};
    g.map=2;g.run(9000);CHECK(g.w.count==3 && !s.character(11) && !s.character(22) && !s.character(33) && s.report(33)->stage==Stage::close);
    // Who is shot down there is to be seen: somebody has to help.
    g.friends[2].place.ap=1;g.run(5000);CHECK(g.w.count==4 && s.character(33) && ap(g.w,s.character(33))==1 && s.report(33)->stage==Stage::here && !s.character(11) && !s.character(22));
    // And who lies there himself sees who is beside him.
    g.w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,1);g.run(9000);CHECK(g.w.count==6 && s.character(11) && s.character(22) && ap(g.w,s.character(11))==400);
    s.end();g.friends.clear();g.run(100);
}
// The game needs 25 seconds for a friend's AC. It comes with its own parts, on the own side, and the next one after it. Who has left meanwhile: his goes again.
void late(){
    for(const bool leaves:{false,true}){
        const auto it_=std::make_unique<Sortie>();auto& g=*it_;g.w.slow=true;
        CHECK(g.s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)},{22,variant(2)}}));
        g.friends={{11,variant(1),{{200,6,-30},0,400,470,9100},{},{},{},{}},{22,variant(2),{{-50,7,10},0,470,470,9100},{},{},{},{}}};
        g.run(4000);if(leaves) g.s.lost(11);
        if(leaves) g.friends.erase(g.friends.begin());
        g.run(21000);CHECK(!g.w.count && !g.s.failed(22) && (leaves || !g.s.failed(11)) && g.w.row()==variant(1));
        g.w.slow=false;g.run(200);CHECK(g.w.count==1);
        const auto it=Game::first;CHECK(g.w.peek<int32_t>(it+cf::off::Chr_Side)==0 && g.w.peek<cf::Team>(it+cf::off::Chr_Team)==cf::Team::Host && g.made.at(it)==variant(1));
        g.run(16000);
        const auto other=g.s.character(22);
        CHECK(other && other!=it && g.made.at(other)==variant(2) && g.w.count==2 && !g.s.failed(22) && g.w.row()==stock && g.w.peek<int32_t>(Game::creator+cf::off::Cr_Chara)==77);
        CHECK(leaves?g.w.removed==std::vector<uintptr_t>{it} && !g.s.character(11):g.s.character(11)==it && g.w.removed.empty() && cp::intent(g.w,it)->request[0]==0x100);
        g.s.end();
    }
}
void refused(){
    static Sortie g;g.w.stuck=true;
    CHECK(g.s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)},{22,variant(2)}}));
    g.friends={{11,variant(1),{{200,6,-30},0,400,470,9100},{},{},{},{}}};
    g.run(4000);const auto before=g.farPressed;
    g.run(26000);CHECK(!g.w.count && g.s.failed(11) && g.w.row()==stock);
    CHECK(g.farPressed-before>100); // the others still see what we do
    g.w.stuck=false;g.run(2000);CHECK(!g.w.count || !g.s.character(11)); // what comes too late is not used
    CHECK(g.w.peek<int32_t>(Game::creator+cf::off::Cr_Chara)==77);
    g.s.end();
}
void echo(){
    static World w;
    w.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{100,5,50});w.poke(World::me+0x30000+mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
    w.block(World::me+0x20000,0x400);w.poke<uint64_t>(World::me+0x10000+mem::off::Mod_Data,World::me+0x20000);
    w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,300);w.poke<int32_t>(World::me+0x20000+revive::off::Data_MaxHp,11510);
    static cp::Echo e{w,reset,clockNow,burst};
    unsigned pressed=0,told=0;uint64_t last=0;bool known=false;
    // The title screen: the save is not read yet, and what is there are the parts of a new one. They are not worn.
    const auto holds=[&](const cp::Parts& p){for(size_t i=0;i<cp::Parts::Count;++i) w.poke(World::own+cp::Parts::kOwn[i],p.id[i]);};
    holds(variant(3));CHECK(!(variant(3)==mine));
    for(const auto end=ticks+2000;ticks<end;ticks+=11){e.step(false,0,0);w.update();}
    CHECK(!w.count);holds(mine);
    for(const auto end=ticks+20000;ticks<end;ticks+=11){
        e.step(true,1,9100);w.update();
        if(w.count && !known){known=true;w.ac(Game::first,5,cp::rva::AiControllerVt);CHECK(w.worn()==mine);}
        const bool press=ticks/11%19==0 && ticks<end-500;pressed+=press && e.partner();World::real(w.bodies.at(World::me)->request.data()+cp::off::Req_Now+8)=press?kNews:0;
        if(const auto c=e.partner()){w.think(c);const auto r=cp::intent(w,c)->request[1];told+=r && !last;last=r;}
    }
    CHECK(w.painted(e.partner())==colours(9) && e.acs().painted(e.kPilot)==cp::Squadron::Coat::Worn && cp::Paint::own(w)==colours(9));
    CHECK(w.count==1 && e.partner() && !e.failed() && w.row()==stock && w.named()==cp::kBody.chara && at(w,e.partner()).x==88 && at(w,e.partner()).z==42 && ap(w,e.partner())==300);
    std::fprintf(stderr,"line 0: pressed %u told %u sent %u heard %u drift %.2f\n",pressed,told,e.sent,e.heard,double(e.drift().value_or(-1)));
    CHECK(pressed>50 && std::abs(int(told)-int(pressed))<=1 && e.heard+4>=e.sent && *e.drift()<.03f);
    // The check of the live run: aside, back, a jump, back, a quarter turn; at the end of each (the look in which the next one is asked) it is there.
    e.nudges=true;const auto from=ticks;std::map<uint64_t,cp::Echo::Look> looks;
    for(const auto end=ticks+11000;ticks<end;ticks+=11){e.step(true,1,9100);w.update();w.think(e.partner());if(const auto l=e.look()) looks[l->ms/250]=*l;}
    for(const auto& [k,l]:looks) std::fprintf(stderr,"line 0: way t=%.2f aside=%.0f turn=%.2f off=%.2f turned=%.2f at %.2f\n",l.ms/1000.,double(l.asked.aside),double(l.asked.turn),double(l.off),double(l.turn),double(l.at.x));
    CHECK(looks.size()==42 && std::abs(looks.at(12).at.x-91)<.05f && std::abs(looks.at(18).at.x-88)<.05f && std::abs(looks.at(24).at.x-128)<.05f && std::abs(looks.at(30).at.x-88)<.05f);
    CHECK(std::abs(looks.at(37).turn)<.03f && std::abs(std::remainder(*cp2::heading(w,e.partner())-3.1415927f,6.2831853f))<.05f && looks.at(38).asked.turn==0 && ticks-from>=11000);
    // The own AC lies there: he comes near enough to help, 10 m, without a touch, 9 m; and goes back when it is up again.
    const auto stays=[&](int32_t hp){
        w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,hp);
        for(const auto end=ticks+3000;ticks<end;ticks+=11){e.step(true,1,9100);w.update();w.think(e.partner());}
        const auto f=e.acs().friends();CHECK(f.up==1 && f.nearest && f.nearest->pilot==e.kPilot);
        const auto is=at(w,e.partner());CHECK(std::abs(std::hypot(is.x-100,is.z-50)-f.nearest->distance)<.1f);
        return f.nearest->distance;
    };
    const float up=stays(300),down=stays(1),again=stays(300);
    std::fprintf(stderr,"line 0: beside %.2f, helps %.2f, beside again %.2f\n",double(up),double(down),double(again));
    CHECK(up>12 && down>9.f && down<10.f && std::abs(again-up)<.01f);
    // 60 m ahead: where the weapons point, until the switch is on. From then on it stays.
    e.nudges=false;e.ahead=60;
    const auto stands=[&](mem::Vec3 to,float x,float z){
        w.poke(World::me+cp::off::Chr_AimPoint,std::array<float,4>{to.x,to.y,to.z,1});
        for(const auto end=ticks+3000;ticks<end;ticks+=11){e.step(true,1,9100);w.update();w.think(e.partner());}
        const auto is=at(w,e.partner());
        std::fprintf(stderr,"line 0: ahead %.1f %.1f\n",double(is.x),double(is.z));
        return std::abs(is.x-x)<.5f && std::abs(is.z-z)<.5f;
    };
    CHECK(stands({100,5,-150},100,-10));e.holds=true;CHECK(stands({300,5,50},100,-10));e.holds=false;CHECK(stands({300,5,50},160,50));
}
// The squad as Flight sees it, and the PCs of its members.
struct Members {
    std::vector<uint64_t> in;std::map<uint64_t,cp::Parts> known;std::map<uint64_t,int> got;
    std::function<void(uint64_t,std::span<const uint8_t>)> moved;
    std::vector<uint64_t> others() const {return in;}
    std::optional<cp::Parts> parts(uint64_t id) const {return known.contains(id)?std::optional(known.at(id)):std::nullopt;}
    std::map<uint64_t,cp::Paint> coats;
    std::optional<cp::Paint> paint(uint64_t id) const {return coats.contains(id)?std::optional(coats.at(id)):std::nullopt;}
    bool toss(uint64_t id,std::span<const uint8_t> b){CHECK(cp::motion::decode(b));++got[id];return true;}
};
// Goes on, so that one run shows every stage that is not right.
unsigned missed=0;
#define STAGE(x) do{if(!(x)){std::fprintf(stderr,"flight line %d: %s\n",__LINE__,#x);++missed;}}while(0)
void flight(){
    static World w;w.poke(World::me+0x30000+mem::off::Phys_Position,mem::Vec3{100,5,50});w.poke(World::me+0x30000+mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
    w.block(World::me+0x20000,0x400);w.poke<uint64_t>(World::me+0x10000+mem::off::Mod_Data,World::me+0x20000);w.poke<int32_t>(World::me+0x20000+revive::off::Data_Hp,300);w.poke<int32_t>(World::me+0x20000+revive::off::Data_MaxHp,11510);
    static cp::Squadron acs{w,reset,clockNow,burst};static Members squad;static cp::Flight<Members> f{squad,acs};
    std::map<uint64_t,cp::Recorder> pcs;std::map<uint64_t,int> armour;uint64_t quiet=0;bool own=true;unsigned known=0;int32_t place=9001;uint64_t load=1;
    const auto run=[&](uint64_t ms){
        for(const auto end=ticks+ms;ticks<end;ticks+=11){
            for(auto id:squad.in) if(id!=quiet){pcs[id].add(uint32_t(ticks),{});if(auto p=pcs[id].packet({{float(id),0,0},0,armour.contains(id)?armour[id]:100,470,place})) squad.moved(id,*p);}
            // The ACs are made in the update of the own AC: not while there is none (`own`).
            f.step(true,load,place);if(own) acs.work();w.update();
            for(;known<w.count;++known) w.ac(Game::first+known*0x100000ull,5,cp::rva::AiControllerVt);
            for(auto id:{7,8}) if(const auto c=acs.character(id)) w.think(c);   // the game updates them
        }
    };
    squad.in={7,8};squad.known={{7,variant(1)}};squad.coats={{7,colours(1)}}; // 8 has not told its parts yet
    run(8000);STAGE(!w.count && squad.got.empty()); // all in the garage
    acs.onGameThread();place=7970;load=2;own=false;run(5000);STAGE(!w.count);own=true;run(9000);
    STAGE(w.count==1 && acs.character(7) && at(w,acs.character(7)).x==7 && !acs.character(8) && squad.got[7]>100 && !squad.got.contains(8) && f.flyingWith().size()==1);
    // The parts of the other one come later: its AC, too, on the same map.
    squad.known[8]=variant(2);run(5000);STAGE(w.count==2 && acs.character(8) && squad.got[8]>50 && acs.company()==2);
    STAGE(w.painted(acs.character(7))==colours(1) && w.painted(acs.character(8))==factory);squad.coats[8]=colours(2);run(700);STAGE(w.painted(acs.character(8))==colours(2));
    // Who could help: the place on the friend's own PC, 100 m away from here; not who is down.
    auto close=acs.friends();STAGE(close.up==2 && close.nearest && std::abs(close.nearest->distance-std::hypot(100-8,5,50))<.1f && close.nearest->pilot==8);
    armour[8]=1;run(300);close=acs.friends();STAGE(close.up==1 && close.nearest->pilot==7 && acs.company()==2);armour.clear();
    // One leaves and is back: the same AC.
    squad.in={7};run(300);STAGE(acs.company()==1 && f.flyingWith().size()==1);const auto same=acs.character(8);
    squad.in={7,8};run(1500);STAGE(acs.company()==2 && w.count==2 && acs.character(8)==same && f.flyingWith().size()==2);
    // Gone for longer: the AC is taken away. Back in the middle of that, too: a new one.
    squad.in={7};run(7000);STAGE(!acs.character(8) && w.removed==std::vector<uintptr_t>{same} && acs.character(7));
    squad.in={7,8};run(6000);STAGE(acs.character(8) && acs.character(8)!=same && w.count==3 && acs.company()==2 && w.painted(acs.character(8))==colours(2));
    // Silent for long: not here any more, but still in the squad.
    quiet=8;run(2000);close=acs.friends();STAGE(close.up==2 && close.nearest->pilot==7 && acs.company()==2);run(19000);STAGE(acs.company()==1 && !acs.here(8) && acs.here(7));quiet=0;
    load=3;run(9000);STAGE(w.count==5 && acs.character(7) && acs.character(8) && squad.got[8]>100);
    squad.in={8};run(200);const auto sent=squad.got[7];run(500);STAGE(squad.got[7]==sent && f.flyingWith().size()==1 && w.count==5);
    place=9001;load=4;run(5000);const auto last=squad.got[8];run(1000);STAGE(squad.got[8]==last && f.flyingWith().empty() && !acs.character(8) && w.count==5);
    CHECK(!missed);
}
}  // namespace

// What the log says of a friend (coop_record.hpp): why no AC stands here, both places, and the clocks.
void told(){
    using Stage=cp::Squadron::Stage;
    static Sortie g;
    auto& s=g.s;
    const auto is=[&]{return s.report(11)->stage;};
    CHECK(!s.report(11) && s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)},{22,variant(2)}}) && !s.report(44));
    CHECK(is()==Stage::unheard && s.report(11)->quiet==-1 && !s.report(11)->lag && !s.report(11)->told && !s.report(11)->here);
    g.friends={{11,variant(1),{{200,6,-30},0,400,470,9000},{},{},{},{}},{22,variant(2),{{0,8,90},0,470,470,9100},{},{},{},{}}};
    g.playing=false;g.run(1000);CHECK(is()==Stage::elsewhere && s.report(11)->mission==9000);
    g.friends[0].place.mission=9100;g.run(500);CHECK(is()==Stage::idle);
    g.playing=true;g.run(1000);CHECK(is()==Stage::waits);
    std::set<Stage> seen;for(int i=0;i<800;++i){g.run(11);seen.insert(is());}
    CHECK(seen.contains(Stage::coming) && is()==Stage::here && s.report(22)->stage==Stage::here);
    const auto r=*s.report(11);
    CHECK(r.told && r.here && r.told->x==200 && std::abs(r.here->x-200)<.05f && std::abs(r.here->z+30)<.05f && r.ap==400 && r.quiet<200 && r.count.packets>100 && !r.count.lost && !r.count.late);
    CHECK(r.lag && *r.lag>=30 && *r.lag<=41 && r.behind>=cp::Playback::kLeast);   // 30 ms on the way, looked for every 11 ms
    const auto me=s.own();CHECK(me && me->x==100 && me->z==50);
    // One that never came, and one that came twice.
    auto& f=g.friends[0];const auto lost=r.count.lost;
    f.mail.clear();for(int i=0;i<200;++i){ticks+=11;cp::Intent n;f.out.add(uint32_t(ticks),n);(void)f.out.packet(f.place);}
    g.run(500);CHECK(s.report(11)->count.lost>lost+20);
    ticks+=11;cp::Intent n;f.out.add(uint32_t(ticks),n);ticks+=60;f.out.add(uint32_t(ticks),n);
    const auto twice=f.out.packet(f.place);CHECK(twice && s.hear(11,*twice) && s.hear(11,*twice) && s.report(11)->count.late==1);
    g.talk=false;g.run(21000);CHECK(is()==Stage::here && s.report(11)->quiet>20000);
    g.talk=true;g.run(500);s.lost(11);CHECK(is()==Stage::left);
    s.end();CHECK(!s.report(11));
    for(int i=0;i<11;++i) CHECK(*cp::Squadron::name(Stage(i)));
}
// The game stops updating one AC for good, while its pilot flies on (12-27, on two PCs of four).
void asleep(){
    static Sortie g;
    auto& s=g.s;using Stage=cp::Squadron::Stage;
    CHECK(s.begin(std::vector<cp::Squadron::Pilot>{{11,variant(1)},{22,variant(2)}}));
    g.friends={{11,variant(1),{{200,6,-30},0,400,470,9100},{},{},{},{}},{22,variant(2),{{0,8,90},0,470,470,9100},{},{},{},{}}};
    s.paint(11,colours(1));g.run(12000);
    const auto was=s.character(11),other=s.character(22);CHECK(was && other && g.w.painted(was)==colours(1) && !s.asleep());
    unsigned clean=0;g.w.removing=[&](uintptr_t c){clean+=World::real(g.w.bodies.at(c)->controller.data())==g.w.base()+cp::rva::AiControllerVt;};
    // No reason: the pause menu or a film here, a PC that hangs for a minute, a pilot who says nothing, and one who lies there.
    g.stopped={was,other};g.playing=false;g.run(8000);g.playing=true;
    g.stopped={};g.run(500);g.stopped={was};ticks+=60000;g.run(1000);CHECK(g.w.removed.empty());
    g.stopped={};g.run(500);g.stopped={was};g.talk=false;g.run(8000);CHECK(g.w.removed.empty());g.stopped={};g.talk=true;g.run(500);
    g.friends[0].place.ap=1;g.run(500);g.stopped={was};g.run(8000);CHECK(g.w.removed.empty() && s.character(11)==was);
    g.stopped={};g.friends[0].place.ap=400;g.run(3000);CHECK(s.report(11)->stage==Stage::here && !s.asleep());
    // It stands still, and its pilot is a kilometre away: it is made again there, with its colours, and drives as before.
    g.w.poke<int32_t>(was+cp::off::Chr_Rate,-1);g.w.poke<uint8_t>(was+cp::off::Chr_Fixed,1);
    g.stopped={was};g.friends[0].place.at={1200,6,-30};
    g.run(1500);CHECK(g.w.removed.empty() && s.character(11)==was && at(g.w,was).x==200);
    g.run(1000);CHECK(g.w.removed==std::vector<uintptr_t>{was} && clean==1 && s.character(22)==other);
    for(const auto& x:s.signs()) CHECK(x.id!=11 || (!x.chr && !x.handle && x.at[0]==1200)); // its name goes on where its pilot is
    g.run(6000);
    const auto now=s.character(11);CHECK(now && now!=was && at(g.w,now).x==1200 && g.w.painted(now)==colours(1) && cp::intent(g.w,now)->request[0]==0x100 && ap(g.w,now)==400);
    CHECK(s.character(22)==other && s.report(11)->stage==Stage::here && !s.failed(11) && !s.failed(22) && g.w.row()==stock);
    const auto how=s.asleep();CHECK(how && how->id==11 && how->times==1 && how->rate==-1 && how->fixed==1 && how->stands && how->handle==how->was && !s.asleep());
    // One that sleeps again and again is not made for ever; the next map begins anew, and who never slept keeps its AC.
    g.never=11;g.run(120000);
    CHECK(g.w.removed.size()==cp::Squadron::kRenewals && s.character(22)==other && s.character(11));
    g.run(20000);CHECK(g.w.removed.size()==cp::Squadron::kRenewals);
    g.never=0;g.map=2;g.run(12000);CHECK(s.character(11) && s.character(22) && s.report(11)->stage==Stage::here);
    g.stopped={s.character(11)};g.run(9000);CHECK(g.w.removed.size()==cp::Squadron::kRenewals+1 && s.character(11) && !g.stopped.contains(s.character(11)));
    s.end();
}
// The fake AC flies under its own power. AB starts late on the other
// machine or its local speed differs. A missed position is not a warp.
void boostDrift(float local){
    Sortie g;
    auto& s=g.s;
    const cp::Squadron::Pilot a{11,variant(1)};
    CHECK(s.begin(std::vector<cp::Squadron::Pilot>{a}));
    g.friends={{11,a.parts,{{200,6,-30},0,400,470,9100},{},{},{},{}}};
    g.run(11000);
    const auto c=s.character(11);CHECK(c);
    const int before=g.w.taken;
    float most=0,miss=0;
    for(int k=0;k<620;++k){
        const float v=(k<260?1.f:k<300?0.f:k<520?-1.f:0.f);
        g.friends[0].place.at[0]+=v*1.65f;                  // 150 m/s
        auto p=at(g.w,c);
        p.x+=v*(k<10 || (k>330 && k<340)?0.f:local);    // delay and a speed difference
        g.w.update();
        g.w.solid[c]=p;
        if(k==90 || k==91 || k==92) for(auto& x:g.friends[0].mail)x.first+=33;
        g.run(11);
        most=std::max(most,std::abs(at(g.w,c).x-p.x));
        miss=std::max(miss,*s.drift(11));
    }
    std::printf("boost: local %.1f m/s, immediate puts %d, max correction %.2f m, max drift %.2f m\n",double(local/.011f),int(g.w.taken)-before,double(most),double(miss));
    CHECK(g.w.taken==before && most<2.5f && miss<15);
    g.run(2000);CHECK(*s.drift(11)<.04f);
    // Deliberate relocation still reaches the right place immediately.
    g.friends[0].place.at[0]+=80;g.run(180);
    CHECK(g.w.taken==before+1 && *s.drift(11)<.04f);
    s.end();
}
void boostDrift(){boostDrift(1.02f);boostDrift(0);boostDrift(1.65f);}

int main(){
    boostDrift();
    asleep();
    whole();told();crowded();together();late();refused();echo();flight();
    std::puts("squadron: parts, places, presses both ways, AP, films, a lost pilot, maps and refusals ok");
}
