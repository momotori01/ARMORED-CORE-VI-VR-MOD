// Offline only. Timing replay and HUD diagnostics have separate data paths.
// No SDK, game, sound device, VOIP transport or simulation-provider dependency.
#include "voice_local_health.hpp"
#include "cockpit_sparks.hpp"
#include "hud_probe.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <vector>
#include <set>

namespace {
using V=ac6::VoiceLocalHealth;
using T=V::Time;
using Id=V::Id;
constexpr T ms=1'000'000;
#define REQUIRE(c) do { if(!(c)){std::fprintf(stderr,"health line %d: %s\n",__LINE__,#c); std::exit(1);} }while(0)

void controls(){
    V::Binding local{9,10,11};
    V::Stamp at{1,27,100*ms};
    V::Reading ok{local,at,1600,2000,V::Posture::Stable};
    unsigned refused=0;
    auto reject=[&](auto change){
        auto bad=ok;
        change(bad);
        V tracker;
        auto out=tracker.observe(local,at,at.xrNs,bad);
        REQUIRE(out.advance && !out.sample);
        ++refused;
    };
    reject([](auto& s){++s.binding.lease;});
    reject([](auto& s){++s.binding.owner;});
    reject([](auto& s){++s.binding.actor;});
    reject([](auto& s){++s.stamp.frame;});
    reject([](auto& s){++s.stamp.qpc;});
    reject([](auto& s){++s.stamp.xrNs;});
    reject([](auto& s){s.ap=-1;});
    reject([](auto& s){s.ap=0;});
    reject([](auto& s){s.ap=2001;});
    reject([](auto& s){s.maxAp=0;});
    reject([](auto& s){s.posture=V::Posture::Unknown;});
    reject([](auto& s){s.posture=static_cast<V::Posture>(3);});
    REQUIRE(!V{}.observe(local,at,at.xrNs-1,ok).sample);
    REQUIRE(!V{}.observe(local,at,at.xrNs+150*ms,ok).sample);
    auto fresh=V{}.observe(local,at,at.xrNs+150*ms-1,ok);
    REQUIRE(fresh.sample && fresh.sample->timeNs==at.xrNs);
    V tracker;
    REQUIRE(tracker.observe(local,at,at.xrNs,ok).sample);
    REQUIRE(!tracker.observe(local,at,at.xrNs,{}).advance);
    REQUIRE(!tracker.observe(local,{2,26,at.xrNs+1},at.xrNs+1,{}).sample);
    REQUIRE(!tracker.observe(local,at,at.xrNs+1,ok).advance);
    auto missing=tracker.observe(local,{3,29,at.xrNs+2},at.xrNs+2,{});
    REQUIRE(missing.advance && !missing.sample);
    auto previous=local;
    ++local.lease;
    REQUIRE(!tracker.observe(local,at,at.xrNs,ok).sample);
    REQUIRE(!tracker.observe(previous,at,at.xrNs,ok).advance);
    std::printf("PASS simulation binding: %u bad readings, clock bounds, duplicate, missing, new lease\n",refused);
}

// Relative Present intervals drive synthetic controls only. They are never
// substituted for measured XR times in the evidence path.
void timing(const char* file){
    std::ifstream in(file);
    REQUIRE(in);
    std::set<Id> seen;
    Id pid{},frame{},prior{},owner{},lastFrame{};
    T counter{},hz{},xr{},base{},last{},frequency{};
    V archive,control;
    ac6::CockpitSparks observed,synthetic;
    unsigned rows=0,gaps=0,edges=0;
    int previousAp=0;
    while(in>>pid){
        REQUIRE(in>>frame>>counter>>hz>>owner>>xr);
        REQUIRE(pid && frame && hz==10'000'000 && counter>0 && !owner && !xr);
        if(pid!=prior){
            REQUIRE(seen.insert(pid).second);
            prior=pid;
            base=counter;
            last=0;
            lastFrame=0;
            previousAp=0;
            frequency=hz;
            archive={};control={};
            observed.reset();synthetic.reset();
        }
        REQUIRE(frame>lastFrame && counter>last && hz==frequency && counter-base<3600*hz);
        T now=1+(counter-base)*100;
        // A dummy live room alone does not establish a local actor. Even
        // with the clock running, unowned rows must produce no radio event.
        auto dead=archive.observe({1,0,0},{frame,counter,xr},now,{});
        REQUIRE(dead.advance && !dead.sample);
        auto none=observed.step({now,1,0,dead.sample,true,false});
        REQUIRE(!none.radio.heavy && !none.radio.staggered && !none.red && !none.emitted);
        bool gap=last && (counter-last)*100>=150*ms;
        gaps+=gap;
        // Positive and negative controls use invented IDs, AP and XR only.
        // Force a large AP drop across each gap; it must not start a burst.
        bool hit=gap || (previousAp==1000 && lastFrame+1==frame && frame%31==0);
        V::Binding binding{1,2,3};
        V::Stamp stamp{frame,counter,now};
        V::Reading input{binding,stamp,hit?500:1000,1000,V::Posture::Stable};
        auto checked=control.observe(binding,stamp,now,input);
        REQUIRE(checked.sample && checked.sample->timeNs==now);
        auto out=synthetic.step({now,1,3,checked.sample,true,false});
        if(gap) REQUIRE(!out.radio.heavy && !out.radio.staggered);
        if(hit && !gap){REQUIRE(out.radio.heavy);++edges;}
        lastFrame=frame;
        previousAp=input.ap;
        last=counter;
        ++rows;
    }
    REQUIRE(in.eof() && rows && edges);
    std::printf("PASS archived clock: %zu sessions, %u rows, zero usable health and radio effects; synthetic control %u gaps, %u in-window drops\n",
                seen.size(),rows,gaps,edges);
}

void fullBars(int count,char** files){
    constexpr std::size_t plane=1920*1080*4;
    std::vector<std::uint8_t> bytes(plane);
    for(int i=0;i<count;++i){
        std::ifstream in(files[i],std::ios::binary|std::ios::ate);
        REQUIRE(in && in.tellg()==std::streamoff(104+2*plane));
        in.seekg(104);
        for(int p=0;p<2;++p){
            REQUIRE(in.read(reinterpret_cast<char*>(bytes.data()),plane));
            const auto bar=ac6::hud::playerBar({bytes,1920*4,1920,1080});
            REQUIRE(p?!bar:(bar && *bar==1.f));
        }
    }
    std::printf("PASS HUD only: %d guarded full bars, %d white controls rejected\n",count,count);
}
} // namespace

int main(int argc,char** argv){
    REQUIRE(argc>=3);
    controls();
    timing(argv[1]);
    fullBars(argc-2,argv+2);
}
