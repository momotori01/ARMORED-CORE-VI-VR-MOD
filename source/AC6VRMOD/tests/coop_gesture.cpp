// Four independent roster slots. No runtime, remote renderer, input or audio.
#include "coop_arms.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
namespace {
using namespace ac6;
namespace at=armtrace;
using Time=at::Time;
using Id=CoopLobby::Id;
using Packet=streams::Arms::Packet;
using Route=control::Route;
using Frame=at::Frame;
using Rigs=at::Rigs;
constexpr Id a=101,b=202,c=303,me=404,session=55;
constexpr Time ms=1'000'000;
constexpr Rigs rig{{
    {77,{-3,-1.57f,-3,0},{3,1.57f,3,3},{0,0,0,.25f}},
    {78,{-3,-1.57f,-3,0},{3,1.57f,3,3},{0,0,0,.25f}}
}};
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"gesture line %d: %s\n",__LINE__,#e);std::exit(1);}}while(0)
struct Flight {
    const Id room;
    CoopLobby host;
    CoopGuest second,third,viewer;
    Id tick{},plan{};
    CoopLobby::Member members[4]{{a,true,true},{b,true,true},{c,true,true},{me,true,true}};
    explicit Flight(Id lobby):room(lobby),host(a,room),second(b,room,a),third(c,room,a),viewer(me,room,a){
        CHECK(host.sync(room,a,a,true,{members,1}));
        for(auto id:{b,c,me})CHECK(host.invited(id,true,true));
        CHECK(host.sync(room,a,a,true,members) && host.selectMission(8) && host.equipHost(21,3));
        for(auto id:{b,c,me})
            CHECK(host.equipGuest(id,{room,id,host.session().revision(),1},id+1,2));
        plan=host.session().revision();
        for(auto id:{b,c,me})CHECK(host.ready(id,{room,id,plan,2},true));
        CHECK(host.launch(plan,session));
        auto packet=coopwire::launch(host);
        for(auto guest:{&second,&third,&viewer}){
            CHECK(guest->sync(room,guest->localUser(),a,true,members));
            CHECK(packet && coopwire::receiveLaunch(*guest,a,session,plan,*packet));
        }
    }
    void status(at::Endpoint& endpoint,Time now,std::span<const CoopSession::Event> e={}){
        CHECK(host.resolve(session,plan,++tick,e).accepted);
        auto packet=coopwire::recovery(host);
        for(auto guest:{&second,&third,&viewer})CHECK(packet && coopwire::receiveRecovery(*guest,a,*packet));
        CHECK(endpoint.observe(viewer,now));
    }
};
struct Sender {
    streams::Sortie room;
    streams::Arms tx;
    Id pilot;
    Sender(const streams::Sortie& s,Id id,Id epoch):room(s),tx(room),pilot(id){
        CHECK(tx.change({room,streams::Kind::Arms,me,epoch},true));
    }
    Packet send(Frame pose){
        Packet wire{};
        CHECK(tx.publish(pose,[&](Id peer,const Packet& p){CHECK(peer==me);wire=p;return true;})==1);
        return wire;
    }
};
using Palette=std::array<float,Pilot::jointCount*12>;
Palette matrices(const Pilot& p){Palette m{};p.fullPalette(m.data());return m;}
float seam(const Pilot& p){
    float result=0;
    for(unsigned i=0;i<2;++i){
        Vec w{i?.586532f:-.586532f,.065954f,-.074236f};
        auto wrist=p.bone[3+i*5].at(w);
        auto glove=p.fingers[i*16].at(w);
        CHECK(finite(wrist) && finite(glove));
        result=std::max(result,Pilot::norm(minus(wrist,glove)));
    }
    return result;
}
void handWave(GlovePose (&hands)[2],int t){
    for(int side=0;side<2;++side){
        auto& g=hands[side];g.visible=true;g.grip=.6f;g.index=.4f;
        float k=.01f*t*2*at::pi;
        g.basis.position={(side?1.f:-1.f)*(.32f+.16f*std::sin(k)),.94f+.12f*std::cos(k),.27f};
    }
}
void run(std::ostream& csv,std::ostream& pal){
    constexpr Time t0=1'000*ms;
    auto atTime=[](int t){return t0+t*ms;};
    Flight f(777),foreign(778);
    CHECK(f.host.roster()==foreign.host.roster());
    at::Exchange exchange;
    CoopInvite::Entry admission{777,1};
    auto here=*streams::Sortie::from(f.viewer,me);
    at::Endpoint endpoint(here,admission,exchange);
    Route ra{admission,me,a,91},rb{admission,me,b,92},rc{admission,me,c,93};
    CHECK(endpoint.change(ra,true) && endpoint.change(rb,true) && endpoint.change(rc,true));
    Sender left(*streams::Sortie::from(f.host,a),a,91);
    Sender right(*streams::Sortie::from(f.second,b),b,92);
    Sender both(*streams::Sortie::from(f.third,c),c,93);
    Sender other(*streams::Sortie::from(foreign.host,a),a,91);
    static_assert(Packet{}.size()==96);
    at::Trace tracker;
    Pair xr{};
    Pilot own{},model{};own.nativeHands=model.nativeHands=true;
    Packet delayed{};
    Frame last{};
    float maxSeam=0,lo=4,hi=-4;
    csv<<"ms,left,right,both,self,yaw,elevation,twist,bend,local_wrist_mm\n";
    for(int i=0;i<240;++i){
        Time t=atTime(10*i);
        if(i%10==0)f.status(endpoint,t);
        GlovePose hands[2]{};
        handWave(hands,i);
        model.update(xr,hands);
        auto p=tracker.track(t,3,rig,model,hands);
        CHECK(p.driven==(t-atTime(0)<at::delay?0u:3u));
        GlovePose mine[2]{};
        handWave(mine,2*i);
        mine[0].visible=i<55 || i>=90;
        mine[1].visible=i<155 || i>=190;
        own.update(xr,mine);
        auto before=matrices(own);
        auto diff=seam(own);
        maxSeam=std::max(maxSeam,diff);
        CHECK(diff<.00001f);
        for(float v:before)CHECK(std::isfinite(v));
        if(i%5==0)pal.write(reinterpret_cast<const char*>(before.data()),sizeof(before));
        auto one=p,two=p;
        one.enabled=1;one.driven&=1;
        two.enabled=2;two.driven&=2;
        auto wire=left.send(one);
        CHECK(!endpoint.receive(rb,wire,t) && !endpoint.receive(ra,other.send(one),t));
        CHECK(endpoint.receive(ra,wire,t) && endpoint.receive(rb,right.send(two),t));
        CHECK(endpoint.receive(rc,both.send(p),t));
        auto l=endpoint.sample(a,t,rig),r=endpoint.sample(b,t,rig),d=endpoint.sample(c,t,rig);
        auto self=endpoint.sample(me,t,rig);
        CHECK(!self.enabled && !self.driven && !endpoint.sample(505,t,rig).driven);
        CHECK(l.driven==one.driven && r.driven==two.driven && d.driven==p.driven);
        CHECK(l.arm[1]==at::Angles{} && r.arm[0]==at::Angles{});
        CHECK(l.arm[0]==d.arm[0] && r.arm[1]==d.arm[1] && before==matrices(own));
        CHECK(endpoint.sample(a,t,rig).arm==l.arm);
        if(i>=110){lo=std::min(lo,l.arm[0][0]);hi=std::max(hi,l.arm[0][0]);}
        csv<<10*i<<','<<l.driven<<','<<r.driven<<','<<d.driven<<','<<self.driven;
        for(float v:l.arm[0])csv<<','<<v;
        csv<<','<<1000*diff<<'\n';
        last=p;
    }
    CHECK(hi-lo>.03f);
    std::printf("240 pairs, 4 players, left yaw range %.4f radians, local wrist %.6f mm\n",hi-lo,maxSeam*1000);
    auto sample=[&](int when,const Rigs& rigs){return endpoint.sample(c,atTime(when),rigs);};
    auto push=[&](int when){CHECK(endpoint.receive(rc,both.send(last),atTime(when)));};
    f.status(endpoint,atTime(2400));
    auto accepted=both.send(last);
    CHECK(endpoint.receive(rc,accepted,atTime(2590)));
    CHECK(sample(2649,rig).driven==3 && !sample(2650,rig).enabled);
    // Peer pose arrived later than its authorizing status. A status-only
    // recovery must not reanimate a pose from before the 250 ms timeout.
    exchange.request(atTime(2650));
    CHECK(endpoint.requested()==atTime(2650));
    f.status(endpoint,atTime(2660));
    CHECK(!endpoint.receive(rc,accepted,atTime(2660)));
    auto revived=sample(2660,rig);
    push(2670);CHECK(sample(2670,rig).driven==3);
    Rigs swap=rig;swap[0].binding+=10;
    auto changed=sample(2680,swap);
    auto unchanged=sample(2690,swap);
    push(2700);CHECK(sample(2700,swap).driven==3);
    auto invalid=swap;invalid[1].binding=0;
    CHECK(sample(2710,invalid).driven==1);
    auto restored=sample(2720,swap);
    std::printf("stale status=%u swapped=%u repeated=%u restored=%u\n",
                revived.driven,changed.driven,unchanged.driven,restored.driven);
#ifdef AC6_GESTURE_BASELINE
    CHECK(revived.driven==3 && changed.driven==3 && unchanged.driven==3 && restored.driven==3);
#else
    CHECK(!endpoint.requested());
    CHECK(!revived.enabled && !revived.driven && changed.driven==2 && unchanged.driven==2 && restored.driven==1);
    CHECK(changed.enabled==3 && unchanged.enabled==3 && restored.enabled==3);
    CHECK(changed.arm[0]==at::Angles{} && restored.arm[1]==at::Angles{});
#endif
    push(2730);CHECK(sample(2730,swap).driven==3);
    // Arm datagrams alone time out even with a healthy control stream.
    f.status(endpoint,atTime(2810));f.status(endpoint,atTime(2950));
    CHECK(sample(2979,swap).driven==3 && !sample(2980,swap).enabled);
    push(2990);CHECK(sample(2990,swap).driven==3);
    Frame lost{3,0};
    CHECK(endpoint.receive(rc,both.send(lost),atTime(3000)));
    CHECK(sample(3000,swap).enabled==3 && !sample(3000,swap).driven);
    CHECK(endpoint.receive(rc,both.send({}),atTime(3010)) && !sample(3010,swap).enabled);
    push(3020);CHECK(sample(3020,swap).driven==3);
    delayed=both.send(last);
    auto previous=rc;
    CHECK(endpoint.change(rc,false) && !sample(3030,swap).enabled);
    CHECK(!endpoint.receive(rc,delayed,atTime(3030)));
    ++rc.connection;
    CHECK(endpoint.change(rc,true) && !endpoint.receive(rc,delayed,atTime(3040)));
    CHECK(!endpoint.receive(previous,delayed,atTime(3040)) && !sample(3040,swap).enabled);
    CHECK(both.tx.change({both.room,streams::Kind::Arms,me,rc.connection},true));
    push(3050);CHECK(sample(3050,swap).driven==3);
    auto fresh=both.send(last);
    CoopSession::Event down{CoopSession::Action::Down,c,0};
    f.status(endpoint,atTime(3060),{&down,1});
    CHECK(!sample(3060,swap).enabled && !endpoint.receive(rc,fresh,atTime(3060)));
    CoopSession::Event restart{CoopSession::Action::RestartComplete,c,1,1};
    CHECK(f.host.standby(session,f.plan,c,1,a)); // host REBOOT READY
    f.status(endpoint,atTime(3070),{&restart,1});
    CHECK(!sample(3070,swap).driven);
    push(3080);CHECK(sample(3080,swap).driven==3);
    auto late=both.send(last);
    f.viewer.close();
    CHECK(!endpoint.observe(f.viewer,atTime(3090)) && !sample(3090,swap).enabled);
    Flight rejoin(777);
    CHECK(here==*streams::Sortie::from(rejoin.viewer,me));
    CoopInvite::Entry next{777,2};
    at::Endpoint replacement(here,next,exchange);
    Route current{next,me,c,95};
    CHECK(replacement.change(current,true));
    rejoin.status(replacement,atTime(3100));
    CHECK(!replacement.receive(rc,late,atTime(3100)) && !replacement.receive(current,late,atTime(3100)));
    CHECK(!replacement.sample(c,atTime(3100),swap).enabled);
    Sender renewed(*streams::Sortie::from(rejoin.third,c),c,95);
    CHECK(replacement.receive(current,renewed.send(last),atTime(3110)));
    CHECK(replacement.sample(c,atTime(3110),swap).driven==3);
    endpoint.stop();CHECK(replacement.sample(c,atTime(3120),swap).driven==3);
    auto members=rejoin.members;
    members[2].authenticated=false;
    CHECK(!rejoin.viewer.sync(777,me,a,true,{members,4}));
    CHECK(!replacement.observe(rejoin.viewer,atTime(3130)));
    CHECK(!replacement.sample(c,atTime(3130),swap).driven);
    CHECK(csv && pal);
    std::puts("PASS arm-only expiry, OFF, tracking loss, disconnect, restart, rejoin, other room, retired owner and auth loss");
}
}
int main(int argc,char** argv){
    if(argc==1){std::ostringstream csv,pal;run(csv,pal);return 0;}
    CHECK(argc==3);
    std::ofstream csv(argv[1]),pal(argv[2],std::ios::binary);
    run(csv,pal);
}
