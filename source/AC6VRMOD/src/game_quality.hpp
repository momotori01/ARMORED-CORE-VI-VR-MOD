#pragma once
// The game's own picture settings, finer than its menu has them, for this run only.
//
// The game's menu has steps (LOW, MEDIUM, HIGH, MAX). What a step means stands in tables: how large the shadow maps are,
// how coarse the fog is worked out, how many sparks. The game copies those tables into its renderer at the start. Here
// they are changed there, in memory. No file of the game is touched, so there is nothing to put back afterwards.
//
// AC6 1.09. The renderer is made in 0x1422E8C20:
//   +13C40  the 14 steps in use          +13C78  the 14 steps asked for (the game's options write them)
//   +13CB8  -> the tables, 0x470 bytes: for each of the 14 items five rows, one for each step
//   +13CC0  -> the rows in use, copied out of the tables
// 0x1422E55F0, the beginning of a picture, compares the first two. Where they differ it copies the rows again and tells
// everyone who has made something from them (textures of another size, for example). So a change here is the same thing
// as the player's change in the menu: the row is written, and the step in use is forgotten.
//   0x1422E5655  before that comparison, rcx the renderer
//
// AC6VR_QUALITY="Shadow@3,Volumetric.divide=2"   one set, from the start on
//               "Shadow@3|Volumetric.divide=2|…" several: 4 seconds as the game has it, 4 seconds the first, 4 seconds as
//                                                the game has it, the second, and so on, while the cockpit is there
//   Item@2       the item as in step 2 (0 to 4)
//   Item.field=v one number of the item's row
//   World.distance=v, World.shadow=v   how far things are drawn, and how far they throw shadows: times v. The game shortens
//                both by itself when it gets slow (LoadBalancerNewDrawDistScaleParam: 48 kinds of things, each with a scale
//                for a light and one for a heavy load). Those scales are multiplied. 0x1415A3A80 reads them again and again.
#include "view_mode.hpp"
#include <windows.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ac6::quality {
inline constexpr uintptr_t kSite=0x22e5655;
inline constexpr unsigned char kBytes[]={0x48,0x8d,0xb9,0x78,0x3c,0x01,0,0x4c,0x8d,0xa1,0x40,0x3c,0x01,0,0x48,0x8b,0xd7};
inline constexpr size_t kInUse=0x13c40,kAsked=0x13c78,kTables=0x13cb8,kSize=0x470,kItems=14,kRows=5;
inline constexpr int32_t kForgotten=-1;
inline constexpr uint64_t kTurn=4000;    // milliseconds

struct Field { const char* name; uint8_t at; char type; };   // b byte, c signed byte, i integer, f number
struct Item { const char* name; uint16_t at,size; std::array<Field,16> field; };
inline constexpr std::array<Item,kItems> kItem{{
    {"TextureFilter",0x000,8,{{{"type",0,'i'},{"anisotropy",4,'i'}}}},
    {"AA",0x028,2,{{{"enabled",0,'b'},{"fxaa",1,'b'}}}},
    {"SSAO",0x032,7,{{{"enabled",0,'b'},{"reproject",1,'b'},{"upscale",2,'b'},{"normal",3,'b'},{"reproject2",4,'b'},{"upscale2",5,'b'},{"normal2",6,'b'}}}},
    {"DOF",0x058,12,{{{"enabled",0,'b'},{"a",4,'i'},{"b",8,'i'}}}},
    {"MotionBlur",0x094,20,{{{"enabled",0,'b'}}}},
    {"Shadow",0x0f8,28,{{{"enabled",0,'b'},{"multiply",4,'i'},{"divide",8,'i'},{"smallest",12,'i'},{"largest",16,'i'},{"blur",20,'i'},{"filter",24,'i'}}}},
    {"Lighting",0x184,12,{{{"distance",0,'f'},{"shadow",4,'b'},{"forward",5,'b'},{"shadowLevel",8,'i'}}}},
    {"Effect",0x1c0,40,{{{"soft",0,'b'},{"glow",1,'b'},{"distortion",2,'b'},{"upscale",3,'b'},{"upscale2",4,'b'},{"number",12,'f'},{"span",16,'f'},
                         {"lod1",20,'f'},{"lod2",24,'f'},{"lod3",28,'f'},{"lod4",32,'f'},{"small",36,'f'}}}},
    {"Decal",0x288,1,{{{"enabled",0,'b'}}}},
    {"Reflection",0x290,28,{{{"enabled",0,'b'},{"local",1,'b'},{"forceLocal",2,'b'},{"divide",4,'i'},{"ssr",8,'b'},{"ssrBlur",9,'b'},{"ssrReject",12,'f'},
                             {"ssrStep",16,'f'},{"ssrFade",20,'f'},{"ssrFresnel",24,'f'}}}},
    {"Water",0x31c,1,{{{"interaction",0,'b'}}}},
    {"Shader",0x321,3,{{{"sss",0,'b'},{"tessellation",1,'b'},{"fineNormal",2,'b'}}}},
    {"Volumetric",0x330,36,{{{"fog",0,'b'},{"fogShadow",1,'b'},{"shadowSamples",4,'i'},{"localDistance",8,'f'},{"multiply",12,'i'},{"divide",16,'i'},
                             {"depthMultiply",20,'i'},{"depthDivide",24,'i'},{"volume",28,'b'},{"resolution",29,'b'},{"upscale",30,'b'},{"twoStep",31,'b'},
                             {"edge",32,'b'},{"march",33,'c'},{"volumeShadow",34,'b'},{"forceShadow",35,'b'}}}},
    {"Raytracing",0x3e4,28,{{{"enabled",0,'b'}}}},
}};
using Tables=std::array<unsigned char,kSize>;
using Steps=std::array<int32_t,kItems>;

struct Edit { uint8_t item{}; int8_t row{-1}; uint8_t at{}; char type{}; uint32_t bits{}; };   // row: the whole row of that step
struct Set { std::string name; std::vector<Edit> edits; float distance=1,shadow=1; };

// The word for the drawing distances. False: something else.
[[nodiscard]] inline bool parseDistance(std::string_view text,Set& s) {
    for(auto [name,to]:{std::pair{std::string_view("World.distance="),&s.distance},{std::string_view("World.shadow="),&s.shadow}}) if(text.starts_with(name)){
        const std::string value(text.substr(name.size()));
        char* end{};
        const float v=std::strtof(value.c_str(),&end);
        if(value.empty() || *end || !(v>=.1f && v<=4)) return false;
        *to=v;
        return true;
    }
    return false;
}

[[nodiscard]] inline bool parse(std::string_view text,Edit& e) {
    const auto mark=text.find_first_of("@.");
    if(mark==text.npos) return false;
    const auto item=std::find_if(kItem.begin(),kItem.end(),[&](const Item& i){return text.substr(0,mark)==i.name;});
    if(item==kItem.end()) return false;
    e={};e.item=uint8_t(item-kItem.begin());
    if(text[mark]=='@'){
        if(text.size()!=mark+2 || text[mark+1]<'0' || text[mark+1]>='0'+int(kRows)) return false;
        e.row=int8_t(text[mark+1]-'0');
        return true;
    }
    const auto equals=text.find('=',mark);
    if(equals==text.npos || equals+1==text.size()) return false;
    const auto name=text.substr(mark+1,equals-mark-1);
    for(const auto& f:item->field) if(f.name && name==f.name){
        const std::string value(text.substr(equals+1));
        char* end{};
        const double v=std::strtod(value.c_str(),&end);
        if(*end || !std::isfinite(v) || std::abs(v)>1e6 || (f.type!='f' && v!=std::floor(v)) || (f.type=='b' && (v<0 || v>255)) || (f.type=='c' && std::abs(v)>127)) return false;
        e.at=f.at;e.type=f.type;
        if(f.type=='f'){const float n=float(v);std::memcpy(&e.bits,&n,4);} else e.bits=uint32_t(int32_t(v));
        return true;
    }
    return false;
}
// Empty when a word of it is not known: nothing is changed by halves.
[[nodiscard]] inline std::vector<Set> parseSets(std::string_view text) {
    std::vector<Set> sets;
    for(size_t from=0;from<=text.size() && !text.empty();){
        const auto to=std::min(text.find('|',from),text.size());
        Set s{std::string(text.substr(from,to-from)),{}};
        if(from==to) return {};
        for(size_t a=from;a<to;){
            const auto b=std::min(text.find(',',a),to);
            Edit e;
            if(parse(text.substr(a,b-a),e)) s.edits.push_back(e);
            else if(!parseDistance(text.substr(a,b-a),s)) return {};
            a=b+1;
        }
        sets.push_back(std::move(s));
        from=to+1;
    }
    return sets;
}

[[nodiscard]] inline size_t row(size_t item,int32_t step) noexcept {
    // The game itself takes the first step for the effects when the lowest is asked for.
    return kItem[item].at+kItem[item].size*size_t(std::clamp(step,item==7?1:0,int32_t(kRows)-1));
}
// The tables with this set in the rows of the steps asked for. null: as the game has them.
[[nodiscard]] inline Tables build(const Tables& game,const Steps& asked,const Set* set) noexcept {
    Tables t=game;
    if(set) for(const auto& e:set->edits){
        const auto to=row(e.item,asked[e.item]);
        if(e.row>=0) std::copy_n(game.begin()+row(e.item,e.row),kItem[e.item].size,t.begin()+to);
        else std::memcpy(t.data()+to+e.at,&e.bits,e.type=='b' || e.type=='c'?1:4);
    }
    return t;
}
// Which items are not the same any more. A bit for each.
[[nodiscard]] inline uint32_t changed(const Tables& a,const Tables& b) noexcept {
    uint32_t bits{};
    for(size_t i=0;i<kItems;++i) if(!std::equal(a.begin()+kItem[i].at,a.begin()+kItem[i].at+kItem[i].size*kRows,b.begin()+kItem[i].at)) bits|=1u<<i;
    return bits;
}

// The table of the drawing distances: a file of the game's own form, in memory. Its first number is where the rows end, +0A
// how many there are, at +40 for each its number and where it lies. A row: +04 +08 the scales for things, +10 +14 for shadows.
class Distances {
public:
    static constexpr uint32_t kRepository=0x4e27300,kTable=0x8b;
    static constexpr std::array<size_t,4> kAt{4,8,16,20};
    [[nodiscard]] static unsigned char* find(unsigned char* exe) noexcept {
        const auto next=[](unsigned char* at)->unsigned char*{unsigned char* p{};if(at) std::memcpy(&p,at,sizeof(p));return p;};
        auto* entry=next(exe+kRepository);
        entry=entry?next(entry+kTable*72+0x88):nullptr;
        auto* holder=entry?next(entry+0x80):nullptr;
        return holder?next(holder+0x80):nullptr;
    }
    // Only a table that looks like one: every scale between 0 and 10. Written only where something changes.
    bool set(unsigned char* file,float distance,float shadow) {
        if(!file || (file!=file_ && !learn(file))) return false;    // none yet: not done, so it is tried again
        for(size_t i=0;i<rows_.size();++i) for(size_t k=0;k<kAt.size();++k){
            const float v=rows_[i].game[k]*(k<2?distance:shadow);
            std::memcpy(file+rows_[i].at+kAt[k],&v,4);
        }
        return true;
    }
    [[nodiscard]] size_t rows() const noexcept { return rows_.size(); }
private:
    struct Row { size_t at{}; std::array<float,4> game{}; };
    bool learn(unsigned char* file) {
        rows_.clear();file_=nullptr;
        if(!file) return false;
        uint32_t end;uint16_t count;
        std::memcpy(&end,file,4);std::memcpy(&count,file+10,2);
        if(!count || count>64 || end>0x10000) return false;
        for(size_t i=0;i<count;++i){
            int64_t at;
            std::memcpy(&at,file+0x40+i*24+8,8);
            if(at<int64_t(0x40+count*24) || at+24>int64_t(end)) {rows_.clear();return false;}
            Row r{size_t(at),{}};
            for(size_t k=0;k<kAt.size();++k){
                std::memcpy(&r.game[k],file+at+kAt[k],4);
                if(!(r.game[k]>=0 && r.game[k]<=10)) {rows_.clear();return false;}
            }
            rows_.push_back(r);
        }
        file_=file;
        return true;
    }
    unsigned char* file_{};
    std::vector<Row> rows_;
};

// Whose turn it is: 0 the game's own, n the nth set. One set alone is always on.
class Turns {
public:
    explicit Turns(size_t sets):sets_(sets){}
    [[nodiscard]] int now(uint64_t milliseconds,bool cockpit) noexcept {
        if(sets_<2) return int(sets_);
        if(cockpit) seen_=milliseconds;
        else if(milliseconds-seen_>500) started_=0;
        if(!cockpit && !started_) return 0;
        if(!started_) started_=milliseconds;
        const auto turn=(milliseconds-started_)/kTurn;
        number=uint32_t(turn);
        return turn%2?int(turn/2%sets_)+1:0;
    }
    uint32_t number{};    // turns since the cockpit was there
private:
    size_t sets_{};
    uint64_t seen_{},started_{};
};

// How the edges of the world are smoothed. A session with the headset writes DISABLE into the game's own setting (tools/Graphics.cs), so
// it is done here: in the row of that step, in memory. The game's FXAA is left out: with its own numbers it changes nothing one can see.
//   AC6VR_AA=0 none, 1 the game's TempAA (temp_aa.hpp gives it better numbers), 2 our own SMAA (smaa.hpp, the game's stays off).
//   Not given: kFirst with the headset; on the monitor nothing is touched, there the player's own setting holds.
// A recorded check (AC6VR_HMD_RECORD=1) goes round them with Page Up (Display::feel).
// AC6VR_QUALITY goes before it: a run that measures picks its sets itself.
namespace edge {
struct Kind { const char* name; const char* set; };
inline constexpr std::array kinds{Kind{"none",""},Kind{"TempAA","AA.enabled=1,AA.fxaa=0"}
#if __has_include("smaa.hpp")
    ,Kind{"SMAA",""}
#endif
};
inline constexpr int kOurs=2;      // the one that is not the game's
inline constexpr int kFirst=1;     // with the headset, when AC6VR_AA does not say. TempAA: far more fine detail than SMAA at rest; it trembled in the right eye until 42q moved the camera of the frame before for it in every frame (176, tests/eye_previous.cpp)
[[nodiscard]] inline int number(const char* name) {
    char v[3]{};
    return GetEnvironmentVariableA(name,v,3)==1 && v[0]>='0' && v[0]<='9'?v[0]-'0':-1;
}
[[nodiscard]] inline bool byHand() {
    static const bool value=GetEnvironmentVariableA("AC6VR_QUALITY",nullptr,0)<2 && (number("AC6VR_AA")>=0 || !viewmode::desktop());
    return value;
}
inline std::atomic<int>& chosen() {
    static std::atomic<int> value=[]{const int n=number("AC6VR_AA");return n>=0 && n<int(kinds.size())?n:n<0?kFirst:0;}();
    return value;
}
inline int next() { const int n=(chosen().load(std::memory_order_relaxed)+1)%int(kinds.size()); chosen().store(n,std::memory_order_relaxed); return n; }
[[nodiscard]] inline int set() { const int n=chosen().load(std::memory_order_relaxed); return n<kOurs?n:0; }   // which of sets()
}
inline const std::vector<Set>& sets() {
    static const std::vector<Set> all=[]{
        std::string text(4096,'\0');
        const auto n=GetEnvironmentVariableA("AC6VR_QUALITY",text.data(),DWORD(text.size()));
        text.resize(n<text.size()?n:0);
        if(edge::byHand()) for(const auto& k:edge::kinds) if(*k.set) text+=(text.empty()?"":"|")+std::string(k.set);
        return parseSets(text);
    }();
    return all;
}
[[nodiscard]] inline bool asked() { return GetEnvironmentVariableA("AC6VR_QUALITY",nullptr,0)>1 || edge::byHand(); }
[[nodiscard]] inline bool takesTurns() { return sets().size()>1 && !edge::byHand(); }
inline std::atomic<uint64_t> cockpit{};    // when a cockpit frame was last asked for, milliseconds
inline std::atomic<int> current{};         // the set in the tables now
inline std::atomic<uint32_t> turn{};       // and the number of its turn
inline std::atomic<uint32_t> written{};    // the items told to the game last
inline std::atomic<int> kinds{-1};         // kinds of things whose distances are scaled, -1: never tried, 0: the table was not known

// On the thread that begins a picture, the only one that reads the tables and the steps in use.
inline void step(unsigned char* renderer,uint64_t milliseconds,unsigned char* exe=nullptr) {
    static Tables* tables{};
    static Tables game{};
    static Steps steps{};
    static Turns turns{sets().size()};
    static int last=-1;
    if(!renderer || sets().empty()) return;
    Tables* found;
    Steps want;
    std::memcpy(&found,renderer+kTables,sizeof(found));
    std::memcpy(&want,renderer+kAsked,sizeof(want));
    if(!found) return;
    if(found!=tables){tables=found;game=*found;last=-1;}    // the game's own, before anything of ours
    const int set=edge::byHand()?edge::set():turns.now(milliseconds,milliseconds-cockpit.load(std::memory_order_relaxed)<300);
    if(set==last && want==steps) return;
    const auto next=build(game,want,set?&sets()[size_t(set)-1]:nullptr);
    const auto bits=changed(*tables,next);
    *tables=next;
    for(size_t i=0;i<kItems;++i) if(bits>>i&1) std::memcpy(renderer+kInUse+4*i,&kForgotten,4);
    static Distances distances;
    static bool scaled{};
    const auto* chosen=set?&sets()[size_t(set)-1]:nullptr;
    const float things=chosen?chosen->distance:1,shadows=chosen?chosen->shadow:1;
    if(exe && (scaled || things!=1 || shadows!=1)){
        const bool done=distances.set(Distances::find(exe),things,shadows);
        kinds.store(done?int(distances.rows()):0,std::memory_order_relaxed);
        if(!done && !takesTurns()) return;       // one set from the start on: the game may not have read its tables yet
        scaled=done && (things!=1 || shadows!=1);
    }
    last=set;steps=want;
    turn.store(turns.number,std::memory_order_relaxed);
    written.store(bits,std::memory_order_relaxed);
    current.store(set,std::memory_order_release);
}
template<class Registers> void beginning(Registers* r,void*) {
    static auto* const exe=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    step(reinterpret_cast<unsigned char*>(r->rcx),GetTickCount64(),exe);
}
} // namespace ac6::quality
