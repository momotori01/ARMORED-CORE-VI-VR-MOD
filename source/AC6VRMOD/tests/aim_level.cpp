// 99, src/aim_level.hpp: the aim goes to the horizon once for each push of the thumbstick to the side, whatever the game's
// camera speed and the frame rate are, without swinging, and gives way to the lever at once.
#include "aim_level.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <utility>
#include <vector>

namespace {
namespace mem=ac6::mem;
using namespace ac6::aimlevel;
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"aim_level:%d %s\n",__LINE__,#expr);std::exit(1);}} while(false)

// The game: the stick turns the aim at `fastest` degrees a second at full tilt, gets there in about 0.04 s, and the picture
// that is looked at is `late` frames older than the stick. `pull`: a target assist, degrees a second towards `enemy`.
struct Game {
    float fastest{92}, up{}, speed{};
    int late{2};
    bool locked{};
    float pull{}, enemy{};
    std::deque<float> sent{};
    float seen() const {return up*kDegree;}
    void frame(float stick,double dt){
        sent.push_back(stick);
        float v=0;
        if(int(sent.size())>late){v=sent.front();sent.pop_front();}
        if(locked) v=0;
        speed+=(v*fastest-speed)*float(1-std::exp(-dt/.015));
        up=std::clamp(up+speed*float(dt),-81.f,69.f);
        if(pull>0) up+=std::clamp(enemy-up,-pull*float(dt),pull*float(dt));
    }
};
struct Run {double seconds{};float end{},past{},settled{};int turns{};End why{};};
// One push from `up` degrees.
Run push(Level& level,Game& game,float up,int hz,double& clock){
    game.up=up;game.speed=0;game.sent.clear();
    const double dt=1./hz;
    for(int i=0;i<5;++i){clock+=dt;CHECK(!level.step(clock,Hand{},game.seen()));game.frame(0,dt);}
    Run r;
    const double begun=clock;
    float last=0;
    for(int i=0;i<hz*6;++i){
        clock+=dt;
        const auto v=level.step(clock,Hand{-1,.1f,0},game.seen());
        if(level.started()) CHECK(i==0 && level.start()==game.seen());   // an assist may have moved it since
        if(v){CHECK(std::abs(*v)<=1);if(last*(*v)<0) ++r.turns;last=*v;}
        if(level.ended()!=End::none){r.why=level.ended();r.seconds=clock-begun;r.end=game.up;}
        game.frame(v.value_or(0),dt);
        r.past=std::max(r.past,game.up*(up>0?-1.f:1.f));
        if(r.why!=End::none && !v && level.active()) CHECK(false);
    }
    r.settled=game.up;
    return r;
}
void levels(){
    std::printf("from  speed  Hz: seconds, where it stays\n");
    for(int hz:{45,60,72,90,120}) for(float fastest:{30.f,60.f,92.f,150.f,200.f}) for(int late:{1,2}) for(float up:{45.f,-45.f,69.f,-81.f,12.f,-3.f}){
        Level level;
        Game game;
        game.fastest=fastest;game.late=late;
        double clock=100;
        const auto r=push(level,game,up,hz,clock);
        if(hz==90 && late==2 && up==45) std::printf("%4.0f %5.0f %4d: %.2f s, %.2f deg\n",up,fastest,hz,r.seconds,r.settled);
        CHECK(r.why==End::level && r.turns==0);
        const float way=std::abs(up)/fastest;
        CHECK(r.seconds<std::max(way+.4,.6));                 // 0.4 s more than the way needs, and a short way in 0.6 s
        CHECK(std::abs(r.settled)<(fastest>170?4.2f:fastest>100?1.8f:.8f));
        // Having learnt it on the first push the second is no worse.
        const auto again=push(level,game,up,hz,clock);
        CHECK(again.why==End::level && again.turns==0 && std::abs(again.settled)<(fastest>170?3.2f:fastest>100?1.8f:.8f));
    }
}
void once(){
    Level level;
    double t=10;
    const float up=30*kDegree;
    const auto step=[&](std::optional<Hand> h,float u){t+=1./90;return level.step(t,h,u);};
    // Held over from before, as after the window of a question or ARM TRACE: nothing until it has been back.
    CHECK(!step(std::nullopt,up) && !step(Hand{-1,0,0},up) && !step(Hand{-.5f,0,0},up) && !step(Hand{-1,0,0},up));
    CHECK(!step(Hand{-.1f,0,0},up) && step(Hand{-.8f,0,0},up) && level.started());
    // More up or down than to the side is the boost and the shift, a small tilt is nothing.
    Level other;
    level=other;
    CHECK(!step(Hand{},up) && !step(Hand{-.75f,.8f,0},up) && !step(Hand{-.69f,0,0},up) && !step(Hand{0,1,0},up));
    // Once for a push, even when the aim is raised again.
    Level held;
    level=held;
    CHECK(!step(Hand{},up) && step(Hand{-1,0,0},up));
    CHECK(!step(Hand{-1,0,0},0) && level.ended()==End::level);
    for(int i=0;i<90;++i) CHECK(!step(Hand{-1,0,0},up));
    CHECK(!step(Hand{},up) && step(Hand{-1,0,0},up));
    // The hand off the lever, a menu, a question: at once.
    CHECK(!step(std::nullopt,up) && level.ended()==End::taken && !level.active());
    CHECK(!step(Hand{-1,0,0},up));
    // Pushed while the window of a question had it, and still pushed when that closes: that push was the window's.
    CHECK(!step(Hand{},up) && !step(std::nullopt,up) && !step(Hand{-1,0,0},up) && !step(Hand{},up) && step(Hand{-1,0,0},up) && !step(std::nullopt,up));
    // Level already: nothing to do, no jerk.
    CHECK(!step(Hand{},.2f*kDegree) && !step(Hand{-1,0,0},.2f*kDegree) && level.ended()==End::level);
    CHECK(!step(Hand{NAN,0,0},up) && !step(Hand{},up) && step(Hand{-1,0,0},up) && !step(Hand{-1,0,0},NAN) && !level.active());
}
// The other side is the view's: the aim does not move for it, and the view's push is once as well.
void sides(){
    Level level;
    Side view{kRight};
    double t=3;
    const float up=-50*kDegree;
    int views=0;
    const auto both=[&](std::optional<Hand> h){
        t+=1./90;
        if(view.step(h.has_value(),h?h->x:0,h?h->y:0)) ++views;
        return level.step(t,h,up).has_value();
    };
    CHECK(!both(Hand{}) && !both(Hand{1,0,0}) && views==1 && level.ended()==End::none);
    for(int i=0;i<90;++i) CHECK(!both(Hand{1,0,0}));
    CHECK(views==1);
    CHECK(both(Hand{-1,0,0}) && level.started() && views==1);     // straight over to the other side
    CHECK(both(Hand{}) && both(Hand{1,0,0}) && views==2);         // the aim is still on its way: both
    CHECK(both(Hand{}) && both(Hand{.9f,.95f,0}) && both(Hand{.65f,0,0}) && views==2);
    CHECK(!both(std::nullopt) && !both(Hand{1,0,0}) && views==2 && !both(Hand{.5f,0,0}) && !both(Hand{1,0,0}) && views==2);
    CHECK(!both(Hand{.1f,0,0}) && !both(Hand{.71f,-.2f,0}) && views==3);
    CHECK(!both(Hand{}) && !both(Hand{NAN,0,0}) && !both(Hand{1,NAN,0}) && !both(Hand{1,0,0}) && views==3);
}
// The raw XR action alone owns a hold, even on the first active sample.
void views(){
    const Hand over{1,0,0},rest{};
    for(int hz:{30,45,60,72,75,90,120,144}){
        ViewBack v;
        for(int i=0;i<hz*3;++i) CHECK(!v.step(uint64_t(i)*1000000/hz,over) && v.holding());
        CHECK(!v.step(2999999,over) && v.holding());
        CHECK(v.step(3000000,over) && !v.holding());
        CHECK(!v.step(3100000,{}) && !v.holding());
        for(int i=0;i<hz*4;++i) CHECK(!v.step(4000000+uint64_t(i)*1000000/hz,over) && !v.holding());
        CHECK(!v.step(8100000,rest) && !v.step(8200000,over) && v.holding());
    }
    for(auto broken:{Hand{.60f,0,0}, Hand{.75f,.8f,0}, Hand{.8f,-.8f,0}, Hand{-1,0,0}, Hand{NAN,0,0},rest}){
        ViewBack v;
        for(int i=0;i<30;++i) CHECK(!v.step(i*100000,over) && v.holding());
        CHECK(!v.step(2999999,broken) && !v.holding());
        CHECK(!v.step(3000000,over) && v.holding());
        CHECK(!v.step(3100000,{}) && !v.holding());
        for(int i=0;i<30;++i) CHECK(!v.step(3200000+i*100000,over) && v.holding());
        CHECK(v.step(6200000,over));
    }
    {   // No credit on a fresh gesture for a slight tilt, or after a gap.
        ViewBack v;
        const Hand slightDrift{.68f,.2f,0};
        CHECK(!v.step(1,slightDrift) && !v.holding());
        CHECK(!v.step(100,over) && v.holding());
        CHECK(!v.step(130000,slightDrift) && !v.holding());
        for(uint64_t start : {1'000'000ull,6'000'000ull,11'000'000ull}){
            CHECK(!v.step(start-20000,rest) && !v.holding());
            CHECK(!v.step(start-10000,slightDrift) && !v.holding());
            CHECK(!v.step(start,over) && v.holding());
            for(int k=1;k<30;++k) CHECK(!v.step(start+k*100000,k%2?slightDrift:over) && v.holding());
            CHECK(v.elapsed(start+3000000)==3000000 && v.step(start+3000000,over));
            CHECK(!v.step(start+3050000,over) && !v.holding());
        }
    }
    {   // Not for the view for a while (LEVER DETACH, 233): what was held is gone, and the thumb that is over still is no new push.
        ViewBack v;
        for(int i=0;i<30;++i) CHECK(!v.step(i*100000,over) && v.holding());
        v.wait();
        CHECK(!v.holding() && !v.elapsed(2950000));
        for(int i=30;i<80;++i) CHECK(!v.step(i*100000,over) && !v.holding());
        CHECK(!v.step(8000000,rest));
        for(int i=0;i<30;++i) CHECK(!v.step(8100000+i*100000,over) && v.holding());
        CHECK(v.step(11100000,over));
    }
    ViewBack v;
    CHECK(!v.step(0,over) && !v.step(3000000,over) && v.holding()); // no credit for a gap
    CHECK(!v.step(1,over) && v.holding()); // a new clock begins a new hold
    for(int i=1;i<30;++i) CHECK(!v.step(1+i*100000,over));
    CHECK(v.step(3000001,over));
    std::puts("right stick: 3 s once, no inherited time, gaps, neutral and 8 rates OK");
}
// ---- the angle itself (aim_turn.hpp), on a made-up game that does with it what exe+0x6CDFF0 does
constexpr uintptr_t kBase=0x140000000,kManager=0x200000,kCamera=0x300000,kPart=0x400000;
struct Aim final:mem::Memory{
    mutable std::vector<uint8_t> manager=std::vector<uint8_t>(0x3200),camera=std::vector<uint8_t>(0x1200),part=std::vector<uint8_t>(0xB00);
    float sign=1,pull=0,enemy=0,stickSpeed=92;    // the game's angle against the elevation; an assist, degrees a second
    float lean=0;                                 // the picture looks so much higher than the points, degrees
    bool locked{},deaf{};                         // the fixed lock has the aim; what is written comes too late
    int writes{};
    Aim(){
        set(kManager+mem::off::LockMgr_AimCamera,kCamera);set(kCamera+mem::off::AimCam_Part,kPart);
        set(kPart,kBase+mem::rva::AimPartVtable);
        place(0,.3f,5.5f);
    }
    uint8_t* at(uintptr_t a,size_t n) const {
        if(a==kBase+mem::rva::LockTgtMan) return reinterpret_cast<uint8_t*>(&top);
        for(auto [b,v]:{std::pair{kManager,&manager},{kCamera,&camera},{kPart,&part}}) if(a>=b && a+n<=b+v->size()) return v->data()+(a-b);
        return nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {const auto p=at(a,n);if(p) std::memcpy(out,p,n);return p;}
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        const auto p=at(a,n);
        CHECK(p && a>=kPart && ((a==kPart+0x180 && n==12) || (a==kPart+0x1E0 && n==4) || (a==kPart+0x210 && n==4)));   // nothing else of the game
        ++const_cast<Aim*>(this)->writes;
        if(!deaf) std::memcpy(p,in,n);
        return true;
    }
    uintptr_t base() const noexcept override {return kBase;}
    template<class T> void set(uintptr_t a,T v){std::memcpy(at(a,sizeof v),&v,sizeof v);}
    template<class T> T of(uintptr_t a) const {T v;std::memcpy(&v,at(a,sizeof v),sizeof v);return v;}
    float up() const {return *elevation(*this)/kDegree;}
    float yaw() const {const auto f=of<std::array<float,3>>(kCamera+0x30);return std::atan2(f[0],f[2]);}
    void place(float up,float yaw,float distance){
        const std::array<float,3> pivot{12,40,-7},d{std::cos(up)*std::sin(yaw),std::sin(up),std::cos(up)*std::cos(yaw)};
        set(kPart+0x170,pivot);
        set(kPart+0x180,std::array{pivot[0]-d[0]*distance,pivot[1]-d[1]*distance,pivot[2]-d[2]*distance});
        set(kPart+0x1E0,sign*up);set(kPart+0x210,sign*up);look(up,yaw);
    }
    void look(float up,float yaw){
        up+=lean*kDegree;
        set(kCamera+0x30,std::array{std::cos(up)*std::sin(yaw),std::sin(up),std::cos(up)*std::cos(yaw)});
    }
    // The camera's update: the angles from the points, the stick, the pull to the angle it had last by the stick, the points anew.
    void frame(float dt,float stickUp=0,float stickSide=0){
        const auto pivot=of<std::array<float,3>>(kPart+0x170),eye=of<std::array<float,3>>(kPart+0x180);
        const float x=pivot[0]-eye[0],y=pivot[1]-eye[1],z=pivot[2]-eye[2],n=std::sqrt(x*x+y*y+z*z);
        float up=std::atan2(y,std::hypot(x,z)),yaw=std::atan2(x,z);
        set<uint8_t>(kPart+0x5A8,locked);
        if(locked) up=enemy*kDegree;
        else {
            up+=stickUp*stickSpeed*kDegree*dt;yaw+=stickSide*2*dt;
            up+=std::clamp(enemy*kDegree-up,-pull*kDegree*dt,pull*kDegree*dt);
            if(stickUp!=0 || pull>0) set(kPart+0x210,sign*up);
            else up+=(sign*of<float>(kPart+0x210)-up)*.2f;
        }
        up=std::clamp(up,-81*kDegree,69*kDegree);
        const std::array<float,3> on{pivot[0]+4*dt,pivot[1]+dt,pivot[2]},d{std::cos(up)*std::sin(yaw),std::sin(up),std::cos(up)*std::cos(yaw)};
        set(kPart+0x170,on);
        set(kPart+0x180,std::array{on[0]-d[0]*n,on[1]-d[1]*n,on[2]-d[2]*n});
        set(kPart+0x1E0,sign*up);look(up,yaw);
    }
private:
    mutable uintptr_t top{kManager};
};
struct Way {double seconds{};float end{},most{},past{};End why{};bool stick{};};
// One push. The game runs at `game` updates a second, the pictures at `hz`; the stick of the pad has the value of the picture before.
Way led(Level& level,Turn& turn,Aim& aim,float up,int hz,int game,float side=0,float seconds=1.2f){
    aim.place(up*kDegree,.3f,5.5f);
    Way r;
    double picture=50,update=50;
    std::optional<float> sent;
    for(int i=0;i<3;++i) CHECK(!level.step(picture-.1+.01*i,Hand{},elevation(aim),&turn));
    const float start=aim.up();
    float last=start;
    bool first=true;
    while(picture<50+seconds){
        if(update<=picture){
            if(turn.wanted()) turn.update(aim,update+1000);     // a clock of its own
            aim.frame(1.f/game,sent.value_or(0),side);
            r.most=std::max(r.most,std::abs(aim.up()-last)*game/60);  // degrees in a sixtieth of a second
            if(r.why==End::none) r.past=std::max(r.past,-aim.up()*(start>0?1.f:-1.f));
            last=aim.up();
            if(r.why==End::none && std::abs(last)<.5f && r.seconds==0) r.seconds=update-50;
            update+=1./game;
        }else{
            sent=level.step(picture,Hand{-1,.1f,0},elevation(aim),&turn);
            CHECK(level.started()==first);
            first=false;
            if(level.ended()!=End::none){r.why=level.ended();r.stick=level.byStick();}
            picture+=1./hz;
        }
    }
    r.end=aim.up();
    return r;
}
void direct(){
    // The way: never back, never past, off at once, most of it early. A long way takes longer, the longest still a sixth of a second.
    static_assert(Turn::part(0)==0 && Turn::part(1)==1);
    CHECK(Turn::part(.7f)>.9f);
    static_assert(Turn::seconds(45*kDegree)<.13 && Turn::seconds(-81*kDegree)<.16 && Turn::seconds(-81*kDegree)>Turn::seconds(45*kDegree));
    for(int i=0;i<100;++i){const float by=Turn::part((i+1)/100.f)-Turn::part(i/100.f);CHECK(by>=0 && by<.018f);}
    float longest=0,largest=0;
    for(int hz:{45,72,90,120}) for(int game:{30,60,90,120}) for(float sign:{1.f,-1.f}) for(float up:{69.f,-81.f,45.f,-55.f,12.f,-3.f,.8f}) for(float side:{0.f,.8f}) for(float lean:{0.f,-1.f}){
        Level level;Turn turn;Aim aim;
        aim.sign=sign;aim.lean=lean;                           // the game's own: a degree lower
        const auto r=led(level,turn,aim,up,hz,game,side);
        if(std::abs(up+lean)<.5f){                             // level already: left alone
            CHECK(r.why==End::level && !r.stick && !aim.writes && std::abs(r.end-up-lean)<.01f);
            continue;
        }
        CHECK(r.why==End::level && !r.stick && std::abs(r.end)<.05f && r.past<.05f && turn.state()==Turn::State::idle);
        CHECK(r.seconds<Turn::seconds(up*kDegree)+1./hz+1.5/game);
        // Led, not thrown: in a sixtieth of a second no more than the steepest place of the way, a third of a short one, a fifth of a long one.
        if(game>=60) CHECK(r.most<std::abs(up+lean)*1.8f/float(60*Turn::seconds(up*kDegree))+.05f && r.most<std::abs(up+lean)/3+.05f && r.most<16.5f);
        if(side!=0) CHECK(aim.yaw()>.3f+1.2f);                 // the turn to the side goes on
        else CHECK(std::abs(aim.yaw()-.3f)<1e-3f);
        if(game==90) longest=std::max(longest,float(r.seconds)),largest=std::max(largest,r.most);
    }
    std::printf("by the angle: %.3f s at most with 90 updates a second, %.1f degrees at most in 1/60 s\n",longest,largest);
}
void leans(){
    // An assault boost begins on the way: the degree goes away while the aim is led. And a jolt of the picture is no reason to miss.
    for(float jolt:{0.f,8.f}){
        Turn turn;Aim aim;
        aim.lean=-1;aim.place(30*kDegree,0,5.5f);turn.ask();
        float was=30;
        for(int i=0;i<40 && turn.wanted();++i){
            aim.lean=std::min(0.f,-1+i/12.f)+(i%4==1?jolt:0);
            turn.update(aim,5+i/90.);
            aim.frame(1/90.f);
            const float now=aim.up()-aim.lean;                 // of the points: no jump, whatever the picture does
            CHECK(std::abs(now-was)<5.6f);                      // 30 degrees in 0.114 s: 5.2 in the fastest ninetieth of a second
            was=now;
        }
        aim.lean=0;aim.frame(1/90.f);
        CHECK(turn.state()==Turn::State::level && std::abs(aim.up())<.15f);
    }
    // One that never stands still is not followed for ever: the lever's soon, and as level as that picture.
    Turn turn;Aim aim;
    aim.place(30*kDegree,0,5.5f);turn.ask();
    int updates=0;
    for(;updates<90 && turn.wanted();++updates){aim.lean=std::sin(updates*.9f);turn.update(aim,5+updates/90.);aim.frame(1/90.f);}
    CHECK(turn.state()==Turn::State::level && updates/90.<Turn::seconds(30*kDegree)+.06+2./90 && std::abs(aim.up())<2);
}
void unfit(){
    // An assist draws at the aim: level first, then the assist has it again, without a fight.
    {
        Level level;Turn turn;Aim aim;
        aim.pull=60;aim.enemy=20;
        const auto r=led(level,turn,aim,-50,90,90);
        CHECK(r.why==End::level && !r.stick && std::abs(r.end-20)<4 && !turn.wanted());
    }
    // The fixed lock has the aim: nothing is written, and no stick either.
    {
        Level level;Turn turn;Aim aim;
        aim.locked=true;aim.enemy=30;
        aim.set<uint8_t>(kPart+0x5A8,1);
        const auto r=led(level,turn,aim,30,90,90);
        CHECK(r.why==End::held && !aim.writes && std::abs(r.end-30)<.01f);
        aim.locked=false;aim.set<uint8_t>(kPart+0x5A8,0);aim.set<uint8_t>(kPart+0x5AC,1);
        CHECK(led(level,turn,aim,30,90,90).why==End::held && !aim.writes);
    }
    // Another object, an angle that is something else, a point that makes no sense: with the stick, as before.
    for(int what=0;what<5;++what){
        Level level;Turn turn;Aim aim;
        const auto spoil=[&]{
            if(what==0) aim.set(kPart,kBase+0x37D0328);
            if(what==1) aim.set(kPart+0x1E0,.1f);
            if(what==2) aim.set(kPart+0x1E0,NAN);
            if(what==3) aim.set(kPart+0x180,aim.of<std::array<float,3>>(kPart+0x170));
            if(what==4) aim.set(kCamera+mem::off::AimCam_Part,uintptr_t{0});
        };
        aim.place(40*kDegree,0,5);
        spoil();
        turn.ask();
        turn.update(aim,1);
        CHECK(turn.state()==Turn::State::refused && !aim.writes);
        CHECK(!level.step(1,Hand{},40*kDegree,&turn) && level.step(1.01,Hand{-1,0,0},40*kDegree,&turn)==0.f && turn.state()==Turn::State::asked);
        turn.update(aim,1);
        const auto v=level.step(1.02,Hand{-1,0,0},40*kDegree,&turn);
        CHECK(v && *v<-.5f && level.active() && !turn.wanted());
        CHECK(!level.step(1.03,Hand{-1,0,0},0,&turn) && level.ended()==End::level && level.byStick());
    }
    // What is written does not stay: given up after some updates, and the stick has it.
    {
        Level level;Turn turn;Aim aim;
        aim.deaf=true;
        const auto r=led(level,turn,aim,-50,90,90);
        CHECK(aim.writes>0 && aim.writes<40 && r.why==End::level && r.stick && std::abs(r.end)<1.5f);
    }
    // No update of the game takes it up: the stick, and nothing stays asked for.
    {
        Level level;Turn turn;
        double t=1;
        CHECK(!level.step(t,Hand{},.5f,&turn));
        float v=0;
        int still=0;
        while(v==0.f && still<100){const auto got=level.step(t+=.01,Hand{-1,0,0},.5f,&turn);CHECK(got);v=*got;++still;}
        CHECK(still>9 && still<14 && v<0 && !turn.wanted());
    }
    // The lever, the hand, a menu: taken back at once, wherever it is. The next push goes on from there.
    for(int what=0;what<2;++what){
        Level level;Turn turn;Aim aim;
        aim.place(60*kDegree,0,5);
        double t=1;
        CHECK(!level.step(t,Hand{},elevation(aim),&turn));
        for(int i=0;i<4;++i){CHECK(level.step(t+=.011,Hand{-1,0,0},elevation(aim),&turn)==0.f);turn.update(aim,t);aim.frame(.011f);}
        const float there=aim.up();
        CHECK(there>15 && there<45);
        const auto v=what?level.step(t+=.011,std::nullopt,elevation(aim),&turn):level.step(t+=.011,Hand{-1,0,.6f},elevation(aim),&turn);
        CHECK(!v && level.ended()==(what?End::taken:End::lever) && !turn.wanted());
        const int before=aim.writes;
        for(int i=0;i<20;++i){turn.update(aim,t+=.011);aim.frame(.011f);}
        CHECK(aim.writes==before && std::abs(aim.up()-there)<.6f);
        CHECK(!level.step(t+=.011,Hand{},elevation(aim),&turn) && level.step(t+=.011,Hand{-1,0,0},elevation(aim),&turn)==0.f);
        for(int i=0;i<30;++i){turn.update(aim,t+=.011);aim.frame(.011f);}
        CHECK(std::abs(aim.up())<.05f && turn.state()==Turn::State::level);
    }
    // The boost lays the points anew somewhere else, and a picture that takes long: still there, no step past it.
    {
        Turn turn;Aim aim;
        aim.place(-60*kDegree,1,5);
        turn.ask();
        double t=1;
        for(int i=0;i<4;++i){turn.update(aim,t+=.011);aim.frame(.011f);}
        const auto shift=[&](uintptr_t a){auto v=aim.of<std::array<float,3>>(a);v[0]+=80;v[2]-=30;aim.set(a,v);};
        shift(kPart+0x170);shift(kPart+0x180);
        turn.update(aim,t+=.3);aim.frame(.05f);
        CHECK(std::abs(aim.up())<.05f && turn.state()==Turn::State::going);
        turn.update(aim,t+=.011);
        CHECK(turn.state()==Turn::State::level);
    }
}
void lever(){
    double t=5;
    float up=1;
    // Some pictures with the lever there, the aim on its way down.
    const auto go=[&](Level& l,float at,double seconds){
        bool all=true;
        for(double end=t+seconds;t<end-.001;) all&=l.step(t+=.01,Hand{-1,0,at},up-=.01f).has_value();
        return all;
    };
    const auto begin=[&](Level& l,float at){up=1;return !l.step(t+=.01,Hand{0,0,at},up) && l.step(t+=.01,Hand{-1,0,at},up).has_value();};
    // Pushed on the way: the lever has it, in the same picture, and it stays with the lever.
    for(float to:{.3f,-.2f,1.f}){                              // from .05: more than kMoved away
        Level level;
        CHECK(begin(level,0) && go(level,.05f,.2) && !go(level,to,.01) && level.ended()==End::lever);
        CHECK(!go(level,0,.01) && level.ended()==End::none);
    }
    // The thumb that pushes shakes the lever along: that is no wish. A real push is one from the first picture on.
    Level level;
    CHECK(begin(level,0) && go(level,.3f,.03) && go(level,-.2f,.03) && go(level,.1f,.3) && !go(level,.35f,.01));
    Level early;
    CHECK(begin(early,0) && !go(early,.5f,.01) && early.ended()==End::lever);
    // Held up while the thumb pushes: that is no new wish, nor is letting it go; pushing it again is.
    Level held;
    CHECK(begin(held,.6f) && go(held,.65f,.2) && go(held,.3f,.05) && go(held,0,.05) && !go(held,.25f,.01) && held.ended()==End::lever);
    Level other;
    CHECK(begin(other,.6f) && go(other,.6f,.2) && !go(other,-.2f,.01) && other.ended()==End::lever);
}
void held(){
    // A fixed lock holds the aim: it gives up, soon, and leaves the stick alone.
    Level level;
    Game game;
    game.locked=true;
    double clock=1;
    auto r=push(level,game,30,90,clock);
    CHECK(r.why==End::stuck && r.seconds<.4 && r.turns==0 && std::abs(r.settled-30)<.01f);
    // Free again the next push works, and no wrong speed was learnt.
    game.locked=false;
    r=push(level,game,30,90,clock);
    CHECK(r.why==End::level && std::abs(r.settled)<1.2f);
    // A target assist that is weaker than the stick: level for a moment, then the game has the aim again. No fight.
    game.pull=40;game.enemy=25;
    r=push(level,game,45,90,clock);
    CHECK(r.why==End::level && r.turns==0 && std::abs(r.settled-25)<1);
    // One that is stronger: given up.
    game.pull=200;
    r=push(level,game,25,90,clock);
    CHECK(r.why==End::stuck && std::abs(r.settled-25)<1);
    // The aim moves the other way whatever the stick says: not longer than that.
    Level lost;
    double t=1;
    float up=.2f;
    CHECK(!lost.step(t,Hand{},up));
    int frames=0;
    while(lost.step(t+=1./90,Hand{-1,0,0},up+=.01f)) ++frames;
    CHECK(frames<40 && lost.ended()==End::stuck);
    // A picture that took long, or a clock that stands: no value out of the range, no wrong speed.
    Level slow;
    CHECK(!slow.step(1,Hand{},.5f) && slow.step(1.01,Hand{-1,0,0},.5f) && slow.step(1.01,Hand{-1,0,0},.5f) && slow.step(1.2,Hand{-1,0,0},.3f));
    CHECK(slow.fullTilt()>91*kDegree && slow.fullTilt()<93*kDegree);
}
}
int main(){
    levels();once();sides();views();direct();leans();unfit();lever();held();
    std::puts("aim_level OK: 5 camera speeds, 5 frame rates, left for the aim and right for the view, once for a push, the lever first, fixed lock and assist");
}
