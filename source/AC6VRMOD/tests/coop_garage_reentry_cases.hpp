#pragma once
// Reuse the same SDK fixture without extending its existing launch case.
struct RepeatPilot : GaragePilot {
    using GaragePilot::GaragePilot;
    Garage::Combat loaded{};
    auto hud() const {return garage.hudKey(loaded);}
    auto ink() const {return garage.garageInk(frame,frame.xrTime,true,true);}
    void sampleInk(){
        frame.xrTime=10000+frame.frame;
        key(Key::Neutral);
    }
    void load(Id sortieSession,Id plan) {
        frame.row=Garage::Row::Native::Unknown;
        frame.verifiedRootPair=false;
        key(Key::Neutral);
        loaded={sortieSession,plan,frame.session,frame.frame,frame.frame*100};
    }
};
void repeatGarage(Id epoch){
    Client h(leader,epoch);
    h.host();
    std::array<std::unique_ptr<RepeatPilot>,3> p;
    for(unsigned i=0;i<3;++i) p[i]=std::make_unique<RepeatPilot>(h,i+1,epoch,4);
    h.api.size=4;
    for(auto& a:p){a->join();CHECK(h.bridge.ready(a->hr));}
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->session().size()==4);
    auto sync=[&]{
        CHECK(h.menu.update(CoopMenu::project(*lobby,leader,h.gate.memberCount(h.entry))));
        for(auto& a:p){
            CHECK(a->host.publish() && a->poll()==Event::View);
            CHECK(a->garage.step()==Garage::Step::Lobby && !a->hud());
        }
    };
    auto snapshot=[&](unsigned i){
        auto& g=p.at(i-1)->guest;
        return streams::Sortie::from(*g.gate.guest(g.entry),leader+i);
    };
    sync();
    CHECK(h.menu.open(A::Mission) && h.menu.selectMission(*lobby,21));
    CHECK(h.menu.open(A::Garage) && h.menu.equipHost(*lobby,88,3));
    sync();
    for(auto& a:p){
        auto req=a->choose();
        CHECK(a->process(a->outbound.pop())==Event::Equipment);
        a->confirm(req);
        sync();
    }
    for(auto& a:p){
        CHECK(!a->ink());
        a->sampleInk();
        CHECK(a->ink() && a->ink()->guest && a->ink()->enabled && !a->ink()->checked);
        auto saved=a->frame;
        CHECK(!a->garage.garageInk(saved,saved.xrTime,false,true));
        CHECK(!a->garage.garageInk(saved,saved.xrTime,true,false));
        CHECK(!a->garage.garageInk(saved,saved.xrTime+1,true,true));
        ++saved.frame;
        CHECK(!a->garage.garageInk(saved,saved.xrTime,true,true));
        auto vote=a->garage.ready(a->gear);
        CHECK(a->ink() && a->ink()->pending && !a->ink()->enabled && !a->ink()->checked);
        CHECK(vote && a->process(a->outbound.pop())==Event::Ready);
        a->confirm(*vote);
        CHECK(a->ink() && a->ink()->checked && !a->ink()->pending);
        sync();
    }
    CHECK(h.menu.enabled(A::Sortie) && h.menu.launch(*lobby,epoch));
    for(auto& a:p){
        CHECK(a->host.publish() && a->poll()==Event::Staged && !a->hud());
        CHECK(!a->ink());
        CHECK(a->poll()==Event::Launch && a->garage.step()==Garage::Step::Deployed);
    }
    // Return all four pilots to the SAME room. Keep the SDK, connection,
    // input adapter and UI alive, including the delay before the next View.
    std::array<Garage::HudKey,3> prior{};
    std::array<Bytes,3> oldGarage;
    using RouteKey=Garage::Row::Route;
    for(unsigned i=0;i<3;++i){
        auto& a=*p[i];
        CHECK(!a.hud());
        a.key(Key::Neutral);
        a.loaded={epoch,lobby->session().revision(),a.frame.session,a.frame.frame,a.frame.frame*100};
        CHECK(!a.hud()); // still a verified garage image
        a.load(epoch,lobby->session().revision());
        auto ticket=a.hud();
        CHECK(ticket && ticket->session==epoch && ticket->viewer==a.id);
        prior[i]=*ticket;
        a.key(Key::Accept);
        CHECK(!a.hud()); // cannot reuse a layer at a new input frame
        CHECK(a.host.garage());
        oldGarage[i]=a.inbound.packets.front();
    }
    CHECK(lobby->returnToGarage(epoch));
    for(unsigned i=0;i<3;++i){
        auto& a=*p[i];
        CHECK(a.poll()==Event::Garage && !a.hud());
        CHECK(!a.ink());
        a.frame.row=Garage::Row::Native::Operation;
        a.frame.verifiedRootPair=true;
        CHECK(a.garage.step()==Garage::Step::Returning);
        CHECK(a.prep.status()==CoopPrep::Status::Returning);
        CHECK(!a.prep.ui().checked() && a.prep.ui().page()==CoopMenu::Page::Returning);
        CHECK(!a.prep.ui().state().session && !a.prep.ui().state().deployed);
        CHECK(!a.prep.ui().state().mission && !a.prep.ui().state().loadout);
        CHECK(a.prep.ui().rows().empty() && !a.prep.waiting());
        CHECK(!a.garage.ready(a.gear) && !a.prep.show(a.gear));
        CHECK(a.key(Key::Accept).route==RouteKey::Consumed);
        CHECK(a.garage.receive(a.gr,oldGarage[i],a.lookup())==Event::Rejected);
        CHECK(a.session.refresh() && !snapshot(i+1));
    }
    sync();
    for(auto& a:p){
        CHECK(!a->hud() && a->prep.ui().page()==CoopMenu::Page::Lobby);
        CHECK(!a->prep.enabled(A::Ready) && !a->prep.ui().checked());
        CHECK(a->key(Key::Accept).route==RouteKey::Consumed);
        a->frame.foreground=false;
        CHECK(a->key(Key::Neutral).route==RouteKey::Consumed);
        CHECK(!a->ink());
        a->frame.foreground=true;
        CHECK(a->key(Key::Accept).route==RouteKey::Consumed);
        CHECK(a->key(Key::Neutral).route==RouteKey::CoopMenu);
        a->sampleInk();
        CHECK(a->ink() && !a->ink()->enabled && !a->ink()->checked && !a->ink()->pending);
    }
    CHECK(!h.menu.enabled(A::Sortie));
    CHECK(h.menu.open(A::Mission) && h.menu.selectMission(*lobby,22));
    CHECK(h.menu.open(A::Garage) && h.menu.equipHost(*lobby,89,3));
    sync();
    for(auto& a:p){
        auto req=a->choose();
        CHECK(a->process(a->outbound.pop())==Event::Equipment);
        a->confirm(req);
        sync();
    }
    for(unsigned i=0;i<3;++i){
        auto& a=*p[i];
        if(!i) a.frame.exclusive=false;
        if(i==1) a.frame.foreground=false;
        if(i==2) --a.frame.frame;
        CHECK(a.key(Key::Neutral).route==RouteKey::Consumed);
        CHECK(!a.ink());
        a.frame.foreground=a.frame.exclusive=true;
        CHECK(a.key(Key::Accept).route==RouteKey::Consumed && !a.garage.ready(a.gear));
        CHECK(a.outbound.packets.empty());
        CHECK(a.key(Key::Neutral).route==RouteKey::CoopMenu);
        auto request=a.garage.ready(a.gear);
        CHECK(request && a.process(a.outbound.pop())==Event::Ready);
        a.confirm(*request);
        sync();
    }
    CHECK(h.menu.enabled(A::Sortie) && h.menu.launch(*lobby,epoch+1));
    for(unsigned i=0;i<3;++i){
        auto& a=*p[i];
        CHECK(a.host.publish() && a.poll()==Event::Staged);
        CHECK(!a.hud() && !a.garage.ready(a.gear));
        CHECK(a.key(Key::Accept).route==RouteKey::Consumed && a.outbound.packets.empty());
        CHECK(a.poll()==Event::Launch && !a.hud());
        CHECK(a.key(Key::Neutral).route==RouteKey::CoopMenu);
        a.load(epoch,prior[i].plan);
        CHECK(!a.hud()); // old session with freshly updated timing
        a.load(epoch+1,lobby->session().revision());
        auto next=a.hud();
        CHECK(next && next->session==epoch+1 && next->plan>prior[i].plan && *next!=prior[i]);
        CHECK(a.garage.receive(a.gr,oldGarage[i],a.lookup())==Event::Rejected);
        CHECK(a.hud()==next && snapshot(i+1));
        CHECK(a.guest.api.joins==1);
    }
    for(auto& a:p){
        a->session.close();
        CHECK(!a->hud());
        CHECK(!a->guest.source.occupied() && !a->guest.gate.guest(a->guest.entry));
    }
    h.api.size=1;
    CHECK(h.gate.left(h.entry,pilot) && !lobby->roster());
}

// Use the same input owner for both sorties. Only local logical button
// samples carry a target. No SDK callback, View or HUD can assign one.
void garageExclusiveReturn(){
    using R=Garage::Row::Route;
    using Press=Garage::Press;
    Client h(leader,101);
    h.host();
    std::array<std::unique_ptr<RepeatPilot>,3> team;
    for(unsigned i=0;i<3;++i)
        team[i]=std::make_unique<RepeatPilot>(h,i+1,101,4,Garage::InputMode::Exclusive);
    h.api.size=4;
    for(auto& g:team){g->join();CHECK(h.bridge.ready(g->hr));}
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->session().size()==4);
    auto sync=[&]{
        for(auto& g:team) CHECK(g->host.publish() && g->poll()==Event::View);
    };
    auto button=[](RepeatPilot& p,Key k,A target){
        ++p.frame.frame;
        return p.session.input(p.frame,k,target);
    };
    std::array<std::optional<Press>,3> former{};
    sync();
    for(Id sortie=1;sortie<=2;++sortie){
        CHECK(lobby->selectMission(20+sortie) && lobby->equipHost(88,3));
        sync();
        for(auto& item:team){
            auto& p=*item;
            CHECK(!p.garage.ready(p.gear));
            p.sampleInk();
            CHECK(button(p,Key::Accept,A::Garage).route==R::CoopMenu);
            auto token=p.prep.show(p.gear);
            CHECK(token && !button(p,Key::Accept,A::Garage).press);
            p.sampleInk();
            p.prep.key(token,CoopPrep::Key::Released);
            auto edit=button(p,Key::Accept,A::Garage).press;
            CHECK(edit && p.prep.key(token,CoopPrep::Key::Accept));
            CHECK(!p.garage.equipment(token+1,p.gear,edit) && !p.garage.ready(p.gear,edit));
            auto req=p.garage.equipment(token,p.gear,edit);
            CHECK(req && p.process(p.outbound.pop())==Event::Equipment);
            p.confirm(*req);
            CHECK(!p.garage.ready(p.gear,edit) && !p.garage.ready(p.gear));
            CHECK(button(p,Key::Accept,A::Ready).route==R::Consumed);
            CHECK(p.outbound.packets.empty());
            sync();
        }
        std::array<std::optional<Press>,3> previousPlan{};
        for(unsigned i=0;i<3;++i){
            auto& p=*team[i];
            p.sampleInk();
            CHECK(p.key(Key::Accept).route==R::Consumed && !p.garage.ready(p.gear));
            p.sampleInk();
            CHECK(!button(p,Key::Back,A::Ready).press && !p.garage.ready(p.gear));
            p.sampleInk();
            p.frame.exclusive=false;
            CHECK(!button(p,Key::Accept,A::Ready).press);
            p.frame.exclusive=true;
            CHECK(!button(p,Key::Accept,A::Ready).press);
            p.sampleInk();
            auto lost=button(p,Key::Accept,A::Ready).press;
            CHECK(lost);
            p.sampleInk();
            CHECK(!p.garage.ready(p.gear,lost) && p.outbound.packets.empty());
            previousPlan[i]=button(p,Key::Accept,A::Ready).press;
            CHECK(previousPlan[i]);
        }
        // A newly received plan invalidates all three outstanding presses.
        CHECK(lobby->selectMission(30+sortie));
        sync();
        std::array<std::optional<Press>,3> pending{};
        for(unsigned i=0;i<3;++i){
            auto& p=*team[i];
            CHECK(!p.garage.ready(p.gear,previousPlan[i]));
            CHECK(!button(p,Key::Accept,A::Ready).press);
            p.sampleInk();
            pending[i]=button(p,Key::Accept,A::Ready).press;
            CHECK(pending[i]);
        }
        for(unsigned i=0;i<3;++i){
            auto& p=*team[i];
            CHECK(!p.garage.ready(p.gear,pending[(i+1)%3]));
            CHECK(!p.garage.ready(p.gear,former[i]));
            auto wrong=*pending[i];
            ++wrong.connection;
            CHECK(!p.garage.ready(p.gear,wrong));
            auto vote=p.garage.ready(p.gear,pending[i]);
            CHECK(vote && p.process(p.outbound.pop())==Event::Ready);
            if(i==1){
                p.sampleInk();
                CHECK(!button(p,Key::Accept,A::Ready).press);
            }
            p.confirm(*vote);
            CHECK(!p.garage.ready(p.gear,pending[i]) && !p.garage.ready(p.gear));
            CHECK(button(p,Key::Accept,A::Ready).route==R::Consumed);
            CHECK(!p.garage.ready(p.gear,pending[i]) && p.prep.confirmedReady());
            CHECK(p.outbound.packets.empty());
        }
        former=pending;
        CHECK(lobby->session().canLaunch());
        if(sortie==2){
            auto& p=*team[2];
            p.sampleInk();
            auto withdraw=button(p,Key::Accept,A::Ready).press;
            auto request=p.garage.ready(p.gear,withdraw);
            CHECK(request && p.process(p.outbound.pop())==Event::Ready);
            CHECK(!lobby->session().canLaunch() && p.prep.confirmedReady());
            p.confirm(*request);
            CHECK(!p.prep.confirmedReady() && !p.garage.ready(p.gear,withdraw));
            // A failed local selection must not become a deferred vote once
            // the missing item becomes available in the same frame.
            p.sampleInk();
            auto stale=button(p,Key::Accept,A::Ready).press;
            auto missing=p.gear;
            missing.rows.clear();
            CHECK(stale && !p.garage.ready(missing,stale));
            CHECK(!p.garage.ready(p.gear,stale) && p.outbound.packets.empty());
            p.sampleInk();
            auto retry=button(p,Key::Accept,A::Ready).press;
            auto again=p.garage.ready(p.gear,retry);
            CHECK(again && p.process(p.outbound.pop())==Event::Ready);
            p.confirm(*again);
            CHECK(p.prep.confirmedReady() && lobby->session().canLaunch());
        }
        CHECK(lobby->launch(lobby->session().revision(),sortie));
        for(auto& item:team){
            auto& p=*item;
            CHECK(p.host.publish() && p.poll()==Event::Staged && p.poll()==Event::Launch);
            CHECK(p.guest.api.joins==1 && !p.garage.ready(p.gear));
            p.load(sortie,lobby->session().revision());
            CHECK(p.hud());
        }
        if(sortie==2) break;
        for(auto& p:team) CHECK(p->host.garage());
        CHECK(lobby->returnToGarage(sortie));
        for(auto& item:team){
            auto& p=*item;
            CHECK(p.poll()==Event::Garage);
            p.frame.row=Garage::Row::Native::Operation;
            p.frame.verifiedRootPair=true;
            p.sampleInk();
            CHECK(!button(p,Key::Accept,A::Ready).press && !p.ink());
        }
        sync();
        for(auto& p:team) CHECK(button(*p,Key::Accept,A::Garage).route==R::Consumed);
    }
    std::puts("PASS exclusive guest buttons: four pilots, two sorties, release, retarget, delayed decision, foreign and duplicate presses, withdrawal, retry");
}
