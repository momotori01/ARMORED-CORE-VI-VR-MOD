#pragma once
// The two side decks go apart and together with the arms of the pilot (BACKLOG 141, docs/cabin_functions.md). What carries a stick, with
// all that stands on it - the purge rockers at the left, MAIN POWER at the right, lamps, plates, print - is one slab on rails. The box
// below it, the armrest behind and the slanted panels in front stay.
// The small lever in the slot at the lower left of the centre display unlocks them: pushed forward, a closed hand on a stick takes its
// deck along to the side, each its own, and the AC gets nothing from the sticks. Pulled back, the decks stay where they are, also over
// the next start of the game.
// Everything that reaches for a thing on a deck goes on in the metres of the stock cabin: the hand is taken off by the shift of the
// deck, and what is seen is put on by it. So the one number per side is all that there is of it.
#include "purge_mount.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ac6 {
struct DeckLever {
    static constexpr int part=85;                               // of the mesh, one after the pedals
    static constexpr Vec hinge{-.2905f,.4207f,.4144f};          // its axis, in the round housing (CAB03, seat metres)
    static constexpr Vec knob{-.2905f,.4921f,.3742f};           // the middle of its round grip, as it stands in the bought cabin: locked
    static constexpr float over=1.012f,radius=.0819f;           // radians from the near end of its slot to the far one; axis to grip
    bool on{};              // at the far end: the decks can be moved
    int by=-1;              // the hand that has just brought it to an end, for one update: it clicks
    float angle() const {return lean;}
    float lamp() const {return on?1.f:0.f;}
    // A place on the lever as it stands with that angle; the same turn as in the shader.
    static Vec turned(Vec p,float angle){
        const float c=std::cos(angle),s=std::sin(angle),y=p.y-hinge.y,z=p.z-hinge.z;
        return {p.x,hinge.y+c*y-s*z,hinge.z+s*y+c*z};
    }
    Vec tip() const {return turned(knob,lean);}
    // Back at the near end, without a click: a new sortie.
    void reset(){*this={};}
    // Once per stereo pair. `holder`: the hand that has it, or -1; `at`: a place on that hand, always the same one, in seat metres.
    // Let go, or lost, it goes on to the nearer end. Without `live` nobody holds it.
    void update(int holder,Vec at,float dt,bool live){
        by=-1;
        if(!(dt>0 && dt<=.2f)){held=-1;return;}
        if(!live || holder>1 || !finite(at)) holder=-1;
        if(holder>=0){
            // Along its way at the place where it is. Past an end nothing is saved up: on the way back it comes along at once.
            if(held==holder){
                const Vec d=minus(at,last);
                const float gone=(d.y*-std::sin(pull-rest)+d.z*std::cos(pull-rest))/radius;
                if(std::abs(gone)<jump) pull=std::clamp(pull+gone,0.f,over);
            }
            last=at;hand=holder;
            if(!loose && std::abs(pull-(on?over:0.f))>leave) loose=true;
        }else if(loose) pull=pull<=.5f*over?0:over;
        else pull=on?over:0;
        held=holder;
        const float to=loose?pull:on?over:0.f,way=over*std::min(dt,.1f)/.10f;
        lean=std::abs(to-lean)<=way?to:lean+std::copysign(way,to-lean);
        if(!loose) return;
        for(const float stop:{0.f,over}) if(std::abs(pull-stop)<=catches && std::abs(lean-stop)<=catches){
            lean=pull=stop;
            loose=false;
            by=hand;
            on=stop>0;
            break;
        }
    }
    // The lever as the shader knows it, in the copy that is drawn. On another mesh it stays decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;
        for(unsigned i=first;i<end;++i){
            const auto& v=mesh[i];
            if(v.part!=0 || !finite(v.pos) || std::abs(v.pos.x-hinge.x)>.0125f || std::hypot(v.pos.y-hinge.y,v.pos.z-hinge.z)>.1020f || v.pos.y<.4220f) return false;
        }
        for(unsigned i=first;i<end;++i) mesh[i].part=float(part);
        return true;
    }
    static constexpr float rest=.5128f;        // radians that it leans towards the pilot when it is locked
private:
    static constexpr unsigned first=3*31766u,end=3*32170u;
    // Radians: so far from an end the end takes it, and so far from it the hand has it free again (4 and 8 mm at the grip).
    static constexpr float catches=.05f,leave=.10f,jump=1.4f;
    float lean{},pull{};    // as it is drawn; where the hand has it
    Vec last{};             // that hand, one update ago
    int held=-1,hand=-1;
    bool loose{};           // off its ends
};

struct DeckSlide {
    // Metres that a deck goes from its stock place, inwards and outwards. Inwards nothing of the cabin is in its way, nor of the sticks
    // and the hands on them; it is as far as the player asked for (BACKLOG 148). The seat goes on under it, out of sight, and the knees
    // of the pilot make room (Pilot::deckRoom, room()). Outwards the front corner meets the wall of the cabin.
    static constexpr float in=.100f,out=.010f;
    static constexpr float low(int side){return side?-in:-out;}
    static constexpr float high(int side){return side?out:in;}
    float off[2]{};         // left and right deck, metres to the right, as they stand
    float want[2]{};        // and where the player has put them, which is what is saved: the legs may not let them come so far
    static constexpr float unknown=std::numeric_limits<float>::quiet_NaN();     // of a hand: compares with nothing, so no deck goes from there

    static float ramp(float from,float to,float v){const float t=std::clamp((v-from)/(to-from),0.f,1.f);return t*t*(3-2*t);}
    float inwards(int side) const {return side?-off[1]:off[0];}
    // What a hand has to be taken off by that is at p: all of the shift over the deck where it stands and 1 cm beside it, nothing over the
    // panels in front of it, behind it, below it and beside it, and in between no jump. To the side it takes 18 cm at the inner edge, to
    // the middle of the cabin, and 20 at the outer one, to the wall: a hand that goes out goes out in the stock cabin as well, a quarter
    // as fast at the least.
    float at(Vec p) const {
        if(!finite(p)) return 0;
        const int side=p.x<0?0:1;
        const float x=std::abs(p.x)+inwards(side),from=inwards(side);
        return off[side]*ramp(.338f,.298f,p.z)*ramp(-.080f,-.030f,p.z)*ramp(.420f,.465f,p.y)*ramp(from,.280f,x)*ramp(.708f,.508f,x);
    }
    // p is in the slab of a deck that has come in, or over it. What is below, the lever of the seat, nobody takes through it.
    bool covers(Vec p) const {
        if(!finite(p)) return false;
        const int side=p.x<0?0:1;
        return inwards(side)>0 && p.y>.470f && p.z>-.022f && p.z<.355f && std::abs(p.x)+inwards(side)>.3024f;
    }
    void place(const std::array<float,2>& to){
        for(int i=0;i<2;++i){want[i]=std::isfinite(to[i])?std::clamp(to[i],low(i),high(i)):0;off[i]=within(i,want[i]);}
    }
    // So far in the legs let a deck come, in metres. One that stands further in waits there, and goes back to where the player has put it
    // as soon as it may. True when one has gone.
    bool room(float metres){
        most=std::isfinite(metres)?std::clamp(metres,0.f,in):in;
        bool gone=false;
        for(int i=0;i<2;++i){const float to=within(i,want[i]);gone|=to!=off[i];off[i]=to;}
        return gone;
    }
    // Once after a hand that has moved a deck has let go of it, or the lever is back: time to save.
    bool moved(){return std::exchange(settled,false);}
    // Once per stereo pair, before the sticks. `held`: a hand has the stick of that side since the last pair, and so the deck goes from
    // where the hand was then; `x`: how far to the right it is, seat metres, or not a number while nobody knows where it is; `open`:
    // the lever stands at its far end.
    void update(const bool (&held)[2],const float (&x)[2],bool open){
        for(int i=0;i<2;++i){
            const bool now=open && held[i] && std::isfinite(x[i]);
            if(now && std::abs(x[i]-last[i])<jump){
                const float to=within(i,off[i]+(x[i]-last[i]));
                if(to!=off[i]){off[i]=want[i]=to;changed[i]=true;}
            }
            if(!now && changed[i]){settled=true;changed[i]=false;}
            last[i]=x[i];
        }
    }
private:
    static constexpr float jump=.12f;   // metres in one frame: no hand, the tracking
    float within(int side,float to) const {return side?std::clamp(to,-most,out):std::clamp(to,-out,most);}
    float most=in;
    float last[2]{unknown,unknown};
    bool changed[2]{},settled{};
};

// AC6VR.decks.ini beside the add-on: millimetres that each deck stands further in than in the bought cabin.
class DeckFile {
    std::filesystem::path path;
public:
    explicit DeckFile(std::filesystem::path p={}):path(std::move(p)){}
    bool enabled() const {return !path.empty();}
    static std::string text(const float (&off)[2]){
        char line[96]{};
        std::snprintf(line,sizeof(line),"[Decks]\nLeftInwards=%.1f\nRightInwards=%.1f\n",double(off[0]*1000),double(-off[1]*1000));
        return line;
    }
    // Both numbers or nothing. A damaged file leaves the decks where the cabin has them.
    static std::optional<std::array<float,2>> parse(std::string_view s){
        std::optional<float> in[2];
        bool section=false;
        while(!s.empty()){
            const auto end=s.find('\n');
            auto line=s.substr(0,end);
            s=end==s.npos?std::string_view{}:s.substr(end+1);
            while(!line.empty() && (line.back()=='\r' || line.back()==' ')) line.remove_suffix(1);
            if(!line.empty() && line.front()=='['){section=line=="[Decks]";continue;}
            if(!section) continue;
            for(auto [key,to]:{std::pair{std::string_view{"LeftInwards="},&in[0]},std::pair{std::string_view{"RightInwards="},&in[1]}}){
                if(!line.starts_with(key)) continue;
                const auto v=line.substr(key.size());
                float n{};
                const auto r=std::from_chars(v.data(),v.data()+v.size(),n);
                if(r.ec!=std::errc{} || r.ptr!=v.data()+v.size() || !std::isfinite(n) || std::abs(n)>1000) return {};
                *to=n;
            }
        }
        if(!in[0] || !in[1]) return {};
        DeckSlide d;
        d.place({*in[0]*.001f,*in[1]*-.001f});
        return std::array<float,2>{d.off[0],d.off[1]};
    }
    std::optional<std::array<float,2>> load() const {
        if(!enabled()) return {};
        std::ifstream file(path,std::ios::binary);
        char bytes[512];
        file.read(bytes,sizeof(bytes));
        const auto n=file.gcount();
        if(n<=0 || n>=std::streamsize(sizeof(bytes))) return {};
        return parse({bytes,size_t(n)});
    }
    // Replace the file in one step: a crash leaves the old or the new one.
    bool save(const float (&off)[2]) const {
        if(!enabled()) return false;
        std::error_code e;
        auto next=path;
        next+=L".new";
        {
            std::ofstream file(next,std::ios::binary|std::ios::trunc);
            file<<text(off);
            if(!file.flush()){file.close();std::filesystem::remove(next,e);return false;}
        }
        std::filesystem::rename(next,path,e);
        if(!e) return true;
        std::error_code ignored;
        std::filesystem::remove(next,ignored);
        return false;
    }
};
// Set by the pixel shader: how far this place has gone with a side deck. Before the shaders of the lamps.
inline constexpr char deckSlideShader[]="static float deckGone=0;\n";
}  // namespace ac6
