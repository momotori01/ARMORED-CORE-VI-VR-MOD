// Part of coop_control.cpp. Reuse the actual Admission -> Ready -> Launch ->
// Recovery sequence and independent local authenticated identities.
void armCases(){
    namespace at=ac6::armtrace;
    using Path=at::LocalControl::Path;
    using Time=at::Time;
    using Packet=streams::Arms::Packet;
    constexpr Time ms=1'000'000;
    constexpr at::Rigs rigs{{
        {7,{-1,-1,-1,0},{1,1,1,1},{}},{8,{-1,-1,-1,0},{1,1,1,1},{}}
    }};
    Squad s(3,Access::Friends,303);
    s.admit();s.equip();s.ready();
    CHECK(!streams::Sortie::from(s.lobby(),owner));
    s.launch(55,true); // guest 1 is down, guest 2 is active
    auto& p=s.peer(2);
    auto& h=s.lobby();
    auto& g=*p.remote.gate.guest(p.remote.entry);
    auto hs=streams::Sortie::from(h,owner),gs=streams::Sortie::from(g,owner+2);
    CHECK(hs && gs);
    at::Exchange a,b;
    at::Endpoint host(*hs,s.local.entry,a),guest(*gs,p.remote.entry,b);
    auto ha=p.hostRoute,gb=p.guestRoute;
    auto wrong=ha;
    ++wrong.entry.generation;
    CHECK(!host.change(wrong,true));
    CHECK(host.change(ha,true) && guest.change(gb,true));
    Time now=1000*ms;
    Id tick=1;
    auto update=[&](std::span<const CoopSession::Event> events={}){
        CHECK(h.resolve(55,hs->roster().sortie,++tick,events).accepted);
        CHECK(p.host.recovery());p.expectGuest(Event::Recovery);
        CHECK(host.observe(h,now) && guest.observe(g,now));
    };
    CHECK(host.observe(h,now) && guest.observe(g,now));
    // No XR runtime. Run the real rocker, delayed pose, pad overlay, codec and
    // receiver, with only the input evidence, motion targets and I/O simulated.
    struct Surface {
        Time t{};
        at::Session session{};
        at::Panel panel;
        at::Trace filter;
        at::Frame pose{};
        void updateArmTrace(const at::Session& next){
            if(!next.current(t) || !session.matches(next)){
                panel.reset();
                filter.reset();
            }
            session=next;
        }
        unsigned traceMask() const {return panel.mask();}
        std::optional<at::Frame> traceOutput(Time when) const {
            return session.current(when)?std::optional(pose):std::nullopt;
        }
        void track(unsigned side,float depth,bool lost){
            GlovePose hands[2]{};
            auto& hand=hands[1];
            hand.visible=true;hand.index=.15f;
            hand.basis.position=minus(plus(panel.tip(side),scale(VoicePanel::out,depth)),
                                      Ignition::fingertip(hand,1));
            panel.update(hands,.01f,session.current(t));
            at::Trace::Targets targets{};
            if(!lost) for(auto& target:targets) target=at::Angles{.7f,.1f,.1f,.1f};
            pose=filter.update(t,panel.mask(),session.rigs(),targets);
        }
    } display,other;
    using Proof=at::WeaponRoute;
    using Key=Proof::Key;
    auto evidence=[&](Id user,int fault=0){
        namespace ai=actor_identity;
        ai::Revision update{5,tick,now};
        const Id controller=user+109,machine=user+88;
        ai::Actor members[]={{update,machine,controller,711},{update,machine+1,0,711}};
        ai::Snapshot roster{{update,controller,machine},members,{}};
        Proof::Mapping mapping{update,user,controller,machine,hs->roster().sessionId,hs->roster().sortie,
                               0,Key::LT,Key::RT,Key::LB,Key::RB,true,true};
        switch(fault){
            case 1: mapping.leftArm=Key::Unknown;break;
            case 2: mapping.rightArm=Key::LT;break;
            case 3: mapping.leftShoulder=Key::RB;break;
            case 4: mapping.rightShoulder=Key::Other;break;
            case 5: mapping.slot=1;break;
            case 6: mapping.exclusive=false;break;
            case 7: mapping.consumedXInput=false;break;
            case 8: ++mapping.stamp.update;break;
            case 9: ++mapping.stamp.generation;break;
            case 10: ++mapping.stamp.ticket;break;
            case 11: ++mapping.controller;break;
            case 12: ++mapping.machine;break;
            case 13: ++mapping.session;break;
            case 14: ++mapping.plan;break;
            case 15: ++mapping.pilot;break;
            case 16: members[1].controller=controller;break;
            case 17: members[1].instance=machine;break;
        }
        return Proof::confirm(update,roster,mapping);
    };
    auto local=[&](Id user,Path path){
        return at::LocalControl{user,user+88,now,path,true,rigs,evidence(user)};
    };
    a.request(now);
    auto bare=local(owner,Path::XInputTypeAExclusive);
    bare.weapons={};
    CHECK(!host.stage(h,bare)); // a self-declared input path does not suffice
    for(int fault=1;fault<=17;++fault){
        auto bad=local(owner,Path::XInputTypeAExclusive);
        bad.weapons=evidence(owner,fault);
        CHECK(!host.stage(h,bad));
    }
    auto prior=local(owner,Path::XInputTypeAExclusive);
    now+=ms;a.request(now);
    prior.when=now;
    CHECK(!host.stage(h,prior));
    now+=9*ms;
    std::puts("PASS weapon assignment: unproved path, 17 wrong mappings/owners/revisions and retired XR sample refused");
    constexpr WORD fire=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
    constexpr WORD keep=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_RIGHT_THUMB;
    SwitchPulse pad;
    PadDelivery delivery;
    auto read=[&](bool held,bool blocked){
        XINPUT_STATE value{};
        auto& v=value.Gamepad;
        v.sThumbLX=-28000;v.sThumbRX=21000;v.wButtons=keep;
        if(held){v.bLeftTrigger=v.bRightTrigger=200;v.wButtons|=fire;}
        delivery.read(pad,value,ULONGLONG(now/ms),true,true);
        CHECK(v.sThumbLX==-28000 && v.sThumbRX==21000);
        CHECK(v.wButtons==(keep|((held && !blocked)?fire:0)));
        CHECK(v.bLeftTrigger==(held && !blocked?200:0) && v.bRightTrigger==v.bLeftTrigger);
    };
    Packet wire{};
    auto transmit=[&]{
        CHECK(host.publish(h,now,[&](Id peer,const Packet& packet){
            CHECK(peer==owner+2);
            wire=packet;
            return true;
        })==1);
        CHECK(guest.receive(gb,wire,now));
        CHECK(!guest.receive(gb,wire,now));
        return guest.sample(owner,now,rigs);
    };
    auto frame=[&](unsigned side,float z,unsigned expected,bool lost=false,
                   Path path=Path::XInputTypeAExclusive,bool ready=true,bool sent=true){
        now+=10*ms;
        if((now/ms)%100==0) update();
        display.t=now;
        a.request(now);
        CHECK(host.requested()==now);
        auto input=local(owner,path);
        auto invalid=input;
        invalid.owner++;
        CHECK(!host.stage(h,invalid));
        CHECK(!host.localPose(h,now).enabled);
        invalid=input;invalid.when--;
        CHECK(!host.stage(h,invalid));
        invalid=input;invalid.rigs[0]={};
        CHECK(!host.stage(h,invalid));
        CHECK(host.stage(h,input)==(path==Path::XInputTypeAExclusive));
        const auto stamp=ULONGLONG(now/ms);
        XINPUT_STATE polled{};
        if(ready) delivery.read(pad,polled,stamp,true,true);
        else delivery.reset();
        auto ticket=a.begin(display,now,[&]{return delivery.recent(stamp);});
        CHECK(!host.stage(h,input));
        display.track(side,z,lost);
        CHECK(display.traceMask()==expected);
        Buttons hands[2]{};     // a gamepad has the game here: the hands only move the arms (pad_turn.hpp)
        auto vr=at::pad(expected,{},hands);
        const bool applied=delivery.publish(pad,sent?&vr:nullptr,{},expected,stamp,true,true);
        CHECK(applied==sent);
        a.finish(display,ticket,applied);
        auto result=transmit();
        CHECK(host.localPose(h,now).enabled==result.enabled);
        CHECK(result.enabled==(sent?expected:0u));
        CHECK(result.driven==(sent?display.pose.driven:0u));
        return result;
    };
    for(auto path:{Path::Unknown,Path::Steam}){
        for(float depth:{.05f,.005f,-.007f}) frame(0,depth,0,false,path);
        read(true,false);
    }
    frame(0,.05f,0,false,Path::XInputTypeAExclusive,false);
    read(true,false);
    auto flip=[&](unsigned arm,unsigned before,unsigned after){
        frame(arm,.05f,before);frame(arm,.005f,before);frame(arm,-.007f,after);
    };
    flip(0,0,1);read(true,true);
    for(int i=0;i<int(at::delay/(10*ms))-1;++i) CHECK(!frame(0,.05f,1).driven);
    CHECK(frame(0,.05f,1).driven==1);
    CHECK(frame(0,.05f,1).arm[0][0]>0);
    CHECK(!frame(0,.05f,1,true).driven);
    read(true,true);
    flip(1,1,3);read(true,true);
    flip(0,3,2);read(true,true);
    // Reverse direction. The guest's local OFF must not cancel host noncombat.
    b.request(now);other.t=now;
    CHECK(guest.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
    auto token=b.begin(other,now,[]{return true;});
    other.track(0,.05f,false);
    b.finish(other,token,true);
    Packet backward{};
    CHECK(guest.publish(g,now,[&](Id target,const Packet& bytes){
        CHECK(target==owner);backward=bytes;return true;
    })==1);
    CHECK(host.receive(ha,backward,now) && !host.sample(owner+2,now,rigs).enabled);
    read(true,true);
    auto reverse=[&](float z,unsigned expected){
        frame(1,.05f,2);
        b.request(now);other.t=now;
        CHECK(guest.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
        auto stale=local(owner+2,Path::Steam);--stale.when;
        CHECK(!guest.stage(g,stale)); // late arrival must not erase the pending pair
        auto t=b.begin(other,now,[]{return true;});
        other.track(0,z,false);
        b.finish(other,t,true);
        CHECK(guest.publish(g,now,[&](Id target,const Packet& bytes){
            CHECK(target==owner);backward=bytes;return true;
        })==1 && host.receive(ha,backward,now));
        CHECK(host.sample(owner+2,now,rigs).enabled==expected);
        CHECK(display.traceMask()==2);
        read(true,true);
    };
    reverse(.005f,0);reverse(-.007f,1);
    reverse(.05f,1);reverse(.005f,1);reverse(-.007f,0);
    auto old=wire;
    CHECK(host.change(ha,false) && guest.change(gb,false));
    CHECK(!guest.sample(owner,now,rigs).enabled);
    read(true,true);
    ++ha.connection;++gb.connection;
    CHECK(host.change(ha,true) && guest.change(gb,true));
    CHECK(!guest.receive(gb,old,now));
    CHECK(transmit().enabled==2);
    CHECK(!guest.receive(p.guestRoute,wire,now));
    Packet missed{};
    CHECK(host.publish(h,now,[&](Id,const Packet& bytes){missed=bytes;return true;})==1);
    CHECK(!guest.receive(p.guestRoute,missed,now) && guest.receive(gb,missed,now));
    // No pad publication for a skipped stereo pair: publish OFF again even
    // when the transport could not enqueue the first OFF.
    a.finish(display,{},false);
    CHECK(!host.publish(h,now,[](Id,const Packet&){return false;}));
    CHECK(!transmit().enabled && !guest.receive(gb,missed,now));
    CHECK(frame(1,.05f,2).enabled==2);
    flip(1,2,0);
    read(true,true);read(false,false);read(true,false);
    flip(0,0,1);read(true,true);
    frame(0,.05f,1,false,Path::XInputTypeAExclusive,true,false);
    read(true,true);read(false,false);read(true,false);
    frame(0,.05f,0);
    frame(0,.05f,0,false,Path::Steam);
    flip(0,0,1);
    now+=at::gap;
    CHECK(!transmit().enabled);
    update();
    flip(0,1,0);
    flip(0,0,1);
    now+=10*ms;
    CoopSession::Event down{CoopSession::Action::Down,owner,0};
    update({&down,1});
    a.request(now);
    CHECK(!host.stage(h,local(owner,Path::XInputTypeAExclusive)));
    CHECK(!guest.sample(owner,now,rigs).enabled);
    now+=at::Link::expiry;
    CHECK(host.observe(h,now) && guest.observe(g,now));
    b.request(now);
    CHECK(!guest.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
    update();
    b.request(now);other.t=now;
    CHECK(guest.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
    auto late=b.begin(other,now,[]{return true;});
    at::Endpoint replacement(*gs,p.remote.entry,b);
    b.request(now+ms);
    b.finish(other,late,true);
    CHECK(!guest.publish(g,now,[](Id,const Packet&){return true;}));
    CHECK(!guest.change(gb,false));
    guest.stop();
    CHECK(replacement.requested()==now+ms);
    now+=ms;
    CHECK(replacement.observe(g,now));
    CHECK(replacement.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
    auto previousSession=other.session;
    other.t=now;
    auto renewed=b.begin(other,now,[]{return true;});
    CHECK(renewed.owner && !other.session.matches(previousSession));
    // Entry suppresses one pad publication. The second session must match
    // or the cockpit would clear both physical switches every frame.
    const auto entered=other.session;
    b.finish(other,renewed,false);
    now+=10*ms;
    b.request(now);other.t=now;
    CHECK(replacement.stage(g,local(owner+2,Path::XInputTypeAExclusive)));
    auto resumed=b.begin(other,now,[]{return true;});
    CHECK(resumed.owner && other.session.matches(entered));
    b.finish(other,resumed,true);
    // Old packets and samples cannot be picked up on a restart.
    CoopSession::Event restart{CoopSession::Action::RestartComplete,owner,h.status()->shutdown[0],1};
    CHECK(h.standby(55,hs->roster().sortie,owner,h.status()->shutdown[0],owner+2)); // REBOOT READY
    CHECK(h.resolve(55,hs->roster().sortie,++tick,{&restart,1}).count==1);
    CHECK(p.host.recovery());p.expectGuest(Event::Recovery);
    CHECK(host.observe(h,now) && replacement.observe(g,now));
    CHECK(!host.localPose(h,now).enabled && !replacement.sample(owner,now,rigs).enabled);
    a.request(now);display.t=now;
    CHECK(host.stage(h,local(owner,Path::XInputTypeAExclusive)));
    auto restored=a.begin(display,now,[]{return true;});
    CHECK(restored.owner && !display.traceMask());
    a.finish(display,restored,false);
    s.garage(55);
    CHECK(!host.observe(h,now) && !replacement.observe(g,now));
    CHECK(!host.requested() && !guest.requested() && !guest.receive(gb,wire,now));
    std::puts("PASS control launch to ARM TRACE: both endpoints, 300 ms, OFF, missing tracking, XInput guard, Steam bypass, reconnect, down and garage");
}
