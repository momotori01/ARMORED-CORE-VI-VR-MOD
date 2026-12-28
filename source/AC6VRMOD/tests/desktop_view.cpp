// The cockpit on the monitor (src/desktop_view.hpp): the aim stands still in the window, whatever the seat does.
#include "../src/desktop_view.hpp"
#include "../src/hud_stage.hpp"
#include "../src/pad.hpp"
#include <array>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
using namespace ac6;
#define CHECK(...) do{ if(!(__VA_ARGS__)){ std::printf("line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1);} }while(0)
static bool near_(float a,float b,float e=1e-3f){return std::abs(a-b)<=e;}
static Camera turned(float yaw,float pitch,float roll){
    const auto about=[](Vec v,Vec k,float a){return plus(plus(scale(v,std::cos(a)),scale(cross(k,v),std::sin(a))),scale(k,dot(k,v)*(1-std::cos(a))));};
    Camera c;
    for(auto [k,a]:{std::pair{Vec{0,1,0},yaw},{c.right,0.f}}) for(Vec* v:{&c.right,&c.up,&c.forward}) *v=about(*v,k,a);
    const Vec r=c.right;for(Vec* v:{&c.up,&c.forward}) *v=about(*v,r,-pitch);
    const Vec f=c.forward;for(Vec* v:{&c.right,&c.up}) *v=about(*v,f,roll);
    c.position={100,20,-300};
    return c;
}
// BACKLOG 63: up and down either way, and the stick that is twisted. The thumb's stick comes back out of the hand.
template<class L> void rightStick(L levers,const XrPosef& level){
    using namespace ac6::desktop;
    if constexpr(requires{levers.select(true,true);levers.lookReversed;}){
        // A seat that is turned and leans: the sums are the seat's own.
        XrPosef seat=level;
        seat.orientation={std::cos(.4f)*std::sin(.15f),std::sin(.4f)*std::cos(.15f),-std::sin(.4f)*std::sin(.15f),std::cos(.4f)*std::cos(.15f)};
        for(int mode=0;mode<8;++mode){
            levers.select((mode&1)!=0,(mode&2)!=0);
            levers.lookReversed=(mode&4)!=0;
            levers.clear();
            XINPUT_GAMEPAD pad{};
            const auto step=[&]{
                const auto h=holding(1,pad,levers,seat);
                levers.side[1].update(h,grips[1],seat,false);
            };
            step();step();step();
            CHECK(levers.side[1].latched && levers.side[1].axis.x==0 && levers.side[1].axis.y==0);
            for(int i=-4;i<=4;++i) for(int j=-4;j<=4;++j){
                const float x=i*.24f,y=j*.24f,n=std::sqrt(x*x+y*y),part=n>.1f?std::min(1.f,(n-.1f)/.85f)/n:0.f;
                pad.sThumbRX=SHORT(x*32767);pad.sThumbRY=SHORT(y*32767);
                step();
                const auto a=levers.side[1].axis;
                CHECK(levers.side[1].latched && near_(a.x,x*part,.01f));
                // Up for the player is up for the stick, whatever the game makes of a thumb's stick.
                const float up=levers.lookReversed?-y:y;
                CHECK(near_(a.y,(levers.pushUp?up:-up)*part,.01f) && near_(thumbFor(levers,up),y));
                CHECK(near_(levers.side[1].turn(),levers.twist?a.x*25*.0174532925f:0.f));
            }
        }
        std::puts("right stick: pushed or pulled, tilted or twisted");
    }else{
        CHECK(!thumbUpPulls(levers) && thumbFor(levers,.5f)==.5f);
        std::puts("right stick: as the thumb's (no BACKLOG 63 here)");
    }
}
// What the HUD shows at times, out of the game's memory as its code has it.
struct Game final:mem::Memory {
    static constexpr uintptr_t start=0x140000000;
    std::map<uintptr_t,uint8_t> bytes;
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i){const auto b=bytes.find(a+i);if(b==bytes.end()) return false;static_cast<uint8_t*>(out)[i]=b->second;}
        return true;
    }
    bool write(uintptr_t,const void*,size_t) const noexcept override {return false;}
    uintptr_t base() const noexcept override {return start;}
    template<class T> void set(uintptr_t a,T v){for(size_t i=0;i<sizeof v;++i) bytes[a+i]=reinterpret_cast<const uint8_t*>(&v)[i];}
};
void onHudParts(){
    using namespace desktop;
    namespace off=desktop::off;
    namespace rva=desktop::rva;
    Game m;
    CHECK(onHud(m)==OnHud{} && !hudKnown(m));                       // nothing there to be read
    for(const auto& s:kHudSites) for(size_t i=0;i<s.size;++i) m.set(Game::start+s.rva+i,s.bytes[i]);
    CHECK(hudKnown(m));
    constexpr uintptr_t talk=0x20000000,radio=0x20010000,says=0x20020000,fe=0x20030000,data=0x20040000;
    m.set(Game::start+rva::Talk,talk);m.set(talk+off::Talk_Mission,uintptr_t{});
    m.set(Game::start+rva::FeMan,fe);m.set(fe+off::Fe_Data,data);
    m.set(data+off::Data_Seconds,int32_t{-1});
    for(uint32_t i=0;i<3;++i) m.set(fe+off::Fe_Bosses+i*off::Fe_BossStep,int32_t{-1});
    CHECK(onHud(m)==OnHud{});                                       // the garage: no script speaks
    m.set(talk+off::Talk_Mission,radio);m.set(radio,says);
    m.set(says+off::Say_Text,int32_t{});m.set(says+off::Say_Shown,uint8_t{});
    CHECK(onHud(m)==OnHud{});
    m.set(says+off::Say_Text,int32_t{100120});
    CHECK(onHud(m)==OnHud{});                                       // captions are off in the game's settings
    m.set(says+off::Say_Shown,uint8_t{1});
    CHECK((onHud(m)==OnHud{true,false,false}));
    // The fight's own radio has a part of its own, and so has each speaker of the talk scripts: those show in the manager's mark.
    constexpr uintptr_t fight=0x20050000;
    const auto radioSays=[&](int32_t text){m.set(says+off::Say_Text,text);};
    radioSays(0);
    m.set(talk+off::Talk_Battle,fight);m.set(fight+off::Say_Who,int32_t{-1});m.set(fight+off::Say_Text,int32_t{});m.set(fight+off::Say_Shown,uint8_t{1});
    CHECK(onHud(m)==OnHud{});
    m.set(fight+off::Say_Text,int32_t{200310});
    CHECK((onHud(m)==OnHud{true,false,false}));
    m.set(fight+off::Say_Shown,uint8_t{});
    CHECK(onHud(m)==OnHud{});
    m.set(fight+off::Say_Text,int32_t{});
    for(const int32_t who:{-1,0,77}){                               // whatever number the radio has: its old mark is nobody's speech
        m.set(says+off::Say_Who,who);m.set(talk+off::Talk_Last,who);m.set(talk+off::Talk_Shown,uint8_t{1});
        CHECK(onHud(m)==OnHud{});
    }
    m.set(talk+off::Talk_Last,int32_t{1050010});
    CHECK((onHud(m)==OnHud{true,false,false}));                     // a talk script speaks
    m.set(talk+off::Talk_Shown,uint8_t{});
    CHECK(onHud(m)==OnHud{});                                       // without captions
    radioSays(100120);
    CHECK((onHud(m)==OnHud{true,false,false}));
    m.set(data+off::Data_Seconds,int32_t{0});
    CHECK((onHud(m)==OnHud{true,true,false}));
    m.set(says+off::Say_Text,int32_t{});m.set(fe+off::Fe_Bosses+2*off::Fe_BossStep,int32_t{30010});
    CHECK((onHud(m)==OnHud{false,true,true}));
    m.bytes.erase(Game::start+kHudSites[2].rva+3);
    CHECK(!hudKnown(m));                                            // another version of the game
    // Half a second longer than its data, and at once when it comes.
    Lingers l;
    CHECK(l.at({},1000)==OnHud{} && l.at({true,false,false},1010).speech && l.at({},1500).speech && !l.at({},1511).speech && !l.at({},1512).time);
    CHECK(l.at({false,true,true},2000)==(OnHud{false,true,true}) && l.at({false,true,false},2499)==(OnHud{false,true,true}) && l.at({false,true,false},2500)==(OnHud{false,true,false}));
}

int main(){
    onHudParts();
    using namespace desktop;
    CHECK(Framing::parse(nullptr).height==60 && Framing::parse(L"70,40,80").height==70 && near_(Framing::parse(L"70,40,80").aim,.4f));
    // The stage of the game's HUD: all of a 16:9 window, else the largest 16:9 in its middle.
    for(const auto& [w,h,wide,high]:{std::array{1280,720,1280,720},{1920,1080,1920,1080},{3840,2160,3840,2160},{1366,768,1366,768},{1360,768,1360,768},
                                     {1280,800,1280,720},{1920,1200,1920,1080},{2560,1600,2560,1440},{1680,1050,1680,945},
                                     {2560,1080,1920,1080},{3440,1440,2560,1440},{5120,1440,2560,1440}}){
        const auto s=HudStage::of(uint32_t(w),uint32_t(h));
        CHECK(std::abs(s.width-wide)<.6f && std::abs(s.height-high)<.6f);
        CHECK(std::abs(s.left*2+s.width-w)<.01f && std::abs(s.top*2+s.height-h)<.01f && s.left>=0 && s.top>=0);
    }
    CHECK(Framing::parse(L"60,37,74,110").widest==110 && Framing::parse(L"60,37,74,190").widest==130 && Framing::parse(L"60,37,74").widest==130);
    CHECK(Framing::parse(L"70,40").height==60 && Framing::parse(L"0,0,0").height==60 && Framing::parse(L"x").hud==0);
    CHECK(Framing::parse(L"70,40,0").height==70 && Framing::parse(L"70,40,0").hud==0 && Framing::parse(L"70,40,20").height==60);
    const auto turns=framings(L"50,37,70/60,37,74/70,38,80");
    CHECK(turns.count==3 && turns.all[0].height==50 && turns.all[1].height==60 && near_(turns.all[2].aim,.38f) && turns.all[2].height==70);
    CHECK(framings(nullptr).count==1 && framings(L"").count==1 && framings(L"70,40,80").count==1 && framings(L"70,40,80").all[0].height==70);
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> any(-1,1);
    for(const float aspect:{16.f/9,16.f/10,4.f/3,21.f/9,32.f/9}) for(const Framing f:{Framing{},Framing{50,.37f},Framing{75,.42f,.8f}}){
        const auto half=f.half(aspect);
        CHECK(near_(half.x,half.y*aspect) && 2*57.2958f*std::atan(half.x)<=130.1f && 2*57.2958f*std::atan(half.y)<=f.height+.01f);
        // Sixty degrees from top to bottom in every shape up to 32:9: all of the instruments are in the window.
        if(aspect<1.8f || f.height<=60) CHECK(near_(2*57.2958f*std::atan(half.y),f.height,.01f));
        for(int n=0;n<400;++n){
            const Camera seat=turned(3*any(rng),.9f*any(rng),.5f*any(rng));
            const Camera game=turned(3*any(rng),1.3f*any(rng),0);
            const Vec aims=sight(game);
            CHECK(near_(dot(aims,aims),1) && near_(std::asin(aims.y)-std::asin(game.forward.y),sightUp,2e-3f));
            const auto turn=look(seat,aims,f.below(aspect));
            if(!turn){CHECK(std::abs(dot(seat.up,aims))>.99f);continue;}
            XrView eyes[2];
            place(eyes,*turn,aspect,f);
            CHECK(valid(eyes[0]) && valid(eyes[1]));
            Seat s;
            s.settle();
            Limits limits;
            const auto pair=s.locate(1000+n,seat,eyes,aspect,limits);
            CHECK(pair);
            const Eye& e=pair->eye[0];
            // Exactly in the seat, and the aim at its place in the window.
            const Vec off=minus(e.camera.position,seat.position);
            CHECK(dot(off,off)<1e-8f);
            const auto at=e.project(plus(e.optical.position,scale(aims,500)));
            CHECK(at && near_(at->x,.5f) && near_(at->y,f.aim));
            // The picture's sides are level in the cabin: no roll against the seat.
            CHECK(std::abs(dot(e.optical.right,seat.up))<2e-3f);
            if(std::abs(dot(aims,seat.up))<.96f) CHECK(dot(e.optical.up,seat.up)>0); // not almost straight down
            // The game renders just this view: the picture goes over one to one.
            CHECK(near_(pair->tanY,half.y,2e-4f) && near_(pair->tanX,half.x,4e-4f));
            const auto& w=e.warp;
            for(float u:{0.f,.5f,1.f}) for(float v:{0.f,.5f,1.f}){
                const float z=w[2]+u*w[6]+v*w[10];
                CHECK(near_((w[0]+u*w[4]+v*w[8])/z,u,3e-4f) && near_((w[1]+u*w[5]+v*w[9])/z,v,3e-4f));
            }
            CHECK(near_(pair->panel.orientation.w,1) && near_(pair->panel.position.z,-2));
        }
        // Straight ahead with the seat level: the eye looks `below` down.
        const auto level=look(Camera{},{0,0,1},f.below(aspect));
        const Vec ahead=rotate(*level,{0,0,-1});
        CHECK(near_(ahead.x,0) && near_(std::asin(-ahead.y),f.below(aspect)) && ahead.z<0);
        CHECK(!look(Camera{},{0,1,0},.1f) && !look(Camera{},{NAN,0,1},.1f) && !look(Camera{},{},.1f));
        // The game's circle, at rest at line 517.24 of 1080, is on the aim, and the HUD keeps its shape.
        constexpr float view=.7853982f;
        const auto g=hudGrid(false,aspect,view,f);
        const Vec mid=mirror::through(g,.5f,f.aim);
        CHECK(near_(mid.x,.5f) && near_(mid.y,517.24f/1080,1e-4f) && near_(mid.z,1) && near_(g[0],g[4]));
        CHECK(near_(hudGrid(true,aspect,view,f)[0],1) && !pins(true,aspect,{true,true,true},f).count && hudGrid(false,aspect,0,f)==g && hudGrid(false,aspect,NAN,f)==g);
        // An enemy a few degrees beside the aim: the circle that the game has moved to it is on it in the window too. In a boost as
        // well, and wherever the game rests its circle: one degree above its middle or none (y = -sightUp).
        if(f.hud==0) for(const float wide:{view,1.f}) for(float x:{-.07f,0.f,.07f}) for(float y:{-.05f,-sightUp,0.f,.05f}){
            const Camera game;
            const Vec enemy=plus(game.forward,plus(scale(game.right,x),scale(game.up,y+sightUp)));
            XrView eyes[2];
            place(eyes,*look(Camera{},sight(game),f.below(aspect)),aspect,f);
            Seat s;
            s.settle();
            const auto pair=s.locate(1,Camera{},eyes,aspect,Limits{});
            CHECK(pair);
            const auto at=pair->eye[0].project(plus(pair->eye[0].optical.position,scale(enemy,500)));
            CHECK(at);
            const Vec there=mirror::through(hudGrid(false,aspect,wide,f),at->x,at->y);
            const float across=std::tan(.5f*wide);
            CHECK(near_(there.x,.5f+.5f*x/across/aspect,.004f) && near_(there.y,.5f-.5f*(y+sightUp)/across,.006f));
        }
        // What is to be read stands at the game's place, in one piece; the compass between the circle's arcs and the desk. The parts
        // that are there only at times change nothing about the others.
        const auto stage=HudStage::of(uint32_t(std::lround(aspect*1080)),1080);
        const auto p=pins(false,aspect,{},f);
        for(int times=0;times<8;++times){
            const OnHud on{(times&1)!=0,(times&2)!=0,(times&4)!=0};
            const auto q=pins(false,aspect,on,f);
            CHECK(q.count==5u+on.speech+on.time+on.boss && q.count<=mirror::Pins::most && q.lift==p.lift && q.lift>=0);
            CHECK(q.part[0]==p.part[0] && q.part[3]==p.part[3] && q.part[q.count-1]==p.part[p.count-1]);
            for(unsigned i=0;i<q.count;++i){
                const auto& a=q.part[i];
                CHECK(a[0]>=-1e-4f && a[1]>=-1e-4f && a[2]<=1.0001f && a[3]<=1.0001f && a[0]<a[2] && a[1]<a[3]);
                for(unsigned k=0;k<i;++k) CHECK(a[0]>=q.part[k][2]-1e-5f || a[2]<=q.part[k][0]+1e-5f || a[1]>=q.part[k][3]-1e-5f || a[3]<=q.part[k][1]+1e-5f);
            }
            // Of 1920x1080, as in the game's layout: a corner and its opposite are in the same part or in parts that touch.
            const auto kept=[&](float l,float t,float r,float b){
                int in=0,all=0;
                for(float x=l;x<=r;x+=4) for(float y=t;y<=b;y+=2){
                    const float u=(stage.left+x/1920*stage.width)/(aspect*1080),v=(stage.top+y/1080*stage.height)/1080;
                    ++all;
                    for(unsigned i=0;i<q.count;++i) in+=u>=q.part[i][0] && u<q.part[i][2] && v>=q.part[i][1] && v<q.part[i][3];
                }
                return in==all?1:in?0:-1;       // whole, cut, not at all
            };
            CHECK(kept(592,112,1328,144)==(on.speech?1:-1) && kept(460,146,1460,212)==(on.speech?1:on.time?0:-1));   // who speaks, two full lines
            CHECK(kept(860,193,1060,240)==(on.time?1:on.speech?0:-1));                                              // what is left of the time
            CHECK(kept(676,9,1240,104)==(on.boss?1:-1) && kept(90,9,1830,104)==(on.boss?1:-1));                     // one boss, three of them
        }
        const auto place_=[&](float x,float y,unsigned part){    // of 1280x720, as in the recorded pictures
            const float u=(stage.left+x/1280*stage.width)/(aspect*1080),v=(stage.top+y/720*stage.height)/1080;
            for(unsigned i=0;i<p.count;++i) if(u>=p.part[i][0] && u<p.part[i][2] && v>=p.part[i][1] && v<p.part[i][3]) return i==part;
            return part==9;
        };
        CHECK(place_(41,113,0) && place_(290,130,0));
        CHECK(place_(37,204,1) && place_(20,344,1) && place_(62,386,1) && place_(62,478,2) && place_(24,406,2) && place_(236,487,2) && place_(285,433,2));
        CHECK(place_(1216,204,3) && place_(1270,344,3) && place_(1255,478,3));
        CHECK(place_(298,695,4) && place_(982,695,4) && place_(334,676,4) && place_(945,660,4) && place_(457,652,4));
        CHECK(place_(640,253,9) && place_(640,458,9) && place_(528,345,9) && place_(752,345,9) && place_(100,600,9) && place_(1050,630,9));
        // The red warning, the arcs of a target as high as the circle goes, and TARGET ASSIST around the circle go with it. With
        // nobody speaking, no limit and no boss, all of the upper middle does.
        CHECK(place_(521,156,9) && place_(760,178,9) && place_(640,161,9) && place_(312,480,9) && place_(360,130,9) && place_(900,112,9));
        CHECK(place_(545,75,9) && place_(735,107,9) && place_(640,30,9));
        const float bottom=p.part[4][3]-p.lift,top=p.part[4][1]-p.lift;
        const float desk=.5f+.5f*std::tan(15.9f*.0174532925f-f.below(aspect))/f.half(aspect).y;
        const float arcs=((stage.top+458.f/720*stage.height)/1080-g[5])/g[4];
        CHECK(p.lift==0 || (bottom<desk && bottom>desk-.03f));
        if(f.height==60) CHECK(top>arcs && bottom<desk);
    }
    // The hands: open for one frame, closed, and then the sticks go with the pad's.
    const XrPosef panel{{0,0,0,1},{0,0,-2}};
    XINPUT_GAMEPAD pad{};
    Levers levers;
    levers.clear();
    const auto step=[&]{
        HandInput h[2];
        for(int i=0;i<2;++i){
            h[i]=holding(i,pad,levers,panel);
            levers.side[i].update(h[i],grips[i],panel,false);
        }
    };
    step();CHECK(!levers.side[0].latched);
    step();CHECK(levers.side[0].latched && levers.side[1].latched && levers.side[0].axis.x==0);
    pad.sThumbLX=32767;pad.sThumbRY=-32768;
    step();CHECK(near_(levers.side[0].axis.x,1,.02f) && near_(levers.side[0].axis.y,0) &&
                 near_(levers.side[1].axis.y,thumbUpPulls(levers)?1.f:-1.f,.02f));
    pad={};pad.sThumbLX=1500;pad.bRightTrigger=255;pad.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_DPAD_LEFT;
    step();CHECK(levers.side[0].axis.x==0 && levers.side[0].latched);
    const auto l=holding(0,pad,levers,panel),r=holding(1,pad,levers,panel);
    CHECK(l.secondary && !l.primary && !r.primary && !r.secondary && l.stick.x==-1 && r.trigger==1 && l.trigger==0);
    pad.wButtons=XINPUT_GAMEPAD_A;     // the picture's thumbs lie where a hand would press for the same
    CHECK(!holding(0,pad,levers,panel).primary && holding(1,pad,levers,panel).primary && !holding(1,pad,levers,panel).secondary);
    // And the left thumb goes to where a hand has the same: the scan is up, the repair kit down (BACKLOG 182).
    for(const WORD one:{WORD(XINPUT_GAMEPAD_DPAD_UP),WORD(XINPUT_GAMEPAD_DPAD_DOWN)}){
        pad={};pad.wButtons=one;
        Buttons thumbs[2]{};
        thumbs[0].stick=holding(0,pad,levers,panel).stick;
        CHECK(thumbs[0].stick.y==(one==XINPUT_GAMEPAD_DPAD_DOWN?1.f:-1.f) && typeA(levers,thumbs).wButtons==one);
    }
    rightStick(levers,panel);
    std::puts("desktop view: aim, seat, picture, HUD and hands");
    return 0;
}
