// The VR pad through ISteamInput, with a stand-in for Steam and one for the game's own
// device (1.09: 0x142A35870, 0x14300AD40, 0x14300AEC0, 0x14300B420, 0x143008940).
// No Steam, no hook in another module, no controller.
#define AC6VR_STEAM_ROUTE_TEST
#include "pad_delivery.hpp"
#include "steam_route.hpp"
#include "manual_steam.hpp"
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {
using namespace ac6;
using namespace ac6::steampad;
using Handle=ac6::steampad::Handle; // not the seat lever's
int line{};
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"steam_pad:%d (from %d): %s\n",__LINE__,line,#x);std::exit(1);}}while(false)
#define AT line=__LINE__

// SteamInput006 in its published order. The compiler lays out the table and the hidden
// result argument, so the replacements are called exactly as the game calls Steam.
struct Interface {
    virtual bool Init(bool)=0; virtual bool Shutdown()=0; virtual bool Manifest(const char*)=0;
    virtual void RunFrame(bool)=0; virtual bool Wait(bool,uint32_t)=0; virtual bool NewData()=0;
    virtual int GetConnectedControllers(Handle*)=0;
    virtual void DeviceCallbacks()=0; virtual void ActionCallbacks(void*)=0;
    virtual Handle GetActionSetHandle(const char*)=0; virtual void ActivateActionSet(Handle,Handle)=0;
    virtual Handle GetCurrentActionSet(Handle)=0;
    virtual void ActivateActionSetLayer(Handle,Handle)=0; virtual void DeactivateActionSetLayer(Handle,Handle)=0;
    virtual void DeactivateAllActionSetLayers(Handle)=0; virtual int GetActiveActionSetLayers(Handle,Handle*)=0;
    virtual Handle GetDigitalActionHandle(const char*)=0; virtual Digital GetDigitalActionData(Handle,Handle)=0;
    virtual int GetDigitalActionOrigins(Handle,Handle,Handle,int32_t*)=0; virtual const char* DigitalName(Handle)=0;
    virtual Handle GetAnalogActionHandle(const char*)=0; virtual Analog GetAnalogActionData(Handle,Handle)=0;
    virtual int GetAnalogActionOrigins(Handle,Handle,Handle,int32_t*)=0;
    virtual const char* Png(int,int,uint32_t)=0; virtual const char* Svg(int,uint32_t)=0; virtual const char* Legacy(int)=0;
    virtual const char* OriginName(int)=0; virtual const char* AnalogName(Handle)=0;
    virtual void StopMomentum(Handle,Handle)=0; virtual void Motion(Handle)=0;
    virtual void TriggerVibration(Handle,unsigned short,unsigned short)=0;
    virtual void VibrationExtended(Handle,unsigned short,unsigned short,unsigned short,unsigned short)=0;
    virtual void Haptic(Handle,int,uint8_t,char,uint8_t,char)=0; virtual void Led(Handle,uint8_t,uint8_t,uint8_t,unsigned)=0;
    virtual void Pulse(Handle,int,unsigned short)=0;
    virtual void PulseRepeated(Handle,int,unsigned short,unsigned short,unsigned short,unsigned)=0;
    virtual bool ShowBindingPanel(Handle)=0; virtual int GetInputTypeForHandle(Handle)=0;
    virtual Handle ForGamepad(int)=0; virtual int GamepadFor(Handle)=0; virtual const char* XboxName(int)=0;
    virtual const char* XboxGlyph(int)=0; virtual int FromXbox(Handle,int)=0; virtual int Translate(int,int)=0;
    virtual bool Revision(Handle,int*,int*)=0; virtual uint32_t RemotePlay(Handle)=0; virtual uint16_t Settings()=0;
};

struct Steam final : Interface {
    struct Pad { XINPUT_GAMEPAD state{}; bool active=true; Handle set{}; float exact{}; };
    std::map<Handle,Pad> pads;            // connected
    std::vector<Handle> order;
    bool configured{};                    // action names exist only with a controller's configuration
    // Steam numbers the sets, the buttons and the sticks apart, each from 1: the third button and the third stick have the same
    // number. `apart` is the made-up Steam before 42m, with one row of numbers for all.
    enum Kind { Set,Button_,Stick,Kinds };
    std::map<std::string,Handle> names,kinds[Kinds];
    bool apart{};
    unsigned dataCalls{},rumbles{},panels{};
    std::set<Handle> gone;
    void plug(Handle h){pads[h]={};order.push_back(h);configured=true;gone.erase(h);}
    void unplug(Handle h){pads.erase(h);std::erase(order,h);gone.insert(h);}
    void known(Handle c) const {CHECK(pads.count(c) || gone.count(c));} // nothing made up reaches Steam
    Handle name(const char* n,Kind k){
        if(!configured) return 0;
        auto& h=names[n];
        if(!h) h=kinds[k][n]=apart?100+names.size():kinds[k].size()+1;
        return h;
    }
    const char* find(Handle a,Kind k){for(auto& [n,h]:kinds[k]) if(h==a) return n.c_str();CHECK(!"unknown action");return "";}

    bool Init(bool) override {return true;} bool Shutdown() override {return true;} bool Manifest(const char*) override {return true;}
    void RunFrame(bool) override {} bool Wait(bool,uint32_t) override {return false;} bool NewData() override {return false;}
    int GetConnectedControllers(Handle* out) override {int n=0;for(auto h:order) out[n++]=h;return n;}
    void DeviceCallbacks() override {} void ActionCallbacks(void*) override {}
    Handle GetActionSetHandle(const char* n) override {return name(n,Set);}
    void ActivateActionSet(Handle c,Handle s) override {known(c);CHECK(s && s==names[setName]);if(pads.count(c)) pads[c].set=s;}
    Handle GetCurrentActionSet(Handle c) override {known(c);return pads.count(c)?pads[c].set:0;}
    void ActivateActionSetLayer(Handle c,Handle) override {known(c);} void DeactivateActionSetLayer(Handle c,Handle) override {known(c);}
    void DeactivateAllActionSetLayers(Handle c) override {known(c);}
    int GetActiveActionSetLayers(Handle c,Handle*) override {known(c);return 0;}
    Handle GetDigitalActionHandle(const char* n) override {return name(n,Button_);}
    Digital GetDigitalActionData(Handle c,Handle a) override {
        known(c);++dataCalls;
        const std::string n=find(a,Button_);
        if(!pads.count(c) || !pads[c].active || !pads[c].set) return {};
        for(auto& b:buttons) if(n==b.name) return {uint8_t((pads[c].state.wButtons&b.bit)!=0),1};
        return {};
    }
    int GetDigitalActionOrigins(Handle c,Handle s,Handle a,int32_t* out) override {known(c);CHECK(s==names[setName]);find(a,Button_);out[0]=7;return 1;}
    const char* DigitalName(Handle) override {return "";}
    Handle GetAnalogActionHandle(const char* n) override {return name(n,Stick);}
    Analog GetAnalogActionData(Handle c,Handle a) override {
        known(c);++dataCalls;
        const std::string n=find(a,Stick);
        if(!pads.count(c) || !pads[c].active || !pads[c].set) return {};
        const auto& p=pads[c].state;const float e=pads[c].exact;
        if(n==axes[LeftStick]) return {6,p.sThumbLX/32767.f+e,p.sThumbLY/32767.f,1};
        if(n==axes[RightStick]) return {6,p.sThumbRX/32767.f+e,p.sThumbRY/32767.f,1};
        if(n==axes[LeftTrigger]) return {10,p.bLeftTrigger/255.f+e,0,1};
        if(n==axes[RightTrigger]) return {10,p.bRightTrigger/255.f+e,0,1};
        return {};
    }
    int GetAnalogActionOrigins(Handle c,Handle s,Handle a,int32_t* out) override {known(c);CHECK(s==names[setName]);find(a,Stick);out[0]=8;return 1;}
    const char* Png(int,int,uint32_t) override {return "";} const char* Svg(int,uint32_t) override {return "";}
    const char* Legacy(int) override {return "";} const char* OriginName(int) override {return "";}
    const char* AnalogName(Handle) override {return "";}
    void StopMomentum(Handle,Handle) override {} void Motion(Handle) override {}
    void TriggerVibration(Handle c,unsigned short,unsigned short) override {known(c);++rumbles;}
    void VibrationExtended(Handle,unsigned short,unsigned short,unsigned short,unsigned short) override {}
    void Haptic(Handle,int,uint8_t,char,uint8_t,char) override {} void Led(Handle,uint8_t,uint8_t,uint8_t,unsigned) override {}
    void Pulse(Handle,int,unsigned short) override {}
    void PulseRepeated(Handle,int,unsigned short,unsigned short,unsigned short,unsigned) override {}
    bool ShowBindingPanel(Handle c) override {known(c);++panels;return true;}
    int GetInputTypeForHandle(Handle c) override {if(c) known(c);return c?13:0;}
    Handle ForGamepad(int) override {return 0;} int GamepadFor(Handle) override {return -1;}
    const char* XboxName(int) override {return "xbox";} const char* XboxGlyph(int) override {return "";}
    int FromXbox(Handle,int) override {return 0;} int Translate(int,int) override {return 0;}
    bool Revision(Handle,int*,int*) override {return false;} uint32_t RemotePlay(Handle) override {return 0;}
    uint16_t Settings() override {return 77;}
};
__declspec(noinline) Interface* opaque(Interface* p){static Interface* volatile at;at=p;return at;} // no direct calls

// The game's device, as it was read in the game's code.
struct Device {
    Interface* in{};
    // The game's own order of the names; a poll stops at the first handle that is 0.
    std::vector<const char*> digitalNames,analogNames;
    Handle digital[32]{},analog[16]{},sets[2]{};
    Handle active{};         // from Steam's action event: the controller used last
    Handle bound{};
    unsigned set{};
    bool present{},toggle{};
    unsigned ticks{};
    uint8_t keys[32]{};
    float sticks[32]{};
    explicit Device(Interface* i):in(i){
        for(auto& b:buttons) digitalNames.push_back(b.name);
        for(auto n:axes) analogNames.push_back(n);
        set=1;
    }
    void bind(Handle c){
        Handle layers[16]{};int n=0;
        if(!bound){
            if(!digital[0]){
                for(size_t i=0;i<digitalNames.size();++i) digital[i]=in->GetDigitalActionHandle(digitalNames[i]);
                for(size_t i=0;i<analogNames.size();++i) analog[i]=in->GetAnalogActionHandle(analogNames[i]);
                sets[1]=in->GetActionSetHandle(setName);
            }
        }else n=in->GetActiveActionSetLayers(bound,layers);
        bound=c;
        in->DeactivateAllActionSetLayers(bound);
        in->ActivateActionSet(bound,sets[set]);
        for(int i=0;i<n;++i) if(layers[i]!=sets[set]) in->ActivateActionSetLayer(bound,layers[i]);
        pictures();
    }
    int pictures(){
        int32_t out[8]{};int found=0;
        Handle layers[16]{};
        in->GetActiveActionSetLayers(bound,layers);
        for(auto h:digital) if(h) found+=in->GetDigitalActionOrigins(bound,sets[set],h,out);
        for(auto h:analog) if(h) found+=in->GetAnalogActionOrigins(bound,sets[set],h,out);
        return found;
    }
    void frame(){
        ++ticks;
        in->RunFrame(true);
        if(!bound){
            Handle list[16]{};
            if(in->GetConnectedControllers(list)>0){bind(list[0]);present=true;}
            if(!bound) return;
        }
        if(active && active!=bound) bind(active);
        if(ticks%3==0){
            if((toggle=!toggle)) pictures();
            else{
                Handle list[16]{};present=false;
                const int n=in->GetConnectedControllers(list);
                CHECK(n<=16);
                for(int i=0;i<n;++i) present|=list[i]==bound;
            }
        }
        std::memset(keys,0,sizeof(keys));std::memset(sticks,0,sizeof(sticks));
        if(!present) return;
        for(int i=0;i<32 && digital[i];++i){const auto d=in->GetDigitalActionData(bound,digital[i]);keys[i]=d.active?d.state:0;}
        for(int i=0;i<16 && analog[i];++i){
            const auto a=in->GetAnalogActionData(bound,analog[i]);
            if(a.active){sticks[2*i]=a.x;sticks[2*i+1]=a.y;}
        }
    }
    XINPUT_GAMEPAD sees() const {
        XINPUT_GAMEPAD p{};
        for(size_t i=0;i<buttons.size();++i) if(keys[i]) p.wButtons|=buttons[i].bit;
        const auto a=[&](int i){return SHORT(std::lround(sticks[i]*32767));};
        p.sThumbLX=a(0);p.sThumbLY=a(1);p.sThumbRX=a(2);p.sThumbRY=a(3);
        p.bLeftTrigger=BYTE(std::lround(sticks[4]*255));p.bRightTrigger=BYTE(std::lround(sticks[6]*255));
        return p;
    }
};
bool same(const XINPUT_GAMEPAD& a,const XINPUT_GAMEPAD& b){return !std::memcmp(&a,&b,sizeof(a));}

// The same delivery as pad.cpp, without its window and its log.
struct Vr {
    SwitchPulse overlay;
    PadDelivery delivery;
    bool focused=true;
    unsigned polls{};
    static bool mix(void* c,XINPUT_STATE& s,bool connected){
        auto& v=*static_cast<Vr*>(c);++v.polls;
        return v.delivery.read(v.overlay,s,GetTickCount64(),v.focused,connected);
    }
    bool send(const XINPUT_GAMEPAD& p,unsigned trace=0){
        Route::offer();
        return delivery.publish(overlay,&p,{},trace,GetTickCount64(),focused,true);
    }
    void none(){delivery.publish(overlay,nullptr,{},0,GetTickCount64(),focused,true);}
};
struct World {
    std::unique_ptr<Steam> steam=std::make_unique<Steam>();
    Interface* in{};
    std::unique_ptr<Device> game;
    Vr vr;
    explicit World(bool attach=true){
        Route::forget();
        in=opaque(steam.get());
        game=std::make_unique<Device>(in);
        if(attach) hook();
    }
    void hook(){CHECK(Route::attach(in,0,UINTPTR_MAX,Vr::mix,&vr)==Route::Result::attached);}
    XINPUT_GAMEPAD step(const XINPUT_GAMEPAD& p){vr.send(p);game->frame();return game->sees();}
};
std::vector<XINPUT_GAMEPAD> controls(){
    std::vector<XINPUT_GAMEPAD> all;
    for(auto& b:buttons) if(b.bit!=XINPUT_GAMEPAD_DPAD_LEFT){XINPUT_GAMEPAD p{};p.wButtons=b.bit;all.push_back(p);}
    XINPUT_GAMEPAD p{};p.wButtons=XINPUT_GAMEPAD_DPAD_LEFT;all.push_back(p);
    all.push_back({0,255,0});all.push_back({0,0,255});all.push_back({0,128,0});
    for(SHORT v:{SHORT(32767),SHORT(-32767),SHORT(9000)}){
        all.push_back({0,0,0,v,0,0,0});all.push_back({0,0,0,0,v,0,0});
        all.push_back({0,0,0,0,0,v,0});all.push_back({0,0,0,0,0,0,v});
    }
    for(int k=AuxSwitches::Scan;k<AuxSwitches::Count;++k) all.push_back(switchPad({},AuxSwitches::Slot(k),false));
    all.push_back(switchPad({},AuxSwitches::None,true));
    return all;
}
const XINPUT_GAMEPAD idle{};

// The names against the manual sessions' own list (manual_steam.hpp), which was checked
// with a controller in play. Same order as there.
void names(){
    AT;constexpr WORD order[]={XINPUT_GAMEPAD_RIGHT_THUMB,XINPUT_GAMEPAD_LEFT_THUMB,XINPUT_GAMEPAD_RIGHT_SHOULDER,
        XINPUT_GAMEPAD_LEFT_SHOULDER,XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_X,XINPUT_GAMEPAD_Y,
        XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_DPAD_DOWN,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_DPAD_RIGHT,
        XINPUT_GAMEPAD_START,XINPUT_GAMEPAD_BACK};
    static_assert(std::size(order)==std::size(menu::steam::actions) && std::size(order)==std::tuple_size_v<decltype(buttons)>);
    for(size_t i=0;i<std::size(order);++i){
        int found=0;
        for(auto& b:buttons) if(!std::strcmp(b.name,menu::steam::actions[i])){CHECK(b.bit==order[i]);++found;}
        CHECK(found==1);
    }
    // isteaminput.h: XBoxOne_A..RightBumper 114..119, Menu, View, the two trigger pulls,
    // left stick 126, 127, right stick 132, 133, D-pad 138..141.
    const auto picture=[](WORD bit){for(size_t i=0;i<buttons.size();++i) if(buttons[i].bit==bit) return pictures[i];return 0;};
    constexpr int numbers[]={133,127,119,118,114,115,116,117,138,139,140,141,120,121};
    for(size_t i=0;i<std::size(order);++i) CHECK(picture(order[i])==numbers[i]);
    CHECK(pictures[14+LeftStick]==126 && pictures[14+RightStick]==132 && pictures[14+LeftTrigger]==122 && pictures[14+RightTrigger]==124);
}

// Without a controller: nothing changes until a VR pad exists, then every control arrives.
void alone(){
    AT;World w;
    for(int i=0;i<8;++i) w.game->frame();
    CHECK(!w.game->bound && !w.vr.polls && !w.steam->dataCalls);
    w.step(idle);
    CHECK(w.game->bound==Pads::standIn && w.vr.delivery.recent(GetTickCount64()));
    for(auto h:w.game->digital) if(h) CHECK((h>>48)==0xAC6A);
    unsigned n=0;
    for(auto& p:controls()){
        CHECK(same(w.step(idle),idle));
        CHECK(same(w.step(p),p));
        ++n;
    }
    CHECK(same(w.step(idle),idle));
    CHECK(!w.steam->dataCalls && w.in->GetInputTypeForHandle(w.game->bound)==3);
    CHECK(w.game->pictures()==int(actionCount));
    int32_t shown[8]{};CHECK(w.in->GetDigitalActionOrigins(w.game->bound,w.game->sets[1],w.game->digital[5],shown)==1 && shown[0]==114);
    w.in->TriggerVibration(w.game->bound,1,1);CHECK(!w.steam->rumbles);
    // Nobody is behind the stand-in: the hands feel it (haptics.hpp).
    const auto hands=[]{return haptics::wish.take(haptics::clock());};
    hands();
    w.in->TriggerVibration(w.game->bound,0x8000,0x4000);
    if(const auto m=hands();!(std::abs(m.heavy-.5f)<.001f && std::abs(m.light-.25f)<.001f)) CHECK(!"rumble of the stand-in");
    w.in->TriggerVibration(w.game->bound,0,0);
    if(const auto m=hands();m.heavy || m.light) CHECK(!"rumble goes on");
    CHECK(!w.in->ShowBindingPanel(w.game->bound) && !w.steam->panels);
    // The headset is gone: 100 ms, then nothing is held.
    CHECK(same(w.step({0,0,0,0,32767,0,0}),{0,0,0,0,32767,0,0}));
    Sleep(130);w.game->frame();CHECK(same(w.game->sees(),idle));
    CHECK(same(w.step({XINPUT_GAMEPAD_A}),{XINPUT_GAMEPAD_A}));
    w.vr.none();w.game->frame();CHECK(same(w.game->sees(),idle));
    // Another window in front.
    w.vr.focused=false;CHECK(same(w.step({XINPUT_GAMEPAD_A}),idle));w.vr.focused=true;
    for(int i=0;i<20;++i) w.step(idle);
    CHECK(w.game->present && w.game->bound==Pads::standIn); // never reported as switched off
    std::printf("alone: %u states\n",n);
}
// All 18 answers of one frame are one sample of the VR pad.
void whole(){
    AT;World w;
    w.step(idle);
    auto& g=*w.game;
    w.vr.send({XINPUT_GAMEPAD_A,0,0,0,32767});
    CHECK(!w.in->GetDigitalActionData(g.bound,g.digital[0]).state);
    w.vr.send({XINPUT_GAMEPAD_B});
    CHECK(w.in->GetDigitalActionData(g.bound,g.digital[5]).state);  // A
    CHECK(!w.in->GetDigitalActionData(g.bound,g.digital[7]).state); // B
    CHECK(w.in->GetAnalogActionData(g.bound,g.analog[LeftStick]).y==1.f);
    g.frame();CHECK(same(g.sees(),{XINPUT_GAMEPAD_B}));
}
// A real controller alone gets exactly Steam's answers, with the route in place or not.
void real(){
    AT;World without(false);
    without.steam->plug(11);for(int i=0;i<3;++i) without.game->frame();

    World w;w.steam->plug(11);
    for(int offer=0;offer<2;++offer){
        for(auto& p:controls()) for(float e:{0.f,.00001f}){
            for(auto* x:{&w,&without}){x->steam->pads[11].state=p;x->steam->pads[11].exact=e;}
            w.game->frame();without.game->frame();
            CHECK(w.game->bound==11 && !std::memcmp(w.game->keys,without.game->keys,sizeof(w.game->keys)) &&
                  !std::memcmp(w.game->sticks,without.game->sticks,sizeof(w.game->sticks)));
        }
        w.steam->pads[11].active=without.steam->pads[11].active=false;
        w.game->frame();without.game->frame();
        const auto d=w.in->GetDigitalActionData(11,w.game->digital[0]);CHECK(!d.active && !d.state);
        CHECK(!std::memcmp(w.game->keys,without.game->keys,sizeof(w.game->keys)));
        w.steam->pads[11].active=without.steam->pads[11].active=true;
        Route::offer();
    }
    CHECK(w.game->pictures()==int(actionCount) && w.in->GetInputTypeForHandle(11)==13);
    w.in->TriggerVibration(11,1,1);CHECK(w.steam->rumbles==1);
    w.in->TriggerVibration(11,0xffff,0);CHECK(w.steam->rumbles==2 && haptics::wish.take(haptics::clock()).heavy==1); // and the hands as well
}
// Both: the one in use has the game, and the other only lies there (pad_turn.hpp).
void both(){
    AT;World w;w.steam->plug(11);
    w.step(idle);CHECK(w.game->bound==11);
    for(auto& p:controls()){CHECK(same(w.step(idle),idle));CHECK(same(w.step(p),p));}
    CHECK(same(w.step(idle),idle));
    auto& pad=w.steam->pads[11];
    pad.state={0,0,0,9000,-9000,0,0};pad.exact=.00001f;
    for(auto& p:controls()) CHECK(same(w.step(p),p));  // it lies there off its middle: nothing of it in what the hands do
    CHECK(same(w.step(idle),idle));                    // nor between
    pad.state={0,0,0,0,32767,0,0};
    CHECK(same(w.step({XINPUT_GAMEPAD_A}),{XINPUT_GAMEPAD_A})); // the hands have the game
    pad.state={};
    CHECK(same(w.step(idle),idle));
    Sleep(PadTurn::still+20);
    pad.state={0,0,0,3000,32767,0,0};
    w.step(idle);
    CHECK(w.game->sticks[0]==3000/32767.f+.00001f);     // the controller has it: its own values, unrounded
    pad.state={};pad.exact=0;
    CHECK(same(w.step(idle),idle));
    CHECK(same(w.step({XINPUT_GAMEPAD_A}),{XINPUT_GAMEPAD_A}));
    // Switched off: the VR pad goes on, and the game never sees a lost controller.
    w.steam->unplug(11);
    for(int i=0;i<12;++i){CHECK(same(w.step({0,0,0,0,20000,0,0}),{0,0,0,0,20000,0,0}));CHECK(w.game->present);}
    CHECK(w.game->bound==11);
    w.steam->plug(11);w.step(idle);w.steam->pads[11].set=w.steam->names[setName];
    Sleep(PadTurn::still+20);
    w.step(idle);
    w.steam->pads[11].state={XINPUT_GAMEPAD_X};
    CHECK(same(w.step(idle),{XINPUT_GAMEPAD_X}));
}
// A controller that is switched on after the VR pad: read through the stand-in at once,
// and bound by the game itself when Steam reports a button of it.
void later(){
    AT;World w;
    for(int i=0;i<4;++i) w.step(idle);
    CHECK(w.game->bound==Pads::standIn);
    w.steam->plug(12);
    Sleep(1050); // the names are looked up again once a second
    for(int i=0;i<8;++i) w.step(idle);
    CHECK(w.steam->pads[12].set==w.steam->names[setName] && w.game->bound==Pads::standIn);
    w.steam->pads[12].state={XINPUT_GAMEPAD_Y,0,200};
    CHECK(same(w.step(idle),{XINPUT_GAMEPAD_Y,0,200}));
    int32_t shown[8]{};
    CHECK(w.in->GetDigitalActionOrigins(w.game->bound,w.game->sets[1],w.game->digital[5],shown)==1 && shown[0]==7); // its own pictures
    CHECK(w.game->pictures()==int(actionCount));
    w.game->active=12;
    CHECK(same(w.step(idle),{XINPUT_GAMEPAD_Y,0,200}) && w.game->bound==12);
    w.steam->pads[12].state={};
    CHECK(same(w.step(idle),idle));
    CHECK(same(w.step({0,0,0,0,32767,0,0}),{0,0,0,0,32767,0,0}));
}
// 2026-12-24, on the headset: the player's gamepad was plugged in, the buttons of the hands arrived and not one stick or trigger
// did. All 18, one by one, beside a controller that lies there, whichever way Steam numbers them and whoever was first.
void numbers(){
    AT;
    for(bool apart:{false,true}) for(bool before:{false,true}) for(bool reversed:{false,true}){
        World w(before);
        w.steam->apart=apart;w.steam->plug(11);
        if(reversed) std::reverse(w.game->analogNames.begin(),w.game->analogNames.end());
        w.game->frame();
        if(!before) w.hook();
        w.step(idle);
        auto& g=*w.game;
        CHECK(g.bound==11 && (g.digital[0]==g.analog[0])==!apart);
        const auto got=[&](unsigned i,int y=0){return g.sticks[2*(reversed?AxisCount-1-i:i)+y];}; // of the stick or trigger of that name
        for(unsigned i=0;i<actionCount;++i){
            XINPUT_GAMEPAD p{};
            if(i<buttons.size()) p.wButtons=buttons[i].bit;
            else switch(i-unsigned(buttons.size())){
                case LeftStick:p.sThumbLX=-20000;p.sThumbLY=32767;break;
                case RightStick:p.sThumbRX=32767;p.sThumbRY=-12000;break;
                case LeftTrigger:p.bLeftTrigger=255;break;
                default:p.bRightTrigger=128;
            }
            w.vr.send(idle);g.frame();
            for(int n=0;n<3;++n){
                w.vr.send(p);g.frame();
                for(size_t b=0;b<buttons.size();++b) CHECK((g.keys[b]!=0)==((p.wButtons&buttons[b].bit)!=0));
                CHECK(got(LeftStick)==p.sThumbLX/32767.f && got(LeftStick,1)==p.sThumbLY/32767.f);
                CHECK(got(RightStick)==p.sThumbRX/32767.f && got(RightStick,1)==p.sThumbRY/32767.f);
                CHECK(got(LeftTrigger)==p.bLeftTrigger/255.f && got(RightTrigger)==p.bRightTrigger/255.f);
            }
        }
        int32_t shown[8]{};
        CHECK(w.in->GetDigitalActionOrigins(11,g.sets[1],g.digital[0],shown)==1 && shown[0]==7);
        CHECK(w.in->GetAnalogActionOrigins(11,g.sets[1],g.analog[0],shown)==1 && shown[0]==8); // the picture of a stick, not of a button
        const auto n=Route::numbers();
        CHECK(n.shared==(apart?0u:unsigned(AxisCount)));
        for(size_t b=0;b<buttons.size();++b) CHECK(n.of[b]==g.digital[b]);
    }
    std::puts("numbers: 18 of 18 in 8 ways");
}
// The route comes after the game has bound its controller.
void late(){
    AT;World w(false);w.steam->plug(11);
    for(int i=0;i<4;++i) w.game->frame();
    CHECK(w.game->bound==11);
    w.hook();
    CHECK(same(w.step({XINPUT_GAMEPAD_A,0,255}),{XINPUT_GAMEPAD_A,0,255}));
}
// The noncombat arm trace: a held weapon of the real controller stays out of the game.
void trace(){
    AT;World w;w.steam->plug(11);
    w.step(idle);w.step(idle);
    CHECK(w.vr.delivery.recent(GetTickCount64()) && w.vr.send(idle,armtrace::both));
    w.steam->pads[11].state={XINPUT_GAMEPAD_RIGHT_SHOULDER,0,255};
    w.game->frame();CHECK(same(w.game->sees(),idle));
}
// The same without any real controller: the switch stays in, the sticks and the jump still arrive,
// and no weapon does, whatever the hands hold.
void traceAlone(){
    AT;World w;
    w.step(idle);w.step(idle);
    CHECK(w.game->bound && w.vr.delivery.recent(GetTickCount64()));
    for(int i=0;i<20;++i){
        CHECK(w.vr.send({XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_RIGHT_SHOULDER,255,255,20000,-20000},armtrace::both));
        w.game->frame();
        CHECK(w.vr.delivery.recent(GetTickCount64()));
        CHECK(same(w.game->sees(),i?XINPUT_GAMEPAD{XINPUT_GAMEPAD_A,0,0,20000,-20000}:w.game->sees()));
        CHECK(!w.game->sees().bLeftTrigger && !w.game->sees().bRightTrigger && !(w.game->sees().wButtons&XINPUT_GAMEPAD_RIGHT_SHOULDER));
    }
}
// Everybody else in the process speaks to Steam itself.
void others(){
    AT;World w;
    w.step({XINPUT_GAMEPAD_A});
    Route::callers(0,0);
    Handle list[16]{};
    CHECK(!w.in->GetConnectedControllers(list) && !w.in->GetDigitalActionHandle("pad_l_up"));
    w.steam->plug(11);
    CHECK(w.in->GetConnectedControllers(list)==1 && list[0]==11);
    const auto h=w.in->GetDigitalActionHandle("pad_r_down");
    CHECK(!w.in->GetDigitalActionData(11,h).state);
    Route::callers(0,UINTPTR_MAX);
    w.in->RunFrame(true);CHECK(w.in->Settings()==77);
}
// Steam's API was restarted, and an interface that is not one.
void objects(){
    AT;World w;
    w.step(idle);
    CHECK(Route::attach(w.in,0,UINTPTR_MAX,Vr::mix,&w.vr)==Route::Result::ready);
    auto second=std::make_unique<Steam>();
    w.in=w.game->in=opaque(second.get());
    w.hook();
    CHECK(same(w.step({XINPUT_GAMEPAD_B}),{XINPUT_GAMEPAD_B}));
    void* wrong[SlotCount+1]{};
    void* object[]={wrong+1};
    CHECK(Route::attach(object,0,UINTPTR_MAX,Vr::mix,&w.vr)==Route::Result::refused && object[0]==wrong+1);
    CHECK(Route::attach(nullptr,0,0,Vr::mix,&w.vr)==Route::Result::nothing);
}
}
int main(){
    names();alone();whole();real();both();numbers();later();late();trace();traceAlone();others();objects();
    std::puts("steam pad ok");
}
