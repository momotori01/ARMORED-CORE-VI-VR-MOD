#pragma once
// Uses the fake SDK in coop_steam_invitation.cpp. Each guest has its own
// membership, garage, control route and two byte queues. No remote menu calls.
namespace {
using Garage=CoopGarageInvite;
using Key=Garage::Row::Key;
using Bytes=std::vector<std::uint8_t>;
struct LinkQueue final : Transport {
    Route sender;
    bool full{};
    std::size_t limit=SIZE_MAX;
    std::deque<Bytes> packets;
    explicit LinkQueue(Route r):sender(r){}
    bool enqueue(Route r,Input p) override {
        CHECK(r==sender && p.size()<=128);
        if(full || packets.size()>=limit) return false;
        packets.emplace_back(p.begin(),p.end());
        return true;
    }
    Bytes pop(){
        CHECK(!packets.empty());
        auto b=std::move(packets.front());
        packets.pop_front();
        return b;
    }
};
struct GaragePilot {
    Id id;
    Client guest;
    CoopPrep prep;
    Garage garage;
    Route hr,gr;
    LinkQueue outbound,inbound;
    Host host;
    VoiceExchange otherPlayer;
    VoiceExchange& radio;
    SteamGarage<Bridge> session;
    Garage::Row::Sample frame{1,10,Garage::Row::Native::Operation,true,true,true,true,true};
    CoopPrep::Catalog gear;
    GaragePilot(Client& h,unsigned i,Id epoch,unsigned n,
                Garage::InputMode mode=Garage::InputMode::LocalCallbacks)
        :id(leader+i),guest(id,epoch*10+i),prep(id),garage(id,prep,guest.source,guest.gate,mode),
         hr{h.entry,leader,id,epoch*100+i},gr{guest.entry,id,leader,hr.connection},
         outbound(gr),inbound(hr),host(hr,inbound,h.gate),
         radio(i==1?voiceExchange():otherPlayer),session(garage,guest.bridge,radio),
         gear{id,1,A::Garage,{{id+60,"personal",2,true}}}{
        guest.api.size=n;
        CHECK(h.bridge.invite(h.entry,id,i)==Send::Recorded);
        key(Key::Neutral);
        key(Key::Up);
        key(Key::Neutral);
        key(Key::Accept);
        key(Key::Neutral);
        Id counter=0;
        Events events(guest.bridge,counter);
        mock::LobbyInvite_t invite;
        CHECK(Invites::fire(&invite));
        auto card=events.pending();
        CHECK(card && session.present(*card,guest.entry));
        CHECK(!session.present(*card,guest.entry));
        CHECK(!guest.source.occupied() && !guest.api.joins);
        CHECK(key(Key::Down).step==Garage::Step::Accept);
        CHECK(key(Key::Accept).step==Garage::Step::Accept); // no release
        key(Key::Neutral);
        CHECK(key(Key::Accept).step==Garage::Step::Entering);
        CHECK(key(Key::Accept).step==Garage::Step::Entering && guest.api.joins==1);
        key(Key::Neutral);
        CHECK(!session.connect(gr,outbound));
    }
    Garage::Display key(Key k){++frame.frame;return session.input(frame,k);}
    void join(){
        guest.api.unauthenticated=leader;
        guest.deliver();
        CHECK(session.refresh() && guest.bridge.phase()==Phase::Checking);
        CHECK(!session.connect(gr,outbound) && !guest.gate.guest(guest.entry));
        guest.api.unauthenticated=0;
        auto wrong=gr;
        ++wrong.entry.generation;
        CHECK(!session.connect(wrong,outbound));
        CHECK(session.connect(gr,outbound) && !session.connect(gr,outbound));
        CHECK(garage.step()==Garage::Step::WaitingView && guest.api.joins==1);
        CHECK(outbound.packets.empty() && !guest.bridge.accept({},guest.entry));
    }
    auto lookup() const {
        return [self=id](Id who,Id loadout)->std::optional<unsigned>{
            if(who==self && loadout==self+60) return 2;
            return {};
        };
    }
    Event poll(std::int64_t now=1){return session.receive(gr,inbound.pop(),lookup(),now);}
    Event process(const Bytes& b,bool allow=true){
        return host.receive(hr,b,[&](CoopLobby::Request req,Id loadout,unsigned kits){
            return allow && req.pilot==id && loadout==id+60 && kits==2;
        });
    }
    CoopLobby::Request choose(){
        auto token=prep.show(gear);
        CHECK(token);
        prep.key(token,CoopPrep::Key::Released);
        CHECK(prep.key(token,CoopPrep::Key::Accept));
        auto request=garage.equipment(token,gear);
        CHECK(request && prep.waiting() && !garage.ready(gear));
        return *request;
    }
    void confirm(CoopLobby::Request request){
        auto b=inbound.pop();
        CHECK(b.size()==128 && prep.waiting());
        CHECK(garage.receive(gr,b,lookup(),Garage::Receipt{request,true})==Event::Rejected);
        for(unsigned offset:{8u,16u,24u,32u,72u,116u,124u,126u,127u}){
            auto bad=b;
            bad[offset]^=1;
            CHECK(garage.receive(gr,bad,lookup())==Event::Rejected && prep.waiting());
        }
        CHECK(garage.receive(gr,b,lookup())==Event::View && !prep.waiting());
        CHECK(garage.receive(gr,b,lookup())==Event::Rejected);
    }
};

void garageCancellation(){
    for(unsigned fault=0;fault<3;++fault){
        Client h(leader,2);h.host();
        GaragePilot p(h,1,3,2);
        auto call=p.guest.api.lastCall;
        if(fault==0) p.key(Key::Back);
        if(fault==1){p.frame.foreground=false;p.key(Key::Neutral);}
        if(fault==2){p.guest.api.host=p.id;p.guest.deliver();}
        CHECK(!p.session.refresh() && p.garage.step()==Garage::Step::Browse);
        CHECK(!p.guest.source.occupied() && !p.guest.gate.guest(p.guest.entry));
        mock::LobbyEnter_t late;
        CHECK(!Callback::deliver(call,&late));
    }
}

#include "coop_garage_voice_cases.hpp"
void garageLaunch(Id epoch){
    Client h(leader,epoch);h.host();
    std::array<std::unique_ptr<GaragePilot>,3> p;
    for(unsigned i=0;i<3;++i) p[i]=std::make_unique<GaragePilot>(h,i+1,epoch,4);
    h.api.size=4;
    for(auto& a:p){
        a->join();
        CHECK(h.bridge.ready(a->hr));
    }
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->session().size()==4);
    auto sync=[&]{
        CHECK(h.menu.update(CoopMenu::project(*lobby,leader,h.gate.memberCount(h.entry))));
        for(auto& a:p){
            CHECK(a->host.publish() && a->poll()==Event::View);
            CHECK(a->garage.step()==Garage::Step::Lobby);
            CHECK(a->prep.ui().state().viewer==a->id);
        }
    };
    sync();
    CHECK(h.menu.open(A::Mission) && h.menu.selectMission(*lobby,21));
    CHECK(h.menu.open(A::Garage) && h.menu.equipHost(*lobby,88,3));
    sync();

    // Negative acknowledgement keeps the garage open. No fixture Receipt.
    auto& first=*p[0];
    auto refused=first.choose();
    CHECK(first.process(first.outbound.pop(),false)==Event::Declined);
    first.confirm(refused);
    CHECK(!first.prep.ui().state().loadout && !first.prep.enabled(A::Ready));
    // Two simultaneous edits on one plan. The late one sees the new plan
    // and can be resubmitted only after a fresh local choice.
    auto other=p[1]->choose();
    auto pending=p[1]->outbound.pop();
    for(unsigned i=0;i<3;++i){
        auto& a=*p[i];
        auto req=a.choose();
        auto b=a.outbound.pop();
        auto before=lobby->session().revision();
        a.inbound.full=true;
        CHECK(a.process(b)==Event::EditWait && lobby->session().revision()==before);
        CHECK(!lobby->session().pilot(a.id)->loadout && a.prep.waiting());
        a.inbound.full=false;
        CHECK(a.process(b)==Event::Equipment && a.process(b)==Event::Rejected);
        CHECK(lobby->session().revision()==before+1);
        a.confirm(req);
        CHECK(a.prep.ui().state().loadout==a.id+60);
        if(!i){
            CHECK(p[1]->process(pending)==Event::Declined);
            p[1]->confirm(other);
            CHECK(!p[1]->prep.ui().state().loadout);
        }
        sync();
    }
    for(auto& a:p){
        CHECK(!h.menu.enabled(A::Sortie));
        auto vote=a->garage.ready(a->gear);
        CHECK(vote && !a->garage.ready(a->gear));
        CHECK(a->host.publish() && a->poll()==Event::View && a->prep.waiting());
        auto b=a->outbound.pop();
        a->inbound.full=true;
        CHECK(a->process(b)==Event::EditWait && !lobby->session().pilot(a->id)->ready);
        a->inbound.full=false;
        CHECK(a->process(b)==Event::Ready);
        CHECK(!a->prep.ui().checked() && a->prep.waiting());
        a->confirm(*vote);
        CHECK(a->prep.ui().checked() && !a->prep.waiting());
        sync();
    }
    CHECK(h.menu.enabled(A::Sortie) && h.menu.launch(*lobby,epoch==2?1:epoch));
    for(auto& a:p){
        CHECK(a->host.publish() && a->poll()==Event::Staged);
        CHECK(a->garage.step()==Garage::Step::Lobby);
        CHECK(a->poll()==Event::Launch && a->garage.step()==Garage::Step::Deployed);
        CHECK(a->guest.gate.guest(a->guest.entry)->roster()==lobby->roster());
    }

    // Only the final independently received roster can create an arm route.
    // Verify both directions of every pair, including guest-to-guest.
    auto snapshot=[&](unsigned i){
        if(!i) return streams::Sortie::from(*lobby,leader);
        auto& g=p[i-1]->guest;
        return streams::Sortie::from(*g.gate.guest(g.entry),leader+i);
    };
    std::array<std::unique_ptr<streams::Arms>,4> arms;
    for(unsigned i=0;i<4;++i){
        auto s=snapshot(i);
        CHECK(s);
        arms[i]=std::make_unique<streams::Arms>(*s);
        for(unsigned j=0;j<4;++j) if(i!=j)
            CHECK(arms[i]->change({*s,streams::Kind::Arms,leader+j,epoch},true));
    }
    constexpr armtrace::Rigs rigs{{
        {1,{-1,-1,-1,0},{1,1,1,1},{}},{2,{-1,-1,-1,0},{1,1,1,1},{}}
    }};
    for(unsigned i=0;i<4;++i){
        auto mask=i%3+1;
        armtrace::Frame frame{mask,mask};
        frame.arm[0][0]=.01f*float(i+1);
        frame.arm[1][0]=-.01f*float(i+1);
        CHECK(arms[i]->publish(frame,[&](Id to,const auto& bytes){
            auto& rx=*arms.at(std::size_t(to-leader));
            CHECK(rx.receive(leader+i,bytes,1));
            CHECK(!rx.receive(leader+i,bytes,1));
            CHECK(rx.sample(leader+i,1,rigs).driven==mask);
            auto pose=rx.sample(leader+i,40'000'001,rigs);
            for(unsigned k=0;k<2;++k) if(mask&(1u<<k))
                CHECK(std::abs(pose.arm[k][0]-frame.arm[k][0])<.0001f);
            return true;
        })==3);
    }
    for(auto& a:p){
        if(a==p[0] && epoch<=2) garageVoice(h,*lobby,*a,epoch);
        a->session.close();
        CHECK(!a->guest.source.occupied() && !a->guest.gate.guest(a->guest.entry));
    }
    h.api.size=1;
    CHECK(h.gate.left(h.entry,pilot) && !lobby->roster() && !arms[0]->refresh(snapshot(0)));
}
void boundedDecision(){
    Client h(leader,9);h.host();
    Client g(pilot,10);
    CHECK(h.bridge.invite(h.entry,pilot,1)==Send::Recorded);
    h.api.size=2;
    g.accept();g.deliver();
    Route hr{h.entry,leader,pilot,77},gr{g.entry,pilot,leader,77};
    CHECK(h.bridge.ready(hr) && g.bridge.ready(gr));
    LocalPair pipe(hr,h.gate,gr,g.source,g.gate,g.menu);
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->selectMission(22) && lobby->equipHost(9,2));
    CHECK(pipe.host.publish() && pipe.pollGuest()==Event::View);
    CHECK(g.menu.open(A::Garage));
    auto edit=g.menu.equipGuest(41,2);
    CHECK(edit && pipe.guest.confirm(*edit) && !pipe.guest.confirm(*edit));
    auto plan=lobby->session().revision();
    for(unsigned i=0;i<LocalPair::capacity;++i) CHECK(pipe.host.publish());
    auto verify=[](CoopLobby::Request r,Id gear,unsigned count){
        return r.pilot==pilot && gear==41 && count==2;
    };
    CHECK(pipe.pollHost(verify)==Event::EditWait && pipe.pollHost(verify)==Event::EditWait);
    CHECK(lobby->session().revision()==plan && !lobby->session().pilot(pilot)->loadout);
    CHECK(pipe.pollGuest()==Event::View && !pipe.guest.takeReceipt());
    CHECK(pipe.pollHost(verify)==Event::Equipment && !pipe.pollHost(verify));
    CHECK(lobby->session().revision()==plan+1);
    for(unsigned i=1;i<LocalPair::capacity;++i)
        CHECK(pipe.pollGuest()==Event::View && !pipe.guest.takeReceipt());
    CHECK(pipe.pollGuest()==Event::View && g.menu.state().loadout==41);
    auto result=pipe.guest.takeReceipt();
    CHECK(result && result->accepted && result->request.sequence==edit->request.sequence &&
          result->request.plan==plan && !pipe.guest.takeReceipt() && !pipe.pollGuest());
}
#include "coop_garage_reentry_cases.hpp"
void garageInputSync(){
    using Row=Garage::Row;
    using N=Row::Native;
    using R=Row::Route;
    using P=Row::Paint;
    using Step=Garage::Step;
    // Remove a highlighted card between frames, with or without a refresh.
    // A different lobby may already have its own pending notification.
    for(N anchor:{N::Operation,N::Previous}) for(bool refresh:{false,true}){
        Client g(pilot,10);
        CoopPrep prep(pilot);
        Garage ui(pilot,prep,g.source,g.gate);
        VoiceExchange local;
        SteamGarage<Bridge> session(ui,g.bridge,local);
        Row::Sample f{1,10,anchor,true,true,true,true,true,100};
        auto key=[&](Key k){++f.frame;++f.xrTime;return session.input(f,k);};
        auto ink=[&](bool suppressed){return ui.garageInk(f,f.xrTime,suppressed,true);};
        auto old=g.bridge.offer(mock::LobbyInvite_t{},1);
        CHECK(old && prep.open(CoopPrep::Origin::Garage,true));
        CHECK(!session.present(*old,g.entry) && prep.backToOrigin());
        f.exclusive=false;
        CHECK(key(Key::Neutral).paint==P::Hidden && !ink(false));
        f.exclusive=true;
        CHECK(key(Key::Neutral).paint==P::Idle && ink(false));
        CHECK(key(anchor==N::Operation?Key::Up:Key::Down).paint==P::Selected);
        CHECK(!ink(false) && ink(true) && ink(true)->selected);
        key(Key::Neutral);
        CHECK(key(Key::Accept).paint==P::Entry && !ink(true));
        key(Key::Neutral);
        CHECK(session.present(*old,g.entry) && key(Key::Down).step==Step::Accept);
        key(Key::Neutral);
        CHECK(g.bridge.cancel(*old));
        mock::LobbyInvite_t next{leader+2,testLobbyId+7,game};
        auto replacement=g.bridge.offer(next,2);
        Entry other{next.m_ulSteamIDLobby,11};
        CHECK(replacement && (!refresh || !session.refresh()));
        auto cancelled=key(refresh?Key::Accept:Key::Neutral);
        CHECK(cancelled.step==Step::Browse && !cancelled.canAccept && cancelled.route==R::Consumed);
        CHECK(g.bridge.displaying(*replacement) && !g.api.joins && !ui.intent());
        if(refresh){
            CHECK(!session.present(*replacement,other));
            CHECK(key(Key::Accept).route==R::Consumed);
            key(Key::Neutral);
        }
        CHECK(session.present(*replacement,other));
        CHECK(key(Key::Down).step==Step::Accept);
        key(Key::Neutral);
        auto back=key(Key::Back);
        CHECK(back.route==R::Consumed && back.paint==P::Selected && back.step==Step::Browse);
        CHECK(ink(true) && ink(true)->selected && !back.canAccept && !ui.intent());
        CHECK(key(Key::Back).paint==P::Selected && !g.api.joins && !g.api.sends);
        key(Key::Neutral);
        CHECK(key(Key::Accept).paint==P::Entry);
        key(Key::Neutral);
        CHECK(key(Key::Accept).route==R::CoopMenu && !g.api.joins); // explicit Create
    }
    for(bool attached:{false,true}){
        Client h(leader,2);h.host();
        GaragePilot p(h,1,3,2);
        if(attached) p.join();
        if(attached) p.session.close();
        else CHECK(p.guest.bridge.cancel({1,testLobbyId,leader,p.id}));
        CHECK(p.key(Key::Accept).route==R::Consumed && !p.garage.intent());
        p.key(Key::Neutral);
        CHECK(p.key(Key::Back).paint==P::Selected && p.guest.api.joins==1);
    }
    {
        Client host(leader,2);host.host();
        GaragePilot g(host,1,3,2);
        g.frame.verifiedRootPair=false;
        g.frame.row=N::Unknown;
        CHECK(g.key(Key::Accept).route==R::Consumed);
        CHECK(g.key(Key::Accept).route==R::Consumed);
        CHECK(g.key(Key::Neutral).route==R::NativeMenu);
        CHECK(g.key(Key::Accept).route==R::NativeMenu && !g.garage.intent());
    }
    // Exercise actual Ready delivery and picker revocation after admission.
    Client h(leader,2);h.host();
    RepeatPilot p(h,1,3,2);
    h.api.size=2;
    p.join();
    CHECK(h.bridge.ready(p.hr));
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->selectMission(21) && lobby->equipHost(88,3));
    CHECK(p.host.publish() && p.poll()==Event::View);
    p.sampleInk();
    auto stale=p.prep.show(p.gear);
    CHECK(stale);
    p.prep.key(stale,CoopPrep::Key::Released);
    CHECK(p.prep.key(stale,CoopPrep::Key::Accept));
    ++p.frame.session;
    p.sampleInk();
    CHECK(!p.garage.equipment(stale,p.gear) && p.outbound.packets.empty());
    auto edit=p.choose();
    CHECK(p.process(p.outbound.pop())==Event::Equipment);
    p.confirm(edit);
    for(unsigned fault=0;fault<6;++fault){
        p.sampleInk();
        CHECK(p.ink() && p.ink()->enabled);
        switch(fault){
            case 0:p.frame.verifiedRootPair=false;break;
            case 1:p.frame.slotClear=false;break;
            case 2:p.frame.row=N::Unknown;break;
            case 3:p.frame.row=static_cast<N>(700);break;
            case 4:p.frame.row=N::Design;break;
            case 5:p.frame.exclusive=false;break;
        }
        CHECK(p.key(Key::Accept).route==R::Consumed && !p.ink() && !p.garage.ready(p.gear));
        p.frame.verifiedRootPair=p.frame.slotClear=p.frame.exclusive=true;
        p.frame.row=N::Operation;
        CHECK(p.key(Key::Accept).route==R::Consumed && !p.ink() && !p.garage.ready(p.gear));
        CHECK(p.outbound.packets.empty() && !p.prep.waiting());
    }
    p.sampleInk();
    auto vote=p.garage.ready(p.gear);
    CHECK(vote && p.process(p.outbound.pop())==Event::Ready);
    p.confirm(*vote);
    CHECK(p.ink() && p.ink()->checked && p.outbound.packets.empty());
    std::puts("PASS input sync: two anchors, card replacement, Back, expiry, picker loss, six blocked targets and one acknowledged Ready");
}
void garageCases(){
    garageInputSync();
    garageExclusiveReturn();
    for(Id epoch=1;epoch<=32;++epoch) repeatGarage(epoch);
    std::puts("PASS return: 32 four-pilot round trips, 64 launches, delayed View, focus and HUD expiry");
    boundedDecision();
    garageCancellation();
    for(Id epoch=1;epoch<=32;++epoch) garageLaunch(epoch);
    std::puts("PASS SDK + garage: 32 four-pilot launches, wire decisions, refusal, retry, cancel, 384 arm deliveries");
}
} // namespace
