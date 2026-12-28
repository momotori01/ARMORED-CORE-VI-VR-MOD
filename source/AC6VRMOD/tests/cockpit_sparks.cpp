#include "cockpit_sparks.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>

using Sparks=ac6::CockpitSparks;
using Mounts=ac6::CockpitSparkMounts;
using Mode=Sparks::Mode;
using Time=Sparks::Time;
constexpr Time ms=1'000'000;
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return 1;}} while(false)

struct Vertex { Mounts::Point pos,normal; float u,v,part; };
static_assert(sizeof(Vertex)==36);
// Counts requests without creating, copying or rendering any effect.
struct Counter final:Sparks::Native {
    bool verified=false,allow=true;
    unsigned started{},stopped{};
    Sparks::Cue last{};
    bool cableReady(Sparks::Id sortie,Sparks::Id actor,Mode mode) const noexcept override {
        return verified && sortie && actor && mode!=Mode::Off;
    }
    bool trigger(const Sparks::Cue& cue) noexcept override {
        if(!allow) return false;
        last=cue;
        ++started;
        return true;
    }
    void stop() noexcept override {++stopped;}
};

int main(int argc,char** argv){
    // Read just the already installed cockpit vertex stream, no textures.
    const auto model=std::filesystem::path("offline/addons/cockpit.ac6mesh");
    auto path=argc==2?std::filesystem::path(argv[1]):model;
    if(argc==1 && !std::filesystem::exists(path))
        path=std::filesystem::path(__FILE__).parent_path().parent_path()/model;
    std::ifstream file(path,std::ios::binary);
    char tag[8]{};
    unsigned count{};
    CHECK(file.read(tag,8) && std::memcmp(tag,"AC6CAB03",8)==0);
    CHECK(file.read(reinterpret_cast<char*>(&count),4) && count==190914);
    std::vector<Vertex> vertices(count);
    CHECK(file.read(reinterpret_cast<char*>(vertices.data()),sizeof(Vertex)*count));
    const std::span<const Vertex> mesh(vertices);
    CHECK(Mounts::matches(mesh) && !Mounts::matches(mesh.first(count-1)));
    Counter native;
    Sparks s;
    const auto saved=vertices[18201];
    vertices[18201].pos.z+=.001f;
    CHECK(!s.attach(native,mesh));
    vertices[18201]=saved;
    vertices[190240].part=5;
    CHECK(!s.attach(native,mesh));
    vertices[190240].part=6;
    CHECK(s.attach(native,mesh));
    unsigned seams{};
    for(auto site:Mounts::sites){
        if(site.site!=Mounts::Site::UpperSeam) continue;
        ++seams;
        auto [x,y,z]=site.pos;
        // monitor.hpp forward wall and the arch's positive-rise branch.
        float clearance=.7371f+.27f*.4894f-z-.27f*y-.29f*x*x-(y-1.385f);
        float a=.966f*x,b=1.25f*(y-1.05f-.04f*(z+.28f));
        float arch=.5f*(std::hypot(a,b)+std::sqrt(std::hypot(a*a,b*b)))-(z+.28f);
        CHECK(y>1.385f && y<1.62f && std::abs(clearance)<.00001f && std::abs(arch)<.00001f);
    }
    CHECK(seams==2);
    auto frame=[](Time t,int ap,bool stagger=false,int maxAp=10000){
        return Sparks::Frame{t*ms,11,42,Sparks::Health{t*ms,42,ap,maxAp,stagger},true,false};
    };

    CHECK(s.step(frame(1,2001)).mode==Mode::Off);
    auto low=s.step(frame(2,2000));
    CHECK(low.red && low.mode==Mode::LowAP && !low.emitted && !native.started);
    native.verified=true;
    CHECK(s.step(frame(3,2000)).emitted);
    // Now and then a crack, or up to three in a row, at another place each time; never in time with anything.
    int before=3,volleys=1,more=0,most=0;
    float place=native.last.mount.pos.x+10*native.last.mount.pos.y;
    std::vector<int> gaps;
    for(int t=4;t<=60003;++t){
        auto state=s.step(frame(t,2000));
        CHECK(state.red && state.mode==Mode::LowAP && !state.radio.heavy);
        if(!state.emitted) continue;
        const int gap=t-before;
        const float at=native.last.mount.pos.x+10*native.last.mount.pos.y;
        CHECK(!native.last.first && native.last.sinceNs==(t-3)*ms);
        if(native.last.again){
            CHECK(gap>=70 && gap<=181 && at==place);
            most=std::max(most,++more);
        }else{
            CHECK(gap>=2000 && gap<=4001 && at!=place);
            gaps.push_back(gap);
            ++volleys;
            more=0;
        }
        before=t;place=at;
    }
    CHECK(volleys>=16 && volleys<=30 && most>=1 && most<=2);
    std::sort(gaps.begin(),gaps.end());
    CHECK(gaps.back()-gaps.front()>1200);
    CHECK(!native.stopped);
    CHECK(s.step(frame(60010,2001)).mode==Mode::Off && native.stopped==1);
    s.reset();
    CHECK(!s.step(frame(6020,201,false,1001)).red);
    CHECK(s.step(frame(6030,200,false,1001)).red);
    CHECK(!s.step(frame(6040,0,true,1001)).emitted);
    CHECK(!s.step(frame(6050,1,false,0)).emitted);
    auto huge=(std::numeric_limits<int>::max)();
    CHECK(!s.step(frame(6060,huge/5+1,false,huge)).red);
    CHECK(s.step(frame(6070,huge/5,false,huge)).red);
    s.reset();
    // Compare every frame with VC, including stagger, a small loss while
    // staggered, re-hits in noise, recovery at exactly 3 s, and no stacking.
    ac6::VoiceDamage voice;
    int ap=10000;
    for(int t=1;t<=6801;t+=10){
        if(t==11) ap-=1499;
        if(t==21) ap-=1500;
        if(t==2911 || t==6011) --ap;
        if(t==5511) ++ap;
        auto f=frame(t,ap,t>=5701 && t<6101);
        CHECK(voice.submit(*f.health));
        auto radio=voice.at(f.nowNs);
        auto state=s.step(f);
        CHECK(state.radio.heavy==radio.heavy && state.radio.staggered==radio.staggered);
        CHECK((state.mode==Mode::Surge)==(radio.heavy || radio.staggered));
        if(t==11 || t==5911) CHECK(!radio.heavy);
        if(t==21 || t==5811 || t==6011 || t==6801) CHECK(radio.heavy);
        const auto second=s.step(f);
        CHECK(second.mode==state.mode && !second.emitted);
    }
    for(int t=6901;t<9011;t+=100) CHECK(s.step(frame(t,ap)).radio.heavy);
    CHECK(s.step(frame(9011,ap-1)).mode==Mode::Off);
    s.reset();
    CHECK(s.step(frame(10,2000,true)).mode==Mode::Surge);
    CHECK(native.last.first && !native.last.again);
    CHECK(s.step(frame(140,2000,true)).emitted==false);
    CHECK(s.step(frame(161,2000)).mode==Mode::LowAP);
    auto f=frame(172,1900);
    CHECK(s.step(f).red);
    f.nowNs+=149*ms;
    CHECK(s.step(f).red);
    f.nowNs+=ms;
    CHECK(s.step(f).mode==Mode::Off);
    CHECK(s.step(frame(323,1900)).mode==Mode::LowAP);
    CHECK(s.step(frame(320,1000,true)).mode==Mode::Off);
    f=frame(324,1000,true);
    f.localActor=3;
    CHECK(s.step(f).mode==Mode::Off);
    f.nowNs+=ms;
    f.health->actorId=3;
    CHECK(s.step(f).mode==Mode::Off); // stale pre-gap record
    CHECK(s.step(frame(326,10000)).mode==Mode::Off);
    CHECK(s.step(frame(327,6000)).mode==Mode::Surge);
    f=frame(328,4000);
    f.sortie=12;
    CHECK(s.step(f).mode==Mode::Off);
    f=frame(329,1000);
    f.active=false;
    CHECK(s.step(f).mode==Mode::Off);
    f.active=true;
    f.nowNs+=ms;
    CHECK(s.step(f).mode==Mode::Off);
    f=frame(331,400);
    f.health->timeNs++;
    CHECK(s.step(f).mode==Mode::Off);
    CHECK(s.step(frame(332,0)).mode==Mode::Off);
    f=frame(333,0);
    f.down=true;
    f.health.reset();
    CHECK(s.step(f).mode==Mode::Shutdown && native.last.mode==Mode::Shutdown);
    {
        // Everything at once, then the dark, few while the lamps of the switches come back and none beside them, silence while
        // the emergency supply comes on, then rarely.
        using Site=Mounts::Site;
        int falls=0,dark=0,hush=0,after=0;
        for(int t=334;t<=40333;++t){
            f.nowNs=t*ms;
            if(!s.step(f).emitted) continue;
            const int since=t-333;
            const auto at=native.last.mount.site;
            if(since>=2500 && since<9100 && !native.last.again) CHECK(at!=Site::SideGap && at!=Site::MonitorFoot && at!=Site::Footwell);
            ++(since<1200?falls:since<9100?dark:since<12500?hush:after);
        }
        CHECK(falls>=5 && falls<=10 && dark>=2 && dark<=12 && !hush && after>=4 && after<=20);
    }
    CHECK(s.step(frame(40334,3000)).mode==Mode::Off);
    {
        // All round the pilot, over many sorties: a quarter to a third ahead, left as often as right, and no two sorties alike.
        int places=0,ahead=0,left=0,over=0,beside=0;
        std::vector<float> firsts;
        for(int sortie=1;sortie<=60;++sortie){
            Sparks one;
            CHECK(one.attach(native,mesh));
            int was=-1,sinceAhead=9;
            float first=0;
            for(int t=0;t<9000;t+=10){
                const Time now=(sortie*700'000LL+t)*ms;
                if(!one.step({now,Sparks::Id(sortie),42,Sparks::Health{now,42,900,10000,true},true,false}).emitted || native.last.again) continue;
                const auto& m=native.last.mount;
                const int zone=int(Mounts::zone(m.site));
                CHECK(zone!=was);
                const bool front=Mounts::ahead(m.site);
                if(front) CHECK(sinceAhead>=2);
                sinceAhead=front?0:sinceAhead+1;
                was=zone;
                if(places%7<3) first=first*31+m.pos.x*7+m.pos.y+m.pos.z*3;
                ++places;ahead+=front;left+=m.pos.x<0;
                over+=m.pos.y>1.45f;beside+=std::abs(m.pos.x)>.45f;
            }
            firsts.push_back(first);
        }
        CHECK(places>800 && ahead*100>places*18 && ahead*100<places*34);
        CHECK(left*100>places*42 && left*100<places*58 && over*100>places*25 && beside*100>places*15);
        std::sort(firsts.begin(),firsts.end());
        CHECK(std::unique(firsts.begin(),firsts.end())-firsts.begin()>=55);
        native.verified=true;
    }
    native.allow=false;
    CHECK(!s.step(frame(40335,1000,true)).emitted);
    native.allow=true;
    CHECK(s.step(frame(40336,1000,true)).emitted);
    const auto stops=native.stopped;
    native.verified=false;
    CHECK(!s.step(frame(40337,1000,true)).emitted && native.stopped==stops+1);
    s.detach();
    native.verified=true;
    CHECK(!s.step(frame(40338,1000,true)).emitted);
    Sparks::Config own;
    own.voice={25,20*ms,50*ms};
    own.surge={10*ms,10*ms,0};
    Sparks tuned(own);
    CHECK(tuned.attach(native,mesh));
    CHECK(!tuned.step(frame(1,10000)).emitted);
    CHECK(!tuned.step(frame(2,8000)).emitted);
    CHECK(tuned.step(frame(3,5500)).emitted);
    CHECK(tuned.step(frame(13,5500)).emitted);
    CHECK(tuned.step(frame(23,5500)).mode==Mode::Off);
    CHECK(tuned.step(frame(73,3000)).mode==Mode::Off);
    std::puts("PASS CAB03 places all round, AP, VC timing, irregular volleys, duplicate eyes, trusted frames, provider lifecycle");
}
