// Included by input_transitions.cpp. Order is pollReset -> Cockpit::track ->
// HandGate -> pad publish -> next pollReset, with a game poll at each point.
void gripClock(){
    unsigned gripsChecked=0;
    for(bool force:{false,true}) for(bool toggle:{false,true}) for(int side:{0,1}){
        control_tests::SeatInput seat;
        seat.levers.toggle=toggle;
        for(int i=0;i<2;++i){
            auto& h=seat.raw[i];
            h.tracked=h.oriented=true;h.force=force;
            h.position=Camera{}.fromXR(minus(grips[i],eyePoint));
        }
        const float on=force?.10f:.75f,off=force?.05f:.35f;
        at::HandGate gate[2];
        SwitchPulse port;
        Buttons raw[2]{};
        ULONGLONG t=1000;
        auto poll=[&](bool both,bool other=true){
            XINPUT_STATE s{};
            EXPECT(port.read(s,t,true));
            auto& p=s.Gamepad;
            for(int i=0;i<2;++i){
                auto mask=i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER;
                bool expected=i==side?both:other;
                EXPECT(bool(p.wButtons&mask)==expected);
                EXPECT((i?p.bRightTrigger:p.bLeftTrigger)==(expected?255:0));
            }
        };
        auto observe=[&]{
            t+=10;
            port.observe(seat.raw,raw,seat.levers,seat.pair.panel,t,seat.aux,seat.ignition);
        };
        auto render=[&]{
            seat.levers.update(seat.raw,seat.pair);
            Buttons delivered[2]{raw[0],raw[1]};
            for(int i=0;i<2;++i)
                gate[i].filter(delivered[i],seat.raw[i],seat.levers.side[i].latched,false);
            auto p=typeA(seat.levers,delivered);
            port.publish(&p,++t,true);
        };
        auto fire=[&](int i,bool pressed){
            seat.raw[i].trigger=raw[i].trigger=pressed?1.f:0.f;
            raw[i].secondary=pressed;
        };
        observe();render();poll(false,false);
        for(int i=0;i<2;++i){fire(i,true);seat.raw[i].pressure=on;}
        observe();render();poll(false,false);
        EXPECT(seat.levers.side[side].latched);
        observe();render();poll(false,false);
        fire(0,false);fire(1,false);
        observe();render();poll(false,false);
        fire(0,true);fire(1,true);
        observe();render();poll(true);
        seat.raw[side].pressure=off;
        observe();poll(toggle);
        EXPECT(seat.levers.side[side].latched); // observation never mutates the cockpit
        render();poll(toggle);
        if(toggle){
            seat.raw[side].pressure=on;
            observe();poll(false);render();poll(false);
            seat.raw[side].pressure=off;
            observe();render();poll(false);
        }
        EXPECT(!seat.levers.side[side].latched);
        seat.raw[side].pressure=on;
        observe();render();poll(false);
        EXPECT(seat.levers.side[side].latched);
        fire(side,false);observe();render();poll(false);
        fire(side,true);observe();render();poll(true);
        raw[side].secondaryValid=false;
        observe();
        XINPUT_STATE partial{};
        EXPECT(port.read(partial,t,true));
        EXPECT((side?partial.Gamepad.bRightTrigger:partial.Gamepad.bLeftTrigger)==255);
        EXPECT(!(partial.Gamepad.wButtons&(side?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER)));
        render();
        raw[side].secondaryValid=true;
        seat.raw[side].tracked=false;
        observe();poll(false);render();poll(false);
        seat.raw[side].tracked=true;
        observe();render();poll(false);
        EXPECT(!seat.levers.side[side].latched);
        ++gripsChecked;
    }
    unsigned count=0;
    for(int slot=A::LeftArm;slot<A::Count;++slot) for(int side:{0,1}){
        control_tests::SeatInput seat;
        seat.ignition.running();
        for(float z:{-.06f,-.012f,.012f}){
            seat.rocker(side,A::Slot(slot),z);
            seat.frame();
        }
        EXPECT(seat.aux.pulse==slot && seat.aux.pulseHand()==side);
        const auto purge=switchPad({},seat.aux.pulse,false);
        Buttons buttons[2]{};
        auto sync=[&](SwitchPulse& port,ULONGLONG now){
            port.observe(seat.raw,buttons,seat.levers,seat.pair.panel,now,seat.aux,seat.ignition);
        };
        for(ULONGLONG age:{0u,33u,75u,99u,100u,150u}){
            SwitchPulse port;
            sync(port,1000);
            port.publish(&purge,1000+age,true);
            // Still no lever. A purge is an isolated command, not trigger drift.
            sync(port,1000+age);
            XINPUT_STATE s{};
            EXPECT(port.read(s,1000+age,true)==(age<100));
            auto expected=age<100?purge:idle;
            EXPECT(!std::memcmp(&s.Gamepad,&expected,sizeof(expected)));
            ++count;
        }
        SwitchPulse late;
        sync(late,1000);late.publish(&purge,1090,true);
        sync(late,1095);late.publish(&idle,1096,true);
        XINPUT_STATE s{};
        EXPECT(!late.read(s,1100,true) && !s.Gamepad.wButtons);
        SwitchPulse taken;
        sync(taken,2000);taken.publish(&purge,2008,true);
        // A gamepad in use as well: the purge goes through by itself, never with a trigger of the gamepad, and then it is over.
        s={9,{XINPUT_GAMEPAD_A,0,211}};
        EXPECT(taken.read(s,2009,true) && !std::memcmp(&s.Gamepad,&purge,sizeof(purge)));
        taken.publish(&idle,2010,true);
        s={9,{XINPUT_GAMEPAD_A,0,211}};
        taken.read(s,2011,true);
        EXPECT(s.Gamepad.bRightTrigger==211 && s.Gamepad.wButtons==XINPUT_GAMEPAD_A);
        s={};EXPECT(taken.read(s,2012,true) && !s.Gamepad.wButtons && !s.Gamepad.bRightTrigger);
    }
    // An old attack first seen at publication must not fire after the stall.
    control_tests::SeatInput seat;
    Buttons buttons[2]{};
    SwitchPulse port;
    port.observe(seat.raw,buttons,seat.levers,seat.pair.panel,10,seat.aux,seat.ignition);
    XINPUT_GAMEPAD fire{shoulders,255,255};
    port.publish(&fire,110,true);
    XINPUT_STATE s{};EXPECT(!port.read(s,110,true));
    port.publish(&fire,120,true);
    EXPECT(port.read(s,121,true) && !s.Gamepad.wButtons && !s.Gamepad.bLeftTrigger && !s.Gamepad.bRightTrigger);
    port.publish(&idle,130,true);port.publish(&fire,140,true);
    s={};EXPECT(port.read(s,141,true) && s.Gamepad.wButtons==shoulders && s.Gamepad.bLeftTrigger && s.Gamepad.bRightTrigger);
    std::printf("PASS %u grip modes and sides, %u timed purges, delayed fire, early release, tracking loss and physical takeover\n",gripsChecked,count);
}
