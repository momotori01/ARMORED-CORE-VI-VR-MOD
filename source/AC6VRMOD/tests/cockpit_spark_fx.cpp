// The hot metal out of the cockpit seams (src/cockpit_spark_fx.hpp): when it
// may start, what one crack looks like over time, and the way from AP and ACS
// to the burst through CabinDamage. No D3D, no game.
#include "cabin_damage.hpp"
#include "cockpit_spark_fx.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>

using namespace ac6;
#define CHECK(c) do{if(!(c)){std::cerr<<"cockpit_spark_fx line "<<__LINE__<<" "<<#c<<"\n";return 1;}}while(0)
namespace {
using Time=SparkFx::Time;
using Mode=SparkFx::Mode;
using Point=SparkFx::Point;
constexpr Time ms=1'000'000,start=50'000*ms;
constexpr Point eye{0,1.05f,-.28f};
struct Vertex {Point pos,normal;float u,v,part;};
float apart(Point a,Point b){const auto d=a-b;return std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);}
// The vertices CockpitSparkMounts::matches looks at, nothing else.
std::vector<Vertex> cabin(){
    std::vector<Vertex> m(190914);
    const auto& s=CockpitSparkMounts::sites;
    auto put=[&](size_t i,float part,CockpitSparkMounts::Point p){m[i].pos={p.x,p.y,p.z};m[i].part=part;};
    put(18201,0,s[0].pos);put(45405,0,s[3].pos);
    put(103202,0,{-.329930f,.502128f,.384289f});put(105796,0,{.329930f,.502128f,.384289f});
    put(177624,5,s[4].pos);put(190241,6,s[4].pos);put(178731,5,s[1].pos);put(190240,6,s[1].pos);
    return m;
}
// The installed cabin, when it is there: what the grains fall on.
std::vector<Vertex> installed(){
    std::ifstream file("offline/addons/cockpit.ac6mesh",std::ios::binary);
    // From build/, and from a copy of the sources inside it: upwards from here.
    for(auto at=std::filesystem::absolute(__FILE__).parent_path();!file.is_open() && at.has_relative_path();at=at.parent_path())
        file.open(at/"offline/addons/cockpit.ac6mesh",std::ios::binary);
    char tag[8]{};
    unsigned count{};
    std::vector<Vertex> m;
    if(!file.read(tag,8) || std::memcmp(tag,"AC6CAB03",8) || !file.read(reinterpret_cast<char*>(&count),4) || count>600000) return m;
    m.resize(count);
    if(!file.read(reinterpret_cast<char*>(m.data()),std::streamsize(sizeof(Vertex)*count))) m.clear();
    return m;
}
int burst(){
    std::vector<SparkFx::Card> a(SparkFx::maxCards),b(SparkFx::maxCards);
    const auto real=installed();
    SparkFloor floor;
    if(real.empty()){std::puts("no cabin here: the burst is left out");return 0;}   // without a floor the grains fall for ever
    floor.make(std::span<const Vertex>(real));
    unsigned bounced=0;
    for(const auto& mount:CockpitSparkMounts::sites) for(Mode mode:{Mode::LowAP,Mode::Surge,Mode::Shutdown}) for(int part=0;part<3;++part){
        SparkFx fx;
        CockpitSparks::Cue cue{start,1,1,mode,mount,part==0,part==1,part*Time(6e9)};
        CHECK(!fx.cableReady(1,1,mode) && !fx.trigger(cue) && !fx.live(start)); // no pictures
        fx.ready=true;
        if(!real.empty()) fx.settle(std::span<const Vertex>(real));
        CHECK(fx.cableReady(1,1,mode) && !fx.cableReady(1,1,Mode::Off));
        auto wrong=cue;
        wrong.nowNs=0;
        CHECK(!fx.trigger(wrong));
        wrong=cue;wrong.mode=Mode::Off;
        CHECK(!fx.trigger(wrong));
        CHECK(fx.trigger(cue));
        CHECK(!fx.live(start-1) && !fx.cards(start-1,eye,a));
        const Point at{mount.pos.x,mount.pos.y,mount.pos.z};
        const auto lane=SparkFx::lane(mount);
        // Unit axes, pointing into the cabin. Those beside and over the head go past the pilot, towards the knees.
        const Point in=lane.aimed?Point{0,.60f,.30f}:eye;
        CHECK(std::abs(apart(lane.run,{})-1)<.003f && std::abs(apart(lane.out,{})-1)<.01f);
        CHECK(lane.out.x*(in.x-at.x)+lane.out.y*(in.y-at.y)+lane.out.z*(in.z-at.z)>0);
        unsigned most=0,flashes=0,arcs=0,grains=0,smoke=0,late=0;
        float power=10,low=10;
        Time last=0;
        for(Time t=start;t<start+6'000*ms;t+=5*ms){
            const unsigned n=fx.cards(t,eye,a);
            CHECK(n<=SparkFx::maxCards/SparkFx::maxBursts);
            const auto lamp=fx.lamp(t);
            CHECK(lamp.power>=0 && lamp.power<=1.36f);
            if(lamp.power>0) CHECK(apart(lamp.pos,at)<.50f);
            // One flash of light a crack: up at once, then it only falls.
            if(t>start+12*ms) CHECK(lamp.power<=power+1e-6f);
            power=lamp.power;
            if(t>=start+240*ms) CHECK(lamp.power==0);
            if(!n) continue;
            CHECK(fx.live(t));
            last=t;
            most=std::max(most,n);
            // The other eye of the pair: the same moment, turned to it.
            const unsigned other=fx.cards(t,{.064f,1.05f,-.28f},b);
            for(unsigned i=0;i<n;++i){
                const auto& c=a[i];
                for(float v:{c.centre.x,c.centre.y,c.centre.z,c.across.x,c.across.y,c.across.z,c.along.x,c.along.y,c.along.z,
                             c.light[0],c.light[1],c.light[2]}) CHECK(std::isfinite(v) && std::abs(v)<30);
                if(other==n) CHECK(c.kind==b[i].kind && apart(c.centre,b[i].centre)<.012f); // the glow leans to its eye
                CHECK(c.cell[0]>=0 && c.cell[2]<=1 && c.cell[1]>=0 && c.cell[3]<=1);
                CHECK(apart(c.centre,at)<2.6f);
                if(c.kind==1){
                    // Blue for a moment, only where a heavy hit begins.
                    ++arcs;
                    CHECK(mode==Mode::Surge && part==0 && t<start+75*ms && c.light[2]>c.light[0]);
                    continue;
                }
                CHECK(c.light[0]>=c.light[1] && c.light[1]>=c.light[2] && c.light[2]>=0); // hot metal, never blue
                flashes+=c.kind==0;
                if(c.kind==2){
                    ++grains;
                    CHECK(apart(c.centre,eye)>=SparkFx::clearM-1e-3f && apart(c.centre,eye)>SparkFx::headM-.03f);
                    low=std::min(low,c.centre.y);
                    if(c.centre.y<SparkFloor::top && floor.ready()){
                        const float h=floor.at(c.centre.x,c.centre.z);
                        if(h!=SparkFloor::none) late+=c.centre.y<h-.06f;
                    }
                    const float length=apart(c.along,{});
                    CHECK(length<.040f && apart(c.across,{})<.006f);       // lines, not bars
                }
                if(c.kind>=4){++smoke;CHECK(c.kind<4.2f);}                  // never thick
            }
        }
        CHECK(last && last-start<Time(1e9*SparkFx::lasts(mode))+ms && !fx.live(start+Time(1.01e9*SparkFx::lasts(mode))));
        CHECK(flashes && grains>100 && most>12 && (arcs>0)==(mode==Mode::Surge && part==0) && (smoke>0)==(part!=1));
        // Few get under a surface: those of the two gaps below a rim, where the cabin itself hides them. The footwell is under
        // the consoles.
        if(mount.site!=CockpitSparkMounts::Site::Footwell) CHECK(late<=grains/(mount.pos.y>1?30:7));
        bounced+=low<at.y;
        fx.clear();
        CHECK(!fx.live(start+ms));
    }
    CHECK(bounced>=20);                                                      // they fall
    // A heavy hit throws more, faster and farther than the calm crackle; the shower at the end is the greatest.
    const auto size=[](Mode m,Time since,bool again=false){return SparkFx::size({1,1,1,m,{},false,again,since});};
    CHECK(size(Mode::Surge,0).grains>=2*size(Mode::LowAP,0).grains-4 && size(Mode::Surge,0).fast>size(Mode::LowAP,0).fast);
    CHECK(size(Mode::Shutdown,0).grains>size(Mode::Surge,0).grains && size(Mode::Shutdown,20'000*ms).grains<size(Mode::Shutdown,5'000*ms).grains);
    CHECK(size(Mode::Surge,0,true).grains<size(Mode::Surge,0).grains && size(Mode::Surge,0,true).power<size(Mode::Surge,0).power);
    std::cout<<(real.empty()?"without the cabin's mesh\n":"with the cabin's mesh\n");
    return 0;
}
// A shower of cracks, ten a second: still no more than two great flashes of light in any second.
int flashes(){
    SparkFx fx;
    fx.ready=true;
    std::vector<Time> great;
    float before=0;
    bool rising=false;
    for(Time t=start;t<start+5'000*ms;t+=5*ms){
        if((t-start)%(100*ms)==0) CHECK(fx.trigger({t,1,1,Mode::Shutdown,CockpitSparkMounts::sites[std::size_t((t-start)/(100*ms))%CockpitSparkMounts::sites.size()],false,false,t-start}));
        const float power=fx.lamp(t).power;
        if(power>before) rising=true;
        else if(rising){
            rising=false;
            if(before>.45f) great.push_back(t);
        }
        before=power;
    }
    CHECK(great.size()>=6);
    for(std::size_t i=2;i<great.size();++i) CHECK(great[i]-great[i-2]>1'000*ms);
    return 0;
}
// On every core (s77): nothing flies or drifts through the display, and nothing is drawn nearer than 30 cm to a head that leans 15 cm.
int places(){
    const auto real=installed();
    if(real.empty()){std::puts("no cabin here: the places are left out");return 0;}
    std::vector<SparkFx::Card> cards(SparkFx::maxCards);
    const Point leans[]={{0,0,0},{.15f,0,0},{-.15f,0,0},{0,.15f,0},{0,-.15f,0},{0,0,.15f},{0,0,-.15f}};
    for(const auto& row:MonitorSeams::rows){
        SparkFx fx;
        fx.ready=true;
        fx.settle(std::span<const Vertex>(real));
        fx.follow(row);
        // Metres past the display, along the look from the seat; only over the canopy trim, where there is nothing but the display.
        const auto past=[&](Point p){
            const Point d=p-eye;
            const float far_=apart(p,eye);
            const auto on=MonitorSeams::on(row,{d.x/far_,d.y/far_,d.z/far_});
            return p.y>.62f+(.7371f-p.z)*.2146f?far_-apart({on.x,on.y,on.z},eye):-1.f;
        };
        unsigned grains=0,out=0;
        for(const auto& mount:CockpitSparkMounts::sites) for(Mode mode:{Mode::LowAP,Mode::Surge,Mode::Shutdown}){
            fx.clear();
            const Time now=start+Time(&mount-CockpitSparkMounts::sites.data())*977*ms;
            CHECK(fx.trigger({now,1,1,mode,mount,true,false,0}));
            const auto from=fx.latest().from;
            const bool line=mount.site>=CockpitSparkMounts::Site::UpperSeam && mount.site<=CockpitSparkMounts::Site::Behind;
            if(line && apart({from.x,from.y,from.z},eye)<.50f) std::cerr<<"core "<<row.core<<" site "<<int(mount.site)<<": "<<apart({from.x,from.y,from.z},eye)<<" m from the eye\n";
            if(line) CHECK(apart({from.x,from.y,from.z},eye)>=.50f);
            for(Time t=now;t<now+Time(1e9*SparkFx::lasts(mode));t+=11*ms) for(const Point& lean:leans){
                const Point head=eye+lean;
                const unsigned n=fx.cards(t,head,cards);
                for(unsigned i=0;i<n;++i){
                    const auto& c=cards[i];
                    if(c.kind==2){
                        CHECK(std::min({apart(c.centre,head),apart(c.centre+c.along,head),apart(c.centre-c.along,head)})>=SparkFx::clearM-.004f);
                        if(&lean==leans){++grains;out+=past(c.centre)>.05f;}
                    }else{
                        if(c.light[0]>.02f || c.kind>=4) CHECK(apart(c.centre,head)>=SparkFx::clearM);
                        if(c.kind>=4 && line && &lean==leans) CHECK(past(c.centre)<.001f);
                    }
                }
            }
        }
        // A grain may be a few centimetres out for a moment before it is turned back.
        if(out*200>grains) std::cerr<<"core "<<row.core<<": "<<out<<" of "<<grains<<" grains past the display\n";
        CHECK(grains>20000 && out*200<=grains);
    }
    return 0;
}
int chain(){
    const auto mesh=cabin();
    SparkFx fx;
    CabinDamage damage;
    auto wrong=mesh;
    wrong.pop_back();
    CHECK(!damage.attach(fx,std::span<const Vertex>(wrong)));
    CHECK(damage.attach(fx,std::span<const Vertex>(mesh)));
    std::vector<SparkFx::Card> cards(SparkFx::maxCards);
    Time now=start;
    struct Seen {unsigned cues,lit,frames,lamps;};
    // `seconds` of play at 90 pictures a second.
    auto play=[&](float seconds,int ap,bool staggered=false,bool down=false,bool active=true){
        Seen s{};
        for(int i=0;i<int(seconds*90);++i){
            now+=11'111'111;
            CabinDamage::Frame f{now,3,7,VoiceDamage::Sample{now,7,ap,8900,staggered},active,down};
            damage.stage(f);
            const auto out=damage.present(now,true);
            damage.present(now,true); // the second eye
            s.cues+=out.event.emitted;
            s.lit+=fx.cards(now,eye,cards)>0;
            s.lamps=out.lamps;
            ++s.frames;
        }
        return s;
    };
    fx.ready=false;                                  // without the pictures
    auto s=play(1,1000);
    CHECK(!s.cues && !s.lit && s.lamps==1);          // the red lamps still work
    fx.ready=true;
    s=play(3,8900);
    CHECK(!s.cues && !s.lit && !s.lamps);            // unhurt: nothing
    s=play(6,8600);
    CHECK(!s.cues && !s.lit);                        // small hit above 20 %: nothing
    s=play(3,6900);
    CHECK(s.cues>=5 && s.cues<=9 && s.lit>200);      // 19 % at once: a crack every third to half of a second, as long as the radio noise
    s=play(3,6900);
    CHECK(s.cues<=1 && s.lit<200 && !s.lamps);       // then it ends, and what is in the air falls (the 3 s run out on the first frame here)
    s=play(1.7f,6900,true);
    CHECK(s.cues>=3 && s.cues<=6 && s.lit>100);      // stagger: large sparks while it lasts
    s=play(4,6900);
    CHECK(s.cues<=1);
    play(4,1750);
    s=play(30,1750);
    CHECK(s.cues>=7 && s.cues<=30 && s.lamps==1);    // at 20 % and below: a crack now and then
    CHECK(s.lit>s.frames/6 && s.lit<s.frames);
    s=play(1,1750,false,false,false);
    CHECK(!s.cues && !s.lamps);                      // paused: no more of them
    s=play(3,1750);
    CHECK(s.cues>=1);
    s=play(6,0,false,true);
    CHECK(s.cues>=7 && s.lamps==2);                  // shot down: a shower, then sparks in the dark
    damage.detach();
    fx.clear();
    CHECK(!fx.live(now));
    return 0;
}
} // namespace
int main(){
    if(burst() || flashes() || places() || chain()) return 1;
    std::cout<<"cockpit_spark_fx ok, card "<<sizeof(SparkFx::Card)<<" bytes, at most "<<SparkFx::maxCards<<"\n";
}
