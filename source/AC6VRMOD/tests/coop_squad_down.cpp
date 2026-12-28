// Shot down with friends in the same mission, on a fake game: the shutdown, the ten seconds beside a friend, the
// starter, the end when nobody is left; and the pause menu that does not stop the world.
static const char* const kTest="squad down";
#include "coop_down_game.hpp"
#include "coop_squad_down.hpp"
#include "coop_air.hpp"

namespace {
using namespace ac6::coopdown;
const downed::Body body=downed::Body::around({0,0,0});
constexpr int64_t kSecond=Rescue::kSecond;

// Both threads of one PC, sixty times a second.
struct Pc {
    Game g;SquadDown desk;Rescue rescue;Rescue::Step step;
    double t=1;uint64_t stay=5;
    Friends friends{1,RebootStandby::Ally{77,30.f}};
    bool pressAtReady=true;
    Pc(){g.character(Game::a,10001,{});}
    void run(double seconds,uintptr_t chr=Game::a){
        for(const double end=t+seconds;t<end;t+=1/60.){
            desk.fly(stay);
            step=rescue.step(int64_t(t*1e9),desk.view(),friends);
            if(step.lost) desk.giveUp(desk.view().shutdown);
            if(step.standby.ready && pressAtReady) desk.restart(desk.view().shutdown);
            if(chr){g.press(chr);(void)desk.update(g,chr,body,t);g.motion(chr);}
        }
    }
};
void shutdowns(){
    static Pc p;auto& g=p.g;
    // Alone: the game's own rules.
    p.stay=0;p.run(.1);CHECK(!g.bit(Game::a) && p.desk.view()==SquadDown::View{});
    p.stay=5;p.run(.1);CHECK(g.bit(Game::a) && g.pressed(Game::a) && !p.desk.view().down);
    g.hit(Game::a,20000);p.run(2);
    CHECK((p.desk.view()==SquadDown::View{true,1}) && g.ap(Game::a)==1 && !g.destroyed && !g.pressed(Game::a));
    CHECK(p.step.standby.active && !p.step.standby.inRange && p.step.standby.percent()==0);
    // Two seconds beside the friend, some away, and back until it is full.
    p.friends.nearest->distance=9.f;p.run(2);CHECK(p.step.standby.percent()>=39 && p.step.standby.percent()<=41);
    // 11 m is still beside, for one who came nearer before; 13 m is away.
    p.friends.nearest->distance=11.f;p.run(.5);CHECK(p.step.standby.percent()>=49 && p.step.standby.percent()<=51);
    p.friends.nearest->distance=13.f;p.run(1.5);CHECK(p.step.standby.percent()>=19 && p.step.standby.percent()<=21);
    p.pressAtReady=false;p.friends.nearest->distance=2.f;p.run(4.1);
    CHECK(p.step.standby.ready && p.step.standby.percent()==100 && p.step.standby.rescuer==77 && p.desk.view().down);
    // Ready stays, also when the friend goes or falls. Nothing happens until the starter.
    p.friends={};p.run(20);CHECK(p.step.standby.ready && p.desk.view().down && !p.step.lost);
    p.desk.restart(1);p.run(.1);
    CHECK((p.desk.view()==SquadDown::View{false,1}) && g.ap(Game::a)==5001 && !g.pressed(Game::a) && g.bit(Game::a));   // its cabin is dark still
    p.run(3.5);CHECK((p.desk.view()==SquadDown::View{false,1}) && g.ap(Game::a)==5001 && g.pressed(Game::a) && g.bit(Game::a));
    p.friends={1,RebootStandby::Ally{77,5.f}};p.pressAtReady=true;
    // An old press does not count for the next shutdown.
    g.hit(Game::a,20000);p.run(1);CHECK((p.desk.view()==SquadDown::View{true,2}));p.run(3);CHECK(p.desk.view().down);
    p.run(1.2);CHECK(!p.desk.view().down && g.ap(Game::a)==5001 && !g.destroyed);
    // Another map: the new AC stands with its own AP, the count goes on.
    g.hit(Game::a,20000);p.run(1);CHECK((p.desk.view()==SquadDown::View{true,3}));
    p.run(.5,0);g.character(Game::b,9000,{});p.stay=6;p.run(1,Game::b);CHECK((p.desk.view()==SquadDown::View{false,3}));
    g.hit(Game::b,20000);p.friends.nearest->distance=50;p.run(1,Game::b);CHECK((p.desk.view()==SquadDown::View{true,4}));
    // No hand comes to the starter for half an hour: it lies there (BACKLOG 161). Then one does.
    p.pressAtReady=false;p.friends.nearest->distance=5;
    for(int i=0;i<60;++i){p.run(30,Game::b);CHECK((p.desk.view()==SquadDown::View{true,4}) && p.step.standby.ready && g.ap(Game::b)==1 && !g.destroyed && !p.step.lost);}
    p.pressAtReady=true;p.run(.1,Game::b);CHECK(!p.desk.view().down && g.ap(Game::b)==4500 && !g.destroyed);
}
void theEnd(){
    // The last friend falls, too: the game's own end after five seconds.
    static Pc p;auto& g=p.g;
    p.friends={1,RebootStandby::Ally{77,40.f}};p.run(1);g.hit(Game::a,20000);p.run(9);CHECK(p.desk.view().down && !p.step.lost);
    p.friends={};p.run(4);CHECK(p.desk.view().down);p.friends={1,{}};p.run(1);p.friends={};p.run(4.5);CHECK(p.desk.view().down);
    CHECK(!g.gone(Game::a));
    p.run(1);CHECK(!p.desk.view().down && g.ap(Game::a)==0 && !g.bit(Game::a) && p.desk.view().shutdown==1 && g.gone(Game::a));
    p.run(5);CHECK(g.ap(Game::a)==0 && !g.bit(Game::a) && !(g.peek<uint8_t>(Game::a+0x366)&1)); // and nothing is written any more
    // The retry gives another AC: everything as before.
    g.character(Game::b,9000,{});p.friends={1,RebootStandby::Ally{77,3.f}};p.run(1,Game::b);CHECK(g.bit(Game::b) && !p.desk.view().down);
    g.hit(Game::b,20000);p.run(12,Game::b);CHECK(!p.desk.view().down && g.ap(Game::b)==4500 && p.desk.view().shutdown==2);
    // The squad breaks up while the AC lies there.
    g.hit(Game::b,20000);p.friends.nearest->distance=60;p.run(1,Game::b);CHECK(p.desk.view().down);
    CHECK(!g.gone(Game::b));p.stay=0;p.run(.1,Game::b);CHECK(!p.desk.view().down && g.ap(Game::b)==0 && !g.bit(Game::b) && g.gone(Game::b));
}
// Shot at thirty times a second as long as it lies there. A hit goes the way of coopfoes::detail::hitTaken: the desk is asked first.
// One that counts takes AP, strains, throws the AC a metre and has a motion of its own.
void underFire(){
    static Pc p;auto& g=p.g;
    const auto part=[](uintptr_t c){return c+0xF0000;};
    const auto fit=[&](uintptr_t c){g.blocks[part(c)].assign(0x200,0);g.poke<uint64_t>(part(c)+8,c);g.poke<uint64_t>(c+0x10000+coopfoes::off::Mod_Strain,part(c));};
    const auto strain=[&](uintptr_t c){return g.peek<int32_t>(part(c)+0x130);};
    const auto place=[&](uintptr_t c){return g.peek<mem::Vec3>(c+0x30000+mem::off::Phys_Position);};
    const auto playing=[&]{return g.peek<int32_t>(Game::a+0x50000+downed::off::Action_Motion);};
    const auto strike=[&](uintptr_t c){
        if(p.desk.spares(g,part(c))) return false;
        g.hit(c,500);g.poke<int32_t>(part(c)+0x130,strain(c)+50);
        auto at=place(c);at.x+=1;g.poke(c+0x30000+mem::off::Phys_Position,at);
        g.poke<int32_t>(c+0x50000+downed::off::Action_Motion,7200);
        return true;
    };
    fit(Game::a);p.run(1);CHECK(strike(Game::a) && g.ap(Game::a)==9501 && strain(Game::a)==50);
    g.hit(Game::a,20000);p.run(3);
    const auto lies=place(Game::a);unsigned nothing=0,last=0;
    p.friends.nearest->distance=5;p.pressAtReady=false;
    for(int n=0;n<105;++n){
        for(int k=0;k<3;++k) nothing+=!strike(Game::a);
        p.run(.1);
        const auto now=p.step.standby.percent();
        CHECK(p.desk.view().down && g.ap(Game::a)==1 && strain(Game::a)==50 && place(Game::a).x==lies.x && now>=last);
        CHECK(playing()>=10000 && playing()<=10131 && !g.destroyed);   // it stays in its pose
        last=now;
    }
    CHECK(nothing==315 && p.step.standby.ready && last==100);
    // Up again: it lies for 2.6 s, stands at 3.4 s, and every hit counts from the moment on in which the controls answer (3.2 s).
    p.desk.restart(p.desk.view().shutdown);p.run(.2);
    CHECK(!p.desk.view().down && g.ap(Game::a)==5001 && !strike(Game::a));
    p.run(2.2);CHECK(playing()>=10000 && playing()<=10131 && !g.pressed(Game::a) && !strike(Game::a));
    p.run(.4);CHECK(playing()==downed::Motions{}.rise && g.pressed(Game::a) && !strike(Game::a) && g.ap(Game::a)==5001);
    p.run(.6);CHECK(strike(Game::a) && g.ap(Game::a)==4501 && strain(Game::a)==100 && place(Game::a).x==lies.x+1);
    // Only that AC, only while the memory is that AC's, and not when it is given up.
    g.hit(Game::a,20000);p.run(1);CHECK(!strike(Game::a) && !p.desk.spares(g,0));
    g.poke<uint64_t>(part(Game::a)+8,Game::b);CHECK(!p.desk.spares(g,part(Game::a)));
    g.poke<uint64_t>(part(Game::a)+8,Game::a);CHECK(p.desk.spares(g,part(Game::a)));
    p.friends={};p.run(6);CHECK(!p.desk.view().down && g.ap(Game::a)==0 && !p.desk.spares(g,part(Game::a)));
    p.friends={1,RebootStandby::Ally{77,50.f}};g.character(Game::b,9000,{});fit(Game::b);p.run(1,Game::b);CHECK(strike(Game::b));
    g.hit(Game::b,20000);p.run(1,Game::b);CHECK(!strike(Game::b) && !p.desk.spares(g,part(Game::a)));
    p.desk.fly(5,1);p.desk.leave();CHECK(!p.desk.spares(g,part(Game::b)));   // gone with its map
}
// The last friend goes in the moment of the restart. From then on the game's own rules count, but the motion in which it lies
// carries the mark that destroys it: that is kept away until it stands.
void aloneAtOnce(){
    static Pc p;auto& g=p.g;
    const auto playing=[&]{return g.peek<int32_t>(Game::a+0x50000+downed::off::Action_Motion);};
    p.pressAtReady=false;p.friends.nearest->distance=3;
    p.run(1);g.hit(Game::a,20000);p.run(12);CHECK(p.step.standby.ready && p.desk.view().down);
    p.desk.restart(p.desk.view().shutdown);p.run(.05);CHECK(!p.desk.view().down);
    p.stay=0;p.friends={};p.run(2);
    CHECK(!p.desk.view().down && g.ap(Game::a)==5001 && !g.destroyed && g.bit(Game::a) && playing()>=10000 && playing()<=10131);
    p.run(2);CHECK(!g.destroyed && !g.gone(Game::a) && !g.bit(Game::a) && g.ap(Game::a)==5001 && g.pressed(Game::a) && playing()==downed::Motions{}.rise);
    g.hit(Game::a,20000);CHECK(g.destroyed);                    // alone: the game's own end
}
void starter(){
    // An index finger goes to the starter and pushes it in, 90 times a second.
    SeatRestart seat;
    GlovePose open{};open.visible=true;open.grip=open.index=.15f;
    const auto offset=Ignition::fingertip(open,1);
    bool up=true;
    const auto at=[&](float depth,int64_t when,uint64_t shutdown){ // metres in front of (−) or behind (+) the face of the key
        RestartHands h;h.when=when;h.shutdown=shutdown;h.switches=up;
        for(int i=0;i<2;++i){h.hands[i].basis=open.basis;h.hands[i].index=open.index;}
        const auto tip=plus(Ignition::buttons[Ignition::Starter],scale(Ignition::push[Ignition::Starter],depth));
        h.hands[1].basis.position=minus(tip,offset);
        h.hands[0].basis.position={-3,0,0};
        return h;
    };
    constexpr int64_t frame=kSecond/90;
    const auto stroke=[&](bool ready,uint64_t shutdown,int64_t& t){
        unsigned pressed=0;float most=0;
        for(float d=-.08f;d<.03f;d+=.002f){const auto s=seat.step(at(d,t+=frame,shutdown),shutdown,ready);pressed+=s.pressed;most=std::max(most,s.press);}
        for(float d=.03f;d>-.08f;d-=.004f) pressed+=seat.step(at(d,t+=frame,shutdown),shutdown,ready).pressed;
        return std::pair(pressed,most);
    };
    int64_t t=kSecond;
    CHECK((stroke(false,1,t)==std::pair(0u,0.f)));                  // before READY the key does not move
    const auto [n,most]=stroke(true,1,t);CHECK(n==1 && most==1);
    CHECK(!seat.step({},1,true).pressed && !seat.step(at(.02f,t+=frame,2),1,true).pressed); // no hands, hands of another shutdown
    t+=kSecond;CHECK(stroke(true,2,t).first==1);
    // The eight switches fell with the AC. Without all of them the starter does nothing, and a finger that is already on
    // it when the last one goes up has to come back first.
    up=false;t+=kSecond;CHECK((stroke(true,3,t)==std::pair(0u,0.f)));
    for(float d=-.08f;d<.004f;d+=.002f) CHECK(!seat.step(at(d,t+=frame,3),3,true).pressed);
    up=true;
    for(float d=.004f;d<.03f;d+=.002f){const auto s=seat.step(at(d,t+=frame,3),3,true);CHECK(!s.pressed && s.press==0);}
    for(float d=.03f;d>-.08f;d-=.004f) CHECK(!seat.step(at(d,t+=frame,3),3,true).pressed);
    CHECK(stroke(true,3,t).first==1);
}
// A controller with an empty battery: the other hand starts the AC again, and a hand that goes in the middle of its stroke does not.
void oneHand(){
    constexpr int64_t frame=kSecond/90;
    const XrPosef anchor{{0,0,0,1},{0,0,-2}};
    RestartHands key;key.when=kSecond;key.lobby=key.session=key.sortie=key.pilot=key.lease=key.shutdown=key.actor=1;
    const auto seen=[](bool l,bool r){std::array<HandInput,2> h{};for(int i=0;i<2;++i){h[i].tracked=h[i].oriented=i?r:l;h[i].position={i?.2f:-.2f,-.3f,-.3f};}return h;};
    const auto capture=[&](bool l,bool r){auto h=seen(l,r);HandInput two[2]{h[0],h[1]};return RestartHands::capture(key,anchor,two);};
    const auto both=capture(true,true),left=capture(true,false),right=capture(false,true);
    CHECK(both && !both->hands[0].unseen && !both->hands[1].unseen);
    CHECK(left && !left->hands[0].unseen && left->hands[1].unseen && right && right->hands[0].unseen && !right->hands[1].unseen && !capture(false,false));
    {auto h=seen(true,false);HandInput two[2]{h[0],h[1]};two[0].trigger=2;CHECK(!RestartHands::capture(key,anchor,two));}   // nonsense is still nothing
    for(int with=0;with<2;++with){                              // the hand that is there
        GlovePose open{};open.visible=true;open.grip=open.index=.15f;
        const auto offset=Ignition::fingertip(open,with);
        SeatRestart seat;int64_t t=kSecond;
        const auto at=[&](float depth,bool there){
            RestartHands h;h.when=t+=frame;h.shutdown=1;h.switches=true;h.hands[!with].unseen=true;
            h.hands[with]={open.basis,open.index,!there};
            h.hands[with].basis.position=minus(plus(Ignition::buttons[Ignition::Starter],scale(Ignition::push[Ignition::Starter],depth)),offset);
            return h;
        };
        const auto push=[&](float until,float goes){            // goes: from this depth on the hand is not seen
            unsigned pressed=0;
            for(float d=-.08f;d<until;d+=.002f) pressed+=seat.step(at(d,d<goes),1,true).pressed;
            return pressed;
        };
        CHECK(push(.03f,1)==1);for(float d=.03f;d>-.08f;d-=.004f) CHECK(!seat.step(at(d,true),1,true).pressed);
        CHECK(!push(.03f,fingerfeel::fires));                    // lost with the key half in, before it clicks: it comes out again
        const auto gone=seat.step(at(.03f,false),1,true);CHECK(!gone.pressed && gone.press==0);
        for(int n=0;n<30;++n) CHECK(!seat.step(at(.03f,true),1,true).pressed);   // there again behind the face: not a stroke
        for(float d=.03f;d>-.08f;d-=.004f) CHECK(!seat.step(at(d,true),1,true).pressed);
        CHECK(push(.03f,1)==1);
        // The hand that is not there keeps the radio's switch free; the other one still takes it at the starter.
        GlovePose poses[2]{};poses[with]=open;poses[with].basis.position={-3,0,0};CHECK(RestartHands::voiceClear(poses));
        poses[with].basis=at(0,true).hands[with].basis;CHECK(!RestartHands::voiceClear(poses));
    }
    GlovePose none[2]{};CHECK(RestartHands::voiceClear(none));
}
void button(){
    PadRestart b;constexpr int A=PadRestart::kA,B=0x2000;
    const auto step=[&](int held,bool ready=true,uint64_t shutdown=1,bool free=true){return b.step({held,free},shutdown,ready);};
    CHECK(!step(A,false) && !step(0,false) && !step(A,false) && !step(A));   // down before 100 %: not this press
    CHECK(!step(B) && step(A|B) && !step(A) && !step(0) && step(A));          // once for every press
    CHECK(!step(0) && !step(-1) && !step(A) && !step(0));                     // the game did not read: a new start
    CHECK(!step(0,true,1,false) && !step(A,true,1,false) && !step(A) && !step(0) && step(A)); // a menu, closed with the same button
    CHECK(!step(0) && !step(A,true,2) && !step(0,true,2) && step(A,true,2) && !step(0,true,0) && !step(A,true,0));
    // Z: the same rules, with and without a gamepad. What is held of the one does not hinder the other.
    PadRestart k;
    const auto z=[&](int key,int held=-1,bool ready=true,bool free=true){return k.step({held,free,key},3,ready);};
    CHECK(!z(1,-1,false) && !z(1) && !z(0) && z(1) && !z(1) && !z(0) && z(1));
    CHECK(!z(-1) && !z(1) && !z(0) && !z(0,-1,true,false) && !z(1,-1,true,false) && !z(1) && !z(0) && z(1));    // another window, a menu
    CHECK(!z(0,A) && z(1,A) && !z(0,A) && !z(0,0) && z(0,A) && !z(0,0) && z(1,A) && !z(1,A));
}
void pause(){
    Game g;constexpr uintptr_t menu=0x7FF400F00000,next=0x7FF400F10000;
    g.blocks[g.base()+scene::rva::Menu].assign(8,0);g.blocks[menu].assign(0x200,0);g.blocks[next].assign(0x200,0);
    cooppause::WorldRuns w;
    const auto runs=[&](uintptr_t o){return g.peek<uint8_t>(o+0x82);};
    const auto open=[&](uintptr_t o,uint8_t v){g.poke<uint8_t>(o+0x70,v);};
    CHECK(!w.step(g,true));                                          // no menu object
    g.poke<uint64_t>(g.base()+scene::rva::Menu,menu);CHECK(!w.step(g,true));    // of another kind
    for(auto o:{menu,next}) g.poke<uint64_t>(o,g.base()+scene::rva::MenuVtable);
    CHECK(!w.step(g,true) && !runs(menu));
    open(menu,7);CHECK(!w.step(g,false) && !runs(menu));             // alone: the game's own pause
    CHECK(w.step(g,true) && runs(menu)==1 && w.holding());open(menu,1);CHECK(w.step(g,true) && runs(menu)==1);
    g.poke<uint8_t>(menu+0x82,6);CHECK(w.step(g,true) && runs(menu)==7);  // the other bits are the game's
    open(menu,0);CHECK(!w.step(g,true) && runs(menu)==6 && !w.holding());
    g.poke<uint8_t>(menu+0x82,0);open(menu,7);CHECK(w.step(g,true));CHECK(!w.step(g,false) && !runs(menu)); // the last friend leaves
    // The game's own window is there: not touched, neither now nor when it goes.
    open(menu,0);(void)w.step(g,true);open(menu,7);g.poke<uint8_t>(menu+0x82,1);
    CHECK(!w.step(g,true) && runs(menu)==1);open(menu,0);CHECK(!w.step(g,true) && runs(menu)==1);
    g.poke<uint8_t>(menu+0x82,0);open(menu,7);CHECK(w.step(g,true));
    g.poke<uint64_t>(g.base()+scene::rva::Menu,next);CHECK(!w.step(g,true) && !w.holding() && !runs(next));
    open(next,7);CHECK(w.step(g,true) && runs(next)==1);
    // A window in which the game explains itself, open before a friend was there: the same as the menu, also over it.
    for(const uint32_t guide:{0x83u,0x91u}){
        open(next,0);CHECK(!w.step(g,true) && !runs(next));
        g.poke<uint8_t>(next+guide,1);CHECK(!w.step(g,false) && !runs(next));CHECK(w.step(g,true) && runs(next)==1);
        open(next,7);CHECK(w.step(g,true));g.poke<uint8_t>(next+guide,0);CHECK(w.step(g,true) && runs(next)==1);
        open(next,0);g.poke<uint8_t>(next+guide,1);CHECK(w.step(g,true) && runs(next)==1);g.poke<uint8_t>(next+guide,0);CHECK(!w.step(g,true) && !runs(next));
        open(next,7);CHECK(w.step(g,true) && runs(next)==1);
    }
    // START: the bit is away for 100 ms, and only ours.
    CHECK(w.step(g,true,5000) && runs(next)==1);
    g.poke<uint8_t>(next+0x82,7);cooppause::startDown(g,5000);CHECK(runs(next)==6);            // the other bits stay
    CHECK(w.step(g,true,5010) && runs(next)==6 && w.step(g,true,5099) && runs(next)==6 && w.holding());
    CHECK(w.step(g,true,5100) && runs(next)==7);                                               // it closed nothing: the world goes on
    cooppause::startDown(g,6000);open(next,0);CHECK(!w.step(g,true,6010) && runs(next)==6 && !w.holding());   // it closed the menu
    cooppause::startDown(g,6020);open(next,7);CHECK(w.step(g,true,6030) && runs(next)==7);     // the START that opens it takes nothing away
    cooppause::startDown(g,6040);CHECK(runs(next)==6);open(next,0);(void)w.step(g,true,6050);open(next,7);
    CHECK(w.step(g,true,6055) && runs(next)==7);                                               // closed and opened within the 100 ms
    g.poke<uint64_t>(g.base()+scene::rva::Menu,menu);cooppause::startDown(g,7000);CHECK(runs(next)==7);   // another menu object: not touched
    g.poke<uint8_t>(menu+0x82,1);open(menu,7);CHECK(!w.step(g,true,7010));cooppause::startDown(g,7020);CHECK(runs(menu)==1);   // the game's own window
    g.poke<uint8_t>(menu+0x82,0);open(menu,0);CHECK(!w.step(g,true,7030));open(menu,7);
    CHECK(w.step(g,true,7040) && runs(menu)==1);CHECK(!w.step(g,false,7050));cooppause::startDown(g,7060);CHECK(!runs(menu));  // alone again
    g.poke<uint8_t>(next+0x82,0);
    for(uint32_t i=0x30;i<0x130;++i) if(i!=0x82 && i!=0x70) CHECK(!g.peek<uint8_t>(next+i) && !g.peek<uint8_t>(menu+i));
}
// The whole of one cabin, as the add-on uses it.
void cabin(){
    static Game g;g.character(Game::a,10001,{});
    constexpr uintptr_t menu=0x7FF400F00000;
    g.blocks[g.base()+scene::rva::Menu].assign(8,0);g.blocks[menu].assign(0x200,0);
    g.poke<uint64_t>(g.base()+scene::rva::Menu,menu);g.poke<uint64_t>(menu,g.base()+scene::rva::MenuVtable);
    VoiceExchange exchange;static CoopAir air(exchange);
    unsigned company=1;Friends friends{1,RebootStandby::Ally{77,5.f}};CoopAir::Cabin c;PadRestart::Pad pad;
    int64_t t=kSecond;std::optional<VoiceSquad> heard;
    const std::array<uint64_t,2> pilots{77,78};
    const auto run=[&](double seconds){
        for(const auto end=t+int64_t(seconds*1e9);t<end;t+=kSecond/60){
            c=air.step(g,t,3,company,friends,{},pad);
            const VoiceSquad::Sample health{t,Game::a,g.ap(Game::a),10001,false};
            if(company) CHECK(air.voice(5,900,7970,std::span(pilots).first(company),t,health));else air.silence();
            heard=exchange.frame(t);
            g.press(Game::a);(void)air.desk.update(g,Game::a,body,double(t)*1e-9);g.motion(Game::a);
        }
    };
    run(.5);CHECK(!c.active && heard && heard->room.count==1 && heard->room.sortie==7970 && !heard->down && heard->health && heard->health->ap==10001);
    const auto lease=heard->room.voiceLease;
    air.desk.shoot();run(.5);CHECK(c.active && !c.ready && heard->down && heard->localShutdown==1 && !heard->health && g.ap(Game::a)==1);
    company=2;run(2.25);CHECK(c.progress>.5f && c.progress<.6f && heard->room.count==2 && heard->room.voiceLease==lease);
    run(2.5);CHECK(c.ready && !c.queued && c.progress==1);
    // Nothing starts it but a hand (BACKLOG 161): ten minutes beside a friend who has done his part, under fire, with everything else
    // on the gamepad pressed, and A held since before the 100 %.
    for(int i=0;i<600;++i){
        pad={i%2?0x10000|0x2000:0x2000,true,-1};run(1);
        CHECK(c.active && c.ready && !c.queued && g.ap(Game::a)==1 && g.bit(Game::a) && !g.gone(Game::a) && heard->down);
    }
    pad={};
    air.press();run(.1);CHECK(!c.active && !heard->down && g.ap(Game::a)==5001 && heard->room.voiceLease==lease);
    g.poke<uint8_t>(menu+0x70,7);run(.1);CHECK(air.worldRuns() && g.peek<uint8_t>(menu+0x82)==1);
    // The friend goes while the AC still gets up: the world stands with the menu again at once, but the AC is kept until it stands.
    company=0;run(.1);CHECK(!air.worldRuns() && !g.peek<uint8_t>(menu+0x82) && !heard && g.bit(Game::a));
    run(3.5);CHECK(!c.active && !g.bit(Game::a) && g.ap(Game::a)==5001);
    // READY, and then the last friend is gone: the starter still works, and only after it the game's own rules count.
    company=1;friends={1,RebootStandby::Ally{77,5.f}};run(.2);CHECK(g.bit(Game::a));
    air.desk.shoot();run(11);CHECK(c.active && c.ready);
    company=0;friends={};run(20);CHECK(c.active && c.ready && !c.queued && g.ap(Game::a)==1 && g.bit(Game::a) && !heard);
    for(int i=0;i<600;++i){run(1);CHECK(c.active && c.ready && !c.queued && g.ap(Game::a)==1 && g.bit(Game::a) && !g.gone(Game::a));}     // however long
    pad={PadRestart::kA,false};run(.2);pad.free=true;run(.2);CHECK(c.active && !c.queued); // the A that has closed a menu is not the starter
    pad.held=0;run(.1);pad.held=PadRestart::kA;run(.2);CHECK(!c.active && g.ap(Game::a)==5001 && g.bit(Game::a));
    run(3.5);CHECK(!c.active && g.ap(Game::a)==5001 && !g.bit(Game::a));       // on its feet: alone
    // The same with Z on the keyboard. A hold that is older than the 100 % is none.
    company=1;friends={1,RebootStandby::Ally{77,5.f}};pad={-1,true,1};run(.2);air.desk.shoot();run(11);CHECK(c.ready && !c.queued);
    company=0;friends={};run(120);CHECK(c.active && !c.queued);
    pad.key=0;run(.1);CHECK(c.active && !c.queued);pad.key=1;run(.1);CHECK(!c.active && g.ap(Game::a)==5001);pad={};run(3.5);
    // Not full yet: nobody can help any more, and the game destroys the AC as it does alone.
    company=1;friends={1,RebootStandby::Ally{77,5.f}};run(.2);air.desk.shoot();run(2.5);CHECK(c.active && !c.ready);
    CHECK(!g.gone(Game::a));company=0;friends={};run(.2);CHECK(!c.active && g.ap(Game::a)==0 && !g.bit(Game::a) && g.gone(Game::a));
}
// The two places that touch the running game itself.
void inTheGame(){
    volatile char byte=6;
    CHECK(cooppause::guardedBit(&byte,true) && byte==7 && cooppause::guardedBit(&byte,true) && byte==7);
    CHECK(cooppause::guardedBit(&byte,false) && byte==6 && !cooppause::guardedBit(nullptr,true));
    static unsigned done=0;
    coopGameWork[0]=+[]{throw std::bad_alloc{};};coopGameWork[1]=+[]{++done;};
    coopairdetail::doWork();CHECK(done==1);
    coopGameWork[0]=nullptr;coopGameWork[1]=nullptr;coopairdetail::doWork();CHECK(done==1);
}
}  // namespace

int main(){
    shutdowns();theEnd();underFire();aloneAtOnce();starter();oneHand();button();pause();cabin();inTheGame();
    std::puts("squad down: standby, starter, the last one, maps, a broken squad, and a menu without a pause ok");
}
