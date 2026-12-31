// Every button of every supported controller, from the runtime's paths to the pad
// the game reads: on the levers, off them, in the game's menus, and with a runtime
// that refuses some of the controls. The real Display on the scripted OpenXR runtime
// of seat_runtime.cpp. Prints the table of docs/controllers.md.
//
//   controllers_test <cockpit.ac6mesh> <scratch dir>
#include "pad_delivery.hpp"
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain
#include <set>

// The milliseconds the display reads (GetTickCount64), through this program's own import. A Clock holds them still, and only
// the test moves them on: a picture of the software renderer takes as long as the PC likes.
extern "C" extern decltype(&GetTickCount64) __imp_GetTickCount64;
struct Clock {
    static inline decltype(&GetTickCount64) pc{};
    static inline ULONGLONG held{},ahead{};     // never back
    static ULONGLONG WINAPI ticks(){return held?held:pc()+ahead;}
    Clock(){
        if(!pc){
            pc=__imp_GetTickCount64;
            DWORD was{};
            CHECK(VirtualProtect(&__imp_GetTickCount64,sizeof pc,PAGE_READWRITE,&was));
            __imp_GetTickCount64=ticks;
            CHECK(VirtualProtect(&__imp_GetTickCount64,sizeof pc,was,&was));
        }
        held=ticks();
    }
    ~Clock(){const auto at=held,now=pc()+ahead;held=0;if(at>now) ahead+=at-now;}
    void pass(ULONGLONG ms){held+=ms;}
};

namespace {
constexpr const char* sides[]={"/user/hand/left","/user/hand/right"};
// OpenXR 1.0, section 6.4: what each profile has. Typed from the specification, not
// from controllers.hpp, so a wrong path cannot pass here and fail on a headset.
const std::map<std::string,std::pair<std::vector<std::string>,std::vector<std::string>>> known{
    {"/interaction_profiles/valve/index_controller",{
        {"/input/a/click","/input/b/click","/input/squeeze/force","/input/squeeze/value","/input/trigger/value","/input/trigger/touch","/input/thumbstick",
         "/input/thumbstick/click","/input/thumbstick/touch","/input/trackpad/touch","/input/a/touch","/input/b/touch","/input/trackpad/force","/input/grip/pose","/output/haptic"},{}}},
    {"/interaction_profiles/oculus/touch_controller",{
        {"/input/squeeze/value","/input/trigger/value","/input/trigger/touch","/input/thumbstick","/input/thumbstick/click",
         "/input/thumbstick/touch","/input/thumbrest/touch","/input/grip/pose","/output/haptic"},
        {"L/input/x/touch","L/input/y/touch","R/input/a/touch","R/input/b/touch","L/input/x/click","L/input/y/click","L/input/menu/click","R/input/a/click","R/input/b/click"}}},
    {"/interaction_profiles/microsoft/motion_controller",{
        {"/input/menu/click","/input/squeeze/click","/input/trigger/value","/input/thumbstick","/input/thumbstick/click",
         "/input/trackpad","/input/trackpad/click","/input/grip/pose","/output/haptic"},{}}},
    {"/interaction_profiles/htc/vive_controller",{
        {"/input/menu/click","/input/squeeze/click","/input/trigger/value","/input/trackpad","/input/trackpad/click",
         "/input/grip/pose","/output/haptic"},{}}},
};
bool exists(const std::string& profile,const std::string& path){
    const auto& [both,one]=known.at(profile);
    const bool left=path.rfind(sides[0],0)==0;
    const std::string rest=path.substr(std::strlen(sides[left?0:1]));
    return std::find(both.begin(),both.end(),rest)!=both.end() ||
           std::find(one.begin(),one.end(),(left?"L":"R")+rest)!=one.end();
}

using Set=std::vector<std::pair<const char*,XrVector2f>>;
struct Press {
    const char* what;   // the pilot's words
    Set set;            // controls below /user/hand/<side>
    const char* lever[2];  // the AC, left and right hand
    XINPUT_GAMEPAD pad[2]; // and what the game reads for it
};
XINPUT_GAMEPAD key(WORD b){XINPUT_GAMEPAD p{};p.wButtons=b;return p;}
XINPUT_GAMEPAD pull(int i){XINPUT_GAMEPAD p{};(i?p.bRightTrigger:p.bLeftTrigger)=255;return p;}
XINPUT_GAMEPAD lean(int i,SHORT x,SHORT y){
    XINPUT_GAMEPAD p{};
    (i?p.sThumbRX:p.sThumbLX)=x;(i?p.sThumbRY:p.sThumbLY)=y;
    return p;
}
constexpr SHORT full=32767;
constexpr XrVector2f on{1,0},up{0,1},down{0,-1},left{-1,0},right{1,0};
constexpr const char *stick="/input/thumbstick",*touchpad="/input/trackpad",*pressed="/input/trackpad/click",
                     *menu="/input/menu/click",*trigger="/input/trigger/value";
bool same(const XINPUT_GAMEPAD& a,const XINPUT_GAMEPAD& b){return !std::memcmp(&a,&b,sizeof(a));}
std::string text(const XINPUT_GAMEPAD& p){
    std::string s;
    auto add=[&](bool x,const char* n){if(x) s+=(s.empty()?"":"+")+std::string(n);};
    const std::pair<WORD,const char*> names[]{{XINPUT_GAMEPAD_A,"A"},{XINPUT_GAMEPAD_B,"B"},{XINPUT_GAMEPAD_X,"X"},{XINPUT_GAMEPAD_Y,"Y"},
        {XINPUT_GAMEPAD_LEFT_SHOULDER,"LB"},{XINPUT_GAMEPAD_RIGHT_SHOULDER,"RB"},{XINPUT_GAMEPAD_LEFT_THUMB,"L3"},{XINPUT_GAMEPAD_RIGHT_THUMB,"R3"},
        {XINPUT_GAMEPAD_START,"START"},{XINPUT_GAMEPAD_BACK,"BACK"},{XINPUT_GAMEPAD_DPAD_UP,"UP"},{XINPUT_GAMEPAD_DPAD_DOWN,"DOWN"},
        {XINPUT_GAMEPAD_DPAD_LEFT,"LEFT"},{XINPUT_GAMEPAD_DPAD_RIGHT,"RIGHT"}};
    for(auto& [b,n]:names) add(p.wButtons&b,n);
    add(p.bLeftTrigger,"LT");add(p.bRightTrigger,"RT");
    add(p.sThumbLX || p.sThumbLY,"LS");add(p.sThumbRX || p.sThumbRY,"RS");
    return s.empty()?"-":s;
}
// The levers. Same words and same result on every controller, only the place differs.
std::vector<Press> levers(const std::string& profile){
    const bool index=profile.find("index")!=profile.npos,touch=profile.find("oculus")!=profile.npos,
               vive=profile.find("vive")!=profile.npos;
    const auto shoulder=std::array{key(XINPUT_GAMEPAD_LEFT_SHOULDER),key(XINPUT_GAMEPAD_RIGHT_SHOULDER)};
    const auto jump=std::array{key(XINPUT_GAMEPAD_X),key(XINPUT_GAMEPAD_A)};
    const auto assist=std::array{key(XINPUT_GAMEPAD_LEFT_THUMB),key(XINPUT_GAMEPAD_RIGHT_THUMB)};
    std::vector<Press> out;
    auto add=[&](const char* what,Set set,std::array<const char*,2> lever,std::array<XINPUT_GAMEPAD,2> pad){
        out.push_back({what,std::move(set),{lever[0],lever[1]},{pad[0],pad[1]}});
    };
    const std::array ac{"left shoulder","right shoulder"},move{"quick boost","jump"},press{"assault boost","target assist"};
    add("trigger",{{trigger,on}},{"left arm","right arm"},{pull(0),pull(1)});
    if(index){
        add("A",{{"/input/a/click",on}},move,jump);
        add("B",{{"/input/b/click",on}},ac,shoulder);
    }else if(touch){
        out.push_back({"X",{{"/input/x/click",on}},{move[0],nullptr},{jump[0],{}}});
        out.push_back({"Y",{{"/input/y/click",on}},{ac[0],nullptr},{shoulder[0],{}}});
        out.push_back({"A",{{"/input/a/click",on}},{nullptr,move[1]},{{},jump[1]}});
        out.push_back({"B",{{"/input/b/click",on}},{nullptr,ac[1]},{{},shoulder[1]}});
    }else{
        add("pad lower",{{touchpad,{.1f,-.8f}},{pressed,on}},move,jump);
        add("pad upper",{{touchpad,{.1f,.8f}},{pressed,on}},ac,shoulder);
    }
    if(vive) add("pad centre",{{touchpad,{.1f,.1f}},{pressed,on}},press,assist);
    else add("stick press",{{"/input/thumbstick/click",on}},press,assist);
    // On a wand's right pad the sides belong to its upper half.
    const auto side=vive?key(XINPUT_GAMEPAD_RIGHT_SHOULDER):XINPUT_GAMEPAD{};
    const char* sideWord=vive?"right shoulder":"";
    const std::array<XINPUT_GAMEPAD,2> dirs[]{{key(XINPUT_GAMEPAD_DPAD_DOWN),key(XINPUT_GAMEPAD_B)},{key(XINPUT_GAMEPAD_DPAD_UP),key(XINPUT_GAMEPAD_Y)},
        {key(XINPUT_GAMEPAD_DPAD_LEFT),side},{key(XINPUT_GAMEPAD_DPAD_RIGHT),side}};
    const std::array<const char*,2> names[]{{"scan","boost"},{"repair kit","shift, access"},{"choose left",sideWord},{"choose right",sideWord}};
    const XrVector2f to[]{up,down,left,right};
    const char* words[]{"stick up","stick down","stick left","stick right"};
    const char* wand[]{"menu + pad upper","menu + pad lower","pad left","pad right"};
    for(int k=0;k<4;++k){
        Set set=vive?Set{{touchpad,{to[k].x*.8f,to[k].y*.8f}},{pressed,on}}:Set{{stick,to[k]}};
        if(vive && k<2) set.insert(set.begin(),{menu,on});
        add(vive?wand[k]:words[k],set,names[k],dirs[k]);
    }
    return out;
}
std::vector<Press> menus(const std::string& profile){
    const bool index=profile.find("index")!=profile.npos,touch=profile.find("oculus")!=profile.npos,
               vive=profile.find("vive")!=profile.npos;
    std::vector<Press> out;
    auto add=[&](const char* what,Set set,XINPUT_GAMEPAD l,XINPUT_GAMEPAD r){out.push_back({what,std::move(set),{"",""},{l,r}});};
    add("trigger",{{trigger,on}},pull(0),pull(1));
    const char* grip=index?"/input/squeeze/force":touch?"/input/squeeze/value":"/input/squeeze/click";
    add(index?"firm grip":"grip",{{grip,on}},key(XINPUT_GAMEPAD_LEFT_SHOULDER),key(XINPUT_GAMEPAD_RIGHT_SHOULDER));
    if(index){
        add("A",{{"/input/a/click",on}},key(XINPUT_GAMEPAD_X),key(XINPUT_GAMEPAD_A));
        add("B",{{"/input/b/click",on}},key(XINPUT_GAMEPAD_Y),key(XINPUT_GAMEPAD_B));
        add("trackpad press",{{"/input/trackpad/force",on}},key(XINPUT_GAMEPAD_BACK),key(XINPUT_GAMEPAD_START));
    }else if(touch){
        add("X",{{"/input/x/click",on}},key(XINPUT_GAMEPAD_X),{});
        add("Y",{{"/input/y/click",on}},key(XINPUT_GAMEPAD_Y),{});
        add("A",{{"/input/a/click",on}},{},key(XINPUT_GAMEPAD_A));
        add("B",{{"/input/b/click",on}},{},key(XINPUT_GAMEPAD_B));
        add("menu",{{menu,on}},key(XINPUT_GAMEPAD_START),{});
    }else{
        add("menu",{{menu,on}},key(XINPUT_GAMEPAD_BACK),key(XINPUT_GAMEPAD_START));
        add("pad up",{{touchpad,{0,.8f}},{pressed,on}},key(XINPUT_GAMEPAD_DPAD_UP),key(XINPUT_GAMEPAD_Y));
        add("pad down",{{touchpad,{0,-.8f}},{pressed,on}},key(XINPUT_GAMEPAD_DPAD_DOWN),key(XINPUT_GAMEPAD_A));
        add("pad left",{{touchpad,{-.8f,0}},{pressed,on}},key(XINPUT_GAMEPAD_DPAD_LEFT),key(XINPUT_GAMEPAD_X));
        add("pad right",{{touchpad,{.8f,0}},{pressed,on}},key(XINPUT_GAMEPAD_DPAD_RIGHT),key(XINPUT_GAMEPAD_B));
        add("pad centre",{{touchpad,{0,0}},{pressed,on}},{},key(XINPUT_GAMEPAD_A));
    }
    if(!vive){
        add("stick press",{{"/input/thumbstick/click",on}},key(XINPUT_GAMEPAD_LEFT_THUMB),key(XINPUT_GAMEPAD_RIGHT_THUMB));
        add("stick",{{stick,{1,0}}},lean(0,full,0),lean(1,full,0));
        add("stick up",{{stick,{0,1}}},lean(0,0,full),lean(1,0,full));
    }
    return out;
}

struct Desk : Run {
    std::string profile;
    std::string grip;
    bool force{};
    std::set<std::string> used;
    Desk(Display& x,const ervr::Dx12Frame& b,std::string p):Run{x,b},profile(std::move(p)){
        force=profile.find("index")!=profile.npos;
        grip=force?"/input/squeeze/force":profile.find("oculus")!=profile.npos?"/input/squeeze/value":"/input/squeeze/click";
    }
    void set(int i,const Set& s,bool to){
        for(const auto& [control,value]:s){
            const auto path=std::string(sides[i])+control;
            // Who pulls it touches it.
            if(const auto felt=std::string(sides[i])+"/input/trigger/touch";std::string(control)=="/input/trigger/value" && exists(profile,felt)){
                if(to){rig.raw[felt]={1,0};used.insert(felt);}
                else rig.raw.erase(felt);
            }
            if(!to){rig.raw.erase(path);continue;}
            CHECK(exists(profile,path)); // the controller has this part
            rig.raw[path]=value;
            used.insert(path);
        }
    }
    void squeeze(int i,float v){
        rig.raw[sides[i]+grip]={v,0};used.insert(sides[i]+grip);
        // An Index feels the fingers before they press.
        if(const auto felt=std::string(sides[i])+"/input/squeeze/value";force){rig.raw[felt]={v>0?1.f:0.f,0};used.insert(felt);}
    }
    bool has(int i,const Press& p) const {
        for(const auto& [control,value]:p.set) if(!exists(profile,std::string(sides[i])+control)) return false;
        return true;
    }
    void hands(bool onLevers){for(int i=0;i<2;++i) reach(i,onLevers?grips[i]:Vec{i?.2f:-.2f,.84f,0},0);}
    XINPUT_GAMEPAD pad(){auto p=xr.pad();CHECK(p);return *p;}
    bool holds(int i){
        // A leaning hand is what shows that the lever follows.
        const auto was=hand[i].position;
        hand[i].position.x+=.05f;hand[i].over=asideRight;frame();
        const auto p=pad();
        hand[i].position=was;hand[i].over=notAside;frame();
        if(!i) for(int k=0;k<30;++k){const auto left=xr.pad();if(!left || !(left->sThumbLX || left->sThumbLY)) break;frame();}         // the left one goes on for .3 s (leverfeel::Walk::hold)
        return (i?p.sThumbRX:p.sThumbLX)>8000;
    }
};

// The add-on's Present (addon.cpp) around one frame of the display, and the game's own
// XInputGetState after it. The picture may be a pair, the flat panel or neither.
struct Game {
    enum class Shown {pair,panel,none};
    Desk& d;Display& xr;const ervr::Dx12Frame& f;
    SwitchPulse overlay;
    PadDelivery delivery;
    ULONGLONG now=1000;
    std::optional<Pair> next{};
    bool menu{};                // what followScene() says, between the submission and the next sample
    bool noFlight{};            // and of that menu: the garage or a film
    bool connected{};           // the player's own gamepad
    XINPUT_GAMEPAD own{};
    XINPUT_GAMEPAD late{};      // read after the next sample was taken, before the next picture
    Game(Desk& desk,Display& x,const ervr::Dx12Frame& frame):d(desk),xr(x),f(frame){
        xr.simulatedCheckContext=this;
        xr.simulatedCheck=[](void* self,const HandInput (&h)[2],const Buttons (&b)[2],const Levers& l,const XrPosef& p,
                             const AuxSwitches& a,const Ignition& i,const XINPUT_GAMEPAD* menu,unsigned gloves){
            auto& g=*static_cast<Game*>(self);
            g.overlay.observe(h,b,l,p,g.now,a,i,menu,gloves);
        };
    }
    ~Game(){xr.simulatedCheck=nullptr;}
    void publish(const XINPUT_GAMEPAD* p){delivery.publish(overlay,p,{},0,now,true,true);}
    void begin(){
        auto t=xr.start(1);
        next.reset();
        if(!t) return;
        if(t->recenter) d.seat.recenter();
        Limits limits;limits.home=t->home;
        next=d.seat.locate(t->time,{},t->eyes,1,limits);
        CHECK(next);
        d.panel=next->panel;
    }
    XINPUT_GAMEPAD frame(Shown shown){
        now+=11;
        const bool both=shown==Shown::pair && next;
        if(both) CHECK(xr.copy(f,*next,0) && xr.copy(f,*next,1));
        const bool sent=xr.finish(both?&*next:nullptr,shown==Shown::panel?&f:nullptr);
        CHECK(sent==both);
        const auto pad=xr.pad();
        const bool lost=pad && shown!=Shown::panel && !xr.padStands(sent);
        if(!lost) publish(xr.padStands(sent) && pad?&*pad:nullptr);
        const auto got=read();
        xr.menus(menu,false,menu && noFlight);
        begin();
        if(pad && !xr.pad()) publish(nullptr);
        late=read();
        return got;
    }
    XINPUT_GAMEPAD read(){
        XINPUT_STATE state{};
        if(connected) state.Gamepad=own;
        delivery.read(overlay,state,now,true,connected);
        return state.Gamepad;
    }
};
// Loading pictures, films, the garage's menus and the title are flat, whatever the levers did before.
void flat(Desk& d,Display& xr,const ervr::Dx12Frame& f){
    using Shown=Game::Shown;
    Game g{d,xr,f};
    std::string at="levers";
    auto is=[&](const XINPUT_GAMEPAD& got,const XINPUT_GAMEPAD& want){
        const bool ok=same(got,want);
        if(!ok) std::cerr<<"flat "<<at<<" t="<<g.now<<": "<<text(got)<<" for "<<text(want)<<"\n";
        return ok;
    };
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.hands(true);
    g.begin();
    g.frame(Shown::pair);g.frame(Shown::pair);
    for(int i=0;i<2;++i) d.squeeze(i,1);
    g.frame(Shown::pair);g.frame(Shown::pair);
    d.set(1,{{trigger,on}},true);hand[0].position.x+=.05f;hand[0].over=asideRight;
    g.frame(Shown::pair);
    auto got=g.frame(Shown::pair);
    CHECK(got.bRightTrigger==255 && got.sThumbLX>8000 && g.late.bRightTrigger==255); // firing and walking
    // The panel comes before the game's state is known to be a menu, and the other way round.
    for(int k=0;k<4;++k) CHECK(is(g.frame(Shown::panel),{}));
    CHECK(!xr.leverOutput());
    g.menu=true;
    for(int k=0;k<4;++k) CHECK(is(g.frame(k%2?Shown::none:Shown::panel),{})); // still held: nothing
    d.set(1,{{trigger,on}},false);hand[0].position.x-=.05f;hand[0].over=notAside;
    for(int i=0;i<2;++i) d.squeeze(i,0);
    g.frame(Shown::panel);g.frame(Shown::panel);
    // Every control as in the cabin's menu, and it holds through a frame with no picture at all.
    for(const auto& p:menus(d.profile)) for(int i=0;i<2;++i) if(d.has(i,p)){
        at=p.what+std::string(i?" right":" left");
        d.set(i,p.set,true);
        g.frame(Shown::panel);
        CHECK(is(g.frame(Shown::panel),p.pad[i]) && is(g.late,p.pad[i]));
        CHECK(is(g.frame(Shown::none),p.pad[i]) && is(g.read(),p.pad[i]));
        Clock().pass(300);  // held: a flick of the right stick is the cursor (menu_stick.hpp)
        d.set(i,p.set,false);
        g.frame(Shown::panel);
        CHECK(is(g.frame(Shown::panel),{}) && is(g.late,{}));
    }
    at="own gamepad";
    // The player's own gamepad reads as if no controller were there.
    g.connected=true;
    g.own=lean(0,-20000,12000);g.own.wButtons=XINPUT_GAMEPAD_A;
    for(int k=0;k<3;++k) CHECK(is(g.frame(Shown::panel),g.own));
    g.own={};g.frame(Shown::panel);
    rig.asleep=true;g.frame(Shown::panel);
    g.own=lean(1,5000,-300);g.own.bLeftTrigger=9; // below every threshold, and still not touched
    for(int k=0;k<3;++k) CHECK(is(g.frame(Shown::panel),g.own));
    rig.asleep=false;g.connected=false;g.own={};
    g.frame(Shown::panel);g.frame(Shown::panel);
    at="focus";
    // A headset taken off, or a hole in the tracking, lets go. Nothing comes back by itself.
    d.set(1,{{trigger,on}},true);
    g.frame(Shown::panel);CHECK(g.frame(Shown::panel).bRightTrigger==255);
    xr.simulatedKeys[0]=false;g.frame(Shown::panel);
    CHECK(is(g.frame(Shown::panel),{}));
    xr.simulatedKeys[0]=true;g.frame(Shown::panel);
    CHECK(is(g.frame(Shown::panel),{}));
    d.set(1,{{trigger,on}},false);g.frame(Shown::panel);
    at="cabin again";
    // Back to the cabin with the trigger and both levers' grips held since the panel.
    d.set(1,{{trigger,on}},true);
    for(int i=0;i<2;++i) d.squeeze(i,1);
    g.frame(Shown::panel);CHECK(g.frame(Shown::panel).bRightTrigger==255);
    g.menu=false;g.frame(Shown::panel);
    CHECK(is(g.late,{})); // withdrawn in the same Present that saw the menu close
    for(int k=0;k<3;++k) CHECK(is(g.frame(Shown::panel),{}));
    hand[0].position.x+=.05f;hand[0].over=asideRight;
    for(int k=0;k<5;++k) CHECK(is(g.frame(Shown::pair),{}));
    CHECK(xr.leverOutput());
    hand[0].position.x-=.05f;hand[0].over=notAside;
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.set(1,{{trigger,on}},false);
    g.frame(Shown::pair);g.frame(Shown::pair);
    for(int i=0;i<2;++i) d.squeeze(i,1);
    g.frame(Shown::pair);g.frame(Shown::pair);
    d.set(1,{{trigger,on}},true);g.frame(Shown::pair);
    CHECK(g.frame(Shown::pair).bRightTrigger==255); // a fresh grip and a fresh pull
    d.set(1,{{trigger,on}},false);
    for(int i=0;i<2;++i) d.squeeze(i,0);
    g.frame(Shown::pair);
    if(g.next){ // leave the display between frames, as the caller had it
        CHECK(xr.copy(f,*g.next,0) && xr.copy(f,*g.next,1) && xr.finish(&*g.next));
    }
}

// The sticks pressed in (173) at both ends of a film: what was SELECT and START in it is nothing in the flight before it has been let go, and
// what was the assault boost and the target assist is nothing in the film. In the cabin and in the game's own view, as the game reads its pad.
void pressedIn(Desk& d,Display& xr,const ervr::Dx12Frame& f){
    if(!exists(d.profile,std::string(sides[1])+"/input/thumbstick/click")) return;
    using Shown=Game::Shown;
    constexpr WORD L3=XINPUT_GAMEPAD_LEFT_THUMB,R3=XINPUT_GAMEPAD_RIGHT_THUMB,SELECT=XINPUT_GAMEPAD_BACK,START=XINPUT_GAMEPAD_START;
    const Set press{{"/input/thumbstick/click",on}};
    for(bool plain:{false,true}){
        xr.look(plain,false);
        Game g{d,xr,f};
        const auto shown=plain?Shown::panel:Shown::pair;
        const auto is=[&](const char* at,WORD want,int n=1){
            for(int k=0;k<n;++k){
                const auto got=g.frame(shown);
                if(got.wButtons!=want || g.late.wButtons!=want) std::cerr<<d.profile<<" pressed in, "<<(plain?"normal view, ":"cabin, ")<<at<<" "<<k<<": "<<text(got)<<", "<<text(g.late)<<"\n";
                CHECK(got.wButtons==want && g.late.wButtons==want);
            }
        };
        const auto down=[&](int i,bool to){d.set(i,press,to);g.frame(shown);};
        for(int i=0;i<2;++i) d.squeeze(i,0);
        d.hands(true);
        g.begin();
        for(int k=0;k<3;++k) g.frame(shown);
        if(!plain) for(int i=0;i<2;++i) d.squeeze(i,1);     // both hands stay on their levers through the film
        for(int k=0;k<3;++k) g.frame(shown);
        is("flight",0);
        for(int i=0;i<2;++i){
            const WORD flies=i?R3:L3,film=i?WORD(R3|START):SELECT;
            down(i,true);is("in the flight",flies,3);
            g.menu=g.noFlight=true;g.frame(shown);g.frame(shown);
            is("held into the film",plain?flies:WORD(0),3);     // in its own view the game goes on hearing the press it had
            down(i,false);is("let go in the film",0,3);
            down(i,true);is("in the film",film,12);             // as long as it is held, more than the 50 ms of a START alone
            g.menu=g.noFlight=false;g.frame(shown);
            is("held into the flight",0,12);
            down(i,false);is("let go in the flight",0,3);
            down(i,true);is("in the flight again",flies,3);
            down(i,false);is("and let go",0);
        }
        // Both at once, and one of them let go on the other side.
        g.menu=g.noFlight=true;g.frame(shown);g.frame(shown);
        d.set(0,press,true);down(1,true);is("both in the film",WORD(SELECT|START|R3),3);
        g.menu=g.noFlight=false;g.frame(shown);
        is("both held into the flight",0,6);
        down(0,false);is("the right one still",0,3);
        down(0,true);is("the left one anew",L3,3);
        d.set(0,press,false);down(1,false);is("none",0);
        for(int i=0;i<2;++i) d.squeeze(i,0);
        g.frame(shown);
        if(g.next) CHECK(xr.copy(f,*g.next,0) && xr.copy(f,*g.next,1) && xr.finish(&*g.next));      // the picture that is open
    }
    xr.look(false,false);
    for(int k=0;k<3;++k) d.frame();
    std::cout<<"the sticks pressed in: SELECT and START in a film, nothing of it in the flight\n";
}

// The question in the middle of a mission (choice_pad.hpp), in real time: it waits for a reader. Either thumb answers it: on
// the levers, beside them, on the lap without a pose, and in the game's own view. A stroke that was there before the
// window, and one that outlives it, say nothing, and no weapon goes with the left.
void question(Desk& d,Display& xr){
    const bool vive=d.profile.find("vive")!=d.profile.npos;
    constexpr WORD answer=XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT,shoulders=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
    const auto aside=[&](float x){return vive?Set{{touchpad,{x*.8f,0}},{pressed,on}}:Set{{stick,{x,0}}};};
    struct Seen{WORD given{};bool armed{};unsigned long long slowest{};};
    const auto wait=[&](DWORD ms){
        Seen s;
        const auto end=GetTickCount64()+ms;
        for(int n=0;n<4 || GetTickCount64()<end;++n,Sleep(3)){        // a slow picture: four of them all the same
            const auto began=GetTickCount64();
            d.frame();
            s.slowest=std::max<unsigned long long>(s.slowest,GetTickCount64()-began);
            const auto p=xr.pad().value_or(XINPUT_GAMEPAD{});
            s.given|=p.wButtons&answer;
            s.armed|=(p.wButtons&answer) && (p.bLeftTrigger || p.bRightTrigger || (p.wButtons&shoulders));
        }
        return s;
    };
    const char* where[]{"on the levers","beside the levers","on the lap","in the game's own view"};
    for(int place=0;place<4;++place){
        xr.look(place==3,false);
        for(int i=0;i<2;++i) d.squeeze(i,0);
        d.hands(place==0);
        hand[0].tracked=hand[1].tracked=place!=2;
        d.frame();d.frame();
        if(!place) for(int i=0;i<2;++i) d.squeeze(i,1);
        d.frame();d.frame();
        for(int i=0;i<2;++i){
            const float x=i==place%2?-1.f:1.f;
            const auto say=[&](const char* step,const Seen& s,WORD want){
                if(s.given==want && !s.armed) return true;
                std::cerr<<d.profile<<" question "<<where[place]<<" hand "<<i<<" "<<step<<": "<<s.given<<(s.armed?" with a weapon":"")<<" for "<<want<<", slowest picture "<<s.slowest<<" ms\n";
                return false;
            };
            const Set weapon{{trigger,on}};
            d.set(1-i,weapon,true);         // the other hand is firing
            d.set(i,aside(x),true);d.frame();
            xr.question(true);
            CHECK(say("held since before",wait(60),0) && xr.questioned());
            d.set(i,aside(x),false);
            CHECK(say("at rest",wait(620),0));
            d.set(i,aside(x),true);
            CHECK(say("answered",wait(150),x<0?XINPUT_GAMEPAD_DPAD_LEFT:XINPUT_GAMEPAD_DPAD_RIGHT));
            xr.question(false);d.frame();d.frame();
            // The left pad of a wand is a D-pad by itself in the game's own view, window or not.
            if(!(vive && !i && place==3)) CHECK(say("still held after it",wait(40),0));
            CHECK(!xr.questioned());
            d.set(i,aside(x),false);d.set(1-i,weapon,false);
            wait(70);
        }
    }
    xr.look(false,false);
    hand[0].tracked=hand[1].tracked=true;
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.hands(true);
    for(int k=0;k<4;++k) d.frame();
    CHECK(xr.leverOutput() && !xr.menuOpen() && same(d.pad(),{}));
    std::cout<<"the question of a mission: answered by either thumb in 4 places\n";
}

// A picture that does not get through lets go of nothing; after a hole of a tenth of a second what is pressed has to be pressed anew.
void dropped(Desk& d,Display& xr,const ervr::Dx12Frame& f){
    using Shown=Game::Shown;
    Game g{d,xr,f};
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.hands(true);
    g.begin();
    g.frame(Shown::pair);g.frame(Shown::pair);
    for(int i=0;i<2;++i) d.squeeze(i,1);
    g.frame(Shown::pair);g.frame(Shown::pair);
    d.set(1,{{trigger,on}},true);hand[0].position.x+=.05f;hand[0].over=asideRight;
    g.frame(Shown::pair);
    const auto held=g.frame(Shown::pair);
    CHECK(held.bRightTrigger==255 && held.sThumbLX>8000);
    for(int k=0;k<3;++k){
        const auto lost=g.frame(Shown::none);
        CHECK(lost.bRightTrigger==255 && lost.sThumbLX==held.sThumbLX && g.late.bRightTrigger==255);
        CHECK(g.frame(Shown::pair).bRightTrigger==255 && g.frame(Shown::pair).sThumbLX>8000);
    }
    for(int k=0;k<12;++k) g.frame(Shown::none);
    CHECK(same(g.read(),{}));
    g.frame(Shown::pair);
    CHECK(!g.frame(Shown::pair).bRightTrigger);     // still held: it has to be pulled anew
    d.set(1,{{trigger,on}},false);hand[0].position.x-=.05f;hand[0].over=notAside;
    g.frame(Shown::pair);g.frame(Shown::pair);
    d.set(1,{{trigger,on}},true);g.frame(Shown::pair);
    CHECK(g.frame(Shown::pair).bRightTrigger==255);
    d.set(1,{{trigger,on}},false);
    for(int i=0;i<2;++i) d.squeeze(i,0);
    g.frame(Shown::pair);
    if(g.next) CHECK(xr.copy(f,*g.next,0) && xr.copy(f,*g.next,1) && xr.finish(&*g.next));
}

// A held stick stays held while nobody sees the hand; and the menu button of a wand by itself.
void unseen(Desk& d,Display& xr){
    const bool vive=d.profile.find("vive")!=d.profile.npos;
    d.hands(true);
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.frame();
    for(int i=0;i<2;++i) d.squeeze(i,1);
    d.frame();d.frame();
    hand[0].position.x+=.05f;hand[0].over=asideRight;d.frame();
    const auto fire=Set{{trigger,on}};
    for(int i=0;i<2;++i) d.set(i,fire,true);
    d.frame();
    const auto before=d.pad();
    CHECK(before.bLeftTrigger==255 && before.bRightTrigger==255 && before.sThumbLX>8000);
    for(int i=0;i<2;++i){
        const auto place=hand[i].position;
        hand[i].tracked=false;hand[i].position={7,7,7};   // a runtime may leave anything there
        for(int k=0;k<20;++k){d.frame();CHECK(same(d.pad(),before));}
        d.set(i,fire,false);d.frame();
        CHECK(!(i?d.pad().bRightTrigger:d.pad().bLeftTrigger));
        d.set(i,fire,true);d.frame();
        CHECK(same(d.pad(),before));
        hand[i].tracked=true;hand[i].position=place;d.frame();
        CHECK(same(d.pad(),before));
        // Let go out of sight, and closed again there: a fresh grip where it is seen.
        hand[i].tracked=false;d.frame();
        d.squeeze(i,0);d.frame();
        CHECK(!(i?d.pad().bRightTrigger:d.pad().bLeftTrigger) && (i || !d.pad().sThumbLX));
        d.squeeze(i,1);d.frame();
        hand[i].tracked=true;d.frame();d.frame();
        CHECK(!(i?d.pad().bRightTrigger:d.pad().bLeftTrigger) && (i || !d.pad().sThumbLX));
        d.set(i,fire,false);d.squeeze(i,0);d.frame();d.squeeze(i,1);d.frame();
        if(!i){hand[0].position.x-=.05f;hand[0].over=notAside;d.frame();d.squeeze(0,0);d.frame();d.squeeze(0,1);d.frame();hand[0].position.x+=.05f;hand[0].over=asideRight;}
        d.frame();d.set(i,fire,true);d.frame();
        CHECK(same(d.pad(),before));
    }
    // Switched off: gone at once.
    rig.asleep=true;hand[0].tracked=hand[1].tracked=false;d.frame();
    CHECK(same(xr.pad().value_or(XINPUT_GAMEPAD{}),{}));
    rig.asleep=false;hand[0].tracked=hand[1].tracked=true;
    hand[0].position.x-=.05f;hand[0].over=notAside;
    for(int i=0;i<2;++i){d.set(i,fire,false);d.squeeze(i,0);}
    d.frame();
    if(vive) for(int i=0;i<2;++i){
        d.squeeze(i,1);d.frame();d.frame();
        Clock clock;
        const auto up=key(i?XINPUT_GAMEPAD_B:XINPUT_GAMEPAD_DPAD_DOWN),down=key(i?XINPUT_GAMEPAD_Y:XINPUT_GAMEPAD_DPAD_UP);
        const ULONGLONG brief=i?350:600;     // the left one is the repair kit when it is held
        const auto after=[&](ULONGLONG ms,const XINPUT_GAMEPAD& want){clock.pass(ms);d.frame();CHECK(same(d.pad(),want));};
        // Up to that it is short: the stick up, for a tenth of a second from when it is let go.
        for(const ULONGLONG ms:{ULONGLONG(11),ULONGLONG(350),brief}){
            d.set(i,{{menu,on}},true);after(11,{});
            d.set(i,{{menu,on}},false);after(ms,up);after(99,up);after(1,{});
        }
        // Held it is the stick down, until it is let go, and nothing after that.
        d.set(i,{{menu,on}},true);after(11,{});after(brief,{});
        for(const ULONGLONG ms:{1,11,900}) after(ms,down);
        d.set(i,{{menu,on}},false);after(11,{});after(11,{});
        // Let go a millisecond too late: neither.
        d.set(i,{{menu,on}},true);after(11,{});
        d.set(i,{{menu,on}},false);after(brief+1,{});after(11,{});
        d.squeeze(i,0);d.frame();
    }
    std::cout<<"held out of sight, let go out of sight\n";
}

// The seat lever, taken and let go at once, recentres: with the grip of every controller, of either hand, and not before the pilot
// has looked up from it.
void centre(Desk& d,Display& xr){
    const auto still=[&](int frames){int n=0;for(int k=0;k<frames;++k){d.frame();n+=d.reset;}return n;};
    for(int i=0;i<2;++i){
        const Vec home=xr.seat().position,at=minus(SeatHome::nearest({.28f,.36f,.08f}),home);
        d.reach(i,at,0);d.frame();d.frame();
        CHECK(xr.seat().hover && xr.seat().owner<0);
        d.squeeze(i,1);d.frame();CHECK(xr.seat().owner==i);
        CHECK(!still(8));
        d.squeeze(i,0);d.frame();CHECK(xr.seat().owner<0 && !d.reset);
        int k=0;
        for(;k<60 && !d.reset;++k) d.frame();
        CHECK(k>=20 && k<=26);                  // a quarter of a second at 90 a second
        const Vec now=xr.seat().position,moved=minus(now,home);
        CHECK(!still(60) && dot(moved,moved)<1e-10f);
    }
    d.hands(true);d.frame();d.frame();
    std::cout<<"the seat lever, tapped: recentres\n";
}

// The AC is off and comes on again, by the pilot's own key (BACKLOG 145, Cockpit::handsRest): whatever the hands do, the game gets nothing,
// and what they still held when it is back does nothing before it was let go.
void rests(Desk& d,Display& xr){
    const bool vive=d.profile.find("vive")!=d.profile.npos;
    const auto lever=[&](int i,XrVector2f v){const Vec by{v.x*.075f,0,v.y*.075f};d.reach(i,plus(grips[i],by),0);hand[i].over=leansWith(by);};
    const auto thumb=[&](XrVector2f v){return vive?Set{{touchpad,{v.x*.95f,v.y*.95f}}}:Set{{stick,v}};};
    const auto still=[&]{return same(d.pad(),{}) && xr.leverHeld();};
    {
        d.hands(true);
        for(int i=0;i<2;++i) d.squeeze(i,1);
        d.frame();d.frame();
        CHECK(still());
        // All of it held when the power goes.
        for(int i=0;i<2;++i){lever(i,up);d.set(i,{{trigger,on}},true);}
        d.frame();
        CHECK(!same(d.pad(),{}));
        xr.simulatedRest(true);
        d.frame();
        CHECK(still());
        for(int i=0;i<2;++i) d.set(i,{{trigger,on}},false);
        // Every key and every way, one after the other and both hands at once.
        int tried=0;
        for(const auto& p:levers(d.profile)) for(const float way:{0.f,1.f}){
            for(int i=0;i<2;++i){if(d.has(i,p)) d.set(i,p.set,true);lever(i,{way,1-way});}
            d.frame();CHECK(still() && !xr.levelHand() && xr.scanRequest().hand<0 && !xr.scanRequest().live);
            for(int i=0;i<2;++i) if(d.has(i,p)) d.set(i,p.set,false);
            d.frame();CHECK(still());
            ++tried;
        }
        // Held over the moment at which it is back: the levers ahead, the triggers, the thumbs.
        for(int i=0;i<2;++i){lever(i,up);d.set(i,{{trigger,on}},true);if(!vive) d.set(i,thumb(up),true);}
        for(int k=0;k<20;++k){d.frame();CHECK(still());}
        xr.simulatedRest(false);
        for(int k=0;k<20;++k){d.frame();CHECK(still());}
        // A hand that shakes on it, or pulls a little further, has not let go.
        for(int i=0;i<2;++i) lever(i,{.45f,.80f});
        for(int k=0;k<5;++k){d.frame();CHECK(still());}
        for(int i=0;i<2;++i){lever(i,{});d.set(i,{{trigger,on}},false);if(!vive) d.set(i,thumb(up),false);}
        for(int k=0;k<14;++k){d.frame();CHECK(still());}
        // Then everything as ever.
        lever(0,up);d.frame();
        CHECK(d.pad().sThumbLY>30000 && !d.pad().wButtons);
        lever(0,{});for(int k=0;k<30;++k) d.frame();      // it goes on for .3 s (leverfeel::Walk::hold)
        d.set(1,{{trigger,on}},true);d.frame();
        CHECK(same(d.pad(),pull(1)));
        d.set(1,{{trigger,on}},false);d.frame();
        CHECK(still() && tried>=14);
        for(int i=0;i<2;++i) d.squeeze(i,0);
        d.frame();d.frame();
    }
    d.frame();
    std::cout<<"off and on again by the pilot's own key: nothing of the hands goes out\n";
}

Display* opened(Display& xr,const ervr::Dx12Frame& f,const std::wstring& mesh){
    for(auto& i:images) i.Reset();
    allocated=0;inFrame=false;
    eventState=XR_SESSION_STATE_READY;
    head={{0,1.1f,0},0};
    hand[0]=hand[1]={};
    rig.raw.clear();rig.bound.clear();
    CHECK(xr.open(f,false,mesh));
    return &xr;
}

// The view back to its place by the right thumb pushed to the right (135), also by a hand that is not on its lever (158), as levelAim() of the
// add-on asks for it. Where that stick is for something else it stays what it is there.
void rightHoldFeedback(Desk& d,Display& xr){
    if(d.profile.find("vive")!=d.profile.npos) return;
    const Set over{{stick,right}};
    const float hz=d.profile.find("valve")!=d.profile.npos?170.f:XR_FREQUENCY_UNSPECIFIED;
    felt={};felt.on=true;
    d.set(1,over,true);
    for(int k=0;k<32;++k){
        if(k==4){xr.hush(true);xr.menus(true,true);}
        if(k==8) xr.simulatedFront=false;
        if(k==17){xr.hush(false);xr.menus(false);}
        if(k==22) xr.simulatedFront=true;
        xr.simulatedViewUs=xr.simulatedViewUs.value_or(0)+100000;
        d.frame();
        CHECK(d.reset==(k==30));
        if(k<30){
            CHECK(std::abs(felt.level[1]-.32f)<.005f && felt.tone[1]==hz);
            CHECK(lastPulse[1]==150'000'000 && recenterPulse);
        }else CHECK(!felt.level[1] && !recenterPulse);
    }
    d.set(1,over,false);d.frame();
    // The first hold worked, then the presence sensor went off but
    // the stick remained live (Index). The second hold must feel and
    // fire exactly like the first one, even after a short cancellation.
    xr.simulatedWorn=false;
    d.set(1,over,true);d.frame();CHECK(recenterPulse);
    d.set(1,over,false);d.frame();CHECK(!recenterPulse);
    d.set(1,over,true);
    for(int k=0;k<=35;++k){
        xr.simulatedViewUs=xr.simulatedViewUs.value_or(0)+100000;
        d.frame();
        CHECK(d.reset==(k==30) && recenterPulse==(k<30));
        if(k<30) CHECK(felt.tone[1]==hz && std::abs(felt.level[1]-.32f)<.005f);
        else CHECK(!felt.level[1]);
    }
    d.set(1,over,false);d.frame();
    xr.simulatedWorn=true;
    d.set(1,over,true);d.frame();CHECK(recenterPulse);
    felt.deaf=true;d.frame();CHECK(!recenterPulse && !felt.level[1]);
    felt.deaf=false;d.set(1,over,false);d.frame();
    felt.on=false;
}
void viewBack(Desk& d,Display& xr){
    const bool vive=d.profile.find("vive")!=d.profile.npos;
    uint64_t us=0; // advance a simulated clock, without waiting for the real time of the runtime
    const auto frames=[&](int n){           // how often the view went back
        int went=0;
        for(int k=0;k<n;++k){
            us+=100000;
            xr.simulatedViewUs=us;
            d.frame();went+=d.reset;
        }
        return went;
    };
    const Set over{{stick,right}},other{{stick,left}},steep{{stick,{.75f,.8f}}},slight{{stick,{.6f,0}}},in{{"/input/thumbstick/click",on}};
    const auto push=[&](const Set& s,int n=35,int i=1){d.set(i,s,true);int went=frames(n);d.set(i,s,false);return went+frames(3);};
    const auto place=[&](int p){            // 0 on the levers, 1 beside them, 2 on the lap, out of sight
        for(int i=0;i<2;++i) d.squeeze(i,0);
        hand[0].tracked=hand[1].tracked=true;
        d.hands(p!=1);frames(2);
        if(!p) for(int i=0;i<2;++i) d.squeeze(i,1);
        if(p==2) hand[1].tracked=false;
        frames(3);
        CHECK(xr.leverHeld()==!p);
    };
    if(vive){                               // no stick: its pad says nothing of the kind, on the lever or off it
        for(int p=0;p<3;++p){
            place(p);
            CHECK(!push({{touchpad,{.8f,0}},{pressed,on}}) && !push({{touchpad,{.8f,0}}}));
        }
        hand[1].tracked=true;d.hands(true);for(int i=0;i<2;++i) d.squeeze(i,0);
        frames(3);
        return;
    }
    // The add-on reads levelHand only with a live pad. Aiming up must
    // not strand the pilot when the right grip goes out of reach.
    for(int p=0;p<3;++p){
        place(p);
        ac6::aimlevel::Level level;
        double now=0;
        const auto sample=[&](float up){
            d.frame();
            CHECK(!d.reset && same(d.pad(),{}));
            return level.step(now+=.01,xr.levelHand(),up);
        };
        const float high=65*ac6::aimlevel::kDegree;
        CHECK(!sample(high));
        d.set(1,other,true);
        CHECK(sample(high) && level.started() && xr.levelHand()->lever==0);
        CHECK(!sample(0) && level.ended()==ac6::aimlevel::End::level);
        CHECK(!sample(high) && !level.started());
        d.set(1,other,false);CHECK(!sample(high));
        d.set(1,other,true);CHECK(sample(-high) && level.started());
        d.set(1,other,false);CHECK(!sample(0));
    }
    // A held left deflection across a grab and release is still one push.
    place(1);
    {
        ac6::aimlevel::Level level;
        double now=0;
        const auto sample=[&]{
            d.frame();
            CHECK(xr.pad() && !d.reset);
            level.step(now+=.01,xr.levelHand(),0.f);
            return level.started();
        };
        CHECK(!sample());
        d.set(1,other,true);CHECK(sample());
        d.reach(1,grips[1],0);CHECK(!sample());
        d.squeeze(1,1);CHECK(!sample() && !sample() && xr.leverHeld());
        d.squeeze(1,0);CHECK(!sample() && !sample() && !xr.leverHeld());
        d.set(1,other,false);CHECK(!sample());
        d.set(1,other,true);CHECK(sample());
        d.set(1,other,false);CHECK(!sample());
    }
    // Capture the OpenXR calls, including the right motor, as in seat_runtime.
    felt={};felt.on=true;
    for(int p=0;p<3;++p){
        place(p);
        d.set(1,over,true);
        CHECK(!frames(2) && felt.level[0]==0 && std::abs(felt.level[1]-.32f)<.005f);
        d.set(1,over,false);
        CHECK(!frames(3) && !felt.level[0] && !felt.level[1]);
        CHECK(!push(over,4) && !push(over,29) && push(over)==1 && push(over,65)==1 && push(over)==1);
        CHECK(!push(other) && !push(steep) && !push(slight) && !push(over,4,0));
        // Stick clicks and other game actions cannot disable the hold.
        d.set(1,in,true);frames(2);CHECK(push(over)==1);d.set(1,in,false);CHECK(!frames(3) && push(over)==1);
        if(p){d.set(1,over,true);frames(2);CHECK(same(d.pad(),{}));d.set(1,over,false);frames(3);}      // and the game hears nothing of it
    }
    // The left hand flies on.
    place(1);
    d.reach(0,grips[0],0);frames(2);d.squeeze(0,1);frames(3);hand[0].position.x+=.05f;hand[0].over=asideRight;frames(3);
    const auto flies=d.pad();
    CHECK(flies.sThumbLX>8000 && push(over)==1 && same(d.pad(),flies));
    hand[0].position.x-=.05f;hand[0].over=notAside;
    // One push is one push, with the hand on its way to the lever or off it.
    place(1);
    d.set(1,over,true);
    CHECK(frames(35)==1 && !felt.level[0] && !felt.level[1]);
    d.reach(1,grips[1],0);CHECK(!frames(2));d.squeeze(1,1);CHECK(!frames(10) && xr.leverHeld() && same(d.pad(),{}));
    d.squeeze(1,0);CHECK(!frames(6));d.squeeze(1,1);CHECK(!frames(6));          // nor when it lets go again
    d.set(1,over,false);CHECK(!frames(3) && push(over)==1);
    d.set(1,over,true);CHECK(frames(35)==1);
    d.squeeze(1,0);CHECK(!frames(10) && !xr.leverHeld());
    d.set(1,over,false);CHECK(!frames(3) && push(over)==1);
    // Menus, SYSTEM, normal view and the mission question keep their game input throughout the hold.
    for(int p=1;p<3;++p) for(int what=0;what<4;++what){
        place(p);
        const auto is=[&](bool yes){if(what<2) xr.menus(yes,what==1);else if(what==2) xr.look(yes,false);else xr.question(yes);};
        is(true);frames(3);
        d.set(1,other,true);frames(1);CHECK(!xr.levelHand());
        d.set(1,other,false);frames(3);
        d.set(1,over,true);
        CHECK(!frames(6) && xr.viewThumb() && xr.viewThumb()->x>.7f);
        if(what<2) CHECK(d.pad().sThumbRX==full);
        if(p==1){ CHECK(frames(26)==1);is(false);CHECK(!frames(12)); }
        else { is(false);CHECK(frames(26)==1); }
        d.set(1,over,false);frames(4);
        const int again=push(over);
        if(again!=1) std::cerr<<d.profile<<" view back after "<<what<<" at "<<p<<": "<<again<<"\n";
        CHECK(again==1);
    }
    // The cabin is dark still, no lever works, and the menu of the garage behind it hears nothing: there the pilot sits down.
    place(1);
    xr.simulatedIgnition(true);frames(20);
    CHECK(xr.cabin().starting() && !xr.pad() && !xr.levelHand() && push(over)==1);
    xr.menus(true);frames(3);
    CHECK(!xr.pad() && push(over)==1);
    xr.menus(false);xr.simulatedIgnition(false);frames(5);
    CHECK(!xr.cabin().starting() && xr.leverOutput() && push(over)==1);
    d.hands(true);for(int i=0;i<2;++i) d.squeeze(i,0);
    frames(3);
    CHECK(!felt.level[0] && !felt.level[1] && felt.stops>0);
    felt.on=false;
    std::cout<<"the view back by the right thumb: on the lever, beside it, out of sight, in the dark; not in a menu, SYSTEM, the game's own view, or a question\n";
}

// The sticks on the gloves (BACKLOG 160, lever_detach.hpp): from the mounts, what every control says meanwhile, the GRIP as a weapon and as a
// hand that takes hold of something in the cabin, and back. The numbers of the grip are in tests/lever_detach.cpp.
void detached(Desk& d,Display& xr){
    const bool vive=d.profile.find("vive")!=d.profile.npos;
    const auto thumb=[&](XrVector2f v){return vive?Set{{touchpad,{v.x*.95f,v.y*.95f}}}:Set{{stick,v}};};
    const auto frames=[&](int n){for(int k=0;k<n;++k) d.frame();};
    const auto& cab=xr.cabin();
    const float rest=d.force?.15f:0.f,light=d.force?.5f:1.f,hard=d.force?.9f:1.f;
    using Say=LeverDetach::Say;
    d.hands(true);for(int i=0;i<2;++i) d.squeeze(i,0);
    frames(3);
    CHECK(!cab.detach.any() && cab.detach.say()==Say::None);
    xr.simulatedDetach(true);frames(3);
    CHECK(!cab.detach.any() && cab.detach.say()==Say::Take && cab.detach.missing()==3);
    // BACKLOG 233: the right thumb to a side brings back no view and levels no aim while a stick is off. Tenths of a second: how often the view went
    // back, and in how many of them the hand hummed for it.
    const auto held=[&](int n){
        std::pair<int,int> got{};
        for(int k=0;k<n;++k){xr.simulatedViewUs=xr.simulatedViewUs.value_or(0)+100000;d.frame();got.first+=d.reset;got.second+=recenterPulse;}
        return got;
    };
    const auto none=std::pair{0,0};
    if(!vive){
        felt={};felt.on=true;
        d.set(1,thumb(right),true);CHECK(held(10)==std::pair(0,10));         // both on their mounts: it has begun
        d.squeeze(0,light);frames(3);CHECK(cab.detach.out(0) && !cab.detach.out(1) && !recenterPulse && !xr.levelHand());
        CHECK(held(35)==none);                                                // the left one came off: dropped
        d.set(1,thumb(right),false);frames(2);
    }
    for(int i=0;i<2;++i){
        d.squeeze(i,light);frames(3);
        CHECK(cab.detach.out(i) && !cab.levers.side[i].latched && xr.leverHeld());
    }
    frames(40);CHECK(same(d.pad(),{}) && cab.detach.say()==Say::Taken);       // the grip that took them is no shot
    for(int i=0;i<2;++i) d.squeeze(i,rest);
    frames(5);d.hands(false);frames(5);
    CHECK(cab.detach.out(0) && cab.detach.out(1) && same(d.pad(),{}));
    const XrVector2f to[]{up,down,left,right};
    for(int i=0;i<2;++i) for(const auto& v:to){
        d.set(i,thumb(v),true);d.frame();
        const auto p=d.pad();
        const float x=(i?p.sThumbRX:p.sThumbLX)/32767.f,y=(i?p.sThumbRY:p.sThumbLY)/32767.f;
        CHECK(!p.wButtons && std::abs(x-v.x)<.07f && std::abs(y-v.y)<.07f && !(i?p.sThumbLX || p.sThumbLY:p.sThumbRX || p.sThumbRY));
        CHECK(vive || (xr.viewThumb() && !xr.levelHand() && held(i && v.x>0?35:2)==none));
        d.set(i,thumb(v),false);d.frame();
        CHECK(same(d.pad(),{}));
    }
    // Every button and trigger, by what it is with the stick on its mount.
    for(const auto& p:levers(d.profile)) for(int i=0;i<2;++i){
        const std::string what=p.what;
        if(!d.has(i,p) || (what.starts_with("stick ") && what!="stick press") || what.starts_with("menu") || what=="pad left" || what=="pad right") continue;
        const WORD was=p.pad[i].wButtons;
        WORD now=was&(XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB);
        if(was&XINPUT_GAMEPAD_X) now|=XINPUT_GAMEPAD_B;
        if(was&XINPUT_GAMEPAD_RIGHT_SHOULDER) now|=XINPUT_GAMEPAD_X;
        d.set(i,p.set,true);d.frame();
        const auto got=d.pad();
        if(got.wButtons!=now) std::cerr<<d.profile<<" stick on the glove, hand "<<i<<" "<<what<<": "<<text(got)<<"\n";
        CHECK(got.wButtons==now && got.bLeftTrigger==p.pad[i].bLeftTrigger && got.bRightTrigger==p.pad[i].bRightTrigger);
        const bool upper=(was&XINPUT_GAMEPAD_LEFT_SHOULDER)!=0;
        CHECK(cab.detach.layer(1)==upper && !cab.detach.layer(0));
        d.set(i,p.set,false);d.frame();
        CHECK(same(d.pad(),key(upper?LeverDetach::upper.tap:WORD(0))));     // for a moment: a scan
        frames(12);CHECK(same(d.pad(),{}));
    }
    // The left upper button makes keys of the right thumbstick; the left one walks. (A wand has its menu buttons for that.)
    if(!vive){
        const auto layers=[&](bool on_){for(const auto& p:levers(d.profile)) if(d.has(0,p) && (p.pad[0].wButtons&XINPUT_GAMEPAD_LEFT_SHOULDER)){d.set(0,p.set,on_);return;}};
        layers(true);d.frame();
        d.set(0,thumb(up),true);d.frame();CHECK(d.pad().sThumbLY>30000 && !d.pad().wButtons);d.set(0,thumb(up),false);d.frame();
        d.set(1,thumb(down),true);d.frame();CHECK(same(d.pad(),key(LeverDetach::upper.back)));d.set(1,thumb(down),false);d.frame();
        d.set(1,thumb(up),true);d.frame();
        // One kit: Display::pad() shows it for a moment, however long the thumb stays there (RepairOnce).
        CHECK(same(d.pad(),key(LeverDetach::upper.ahead)));
        d.set(1,thumb(up),false);frames(40);CHECK(same(d.pad(),{}));
        d.set(1,thumb(left),true);d.frame();
        CHECK(!xr.levelHand() && !d.pad().wButtons && !d.pad().sThumbRX);
        d.set(1,thumb(left),false);d.frame();
        d.set(1,thumb(right),true);CHECK(held(35)==none && !xr.levelHand() && !d.pad().wButtons && !d.pad().sThumbRX);
        d.set(1,thumb(right),false);d.frame();
        // A squeeze just after a button of that hand waits for `letting`: nothing for the first moment, then the shot.
        layers(false);d.squeeze(0,hard);frames(4);
        if(d.force) CHECK(!(d.pad().wButtons&XINPUT_GAMEPAD_LEFT_SHOULDER));
        frames(30);CHECK(d.pad().wButtons==XINPUT_GAMEPAD_LEFT_SHOULDER);
        d.squeeze(0,rest);frames(30);CHECK(same(d.pad(),{}));
    }
    // GRIP: the shoulder weapon, for as long as it is held.
    for(int i=0;i<2;++i){
        d.squeeze(i,hard);frames(12);
        if(!same(d.pad(),key(i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER)))
            std::cerr<<d.profile<<" GRIP of hand "<<i<<": "<<text(d.pad())<<", points "<<cab.detach.side[i].points<<"\n";
        CHECK(same(d.pad(),key(i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER)));
        frames(60);CHECK(d.pad().wButtons);
        d.squeeze(i,rest);frames(3);CHECK(same(d.pad(),{}));
    }
    // Between two pictures the game asks again, after the next sample: what is held is still there, what has been let go is not.
    {
        using Shown=Game::Shown;
        Game g{d,xr,d.f};
        g.begin();g.frame(Shown::pair);g.frame(Shown::pair);
        for(int i=0;i<2;++i){
            const WORD arms=i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER;
            d.set(i,{{trigger,on}},true);g.frame(Shown::pair);
            for(int k=0;k<6;++k){const auto got=g.frame(Shown::pair);CHECK((i?got.bRightTrigger:got.bLeftTrigger)==255 && (i?g.late.bRightTrigger:g.late.bLeftTrigger)==255);}
            d.set(i,{{trigger,on}},false);g.frame(Shown::pair);CHECK(same(g.late,{}));
            for(int k=0;k<30;++k) g.frame(Shown::pair);
            d.squeeze(i,hard);for(int k=0;k<12;++k) g.frame(Shown::pair);
            for(int k=0;k<6;++k) CHECK(g.frame(Shown::pair).wButtons==arms && g.late.wButtons==arms);
            d.squeeze(i,rest);g.frame(Shown::pair);CHECK(same(g.late,{}));
            CHECK(same(g.frame(Shown::pair),{}));
        }
        // A menu on the flat panel has no such pictures: what is closed behind it is no shot when it has gone.
        g.menu=true;for(int k=0;k<3;++k) g.frame(Shown::panel);
        d.squeeze(1,hard);for(int k=0;k<30;++k) g.frame(Shown::panel);
        // The last picture of the menu still reads that GRIP as the menu does, a page further: it knows of its end only afterwards.
        g.menu=false;g.frame(Shown::panel);
        for(int k=0;k<40;++k){
            const auto got=g.frame(Shown::pair);
            if(got.wButtons || g.late.wButtons) std::cerr<<d.profile<<" "<<k<<" pictures after the menu: "<<text(got)<<", "<<text(g.late)<<"\n";
            CHECK(!((got.wButtons|g.late.wButtons)&XINPUT_GAMEPAD_RIGHT_SHOULDER));
        }
        d.squeeze(1,rest);for(int k=0;k<4;++k) g.frame(Shown::pair);
        CHECK(same(g.late,{}));
        if(g.next) CHECK(xr.copy(d.f,*g.next,0) && xr.copy(d.f,*g.next,1) && xr.finish(&*g.next));      // the picture that is open
    }
    frames(3);CHECK(same(d.pad(),{}));
    // But at the lever of the seat and at the ring it takes those, and fires nothing, not when it has gone away with it either.
    for(int what=0;what<2;++what) for(int again=0;again<2;++again){
        const int i=what?0:1;
        const auto owner=[&]{return what?cab.eject.owner:cab.seat.owner;};
        d.reach(i,what?ringAt(xr):minus(SeatHome::nearest({.28f,.36f,.08f}),xr.seat().position),0);frames(8);
        CHECK(owner()<0);
        d.squeeze(i,hard);frames(12);
        CHECK(owner()==i && !(d.pad().wButtons&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER)));
        hand[i].position.x+=i?.03f:-.03f;frames(20);
        CHECK(!(d.pad().wButtons&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER)));
        d.squeeze(i,rest);frames(4);CHECK(owner()<0);
        d.hands(false);frames(40);      // let go at once the lever of the seat resets the view, a quarter of a second later: over by then
        CHECK(cab.detach.out(0) && cab.detach.out(1));
        // One that has closed elsewhere takes neither.
        d.squeeze(i,hard);frames(12);CHECK(d.pad().wButtons);
        d.reach(i,what?ringAt(xr):minus(SeatHome::nearest({.28f,.36f,.08f}),xr.seat().position),0);frames(12);
        CHECK(owner()<0 && d.pad().wButtons);
        d.squeeze(i,rest);d.hands(false);frames(8);CHECK(same(d.pad(),{}));
    }
    // The question of a mission: as strict as under ARM TRACE. Walking and aiming on is no answer; one stroke after a stop is.
    {
        constexpr WORD sides=XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT;
        const auto aside=[&](float x){return vive?Set{{touchpad,{x*.8f,0}},{pressed,on}}:Set{{stick,{x,0}}};};
        Clock clock;        // a stop is short or long by the test's own time, however slow the pictures are
        const auto wait=[&](int ms){
            WORD given=0;
            for(int n=std::max(4,ms/40),k=0;k<n;++k){clock.pass(ms*(k+1)/n-ms*k/n);d.frame();given|=xr.pad().value_or(XINPUT_GAMEPAD{}).wButtons&sides;}
            return given;
        };
        for(int i=0;i<2;++i) for(float x:{-1.f,1.f}){
            const WORD says=x<0?XINPUT_GAMEPAD_DPAD_LEFT:XINPUT_GAMEPAD_DPAD_RIGHT;
            CHECK(!wait(30));
            d.set(1-i,thumb(up),true);d.set(i,aside(x),true);CHECK(!wait(60));      // no window: no such key
            xr.question(true);CHECK(!wait(700) && xr.questioned());
            for(int k=0;k<4;++k){d.set(i,aside(x),false);d.set(i,aside(-x),true);CHECK(!wait(60));d.set(i,aside(-x),false);d.set(i,aside(x),true);CHECK(!wait(60));}
            d.set(i,aside(x),false);d.set(1-i,thumb(up),false);CHECK(!wait(250));   // a stop, but a short one
            d.set(i,aside(x),true);CHECK(!wait(150));
            d.set(i,aside(x),false);CHECK(!wait(640));
            d.set(i,aside(x),true);
            const WORD got=wait(250);
            if(got!=says) std::cerr<<d.profile<<" sticks on the gloves, question, hand "<<i<<" to "<<x<<": "<<got<<" for "<<says<<"\n";
            CHECK(got==says);
            xr.question(false);frames(2);CHECK(!wait(40) && !xr.questioned());
            d.set(i,aside(x),false);CHECK(!wait(80));
        }
        frames(5);CHECK(same(d.pad(),{}));
    }
    // Off: they stay until the hand brings them back, and there a closed hand has its stick as ever.
    xr.simulatedDetach(false);frames(3);
    CHECK(cab.detach.any() && cab.detach.say()==Say::Return && cab.detach.missing()==3);
    if(!vive){d.set(1,thumb(right),true);CHECK(held(35)==none);}
    for(int i=0;i<2;++i){
        d.squeeze(i,light);d.reach(i,grips[i],0);frames(4);
        CHECK(!cab.detach.out(i) && cab.levers.side[i].latched && !d.pad().wButtons);
        if(!i && !vive) CHECK(held(5)==none && !xr.levelHand());             // the right one is still off
        CHECK(d.holds(i));
    }
    if(!vive){                                                                // both back: as ever, but from a new push only
        CHECK(held(35)==none && xr.levelHand());
        d.set(1,thumb(right),false);d.frame();
        d.set(1,thumb(right),true);CHECK(held(35)==std::pair(1,30));
        d.set(1,thumb(right),false);d.frame();
        felt.on=false;
    }
    CHECK(cab.detach.say()==Say::Locked && !cab.detach.any());
    for(int i=0;i<2;++i) d.squeeze(i,0);
    frames(3);CHECK(same(d.pad(),{}) && !xr.leverHeld());
    std::cout<<"sticks on the gloves: off, both hands, and back\n";
}

void drive(const std::string& profile,const ervr::Dx12Frame& f,const std::wstring& mesh){
    rig.profile=profile;rig.refused.clear();
    Display xr;
    opened(xr,f,mesh);
    CHECK(rig.bound.size()==std::size(controllers::profiles));
    for(const auto& [name,all]:rig.bound){
        CHECK(known.count(name));
        for(const auto& [action,path]:all) if(!exists(name,path)){std::cerr<<name<<" has no "<<path<<"\n";CHECK(false);}
    }
    xr.simulateHands(true);
    Desk d{xr,f,profile};
    d.hands(true);d.frame();
    CHECK(!xr.leverOutput());          // nothing before both eyes have shown the cabin
    d.hands(true);                     // the first frame set the origin of the seat
    hand[0].tracked=hand[1].tracked=false;
    d.frame();d.frame();
    CHECK(!xr.leverOutput() && !xr.pad()); // controllers switched off: a gamepad is left alone
    hand[1].tracked=true;d.frame();
    CHECK(xr.leverOutput());           // one hand is enough
    hand[0].tracked=true;d.frame();
    CHECK(xr.leverOutput() && same(d.pad(),{}));
    std::cout<<"\n"<<profile<<"\n|control|left lever|pad|right lever|pad|\n|---|---|---|---|---|\n";

    // A grip: Index 10 % of force closes and 5 % opens, the others by travel or a button.
    const bool button=d.grip.ends_with("/click");
    for(int i=0;i<2;++i){
        const float on=d.force?.10f:.75f,off=d.force?.05f:.35f;
        CHECK(!d.holds(i));
        if(!button){d.squeeze(i,on-.005f);d.frame();CHECK(!d.holds(i));}
        d.squeeze(i,button?1:on);d.frame();CHECK(d.holds(i));
        if(!button){d.squeeze(i,off+.005f);d.frame();CHECK(d.holds(i));}
        if(d.force){d.squeeze(i,off);d.frame();CHECK(d.holds(i));}      // the fingers of an Index still rest on it
        d.squeeze(i,button || d.force?0:off);d.frame();CHECK(!d.holds(i));
    }
    // Buttons count on a held lever only, and only that hand's.
    const auto all=levers(profile);
    for(int i=0;i<2;++i) for(const auto& p:all) if(d.has(i,p)){
        d.set(i,p.set,true);d.frame();
        CHECK(same(d.pad(),{}) && !d.reset);
        d.set(i,p.set,false);d.frame();
    }
    for(int i=0;i<2;++i) d.squeeze(i,1);
    d.frame();d.frame();
    CHECK(d.holds(0) && d.holds(1));
    for(const auto& p:all){
        std::cout<<"|"<<p.what;
        for(int i=0;i<2;++i){
            if(!d.has(i,p)){std::cout<<"| | ";continue;}
            d.set(i,p.set,true);d.frame();
            const auto got=d.pad();
            if(!same(got,p.pad[i])) std::cerr<<p.what<<" hand "<<i<<": "<<text(got)<<" for "<<text(p.pad[i])<<"\n";
            CHECK(same(got,p.pad[i]) && !d.reset);
            std::cout<<"|"<<p.lever[i]<<"|"<<text(got);
            d.set(i,p.set,false);d.frame();
            CHECK(same(d.pad(),{}));
        }
        std::cout<<"|\n";
    }
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.frame();
    centre(d,xr);
    rests(d,xr);

    // F10: one squeeze takes the lever, the next one leaves it.
    xr.simulatedKeys[3]=true;d.frame();xr.simulatedKeys[3]=false;d.frame();
    d.squeeze(0,1);d.frame();d.squeeze(0,0);d.frame();
    CHECK(d.holds(0) && d.holds(0));
    d.squeeze(0,1);d.frame();d.squeeze(0,0);d.frame();
    CHECK(!d.holds(0));
    xr.simulatedKeys[3]=true;d.frame();xr.simulatedKeys[3]=false;d.frame();

    // The pause menu opens over a held lever and trigger: neither reaches it.
    for(int i=0;i<2;++i) d.squeeze(i,1);
    d.frame();d.frame();
    d.set(1,{{trigger,on}},true);d.frame();
    CHECK(d.pad().bRightTrigger==255);
    xr.menus(true);d.frame();
    CHECK(same(d.pad(),{}));
    d.set(1,{{trigger,on}},false);
    for(int i=0;i<2;++i) d.squeeze(i,0);
    d.frame();
    // A hand on the lap: no lever near, in part no pose at all.
    d.hands(false);hand[0].tracked=false;d.frame();
    std::cout<<"\n|menu|left|right|\n|---|---|---|\n";
    for(const auto& p:menus(profile)){
        std::cout<<"|"<<p.what;
        for(int i=0;i<2;++i){
            if(!d.has(i,p)){std::cout<<"| ";continue;}
            d.set(i,p.set,true);d.frame();
            const auto got=d.pad();
            if(!same(got,p.pad[i])) std::cerr<<"menu "<<p.what<<" hand "<<i<<": "<<text(got)<<" for "<<text(p.pad[i])<<"\n";
            CHECK(same(got,p.pad[i]));
            std::cout<<"|"<<text(got);
            Clock().pass(300);  // held: no flick
            d.set(i,p.set,false);d.frame();
            CHECK(same(d.pad(),{}));
        }
        std::cout<<"|\n";
    }
    // Either stick selects (110): the right one by a flick, and held while the pause menu is up.
    if(profile.find("vive")==profile.npos) for(bool paused:{false,true}){
        Clock clock;
        const auto frame=[&](ULONGLONG ms){clock.pass(ms);d.frame();return d.pad();};
        xr.menus(true,paused);frame(11);
        const Set up1{{stick,{0,1}}};
        d.set(1,up1,true);
        auto got=frame(11);
        CHECK(same(got,paused?XINPUT_GAMEPAD{0,0,0,0,full,0,full}:lean(1,0,full)));
        if(paused) for(int k=0;k<40;++k) CHECK(same(frame(11),got));
        else frame(60);
        d.set(1,up1,false);
        got=frame(11);
        CHECK(same(got,paused?XINPUT_GAMEPAD{}:lean(0,0,full)));
        if(!paused) CHECK(same(frame(80),lean(0,0,full)));
        CHECK(same(frame(paused?11:20),{}) && same(frame(200),{}));
        d.set(1,up1,true);frame(11);
        for(int k=0;k<30;++k) frame(11);
        CHECK(same(frame(11),paused?XINPUT_GAMEPAD{0,0,0,0,full,0,full}:lean(1,0,full)));
        d.set(1,up1,false);
        for(int k=0;k<20;++k) CHECK(same(frame(11),{}));
    }
    // Where no AC is flown the sticks pressed in are SELECT and START (173), for as long as they are held, and neither takes the view anew.
    // In the pause menu of a sortie both are the game's own.
    if(exists(profile,std::string(sides[1])+"/input/thumbstick/click")){
        const Set press{{"/input/thumbstick/click",on}};
        for(bool noFlight:{false,true}){
            xr.menus(true,false,noFlight);d.frame();
            for(int i=0;i<2;++i){
                const WORD own=i?XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB;
                const WORD is=!noFlight?own:i?WORD(own|XINPUT_GAMEPAD_START):XINPUT_GAMEPAD_BACK;
                d.set(i,press,true);
                for(int k=0;k<4;++k){d.frame();CHECK(!d.reset && d.pad().wButtons==is);}
                d.set(i,press,false);d.frame();CHECK(!d.reset && !d.pad().wButtons);
            }
        }
    }
    xr.menus(true);
    // Switched off in a menu: no pad at all, and nothing held comes back with them.
    d.set(1,{{trigger,on}},true);d.frame();CHECK(d.pad().bRightTrigger==255);
    rig.asleep=true;d.frame();CHECK(!xr.pad());
    rig.asleep=false;d.frame();CHECK(same(d.pad(),{}));
    d.set(1,{{trigger,on}},false);d.frame();
    if(d.force){ // resting fingers are no shoulder button
        d.squeeze(0,.3f);d.frame();CHECK(same(d.pad(),{}));
        d.squeeze(0,0);d.frame();
    }
    // Taking a lever in a menu is no shoulder button, nor is leaving it with the hand still closed.
    hand[0].tracked=true;d.hands(true);d.frame();
    d.squeeze(0,1);d.frame();CHECK(same(d.pad(),{}));d.frame();CHECK(same(d.pad(),{}));
    d.hands(false);d.frame();d.frame();CHECK(same(d.pad(),{}));
    d.squeeze(0,0);d.frame();d.squeeze(0,1);d.frame();
    CHECK(d.pad().wButtons==XINPUT_GAMEPAD_LEFT_SHOULDER);
    d.squeeze(0,0);d.frame();
    // Confirming the way out of the menu must not fire once the AC is back.
    d.hands(true);
    for(int i=0;i<2;++i) d.squeeze(i,1);
    d.set(1,{{trigger,on}},true);d.frame();d.frame();
    xr.menus(false);d.frame();
    CHECK(!d.pad().bRightTrigger && !d.pad().wButtons);
    d.set(1,{{trigger,on}},false);d.frame();
    d.set(1,{{trigger,on}},true);d.frame();
    CHECK(d.pad().bRightTrigger==255);
    d.set(1,{{trigger,on}},false);d.frame();
    // F11 takes the controllers away, from the menus too, and gives them back.
    xr.simulatedKeys[4]=true;d.frame();xr.simulatedKeys[4]=false;d.frame();
    CHECK(!xr.pad());
    xr.menus(true);d.frame();CHECK(!xr.pad());xr.menus(false);d.frame();
    xr.simulatedKeys[4]=true;d.frame();xr.simulatedKeys[4]=false;d.frame();d.frame();
    CHECK(xr.pad());
    question(d,xr);
    viewBack(d,xr);
    detached(d,xr);
    unseen(d,xr);
    flat(d,xr,f);
    pressedIn(d,xr,f);
    dropped(d,xr,f);
    // Another window in front, or the dashboard: silent, and live again afterwards without a key.
    xr.simulatedKeys[0]=false;d.frame();
    xr.menus(true);d.frame();
    CHECK(same(xr.pad().value_or(XINPUT_GAMEPAD{}),{}));
    xr.simulatedKeys[0]=true;xr.menus(false);d.frame();d.frame();
    CHECK(xr.leverOutput());
    // The light tick of the ring, 30 ms: longer where the runtime has named a controller that needs it.
    const int least=controllers::shortest(profile);
    CHECK(least==(profile.find("microsoft")!=profile.npos?40:profile.find("valve")!=profile.npos?10:20));
    const auto ring=[&]{
        d.hands(false);d.frame();d.frame();
        lastPulse[0]=0;
        d.reach(0,ringAt(xr),0);d.frame();
        d.hands(false);d.frame();
        return int(lastPulse[0]/1'000'000);
    };
    const int before=ring();
    controllerNews=true;
    const int after=ring();
    std::cout<<"tick of the ring "<<before<<" ms, with the controller named "<<after<<" ms\n";
    CHECK(!controllerNews && before==30 && after==std::max(30,least));
    rightHoldFeedback(d,xr);
    // An Index and a Touch say when a finger is off the trigger, the others say nothing of it.
    for(int i:{0,1}) CHECK(xr.cabin().fingerPoint.lets[i]==exists(profile,std::string(sides[i])+"/input/trigger/touch"));
    float sensed[2]{-2,-2};
    xr.simulatedCheckContext=sensed;
    xr.simulatedCheck=[](void* ctx,const HandInput (&h)[2],const Buttons (&)[2],const Levers&,const XrPosef&,
                         const AuxSwitches&,const Ignition&,const XINPUT_GAMEPAD*,unsigned){
        for(int i:{0,1}) static_cast<float*>(ctx)[i]=h[i].thumb;
    };
    for(int i:{0,1}){
        const bool index=profile.find("index")!=profile.npos;
        if(!index && profile.find("oculus")==profile.npos) continue;
        d.hands(true);d.frame();
        for(auto path:{"/input/thumbstick/touch",index?"/input/trackpad/touch":"/input/thumbrest/touch",
                       index || i?"/input/a/touch":"/input/x/touch",index || i?"/input/b/touch":"/input/y/touch"}){
            const Set one{{path,{1,0}}};
            d.set(i,one,true);d.frame();CHECK(sensed[i]==1);
            d.set(i,one,false);d.frame();CHECK(sensed[i]==0);
        }
    }
    xr.simulatedCheck=nullptr;xr.simulatedCheckContext=nullptr;
    // Nothing bound was left out above.
    for(const auto& [action,path]:rig.bound[profile])
        if(!path.ends_with("/pose") && !path.ends_with("/haptic") && !d.used.count(path)){
            std::cerr<<"not driven: "<<path<<"\n";CHECK(false);
        }
    std::cout<<d.used.size()<<" controls, "<<d.frames<<" frames\n";
}

// An old runtime without the extras, then one without a face button.
void refuse(const ervr::Dx12Frame& f,const std::wstring& mesh){
    const std::string index="/interaction_profiles/valve/index_controller";
    for(int k=0;k<2;++k){
        rig.profile=index;
        rig.refused={k?"/input/b/click":"/output/haptic"};
        Display xr;
        opened(xr,f,mesh);
        const auto& all=rig.bound[index];
        CHECK(k?all.size()==1 && all[0].second=="/user/hand/right/input/thumbstick":all.size()==14);
        xr.simulateHands(true);
        Desk d{xr,f,index};
        d.frame();d.hands(true);d.frame();d.frame();
        CHECK(xr.leverOutput()==!k);       // only a stick: no levers
        if(!k){d.squeeze(1,1);d.frame();d.frame();CHECK(d.holds(1));}
        rig.raw["/user/hand/right/input/thumbstick"]={0,-1};d.frame();
        CHECK(!d.reset);
    }
    rig.refused.clear();
}

// No controller has been seen since the game began, and there is a gamepad: the pilot's own hands follow it, View held sends them
// to the switches, and the game keeps its pad for itself. The first controller that is seen has the cabin at once.
void padAlone(const ervr::Dx12Frame& f,const std::wstring& mesh){
    const std::string index="/interaction_profiles/valve/index_controller";
    rig.profile=index;
    Display xr;
    opened(xr,f,mesh);
    xr.simulateHands(true);
    Desk d{xr,f,index};
    rig.asleep=true;hand[0].tracked=hand[1].tracked=false;
    const auto& now=xr.cabin();
    const auto frames=[&](int n){for(int k=0;k<n;++k){d.frame();CHECK(!xr.leverOutput() && !xr.pad());}};
    const auto until=[&](int n,auto what){int k=0;while(k<n && !what()){frames(1);++k;}return k<n;};
    const auto held=[&]{return now.levers.side[0].latched && now.levers.side[1].latched;};
    frames(20);CHECK(!xr.handsFollow() && !held() && !xr.padWanted());          // one may still be switched on
    CHECK(until(200,[&]{return xr.handsFollow();}) && until(10,held) && xr.padWanted());    // without padWanted() the MOD never sees the pad of a player who has no controllers on
    // The sticks go with the pad.
    const auto rest=now.levers.side[0].axis;
    xr.simulatedPad.sThumbLX=32767;frames(20);
    const auto off=now.levers.side[0].axis;
    CHECK(held() && off.x>rest.x+.5f);
    xr.simulatedPad={};frames(20);
    // A cold cabin: nothing by itself, nothing in the game's menu, and by the button all of it.
    xr.simulatedIgnition(true);frames(40);
    const auto cold=[&]{return std::all_of(std::begin(now.ignition.travel),std::end(now.ignition.travel),[](float v){return v==0;});};
    CHECK(now.starting() && cold());
    xr.menus(true);xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;frames(120);CHECK(cold());
    xr.simulatedPad={};xr.menus(false);frames(5);
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;
    CHECK(until(900,[&]{return now.ignition.powered;}));
    xr.simulatedPad={};
    CHECK(until(900,[&]{return !now.starting() && held();}));
    frames(4);          // let go of in between
    // Held on in a cabin that runs: IFF OVERRIDE, once for a hold.
    allylock::board().off();
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;frames(300);
    CHECK(allylock::board().on());
    xr.simulatedPad={};CHECK(until(200,held));
    allylock::board().off();
    // The scan button held: AUTO SCAN, which asks every half second.
    CHECK(!now.scan.automatic);
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_DPAD_DOWN;frames(200);
    xr.simulatedPad={};CHECK(until(200,held) && now.scan.automatic);
    int asked=0;
    for(int k=0;k<180;++k){frames(1);asked+=xr.scanRequest().hand>=0;}
    CHECK(asked>=3 && asked<=4);
    // Another window in front: they let go. And a controller at last: its own hands, and nothing the others held.
    xr.simulatedFront=false;frames(3);CHECK(!xr.handsFollow() && !held());
    xr.simulatedFront=true;frames(10);CHECK(xr.handsFollow() && held());
    xr.simulatedPad.sThumbLX=32767;xr.simulatedPad.bRightTrigger=255;frames(5);
    rig.asleep=false;hand[0].tracked=hand[1].tracked=true;d.hands(false);
    d.frame();CHECK(!xr.handsFollow() && !held());
    d.frame();d.frame();CHECK(xr.leverOutput() && same(d.pad(),{}) && !xr.padWanted());
    rig.asleep=true;hand[0].tracked=hand[1].tracked=false;
    for(int k=0;k<200;++k) d.frame();
    CHECK(!xr.handsFollow());
    // Seen since then, and laid down for the gamepad: after two seconds, with the first thing that is done on it.
    rig.asleep=false;hand[0].tracked=hand[1].tracked=true;xr.simulatedPad={};xr.simulatedPadPlays=true;
    for(int k=0;k<250;++k){d.frame();CHECK(!xr.handsFollow());}
    CHECK(xr.leverOutput());
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;frames(1);CHECK(xr.handsFollow());
    frames(3);CHECK(xr.handsFollow()); // gamepad following does not synthesize XR stick input
    xr.simulatedPad={};CHECK(until(20,held));
    // A cold cabin: by the button, as without any controller.
    xr.simulatedIgnition(false);frames(5);xr.simulatedIgnition(true);frames(20);CHECK(now.starting() && xr.handsFollow());
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;CHECK(until(900,[&]{return now.ignition.powered;}));
    xr.simulatedPad={};CHECK(until(900,[&]{return !now.starting() && held();}));
    // A controller is gripped again.
    d.squeeze(1,1);d.frame();CHECK(!xr.handsFollow() && !held());
    d.squeeze(1,0);d.frame();d.frame();CHECK(xr.leverOutput() && same(d.pad(),{}));
    xr.simulatedPadPlays=false;
    // A dark sortie with the controllers in the hands (BACKLOG 161). Their A is not the one that starts it, however often. One press of
    // the gamepad's is: the hands of the pilot come for as long as that takes, and then the cabin is the controllers' again.
    xr.simulatedIgnition(true);
    xr.follow({.sortie=true,.play=true});xr.follow({.play=true});
    for(int k=0;k<150;++k){
        d.set(1,{{"/input/a/click",{1,0}}},k/5%2!=0);
        d.frame();
        CHECK(now.starting() && cold() && !xr.handsFollow() && !xr.pad() && xr.powerless() && xr.disarmed());
    }
    d.set(1,{{"/input/a/click",{1,0}}},false);
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;d.frame();xr.simulatedPad={};
    CHECK(xr.handsFollow());
    int took=1;
    for(;!now.ignition.powered && took<600;++took){d.frame();CHECK(!xr.pad() && !xr.leverOutput());}
    CHECK(now.ignition.powered && took<450);
    for(int k=0;k<900 && now.starting();++k){CHECK(!xr.pad() && xr.powerless() && xr.disarmed());d.frame();}
    CHECK(!now.starting());
    for(int k=0;k<30;++k) d.frame();
    CHECK(!xr.handsFollow() && xr.leverOutput() && !xr.powerless() && !xr.disarmed());
    d.hands(false);d.squeeze(0,0);d.squeeze(1,0);d.frame();d.frame();
    d.hands(true);d.frame();d.squeeze(0,1);d.squeeze(1,1);d.frame();d.frame();
    CHECK(held());
    d.squeeze(0,0);d.squeeze(1,0);d.hands(false);d.frame();
    std::cout<<"a gamepad alone: the pilot's own hands follow it and work the switches\n";
}

void logic(){
    using namespace controllers;
    static_assert(shortest("")==0 && shortest("/interaction_profiles/khr/simple_controller")==0);
    // A press keeps its half until the release, whatever the thumb does.
    PadZone z;Buttons b;
    face(z,{{0,.6f},true,true},true,false,b);CHECK(b.secondary && !b.primary);
    face(z,{{0,-.6f},true,true},true,false,b);CHECK(b.secondary && !b.primary);
    face(z,{{0,-.6f},true,false},true,false,b);CHECK(!b.secondary && !b.primary);
    // A wand without the levers moves the AC by touch; a press on either half is the lower button, the quick boost.
    b={};z={};
    face(z,{{.2f,.9f},true,false},false,true,b);CHECK(b.stick.x==.2f && b.stick.y==.9f && !b.primary && !b.secondary);
    face(z,{{.2f,.9f},true,true},false,true,b);CHECK(b.stick.y==.9f && b.primary && !b.secondary);
    b={};z={};
    face(z,{{.2f,-.9f},true,true},false,true,b);CHECK(b.stick.y==-.9f && b.primary && !b.secondary);
    b={};z={};
    face(z,{{.2f,.9f},true,false},false,false,b);CHECK(!b.stick.x && !b.stick.y); // a resting thumb spends no repair kit
    // What the game shows, and for how long.
    Menus m;
    scene::Reading play{.known=true,.control=true,.ap=9000};
    CHECK(!m.step(play,1000));
    auto flicker=play;flicker.control=false;
    CHECK(!m.step(flicker,1010) && !m.step(play,1100) && !m.step(flicker,1110) && m.step(flicker,1260));
    CHECK(!m.step(play,1270));
    auto pause=play;pause.paused=true;
    CHECK(m.step(pause,1280) && !m.step(play,1290));
    auto film=play;film.film=true;
    CHECK(m.step(film,1300) && !m.step(play,1310)); // the AC may count as driven behind a film
    auto dead=play;dead.ap.reset();
    CHECK(!m.step(dead,2000) && !m.step(dead,2990) && m.step(dead,3000));
    CHECK(!m.step({},3010)); // unreadable: never a menu
    // RESULT stands in front of an AC that still counts as driven, also one that lies there with AP 1.
    CHECK(!m.step(play,3020) && m.step(play,3030,true) && m.step(play,9000,true) && !m.step(play,9010));
    auto lies=play;lies.ap=1;
    CHECK(!m.step(lies,9020) && m.step(lies,9030,true) && !m.step({},9040,true));
}

// Which part of the work this process does: 2/3 = the second of three. Together they do all of it.
struct Share {
    unsigned part{1},of{1};
    static std::optional<Share> read(const wchar_t* text){
        Share s;
        wchar_t rest{};
        if(swscanf_s(text,L"%u/%u%c",&s.part,&s.of,&rest,1u)!=2 || !s.part || s.part>s.of || s.of>std::size(controllers::profiles)+1) return {};
        return s;
    }
    bool takes(size_t job) const {return job%of==part-1;}
};
bool all(const std::wstring& mesh,const std::filesystem::path& dir,Share share){
    using Microsoft::WRL::ComPtr;
    logic();
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();
    ComPtr<ID3D12Resource> back;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=256;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&back))));
    const ervr::Dx12Frame f{dev.Get(),queue.Get(),back.Get(),256,256,DXGI_FORMAT_R8G8B8A8_UNORM};
    std::filesystem::create_directories(dir);
    ervr::LogInit((dir/L"controllers.log").wstring(),ervr::LogLevel::Info);
    size_t job=0,done=0;
    for(const auto& p:controllers::profiles) if(share.takes(job++)){drive(p.name,f,mesh);++done;}
    if(share.takes(job++)){refuse(f,mesh);padAlone(f,mesh);++done;}
    CHECK(done && (share.of>1 || done==job));
    std::cout<<"\n"<<(share.of>1?"its share of the":"all")<<" controllers driven: "<<done<<" of "<<job<<"\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    const auto share=argc==4?Share::read(argv[3]):argc==3?std::optional<Share>{Share{}}:std::nullopt;
    if(!share){std::cerr<<"usage: controllers_test <cockpit.ac6mesh> <scratch dir> [part/of]\n";return 2;}
    return all(argv[1],argv[2],*share)?0:1;
}
