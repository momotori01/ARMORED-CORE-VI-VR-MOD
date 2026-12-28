#pragma once
// Included by coop_control.cpp. All storage, input, assembly and transport
// observations below are independent in-memory fixtures.
void equipmentRun(unsigned n,Access access,Id cycle){
    namespace eq=ac6::equipment;
    using Station=eq::Station;
    using Slot=eq::Slot;
    using Change=eq::Action;
    using Flight=streams::Sortie;
    constexpr Id session=72;
    Squad s(n,access,cycle);
    s.admit();
    auto local=[&](unsigned i)->Endpoint&{return i?s.peer(i).remote:s.local;};
    auto& h=s.lobby();
    auto& menu=s.local.menu;
    std::array<std::optional<eq::Locker>,4> lockers;
    std::array<eq::Assembly,4> privateGear{};
    for(unsigned i=0;i<n;++i){
        auto& a=privateGear[i];
        // Same preset id for every pilot, unrelated private instances.
        a={local(i).entry,owner+i,42,2,15,{}};
        for(unsigned k=0;k<4;++k) a.parts[k]=0xbbcc00000000abcdULL+4*i+k;
        auto& box=lockers[i].emplace(a.entry,a.pilot);
        auto fake=a;
        fake.parts[3]=fake.parts[0];
        CHECK(!box.select(fake));
        fake=a;fake.known=7;
        CHECK(!box.select(fake));
        CHECK(box.select(a) && !box.select(a));
    }
    auto read=[&](Id who){
        CHECK(who>=owner && who-owner<n);
        unsigned i=unsigned(who-owner);
        return lockers[i]->verify(privateGear[i],h.session().revision());
    };
    auto equip=[&](unsigned i){
        auto& p=s.peer(i);
        auto& own=p.remote.menu;
        auto& a=privateGear[i];
        CHECK(own.open(A::Garage));
        auto edit=own.equipGuest(a.revision,a.kits);
        CHECK(edit && p.guest.equipment(*edit));
        auto t=p.toHost.take();
        auto verify=[&](CoopLobby::Request r,Id id,unsigned kits){
            auto proof=read(r.pilot);
            return proof && proof->pilot==r.pilot && proof->room==r.lobby && proof->plan==r.plan &&
                   proof->revision==id && proof->kits==kits;
        };
        CHECK(p.host.receive(Pair::observed(t,p.hostRoute),t.bytes,verify)==Event::Equipment);
        s.views();
    };
    CHECK(menu.open(A::Mission) && menu.selectMission(h,91));
    CHECK(menu.open(A::Garage) && menu.equipHost(h,42,2));
    s.views();
    for(unsigned i=1;i<n;++i) equip(i);
    s.ready();
    CHECK(eq::confirmed(h,read));
    auto other=[&](Id who){return read(who==owner?owner+1:who);};
    CHECK(!eq::launch(menu,h,session,other) && !h.roster());
    auto stale=read(owner+1);
    auto& edited=privateGear[1];
    auto prior=edited;
    std::swap(edited.parts[0],edited.parts[2]);
    CHECK(!eq::launch(menu,h,session,read) && !h.roster());
    CHECK(!lockers[1]->verify(prior,h.session().revision()) && !lockers[1]->select(edited));
    ++edited.revision;
    CHECK(lockers[1]->select(edited) && !eq::launch(menu,h,session,read));
    auto cancel=s.vote(1);
    CHECK(s.peer(1).atHost(cancel)==Event::Ready);
    s.views();
    auto oldVote=s.vote(1);
    auto plan=h.session().revision();
    equip(1);
    CHECK(h.session().revision()>plan && !h.session().canLaunch());
    CHECK(s.peer(1).atHost(oldVote)==Event::Rejected);
    for(unsigned i=1;i<n;++i) CHECK(!local(i).menu.checked());
    s.ready();
    CHECK(!eq::launch(menu,h,session,[&](Id who){return who==owner+1?stale:read(who);}));
    CHECK(eq::launch(menu,h,session,read) && eq::confirmed(h,read));
    plan=h.session().revision();
    for(unsigned i=1;i<n;++i){
        auto& p=s.peer(i);
        CHECK(p.host.publish());
        p.expectGuest(Event::Staged);
        p.expectGuest(Event::Launch);
    }
    std::array<std::optional<Flight>,4> flights;
    std::array<std::unique_ptr<Station>,4> stations;
    std::array<eq::Observation,4> sample{};
    using Packet=Station::Packet;
    auto refresh=[&](unsigned i){
        auto& p=local(i);
        return i?stations[i]->refresh(p.entry,*p.gate.guest(p.entry)):
                 stations[i]->refresh(p.entry,h);
    };
    for(unsigned i=0;i<n;++i){
        auto& p=local(i);
        auto& a=privateGear[i];
        flights[i]=i?Flight::from(*p.gate.guest(p.entry),owner+i):Flight::from(h,owner);
        CHECK(flights[i]);
        sample[i]={a.entry,a.pilot,500+i,session,plan,a.revision,1,1,15,a.parts};
        stations[i]=std::make_unique<Station>(*flights[i],p.menu,a,a,500+i);
        CHECK(!refresh(i) && !stations[i]->observe(sample[i]));
    }
    auto status=[&](Id tick,std::initializer_list<CoopSession::Event> events={}){
        CHECK(h.resolve(session,plan,tick,events).accepted);
        for(unsigned i=1;i<n;++i){CHECK(s.peer(i).host.recovery());s.peer(i).expectGuest(Event::Recovery);}
        for(unsigned i=0;i<n;++i) CHECK(refresh(i));
    };
    status(1);
    auto channel=[&](unsigned i,unsigned j,Id generation){
        return streams::Connection{*flights[i],streams::Kind::Equipment,owner+j,generation};
    };
    auto packet=[&](unsigned i,unsigned j){
        Packet result{};
        CHECK(stations[i]->publish(owner+j,[&](Id to,const auto& b){
            CHECK(to==owner+j);
            result=b;
            return true;
        }));
        for(Id instance:privateGear[i].parts){
            std::array<std::uint8_t,8> bytes{};
            control::detail::put(bytes,0,instance);
            CHECK(std::search(result.begin(),result.end(),bytes.begin(),bytes.end())==result.end());
        }
        return result;
    };
    for(unsigned i=0;i<n;++i){
        auto& station=*stations[i];
        const auto& a=privateGear[i];
        auto wrong=a;
        std::swap(wrong.parts[0],wrong.parts[1]);
        Station mixed(*flights[i],local(i).menu,a,wrong,500+i);
        CHECK(!(i?mixed.refresh(a.entry,*local(i).gate.guest(a.entry)):mixed.refresh(a.entry,h)));
        CHECK(!mixed.observe(sample[i]) && !station.observe(sample[(i+1)%n]));
        CHECK(station.observe(sample[i]));
        CHECK(!station.intent(Slot::Scan,Change::Purge));
        CHECK(!station.intent(Slot::LeftArm,Change::Swap));
        for(unsigned j=0;j<n;++j) if(i!=j) CHECK(station.change(channel(i,j,10),true));
    }
    for(unsigned i=0;i<n;++i){
        auto& from=*stations[i];
        auto& f=sample[i];
        unsigned j=(i+1)%n;
        auto& to=*stations[j];
        const auto unaffected=to.sample(owner+j);
        CHECK(unaffected);
        Id who=owner+i;
        auto original=packet(i,j);
        auto truncated=streams::Input(original).first(original.size()-1);
        CHECK(!to.receive(who,truncated));
        for(unsigned field:{5u,8u,16u,24u,32u,40u,48u,56u,72u}){
            auto wrongRoute=original;
            wrongRoute[field]^=2;
            CHECK(!to.receive(who,wrongRoute));
        }
        CHECK(!to.receive(owner+j,original) && !from.receive(who,original));
        auto bad=original;bad[73]=2;
        CHECK(!to.receive(who,bad));
        bad=original;bad[75]=bad[73];
        CHECK(!to.receive(who,bad));
        CHECK(to.receive(who,original) && !to.receive(who,original));
        auto staleCommand=from.intent(Slot::LeftArm,Change::Purge);
        CHECK(staleCommand);
        auto wrong=*staleCommand;
        wrong.pilot=owner+j;
        CHECK(!from.started(wrong));
        wrong=*staleCommand;wrong.slot=Slot::RightArm;
        CHECK(!from.started(wrong));
        auto observe=[&](){++f.serial;return from.observe(f);};
        ++f.actor;
        CHECK(!observe() && !from.sample(who));
        --f.actor;
        CHECK(observe() && !from.started(*staleCommand));
        for(unsigned k:{2u,3u,0u,1u,2u,3u}){
            const Slot slot=Slot(k+1);
            const bool swap=k>=2 && f.installed[k]==privateGear[i].parts[k];
            auto order=from.intent(slot,swap?Change::Swap:Change::Purge);
            if(!swap){
                CHECK(order);
                // Pure switchPad conversion only. No real controller access.
                XINPUT_GAMEPAD held{};
                held.wButtons=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
                held.bLeftTrigger=held.bRightTrigger=255;
                const auto chord=switchPad(held,order->slot,false);
                CHECK(chord.bLeftTrigger==(k==0?255:0) && chord.bRightTrigger==(k==1?255:0));
                CHECK(chord.wButtons==(XINPUT_GAMEPAD_DPAD_LEFT |
                      (k==2?XINPUT_GAMEPAD_LEFT_SHOULDER:k==3?XINPUT_GAMEPAD_RIGHT_SHOULDER:0)));
            }
            CHECK(order && order->instance==f.installed[k] && from.started(*order));
            CHECK(!from.started(*order) && !from.sample(who) && !from.intent(slot,Change::Purge));
            auto hidden=packet(i,j);
            CHECK(to.receive(who,hidden) && !to.sample(who) && !to.receive(who,original));
            CHECK(!observe()); // newer notification still shows the old kit
            if(swap) std::swap(f.installed[k],f.installed[k-2]);
            else f.installed[k]=0;
            f.known=3;
            CHECK(!observe());
            f.known=15;
            CHECK(observe() && !from.started(*staleCommand));
            auto current=packet(i,j);
            CHECK(to.receive(who,current) && !to.receive(who,hidden));
            auto layout=to.sample(who);
            CHECK(layout && layout==from.sample(who));
            for(unsigned slotId=0;slotId<4;++slotId){
                auto origin=(*layout)[slotId];
                CHECK((origin?privateGear[i].parts[origin-1]:0)==f.installed[slotId]);
            }
            if(!swap){
                CHECK(!from.intent(slot,Change::Purge));
                bad=current;bad[64]+=1;
                std::copy_n(original.begin()+73,4,bad.begin()+73);
                CHECK(!to.receive(who,bad)); // cannot regain a discarded mount
            }
        }
        CHECK(to.sample(owner+j)==unaffected);
        for(unsigned k=0;k<n;++k) if(k!=i && k!=j){
            auto& observer=*stations[k];
            CHECK(!observer.receive(who,original));
            CHECK(observer.receive(who,packet(i,k)) && observer.sample(who)==from.sample(who));
        }
        const Id epoch=n==2 && i==1?11:10;
        CHECK(to.change(channel(j,i,epoch),false) && !to.sample(who));
        CHECK(to.change(channel(j,i,epoch+1),true) && !to.receive(who,original));
        CHECK(from.change(channel(i,j,epoch+1),true) && observe() && to.receive(who,packet(i,j)));
    }
    auto late=packet(0,1);
    status(2,{{CoopSession::Action::Down,owner,0}});
    CHECK(!stations[1]->receive(owner,late));
    for(unsigned i=0;i<n;++i){
        CHECK(!stations[i]->sample(owner+i) && !stations[i]->observe(sample[i]));
        sample[i].tick=2;++sample[i].serial;
        CHECK(stations[i]->observe(sample[i])==(i!=0));
    }
    CHECK(stations[1]->receive(owner,packet(0,1)) && !stations[1]->sample(owner));
    CHECK(h.standby(session,plan,owner,1,owner+1)); // host REBOOT READY
    status(3,{{CoopSession::Action::RestartComplete,owner,1,1}});
    CHECK(!stations[0]->sample(owner) && !stations[0]->observe(sample[0]));
    sample[0].tick=3;
    sample[0].installed=privateGear[0].parts;
    ++sample[0].serial;
    CHECK(!stations[0]->observe(sample[0]) && !stations[0]->sample(owner));
    sample[0].installed={};
    ++sample[0].serial;
    CHECK(stations[0]->observe(sample[0]) && stations[1]->receive(owner,packet(0,1)));
    CHECK(stations[1]->sample(owner)==eq::Layout{});
    auto retired=local(1).entry;
    ++retired.generation;
    CHECK(!stations[1]->refresh(retired,*local(1).gate.guest(local(1).entry)) && !refresh(1));
    s.garage(session);
    for(unsigned i=0;i<n;++i) CHECK(!refresh(i) && !stations[i]->sample(owner+i));
}
void equipmentDuringLoad(unsigned n,Access access,bool changed){
    namespace eq=ac6::equipment;
    Squad s(n,access,70+n);
    s.admit();s.equip();s.ready();
    auto& gate=s.local.gate;
    auto entry=s.local.entry;
    auto& lobby=s.lobby();
    auto plan=lobby.session().revision();
    CoopPrep prep(owner);
    CHECK(prep.open(CoopPrep::Origin::Garage,true));
    CHECK(prep.enter(owner,{entry,1,s.local.menu.state(),2}));
    CoopPrep::Catalog missions{owner,1,A::Mission,{{7,"mission",0,true}}};
    CoopPrep::Catalog own{owner,1,A::Garage,{{gear(owner),"my preset",2,true}}};
    std::array<std::optional<eq::Locker>,4> lockers;
    std::array<eq::Assembly,4> current{};
    for(unsigned i=0;i<n;++i){
        auto admission=i?s.peer(i).remote.entry:entry;
        current[i]={admission,owner+i,gear(owner+i),2,15,{201,202,0,204}};
        CHECK(lockers[i].emplace(admission,owner+i).select(current[i]));
    }
    auto verify=[&](Id who){
        auto i=unsigned(who-owner);
        return lockers.at(i)->verify(current.at(i),plan);
    };
    auto pending=eq::reserve(prep,gate,entry,91,missions,own,verify);
    CHECK(pending && prep.status()==CoopPrep::Status::Loading);
    CoopMission mission;
    if(changed) current[n-1].parts[2]=203; // formerly empty shoulder
    CHECK(eq::begin(prep,gate,entry,*pending,mission,verify)==!changed);
    for(unsigned i=1;i<n;++i) CHECK(s.peer(i).toGuest.data.empty());
    if(changed){
        current[n-1].parts[2]=0;
        CHECK(!eq::begin(prep,gate,entry,*pending,mission,verify));
        CHECK(prep.failed(entry,gate,*pending) && !lobby.roster() && !lobby.session().canLaunch());
        CHECK(mission.status()==CoopMission::State::Idle);
    }else CHECK(mission.current(lobby,pending->attempt));
}
void equipmentCases(){
    for(auto access:{Access::Invited,Access::Friends}) for(unsigned n:{2u,3u,4u}){
        equipmentRun(n,access,50+n);
        equipmentDuringLoad(n,access,false);
        equipmentDuringLoad(n,access,true);
    }
    std::puts("PASS equipment: 6 rooms, 18 private assemblies, 36 same-side swaps, 72 purges, stale Ready, delayed gear, revival and reconnect");
    std::puts("PASS equipment loading: 6 matching and 6 invalidated reservations, no premature launch");
}
