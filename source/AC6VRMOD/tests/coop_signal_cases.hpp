// Included by coop_control.cpp, using its in-process admission and load fixture.
void signalRun(unsigned n,Access mode){
    namespace at=ac6::armtrace;
    namespace ai=ac6::actor_identity;
    namespace eq=ac6::equipment;
    using S=at::Signals;
    using Weapon=at::WeaponRoute;
    using Key=Weapon::Key;
    constexpr at::Time ms=1'000'000;
    constexpr S::Run run{7,13};
    constexpr Id session=71;
    constexpr at::Rigs rigs{{
        {27,{-1,-1,-1,0},{1,1,1,1},{}},{28,{-1,-1,-1,0},{1,1,1,1},{}}
    }};
    Squad s(n,mode,107);
    s.admit();s.equip();s.ready();
    auto& h=s.lobby();
    CHECK(s.local.menu.launch(h,session));
    for(unsigned i=1;i<n;++i){
        auto& link=s.peer(i);
        CHECK(link.host.publish());
        link.expectGuest(Event::Staged);
        link.expectGuest(Event::Launch);
    }
    const Id plan=h.session().revision();
    auto& p=s.peer(n-1);
    auto& g=*p.remote.gate.guest(p.remote.entry);
    auto remote=p.guestRoute;
    auto hf=*streams::Sortie::from(h,owner);
    auto gf=*streams::Sortie::from(g,remote.local);
    eq::Assembly a{s.local.entry,owner,gear(owner),2,15,{51,52,53,54}};
    eq::Assembly b{p.remote.entry,remote.local,gear(remote.local),2,15,{51,52,53,54}};
    const Id mine=500+n-1;
    eq::Station tx(hf,s.local.menu,a,a,500),rx(gf,p.remote.menu,b,b,mine);
    at::Exchange x,y;
    S send(hf,a.entry,x,tx,500,run),view(gf,b.entry,y,rx,mine,run);
    CHECK(send.change(p.hostRoute,true) && view.change(remote,true));
    CHECK(tx.change({hf,streams::Kind::Equipment,remote.local,51},true));
    CHECK(rx.change({gf,streams::Kind::Equipment,owner,51},true));
    ai::Revision rev{8,1,1000*ms};
    std::array<S::Seat,4> seats{};
    std::array<ai::Actor,4> agents{};
    S::Scene scene{b.entry,session,plan,0,run,{},std::span(seats).first(n)};
    S::Skeleton model{rev,500,805,{1,2,3,4},rigs};
    model.rigs[0].high[0]=.045f;
    auto advance=[&](int dt){
        rev.ticket+=dt*ms;
        ++rev.update;
        for(unsigned i=0;i<n;++i){
            seats[i]={rev,owner+i,100+i,500+i};
            agents[i]={rev,500+i,100+i,777,mine,ai::Relation::friendly};
        }
        scene.actors={{rev,100+n-1,mine},std::span(agents).first(n),{}};
        model.revision=rev;
    };
    advance(0);
    eq::Observation installed{a.entry,owner,500,session,plan,a.revision,0,0,15,a.parts};
    auto update=[&]{
        CHECK(h.resolve(session,plan,++scene.tick,{}).accepted);
        for(unsigned i=1;i<n;++i){s.peer(i).host.recovery();s.peer(i).expectGuest(Event::Recovery);}
        CHECK(send.observe(a.entry,h,run,rev.ticket) && view.observe(b.entry,g,run,rev.ticket));
        installed.tick=scene.tick;
    };
    auto equipment=[&](bool confirmed=true){
        if(confirmed){++installed.serial;CHECK(tx.observe(installed));}
        CHECK(tx.publish(remote.local,[&](Id who,const auto& packet){
            return who==remote.local && rx.receive(owner,packet);
        }));
    };
    update();equipment();
    struct Screen {
        at::Frame pose{};
        at::Session session{};
        void updateArmTrace(const at::Session& next){session=next;}
        unsigned traceMask() const {return pose.enabled;}
        std::optional<at::Frame> traceOutput(at::Time now) const {
            return session.current(now)?std::optional(pose):std::nullopt;
        }
    } display;
    auto stage=[&](unsigned on,unsigned moving,bool ok=true){
        ai::Snapshot here{{rev,100,500},std::span(agents).first(n),{}};
        Weapon::Mapping map{rev,owner,100,500,session,plan,0,Key::LT,Key::RT,Key::LB,Key::RB,true,true};
        at::LocalControl state{owner,500,rev.ticket,at::LocalControl::Path::XInputTypeAExclusive,
                               true,rigs,Weapon::confirm(rev,here,map)};
        x.request(rev.ticket);
        CHECK(send.requested()==rev.ticket && send.stage(h,state));
        auto ticket=x.begin(display,rev.ticket,[]{return true;});
        CHECK(ticket.owner);
        display.pose={on,moving,{{{.7f,0,0,0},{-.8f,0,0,0}}}};
        x.finish(display,ticket,ok);
    };
    S::Packet wire{};
    auto publish=[&]{
        return send.publish(h,rev.ticket,[&](Id to,const S::Packet& data){
            CHECK(to==remote.local);wire=data;return true;
        });
    };
    auto packet=[&](unsigned on,unsigned moving){
        advance(1);
        stage(on,moving);
        CHECK(publish()==1 && publish()==0);
        return wire;
    };
    auto accept=[&](const S::Packet& bytes){
        return view.receive(remote,bytes,rev,scene,model);
    };
    S::Layer layer;
    auto draw=[&](unsigned moving,int selection){
        view.project(owner,rev,scene,model,layer);
        unsigned actual=unsigned(bool(layer.joints[0]))+2u*unsigned(bool(layer.joints[1]));
        if(actual!=moving) std::fprintf(stderr,"signal t=%lld expected=%u got=%u\n",rev.ticket/ms,moving,actual);
        CHECK(actual==moving);
        CHECK(layer.confirmedOff()==(selection==0));
        if(selection<0) CHECK(!layer.machine && !layer.skeleton && !layer.switches);
        else CHECK(layer.switches==unsigned(selection) && layer.machine==500 &&
                   layer.skeleton==model.instance && layer.revision==rev);
    };
    // Real WeaponGate belongs exclusively to the local viewer. A peer OFF
    // or no peer layer must never change its noncombat selection.
    at::WeaponGate localGate;
    Screen viewer;
    CHECK(rx.observe({b.entry,b.pilot,mine,session,plan,b.revision,scene.tick,1,15,b.parts}));
    Weapon::Mapping own{rev,b.pilot,100+n-1,mine,session,plan,0,
                        Key::LT,Key::RT,Key::LB,Key::RB,true,true};
    y.request(rev.ticket);
    CHECK(view.stage(g,{b.pilot,mine,rev.ticket,at::LocalControl::Path::XInputTypeAExclusive,
                        true,rigs,Weapon::confirm(rev,scene.actors,own)}));
    auto ticket=y.begin(viewer,rev.ticket,[]{return true;});
    CHECK(ticket.owner);
    viewer.pose={at::left,0};
    y.finish(viewer,ticket,true);
    auto guarded=[&]{
        XINPUT_GAMEPAD pad{};
        pad.bLeftTrigger=pad.bRightTrigger=255;
        pad.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_A;
        CHECK(viewer.traceMask()==at::left && localGate.filter(viewer.traceMask(),pad));
        CHECK(!pad.bLeftTrigger && !pad.bRightTrigger && pad.wButtons==XINPUT_GAMEPAD_A);
    };
    draw(0,-1);
    auto first=packet(3,3);
    for(unsigned pos:{0u,4u,7u,8u,16u,24u,32u,40u,48u,56u,64u,72u}){
        auto fault=first;fault[pos]^=1;
        CHECK(!accept(fault));
    }
    CHECK(!view.receive(remote,streams::Input(first).first(first.size()-1),rev,scene,model));
    CHECK(accept(first) && !accept(first));
    draw(3,3);
    advance(35);draw(3,3);
    CHECK((*layer.joints[0])[0]==.045f && (*layer.joints[1])[0]<-.06f);
    using Motion=at::SignalMotion;
    const Motion::Animation base{{{.1f,.2f,.3f,.4f},{.5f,.6f,.7f,.8f}}};
    auto compose=[&](int fault=0){
        std::array<Motion::Calibration,2> axes{{
            {rev,500,805,27,0,{2,0,1,3},{-1,1,1,1},{.3f,.1f,.2f,.4f}},
            {rev,500,805,28,1,{1,0,2,3},{1,1,1,1},{.6f,.5f,.7f,.8f}}
        }};
        switch(fault){
            case 1: ++axes[0].skeleton;break;
            case 2: axes[0].side=1;break;
            case 3: axes[0].channel[1]=2;break;
            case 4: axes[0].channel[0]=400;break;
            case 5: ++axes[0].revision.update;break;
            case 6: axes[0].sign[1]=0;break;
            case 7: axes[0].zero[2]=.1f;break;
            case 8: axes[0].machine=mine;break;
        }
        return Motion::compose(view,owner,rev,scene,model,axes,base);
    };
    auto both=compose();
    CHECK(both.applied==3 && both.pose[0][2]==.3f-.045f && both.pose[1][1]<.54f);
    CHECK(both.pose[0][0]==base[0][0] && both.pose[1][3]==base[1][3]);
    for(int fault=1;fault<=8;++fault){
        CHECK(accept(packet(3,3)));
        auto result=compose(fault);
        CHECK(result.applied==2 && result.pose[0]==base[0] && compose().applied==2);
    }
    CHECK(accept(packet(2,2)));draw(2,2);guarded();
    CHECK(compose().applied==2 && compose().pose[0]==base[0]);
    CHECK(accept(packet(2,0)));draw(0,2);guarded();
    CHECK(accept(packet(1,1)));draw(1,1);
    CHECK(accept(packet(0,0)));draw(0,0);guarded();
    CHECK(view.publish(g,rev.ticket,[&](Id to,const S::Packet& back){
        // Outer signal header, AC6M header, then AC6T enabled/driven.
        return to==owner && back[40+40+5]==at::left && !back[40+40+6];
    })==1);
    CHECK(accept(packet(3,3)));draw(3,3);
    advance(1);stage(0,0,false);CHECK(!publish());draw(3,3);
    advance(1);stage(0,0);advance(100);CHECK(!publish());draw(3,3);
    advance(108);draw(0,-1);guarded();
    CHECK(!compose().applied && compose().pose==base);
    advance(10);update();equipment();draw(0,-1);
    CHECK(!accept(first));
    CHECK(accept(packet(3,3)));draw(3,3);
    // A release sent before a shoulder swap cannot release either side
    // after the swap. Also refuse to publish a pre-swap XR pair after it.
    auto oldOff=packet(0,0);
    advance(1);stage(3,3);
    auto swap=tx.intent(eq::Slot::LeftShoulder,eq::Action::Swap);
    CHECK(swap && tx.started(*swap));
    equipment(false);
    CHECK(!publish() && !accept(oldOff));
    draw(0,-1);
    // The equipment wait only affects transmission. The same valid local
    // noncombat session stays staged and the physical guard remains live.
    auto prior=display.session;
    advance(1);stage(3,3);
    CHECK(prior.matches(display.session) && !publish());
    guarded();
    std::swap(installed.installed[0],installed.installed[2]);
    equipment();CHECK(!publish() && !accept(oldOff));
    auto exchanged=packet(3,3);
    CHECK(!accept(exchanged));
    std::swap(model.layout[0],model.layout[2]);
    CHECK(accept(exchanged));draw(3,3);
    model.rigs[0].binding+=10;draw(2,3);
    model.rigs[0].binding-=10;draw(2,3);
    CHECK(accept(packet(3,3)));draw(3,3);
    ++model.rigs[0].binding;draw(0,3);
    --model.rigs[0].binding;draw(0,3);
    CHECK(accept(packet(3,3)));draw(3,3);
    auto stale=packet(3,3);
    auto release=tx.intent(eq::Slot::RightArm,eq::Action::Purge);
    CHECK(release && tx.started(*release));
    installed.installed[1]=0;
    equipment();model.layout[1]=0;
    CHECK(!accept(stale));draw(0,-1);
    CHECK(accept(packet(3,3)));draw(3,3);
    // No nudging a matching model, the local AC, AI or a retired armature.
    for(int fault=0;fault<15;++fault){
        auto data=packet(1,1);
        auto original=model;
        auto before=scene;
        switch(fault){
            case 0: seats[0].machine=mine;break;
            case 1: agents[0].controller=0;break;
            case 2: agents[1].controller=100;break;
            case 3: agents[1].instance=500;break;
            case 4: agents[0].relation=ai::Relation::hostile;break;
            case 5: agents[0].relativeTo=500;break;
            case 6: ++seats[0].revision.update;break;
            case 7: scene.seats=scene.seats.first(n-1);break;
            case 8: ++scene.entry.generation;break;
            case 9: ++scene.loaded.attempt;break;
            case 10: ++scene.session;break;
            case 11: ++scene.tick;break;
            case 12: ++model.revision.ticket;break;
            case 13: model.machine=mine;break;
            case 14: model.instance=0;break;
        }
        CHECK(!accept(data));draw(0,-1);
        scene=before;model=original;advance(1);
        draw(0,-1);
        CHECK(accept(packet(3,3)));draw(3,3);
    }
    ++model.instance;draw(0,-1);
    --model.instance;draw(0,-1);
    CHECK(accept(packet(3,3)));draw(3,3);
    auto delayed=packet(0,0);
    advance(1);stage(3,3);
    CHECK(view.change(remote,false));draw(0,-1);
    ++remote.connection;
    CHECK(view.change(remote,true) && !accept(delayed));
    auto route=p.hostRoute;
    ++route.connection;CHECK(send.change(route,true));
    CHECK(!publish());
    CHECK(accept(packet(1,1)));draw(1,1);
    auto old=packet(0,0);
    advance(1);update();equipment();draw(0,-1);
    CHECK(!accept(old));
    CHECK(accept(packet(2,2)));draw(2,2);
    CHECK(!view.observe(b.entry,g,{7,14},rev.ticket));
    draw(0,-1);guarded();
    CHECK(!view.observe(b.entry,g,run,rev.ticket) && !accept(packet(3,3)));
}
void signalCases(){
    for(auto mode:{Access::Friends,Access::Invited}) for(unsigned n:{2u,3u,4u}) signalRun(n,mode);
    std::puts("PASS signals: 6 sorties, independent sides, expired and rejected pairs, swap, purge, "
              "90 owner/scene and 48 calibration faults, mirrored axes, reconnect and retry");
}
