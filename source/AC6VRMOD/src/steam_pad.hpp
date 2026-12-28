#pragma once
#include "haptics.hpp"
#include "pad.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>

// AC6 reads every gamepad through Steam Input (SteamInput006, action set fnr_controls) and
// never calls XInputGetState: 2026-12-22 02:34, 3,383 frames of a pad in play, no XInput
// call at all. So the VR pad has to be in the answers of ISteamInput. This file is the
// logic only, without a hook: pad.cpp puts it between the game and the interface.
//
// Nothing here writes to Steam. Without a real controller the game is told of one stand-in,
// and calls about it end here. A real controller keeps its own answers, bit for bit, on
// every frame to which the VR pad adds nothing.
namespace ac6::steampad {
using Handle=uint64_t;
#pragma pack(push,1)
struct Digital { uint8_t state{},active{}; };
struct Analog { int32_t mode{}; float x{},y{}; uint8_t active{}; };
#pragma pack(pop)
static_assert(sizeof(Digital)==2 && sizeof(Analog)==13 && offsetof(Analog,active)==12);

// Places in the interface's table, as the game itself calls them (1.09, 0x143008940..0x14300BA28).
enum Slot : unsigned {
    Connected=6,SetHandle=9,Activate=10,CurrentSet=11,AddLayer=12,DropLayer=13,DropLayers=14,Layers=15,
    DigitalHandle=16,DigitalData=17,DigitalOrigins=18,AnalogHandle=20,AnalogData=21,AnalogOrigins=22,
    Vibration=30,Panel=36,InputType=37,SlotCount=47
};
inline constexpr const char* setName="fnr_controls";
struct Button { const char* name; WORD bit; };
inline constexpr std::array<Button,14> buttons{{
    {"pad_l_up",XINPUT_GAMEPAD_DPAD_UP},{"pad_l_down",XINPUT_GAMEPAD_DPAD_DOWN},
    {"pad_l_left",XINPUT_GAMEPAD_DPAD_LEFT},{"pad_l_right",XINPUT_GAMEPAD_DPAD_RIGHT},
    {"pad_r_up",XINPUT_GAMEPAD_Y},{"pad_r_down",XINPUT_GAMEPAD_A},
    {"pad_r_left",XINPUT_GAMEPAD_X},{"pad_r_right",XINPUT_GAMEPAD_B},
    {"pad_c_right",XINPUT_GAMEPAD_START},{"pad_c_left",XINPUT_GAMEPAD_BACK},
    {"pad_l_thumb",XINPUT_GAMEPAD_LEFT_THUMB},{"pad_r_thumb",XINPUT_GAMEPAD_RIGHT_THUMB},
    {"pad_l_shoulder",XINPUT_GAMEPAD_LEFT_SHOULDER},{"pad_r_shoulder",XINPUT_GAMEPAD_RIGHT_SHOULDER}
}};
enum Axis : unsigned { LeftStick,RightStick,LeftTrigger,RightTrigger,AxisCount };
inline constexpr std::array<const char*,AxisCount> axes{
    "left_analog_controls","right_analog_controls","pad_l_trigger","pad_r_trigger"};
// EInputActionOrigin of an Xbox One pad, in the order of the two lists: the pictures of the
// game's own prompts. A VR controller's buttons do what the pad's button of that name does.
inline constexpr std::array<int32_t,buttons.size()+AxisCount> pictures{
    138,139,140,141, 117,114,116,115, 120,121, 127,133, 118,119, 126,132, 122,124};
inline constexpr unsigned actionCount=unsigned(buttons.size())+AxisCount;

class Pads {
public:
    // No Steam handle looks like this. The low bits tell the action.
    static constexpr Handle standIn=0xAC6A000000000001ull;
    static constexpr Handle action=0xAC6A000000010000ull;
    static constexpr Handle set=0xAC6A000000020000ull;
    static constexpr ULONGLONG passMs=50,askMs=1000;
    static constexpr int maxControllers=16; // STEAM_INPUT_MAX_COUNT
    // The pad of one pass: in, what the real controller holds. Returns whether it changed.
    using Mix=bool(*)(void*,XINPUT_STATE&,bool connected);
private:
    void* original[SlotCount]{};
    struct Known { Handle real{}; ULONGLONG asked{}; bool tried{}; };
    std::array<Known,actionCount> known{};
    Known knownSet{};
    Handle reading{};       // the controller the game reads
    std::atomic<bool> offered{}; // set by the display's thread, all the rest is the game's
    Handle first{};         // a real controller that came after the stand-in, and is read through it
    Handle asked{};         // the action set the game wants on the stand-in
    struct Pass {
        std::array<Digital,buttons.size()> digital{};
        std::array<Analog,AxisCount> analog{};
        XINPUT_GAMEPAD raw{},pad{};
        bool mixed{};
        Handle controller{};
        uint32_t served{};
        ULONGLONG when{};
        bool open{};
    } pass;
    DWORD packet{};
    XINPUT_GAMEPAD lastRaw{};
    Mix mix{};
    void* context{};

    template<class R,class... A> R call(Slot s,void* self,A... a) const {
        return reinterpret_cast<R(*)(void*,A...)>(original[s])(self,a...);
    }
    static bool ours(Handle h){return (h>>48)==0xAC6A;}
    // Whom a call is really about. 0: nobody, it ends here.
    Handle behind(Handle controller) const {return controller==standIn?first:ours(controller)?0:controller;}
    static const char* nameOf(unsigned i){return i<buttons.size()?buttons[i].name:axes[i-buttons.size()];}
    static int find(const char* text){
        if(text) for(unsigned i=0;i<actionCount;++i) if(!std::strcmp(text,nameOf(i))) return int(i);
        return -1;
    }
    // Steam knows the names only once it has loaded a controller's configuration. The game
    // asks once and keeps the answer, so a stand-in handle is looked up again until it is real.
    Handle real(unsigned i,void* self,ULONGLONG now){
        auto& k=known[i];
        if(!k.real && (!k.tried || now-k.asked>=askMs)){
            k.tried=true;k.asked=now;
            k.real=call<Handle>(i<buttons.size()?DigitalHandle:AnalogHandle,self,nameOf(i));
        }
        return k.real;
    }
    Handle realSet(void* self,ULONGLONG now){
        if(!knownSet.real && (!knownSet.tried || now-knownSet.asked>=askMs)){
            knownSet.tried=true;knownSet.asked=now;
            knownSet.real=call<Handle>(SetHandle,self,setName);
        }
        return knownSet.real;
    }
    // Steam numbers the buttons and the sticks apart: the same number can be one of each, and only the question tells which is
    // meant. Looked up together (until 42l), a stick was taken for the button of its number, and beside a real controller no
    // stick and no trigger of the hands reached the game.
    int index(Handle h,bool analog) const {
        if(!h) return -1;
        const auto from=analog?unsigned(buttons.size()):0u,to=analog?actionCount:unsigned(buttons.size());
        if(ours(h)){
            const auto i=unsigned(h&0xffff);
            return (h&~Handle(0xffff))==action && i>=from && i<to?int(i):-1;
        }
        for(unsigned i=from;i<to;++i) if(known[i].real==h) return int(i);
        return -1;
    }
    // The game may have its handles from before the hook.
    int place(void* self,Handle h,bool analog,ULONGLONG now){
        int i=index(h,analog);
        if(i>=0 || !h || ours(h)) return i;
        for(unsigned k=0;k<actionCount;++k) real(k,self,now);
        return index(h,analog);
    }
    static SHORT axis(float v){return SHORT(std::isfinite(v)?std::lround(std::clamp(v,-1.f,1.f)*32767):0);}
    static BYTE level(float v){return BYTE(std::isfinite(v)?std::lround(std::clamp(v,0.f,1.f)*255):0);}
    static float unit(SHORT v){return std::max(float(v)/32767.f,-1.f);}
    static bool equal(const XINPUT_GAMEPAD& a,const XINPUT_GAMEPAD& b){return !std::memcmp(&a,&b,sizeof(a));}

    // The game asks for the 18 actions one after another, once a frame. All of them must
    // come from the same instant, so they are read together when a new round begins.
    void begin(void* self,Handle controller,ULONGLONG now){
        Pass p;
        p.controller=controller;p.when=now;p.open=true;
        bool there=false;
        if((controller=behind(controller))!=0){
            for(unsigned i=0;i<buttons.size();++i) if(const auto h=real(i,self,now)){
                Digital d;call<Digital*>(DigitalData,self,&d,controller,h);
                p.digital[i]=d;
                there|=d.active!=0;
                if(d.active && d.state) p.raw.wButtons|=buttons[i].bit;
            }
            for(unsigned i=0;i<AxisCount;++i) if(const auto h=real(unsigned(buttons.size())+i,self,now)){
                Analog a;call<Analog*>(AnalogData,self,&a,controller,h);
                p.analog[i]=a;
                if(!a.active) continue;
                there=true;
                if(i==LeftStick){p.raw.sThumbLX=axis(a.x);p.raw.sThumbLY=axis(a.y);}
                if(i==RightStick){p.raw.sThumbRX=axis(a.x);p.raw.sThumbRY=axis(a.y);}
                if(i==LeftTrigger) p.raw.bLeftTrigger=level(a.x);
                if(i==RightTrigger) p.raw.bRightTrigger=level(a.x);
            }
        }
        if(!equal(p.raw,lastRaw)){++packet;lastRaw=p.raw;}
        XINPUT_STATE state{packet,p.raw};
        p.mixed=mix && mix(context,state,there);
        p.pad=p.mixed?state.Gamepad:p.raw;
        pass=p;
    }
    void serve(unsigned i,void* self,Handle controller,ULONGLONG now){
        const uint32_t bit=1u<<i;
        if(!pass.open || pass.controller!=controller || (pass.served&bit) || now-pass.when>=passMs) begin(self,controller,now);
        pass.served|=bit;
    }
public:
    void bind(void* const (&functions)[SlotCount],Mix m,void* c){
        std::copy(std::begin(functions),std::end(functions),original);
        mix=m;context=c;
    }
    // From the first VR pad on. The stand-in then stays for the session: a controller that
    // comes and goes would raise the game's own "disconnected" notice.
    void offer(){offered.store(true,std::memory_order_relaxed);}
    bool offers() const {return offered.load(std::memory_order_relaxed);}
    Handle controller() const {return reading;}
    // Steam's own numbers of the 18 actions, for the log: whether they were all found, and how many are a button's and a stick's.
    struct Numbers { std::array<Handle,actionCount> of{}; bool all{}; unsigned shared{}; };
    Numbers numbers() const {
        Numbers n;
        n.all=true;
        for(unsigned i=0;i<actionCount;++i){n.of[i]=known[i].real;n.all&=known[i].real!=0;}
        for(unsigned a=unsigned(buttons.size());a<actionCount;++a) for(unsigned b=0;b<buttons.size();++b) n.shared+=n.of[a] && n.of[a]==n.of[b];
        return n;
    }

    // The game binds the first controller of the list, and lets go of one that is no longer
    // in it. The VR pad needs that one to stay, whether it was a stand-in or a real
    // controller that has just been switched off. A button on another real controller
    // still takes the game over to it, by Steam's own event. Until then it is read through
    // the stand-in, with the action set the game would have given it.
    int connected(void* self,Handle* out,ULONGLONG now){
        const int n=call<int>(Connected,self,out);
        if(!offers() || !out || n<0 || n>=maxControllers) return n;
        if(const auto real=n?out[0]:0;real!=first){
            first=real;
            if(first && reading==standIn) activate(self,first,asked,now);
        }
        if(n && !reading) return n;
        for(int i=0;i<n;++i) if(out[i]==reading) return n;
        out[n]=reading?reading:standIn;
        return n+1;
    }
    Handle actionHandle(bool analog,void* self,const char* text,ULONGLONG now){
        const int i=find(text);
        if(i<0 || (unsigned(i)>=buttons.size())!=analog) return call<Handle>(analog?AnalogHandle:DigitalHandle,self,text);
        const auto h=real(unsigned(i),self,now);
        return h || !offers()?h:action|Handle(i);
    }
    Handle setHandle(void* self,const char* text,ULONGLONG now){
        if(!text || std::strcmp(text,setName)) return call<Handle>(SetHandle,self,text);
        const auto h=realSet(self,now);
        return h || !offers()?h:set;
    }
    Digital* digital(void* self,Digital* out,Handle controller,Handle h,ULONGLONG now){
        const int i=place(self,h,false,now);
        if(i<0){
            if(ours(h) || !(controller=behind(controller))){*out={};return out;}
            return call<Digital*>(DigitalData,self,out,controller,h);
        }
        reading=controller;
        serve(unsigned(i),self,controller,now);
        *out=pass.mixed?Digital{uint8_t((pass.pad.wButtons&buttons[i].bit)!=0),1}:pass.digital[i];
        return out;
    }
    Analog* analog(void* self,Analog* out,Handle controller,Handle h,ULONGLONG now){
        const int i=place(self,h,true,now);
        if(i<0){
            if(ours(h) || !(controller=behind(controller))){*out={};return out;}
            return call<Analog*>(AnalogData,self,out,controller,h);
        }
        reading=controller;
        serve(unsigned(i),self,controller,now);
        const auto a=unsigned(i)-unsigned(buttons.size());
        *out=pass.analog[a];
        if(!pass.mixed) return out;
        const auto& p=pass.pad;const auto& r=pass.raw;
        auto put=[&](bool same,float x,float y){
            if(same && out->active) return; // the real stick, unrounded
            out->x=x;out->y=y;out->active=1;
        };
        if(a==LeftStick) put(p.sThumbLX==r.sThumbLX && p.sThumbLY==r.sThumbLY,unit(p.sThumbLX),unit(p.sThumbLY));
        if(a==RightStick) put(p.sThumbRX==r.sThumbRX && p.sThumbRY==r.sThumbRY,unit(p.sThumbRX),unit(p.sThumbRY));
        if(a==LeftTrigger) put(p.bLeftTrigger==r.bLeftTrigger,p.bLeftTrigger/255.f,0);
        if(a==RightTrigger) put(p.bRightTrigger==r.bRightTrigger,p.bRightTrigger/255.f,0);
        return out;
    }
    // Sets, layers, pictures and rumble. Steam never sees a stand-in handle.
    void activate(void* self,Handle controller,Handle which,ULONGLONG now){
        if(controller==standIn) asked=which;
        if(!(controller=behind(controller))) return;
        const auto h=which==set?realSet(self,now):which;
        if(h) call<void>(Activate,self,controller,h);
    }
    Handle currentSet(void* self,Handle controller){
        const auto c=behind(controller);
        return c?call<Handle>(CurrentSet,self,c):controller==standIn?asked:0;
    }
    void layer(Slot s,void* self,Handle controller,Handle which){
        const auto c=behind(controller);
        if(c && !ours(which)) call<void>(s,self,c,which);
    }
    void dropLayers(void* self,Handle controller){if(const auto c=behind(controller)) call<void>(DropLayers,self,c);}
    int layers(void* self,Handle controller,Handle* out){const auto c=behind(controller);return c?call<int>(Layers,self,c,out):0;}
    int origins(bool analog,void* self,Handle controller,Handle which,Handle h,int32_t* out,ULONGLONG now){
        const int i=index(h,analog);
        if(controller==standIn && !first && i>=0 && out){out[0]=pictures[i];return 1;}
        if(!(controller=behind(controller))) return 0;
        const auto a=i>=0?real(unsigned(i),self,now):ours(h)?0:h;
        const auto s=which==set?realSet(self,now):which;
        return a && s?call<int>(analog?AnalogOrigins:DigitalOrigins,self,controller,s,a,out):0;
    }
    void vibration(void* self,Handle controller,unsigned short left,unsigned short right){
        // The game asks every frame for the controller it reads, with 0 for nothing. The hands get it as well (xr.cpp).
        haptics::wish.ask(left,right,haptics::clock());
        if(const auto c=behind(controller)) call<void>(Vibration,self,c,left,right);
    }
    bool panel(void* self,Handle controller){const auto c=behind(controller);return c && call<bool>(Panel,self,c);}
    // ESteamInputType: 3, an Xbox One pad. The game names its buttons A, B, X, Y.
    int inputType(void* self,Handle controller){
        const auto c=behind(controller);
        return c || !ours(controller)?call<int>(InputType,self,c):3;
    }
};
} // namespace ac6::steampad
