// Real launch, arm codec and voice radio. Only device samples, delivery and
// authenticated transport events are synthetic. No game, network or hardware.
#include "coop_streams.hpp"
#include "coop_messages.hpp"
#include "arm_trace_session.hpp"
#include "voice_squad.hpp"
#include "voice_known.hpp"
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <vector>

namespace {
using namespace ac6;
using namespace ac6::streams;
using armtrace::Frame;
constexpr Id ids[]={101,202,303,404};
constexpr Id lobby=0x100000001ULL;
constexpr auto active=[]{return true;};
constexpr armtrace::Rigs rigs{{
    {1,{-1,-1,-1,0},{1,1,1,1},{}},{2,{-1,-1,-1,0},{1,1,1,1},{}}
}};
#define CHECK(expr) do{if(!(expr)){std::cerr<<"streams line "<<__LINE__<<" "<<#expr<<"\n";std::exit(1);}}while(0)

struct Deployment {
    CoopLobby host;
    std::vector<CoopGuest> guests;
    std::vector<CoopLobby::Member> members;
    Deployment(unsigned n,Id room,Id session):host(ids[0],room){
        members.push_back({ids[0],true,true});
        CHECK(host.sync(room,ids[0],ids[0],true,members));
        for(unsigned i=1;i<n;++i){
            CHECK(host.invited(ids[i],true,true));
            members.push_back({ids[i],true,true});
            guests.emplace_back(ids[i],room,ids[0]);
        }
        CHECK(host.sync(room,ids[0],ids[0],true,members));
        CHECK(!Sortie::from(host,ids[0]));
        CHECK(host.selectMission(8) && host.equipHost(101,2));
        for(unsigned i=1;i<n;++i)
            CHECK(host.equipGuest(ids[i],{room,ids[i],host.session().revision(),1},ids[i],2));
        auto plan=host.session().revision();
        for(unsigned i=1;i<n;++i)
            CHECK(coopwire::receiveReady(host,ids[i],coopwire::ready({room,ids[i],plan,1},true)));
        CHECK(host.launch(plan,session));
        auto start=coopwire::launch(host);
        CHECK(start && !Sortie::from(host,ids[1]));
        for(auto& g:guests){
            CHECK(g.sync(room,g.localUser(),ids[0],true,members));
            CHECK(coopwire::receiveLaunch(g,ids[0],session,plan,*start));
            CHECK(!Sortie::from(g,ids[0]));
        }
    }
    std::optional<Sortie> snapshot(unsigned i) const {
        return i?Sortie::from(guests[i-1],ids[i]):Sortie::from(host,ids[0]);
    }
};

float level(unsigned i){return float(1u<<i)/64.f;}
// What VOL at 1 and a speaker in the middle make of a voice.
const float ear=std::sqrt(.5f)*voiceloud::kCall;
// What is heard of the pilots in `who`, a bit each, all of them as loud as a call: every value of a block, one ear.
std::array<float,960> chorus(unsigned who){
    static const auto voices=[]{std::array<std::array<float,960>,KnownVoice::pilots> v;for(unsigned i=0;i<v.size();++i) v[i]=KnownVoice::heard(i);return v;}();
    std::array<float,960> out{};
    for(unsigned k=0;k<voices.size();++k) if(who>>k&1) for(size_t i=0;i<out.size();++i) out[i]+=voices[k][i]*ear;
    return out;
}
struct Audio {
    unsigned pilot{};
    VoiceLink::Stereo output{};
    bool opened{};
    unsigned opens{};
    bool open(){CHECK(!opened);++opens;return opened=true;}
    void close(){CHECK(opened);opened=false;}
    bool read(std::span<float> mono){KnownVoice::speak(pilot,mono);return opened;}
    bool write(std::span<const float> stereo){
        std::copy(stereo.begin(),stereo.end(),output.begin());
        return opened;
    }
    void expect(unsigned who,unsigned first=0) const {
        const auto target=chorus(who);
        for(unsigned i=first;i<output.size();++i)
            CHECK(std::abs(output[i]-target[i/2])<.00001f);
    }
    // From the least to the most of what is heard besides them, after the first quarter of the block.
    std::array<float,2> besides(unsigned who) const {
        const auto target=chorus(who);
        std::array<float,2> out{1,-1};
        for(unsigned i=480;i<output.size();++i){
            out[0]=std::min(out[0],output[i]-target[i/2]);
            out[1]=std::max(out[1],output[i]-target[i/2]);
        }
        return out;
    }
};

struct Message {
    Id from,to;
    std::vector<std::uint8_t> bytes;
};
struct Channel {
    Id local{};
    std::deque<Message> inbox,outbox;
    bool open(Id self,std::span<const Id> peers){local=self;return !peers.empty();}
    bool connected() const {return local!=0;}
    void close(){local=0;inbox.clear();}
    bool send(Id to,Input packet){
        outbox.push_back({local,to,{packet.begin(),packet.end()}});
        return true;
    }
    std::size_t receive(Id& from,std::span<std::uint8_t> dst){
        if(inbox.empty()) return 0;
        auto& m=inbox.front();
        auto n=m.bytes.size();
        from=m.from;
        if(n<=dst.size()) std::copy(m.bytes.begin(),m.bytes.end(),dst.begin());
        inbox.pop_front();
        return n;
    }
};
using Radio=Voice<Audio,Channel>;
static_assert(Arms::Packet{}.size()==96 && Radio::Packet{}.size()==712);

struct Node {
    Sortie sortie;
    Audio audio;
    Channel net;
    Arms arms;
    Radio vc;
    VoiceStatus state{0,1,true};
    Frame pose{};
    Node(const Sortie& s,unsigned index,std::uint32_t first=0)
        :sortie(s),arms(s),vc(s,first,audio,net){
        audio.pilot=index;
        pose.enabled=pose.driven=index%3+1;
        pose.arm[0][0]=level(index);
        pose.arm[1][0]=-level(index);
    }
    bool set(Kind k,Id peer,Id epoch,bool up){
        Connection c{sortie,k,peer,epoch};
        return k==Kind::Arms?arms.change(c,up):vc.change(c,up);
    }
    bool tick(){return vc.tick(state,active);}
    void start(){CHECK(vc.start(state,active));}
    Arms::Packet capture(Id to){
        std::optional<Arms::Packet> result;
        arms.publish(pose,[&](Id target,const auto& p){
            if(target==to) result=p;
            return true;
        });
        CHECK(result);
        return *result;
    }
};

struct Squad {
    unsigned count;
    Deployment deployed;
    std::array<std::unique_ptr<Node>,4> nodes;
    armtrace::Time now=1;
    Node& operator[](unsigned i){return *nodes[i];}
    Squad(unsigned n,Id room=lobby,Id session=42,std::uint32_t first=UINT32_MAX-2)
        :count(n),deployed(n,room,session){
        for(unsigned i=0;i<n;++i){
            auto s=deployed.snapshot(i);
            CHECK(s);
            nodes[i]=std::make_unique<Node>(*s,i,first);
            auto& a=*nodes[i];
            for(auto k:{Kind::Voice,Kind::Arms}){
                CHECK(!a.set(k,ids[i],1,true) && !a.set(k,999,1,true));
                for(unsigned j=0;j<n;++j) if(i!=j){
                    CHECK(!a.set(k,ids[j],0,true));
                    CHECK(a.set(k,ids[j],1,true));
                }
            }
            CHECK(!a.audio.opened && !a.tick());
            a.start();
        }
    }
    void pair(unsigned i,unsigned j,Kind k,Id epoch,bool up){
        CHECK(nodes[i]->set(k,ids[j],epoch,up));
        CHECK(nodes[j]->set(k,ids[i],epoch,up));
    }
    void step(){
        now+=20'000'000;
        for(unsigned i=0;i<count;++i){
            auto& a=*nodes[i];
            CHECK(a.arms.refresh(deployed.snapshot(i)) && a.vc.refresh(deployed.snapshot(i)));
            if(a.audio.opened) CHECK(a.tick());
            a.arms.publish(a.pose,[&](Id to,const auto& p){
                for(unsigned j=0;j<count;++j) if(ids[j]==to){
                    CHECK(i!=j && nodes[j]->arms.receive(ids[i],p,now));
                    return true;
                }
                return false;
            });
        }
        for(unsigned i=0;i<count;++i){
            auto& q=nodes[i]->net.outbox;
            for(const auto& m:q){
                CHECK(m.from==ids[i] && m.to!=m.from);
                for(unsigned j=0;j<count;++j)
                    if(ids[j]==m.to && nodes[j]->audio.opened) nodes[j]->net.inbox.push_back(m);
            }
            q.clear();
            for(unsigned j=0;j<count;++j) nodes[i]->arms.sample(ids[j],now,rigs);
        }
    }
    void check(unsigned silent=4,unsigned hidden=4){
        for(unsigned i=0;i<count;++i){
            unsigned speak=0;
            for(unsigned j=0;j<count;++j){
                if(i!=j && i!=silent && j!=silent) speak|=1u<<j;
                auto frame=nodes[i]->arms.sample(ids[j],now,rigs);
                if(i==j || i==hidden || j==hidden){CHECK(!frame.enabled && !frame.driven);continue;}
                auto expected=nodes[j]->pose;
                CHECK(frame.enabled==expected.enabled && frame.driven==expected.driven);
                for(unsigned side=0;side<2;++side) if(frame.driven&(1u<<side))
                    CHECK(std::abs(frame.arm[side][0]-expected.arm[side][0])<.0001f);
            }
            if(nodes[i]->audio.opened) nodes[i]->audio.expect(speak);
        }
    }
    void settle(){for(int i=0;i<6;++i) step();check();}
};

// Each pilot, including the host, loses just one medium to the whole squad.
// A separate jitter queue and arm target must remain intact for every survivor.
void rotate(unsigned n){
    Squad s(n);
    s.settle();
    Id epoch=1;
    for(unsigned round=0;round<2;++round) for(unsigned out=0;out<n;++out){
        const unsigned other=(out+1)%n;
        auto old=s[out].capture(ids[other]);
        Id previous=epoch;
        ++epoch;
        for(unsigned i=0;i<n;++i) if(i!=out){
            s.pair(out,i,Kind::Voice,epoch,false); // close overtook open
            CHECK(!s[out].set(Kind::Voice,ids[i],epoch,true));
        }
        s.step();s.check(out); // includes sample zero of the PCM block
        for(unsigned i=0;i<n;++i) if(i!=out){
            s.pair(out,i,Kind::Arms,epoch,false);
            CHECK(!s[i].arms.sample(ids[out],s.now,rigs).driven);
        }
        s.step();s.check(out,out);
        ++epoch;
        for(unsigned i=0;i<n;++i) if(i!=out){
            s.pair(out,i,Kind::Voice,epoch,true);
            CHECK(!s[i].set(Kind::Voice,ids[out],previous,false));
        }
        for(int t=0;t<4;++t) s.step();
        s.check(4,out);
        for(unsigned i=0;i<n;++i) if(i!=out){
            s.pair(out,i,Kind::Arms,epoch,true);
            CHECK(!s[i].set(Kind::Arms,ids[out],epoch,true));
            CHECK(!s[i].set(Kind::Arms,ids[out],previous,false));
        }
        CHECK(!s[other].arms.receive(ids[out],old,s.now));
        s.settle();
        for(unsigned i=0;i<n;++i) CHECK(s[i].audio.opens==1);
    }
    if(n<4){
        auto bad=s[0].sortie.roster();
        bad.members[n]=999;
        CHECK(!VoiceRoom::from(bad,ids[0]));
    }
    auto& d=s.deployed;
    d.members.pop_back();
    CHECK(d.host.sync(lobby,ids[0],ids[0],true,d.members));
    for(auto& g:d.guests) g.sync(lobby,g.localUser(),ids[0],true,d.members);
    for(unsigned i=0;i<n;++i){
        auto& a=s[i];
        auto current=d.snapshot(i);
        CHECK(!current && !a.arms.refresh(current) && !a.vc.refresh(current));
        CHECK(!a.audio.opened && !a.tick() && !a.vc.start(a.state,active));
        CHECK(!a.arms.refresh(a.sortie) && !a.vc.refresh(a.sortie));
        CHECK(!a.arms.publish(a.pose,[](Id,const auto&){return true;}));
        CHECK(!a.set(Kind::Voice,ids[(i+1)%n],epoch+1,true));
    }
}

void split(){
    Squad s(4);
    s.settle();
    s.pair(0,2,Kind::Voice,1,false);
    s.pair(1,2,Kind::Arms,1,false);
    // Silence one voice path, remove a different arm path. All other pairs
    // keep receiving the same pilot, even after the normal arm timeout.
    for(int t=0;t<16;++t){
        s.step();
        for(unsigned i=0;i<4;++i){
            unsigned speak=0;
            for(unsigned j=0;j<4;++j) if(i!=j){
                if(!((i==0 && j==2) || (i==2 && j==0))) speak|=1u<<j;
                auto arm=s[i].arms.sample(ids[j],s.now,rigs);
                bool missing=(i==1 && j==2) || (i==2 && j==1);
                CHECK(arm.driven==(missing?0:s[j].pose.driven));
            }
            s[i].audio.expect(speak);
        }
    }
    s.pair(0,2,Kind::Voice,2,true);
    s.pair(1,2,Kind::Arms,2,true);
    s.settle();
    auto both=s[2].pose;
    s[2].pose.driven=armtrace::right; // left tracking lost, not a new sortie
    s.step();s.check();
    s[2].pose={};
    s.step();s.check();
    s[2].pose=both;
    s.settle();
}

void boundaries(){
    Squad s(3,lobby,42,9000),foreign(3,lobby+1),other(3,lobby,43);
    auto& sender=s[1];
    auto& receiver=s[0];
    CHECK(foreign[0].sortie.roster()==receiver.sortie.roster());
    auto trace=[](const auto& pilot,Id id){
        return armtrace::Session::capture(pilot,id,1,8,true,rigs);
    };
    auto local=trace(s.deployed.host,ids[0]);
    CHECK(local.current(1) && local.matches(trace(s.deployed.host,ids[0])));
    CHECK(!local.matches(trace(foreign.deployed.host,ids[0])));
    CHECK(!trace(s.deployed.guests[0],ids[1]).matches(trace(foreign.deployed.guests[0],ids[1])));
    CHECK(foreign[0].sortie.voice()!=receiver.sortie.voice());
    auto p=sender.capture(ids[0]);
    for(auto* bad:{&foreign[0],&other[0],&s[2]}){
        CHECK(!bad->arms.receive(ids[1],p,1));
        CHECK(!bad->vc.change({receiver.sortie,Kind::Voice,ids[1],2},true));
        CHECK(!bad->arms.change({receiver.sortie,Kind::Arms,ids[1],2},true));
    }
    CHECK(!receiver.vc.change({receiver.sortie,Kind::Arms,ids[1],2},true));
    CHECK(!receiver.arms.change({receiver.sortie,Kind::Voice,ids[1],2},true));
    CHECK(!receiver.arms.receive(ids[2],p,1));
    CHECK(!receiver.arms.receive(ids[1],Input(p).subspan(40),1));
    CHECK(sender.tick());
    Message v=sender.net.outbox.front();
    CHECK(v.to==ids[0] && v.from==ids[1]);
    CHECK(!receiver.arms.receive(ids[1],v.bytes,1));
    for(auto* bad:{&foreign[0],&other[0],&s[2]}) bad->net.inbox.push_back(v);
    auto& q=receiver.net.inbox;
    q.push_back({ids[1],ids[0],{p.begin(),p.end()}});
    q.push_back(v);q.back().from=ids[2];
    q.push_back(v);q.back().bytes.pop_back();
    q.push_back(v);q.back().bytes.push_back(0);
    q.push_back(v);q.back().bytes.erase(q.back().bytes.begin(),q.back().bytes.begin()+40);
    for(unsigned i:{0u,4u,5u,6u,7u,8u,16u,24u,32u}){
        auto broken=p;
        broken[i]^=1;
        CHECK(!receiver.arms.receive(ids[1],broken,1));
        q.push_back(v);q.back().bytes[i]^=1;
    }
    CHECK(receiver.tick() && q.size()==2); // malformed frames also consume the poll budget
    for(auto* bad:{&receiver,&foreign[0],&other[0],&s[2]}){
        for(int t=0;t<3;++t){CHECK(bad->tick());bad->audio.expect(0);}
    }
    CHECK(receiver.arms.receive(ids[1],p,1) && !receiver.arms.receive(ids[1],p,1));
    CHECK(receiver.arms.sample(ids[1],1,rigs).driven);
    q.push_back(v);
    CHECK(receiver.tick() && receiver.tick());
    receiver.audio.expect(1u<<1,480);

    // New sender object starts both serial numbers over at zero. A previously
    // unseen packet from the same deployment must not seed either receiver.
    auto held=sender.capture(ids[0]);
    sender.net.outbox.clear();
    CHECK(sender.tick());
    auto stale=sender.net.outbox.front();
    for(auto k:{Kind::Voice,Kind::Arms}){
        s.pair(0,1,k,1,false);
        CHECK(!receiver.set(k,ids[1],1,true));
        CHECK(!receiver.set(k,ids[1],1,false));
        CHECK(receiver.set(k,ids[1],2,true));
    }
    CHECK(!receiver.arms.receive(ids[1],held,2));
    CHECK(!receiver.arms.sample(ids[1],2,rigs).enabled);
    q.push_back(stale);
    for(int t=0;t<3;++t){CHECK(receiver.tick());receiver.audio.expect(0);}
    Node fresh(sender.sortie,1);
    fresh.start();
    CHECK(fresh.set(Kind::Voice,ids[0],2,true) && fresh.set(Kind::Arms,ids[0],2,true));
    CHECK(receiver.arms.receive(ids[1],fresh.capture(ids[0]),3));
    CHECK(fresh.tick() && fresh.net.outbox.size()==1);
    q.push_back(fresh.net.outbox.front());
    CHECK(receiver.tick() && receiver.tick());
    receiver.audio.expect(1u<<1,480);
    CHECK(!receiver.vc.refresh(other[0].sortie) && !receiver.arms.refresh(other[0].sortie));
    CHECK(!receiver.audio.opened && !receiver.arms.sample(ids[1],4,rigs).driven);
    foreign.settle(); // foreign launch continues unaffected
}

void manual(){
    Squad s(4);
    s.settle();
    auto& a=s[2];
    a.vc.stop();
    for(unsigned i:{0u,1u,3u}) CHECK(s[i].set(Kind::Voice,ids[2],1,false));
    s.step();s.check(2);
    CHECK(!a.audio.opened && !a.tick());
    a.start();
    CHECK(a.tick() && a.net.outbox.empty()); // manual ON cannot reuse a revoked link
    a.audio.expect(0);
    for(unsigned i:{0u,1u,3u}) s.pair(2,i,Kind::Voice,2,true);
    s.settle();
    auto& d=s.deployed;
    auto status=[&](Id tick,CoopSession::Event event){
        auto r=d.host.roster();
        CHECK(r && d.host.resolve(r->sessionId,r->sortie,tick,{&event,1}).accepted);
        auto recovery=coopwire::recovery(d.host);
        CHECK(recovery);
        for(auto& g:d.guests) CHECK(coopwire::receiveRecovery(g,ids[0],*recovery));
        for(unsigned i=0;i<4;++i){
            auto v=i?VoiceSquad::from(d.guests[i-1],ids[i],s.now,s.now):
                     VoiceSquad::from(d.host,ids[i],s.now,s.now);
            CHECK(v && v->room==s[i].sortie.voice());
            CHECK(v->down==(i==2 && tick==1));
            s[i].state.down=v->down;
        }
    };
    status(1,{CoopSession::Action::Down,ids[2],0});
    auto previousPose=a.pose;
    a.pose={};
    unsigned noisy[4]{};
    constexpr unsigned tail=VoiceTx::cutoff/(VoiceTx::sampleRate/50),back=VoiceTx::returns/(VoiceTx::sampleRate/50);
    const unsigned opens=a.audio.opens;
    for(unsigned t=1;t<=tail;++t){
        s.step();
        CHECK(a.audio.opened);
        a.audio.expect(0b1011);
        for(unsigned i:{0u,1u,3u}){
            CHECK(s[i].net.inbox.size()==3 && s[i].audio.opened);
            const auto [lo,hi]=s[i].audio.besides(0b1111u&~(1u<<i));      // besides three whole voices
            if(hi-lo>.035f*ear) ++noisy[i];
            unsigned j=(i==0)?1:0;
            CHECK(s[i].arms.sample(ids[j],s.now,rigs).driven==s[j].pose.driven);
        }
    }
    for(unsigned i:{0u,1u,3u}) CHECK(noisy[i]>20);
    // The cut: nothing comes from that one, the others hear each other, and every line stays as it is.
    for(unsigned t=tail+1;t<=back;++t){
        s.step();
        CHECK(a.audio.opened);
        a.audio.expect(0b1011);
        for(unsigned i:{0u,1u,3u}){
            CHECK(s[i].net.inbox.size()==2);
            if(t<tail+20) continue;                 // the jitter buffer plays out
            s[i].audio.expect(0b1011u&~(1u<<i));
        }
    }
    CHECK(a.audio.opens==opens);
    // Still down, and back by itself: the faint downed radio (VoiceTx::sent), audible but well below the speech level.
    for(int t=0;t<6;++t) s.step();
    for(unsigned i:{0u,1u,3u}){
        const auto [lo,hi]=s[i].audio.besides(0b1111u&~(1u<<i));
        const float err=std::max(-lo,hi);
        CHECK(err>.0014f*ear && err<.14f*ear);
    }
    {
        auto r=d.host.roster();
        CHECK(r && d.host.standby(r->sessionId,r->sortie,ids[2],1,ids[0])); // REBOOT READY
    }
    status(2,{CoopSession::Action::RestartComplete,ids[2],1,1});
    a.pose=previousPose;
    s.settle();
    for(unsigned i:{0u,1u,3u}) CHECK(s[i].audio.opens==1);
    CHECK(a.audio.opens==opens);
}
} // namespace

int main(){
    for(unsigned n:{2u,3u,4u}) rotate(n);
    split();
    boundaries();
    manual();
    std::cout<<"PASS streams: 2/3/4 pilots, 18 disconnect cycles, crossed outages, wrap, old/foreign traffic, "
                "independent COM, a shutdown with its cut and its return, retirement\n";
}
