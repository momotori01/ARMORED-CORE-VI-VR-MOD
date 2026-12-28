// Included by input_transitions.cpp.
// ARM TRACE by the proof of the weapon hold: a player with keyboard and mouse only has no pad
// for the game to poll, and the sticks and the jump still have to arrive once it does.
void traceByHold(){
    const XINPUT_GAMEPAD hands{XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_SHOULDER,200,200,12000,-9000};
    for(bool stopped:{false,true}){
        SwitchPulse port;
        PadDelivery path;
        EXPECT(!path.recent(100));
        EXPECT(path.publish(port,&hands,{},at::both,100,true,true,false,stopped)==stopped);
        XINPUT_STATE out{7,{}};
        EXPECT(path.read(port,out,110,true,false)==stopped);
        const XINPUT_GAMEPAD free{XINPUT_GAMEPAD_A,0,0,12000,-9000};
        if(stopped) EXPECT(!std::memcmp(&out.Gamepad,&free,sizeof(free)));
        EXPECT(!path.publish(port,&hands,{},at::both,120,true,false,false,stopped)); // no route for the pad
        EXPECT(!path.publish(port,&hands,{},at::both,130,false,true,false,stopped)); // another window
    }
}
// Exercise a reader that caches the last XInput state until dwPacketNumber
// changes, across physical/VR hand-offs.
void padDelivery(){
    unsigned trials=0;
    for(int side:{0,1}) for(bool shoulder:{false,true}) for(bool pressed:{false,true})
    for(DWORD number:{0ul,51ul,0x7ffffffful,0xfffffffful}){
        control_tests::SeatInput seat;
        auto& hand=seat.raw[side];
        hand.tracked=hand.oriented=hand.force=true;
        hand.position=Camera{}.fromXR(minus(grips[side],eyePoint));
        seat.ignition.running();
        seat.frame();
        hand.pressure=.10f;
        seat.frame();
        EXPECT(seat.levers.side[side].latched);
        at::HandGate gate;
        Buttons buttons[2]{};
        gate.filter(buttons[side],hand,true,false);
        buttons[side].secondary=shoulder;
        hand.trigger=buttons[side].trigger=shoulder?0.f:1.f;
        gate.filter(buttons[side],hand,true,false);
        auto fire=typeA(seat.levers,buttons);
        SwitchPulse port;
        PadDelivery path;
        EXPECT(!path.recent(10));
        port.observe(seat.raw,buttons,seat.levers,seat.pair.panel,10,seat.aux,seat.ignition);
        port.publish(&fire,11,true);
        EXPECT(!path.recent(11)); // publication alone cannot confirm a game poll
        XINPUT_STATE cache{number,{}};
        EXPECT(path.read(port,cache,12,true,true));
        EXPECT(!std::memcmp(&cache.Gamepad,&fire,sizeof(fire)));
        EXPECT(cache.dwPacketNumber==number+1 && path.recent(12));
        XINPUT_GAMEPAD physical{XINPUT_GAMEPAD_A};
        if(pressed) physical.bLeftTrigger=180;
        physical.sThumbRY=-14321;
        XINPUT_STATE raw{cache.dwPacketNumber,physical};
        // While the hands fire, and for half a second after, the gamepad has no say. Then it has the game to itself.
        auto output=raw;
        EXPECT(path.read(port,output,13,true,true));
        EXPECT(!std::memcmp(&output.Gamepad,&fire,sizeof(fire)));
        XINPUT_STATE still{raw.dwPacketNumber,{}};
        EXPECT(path.read(port,still,14,true,true));
        port.publish(&idle,15,true);
        output=raw;
        EXPECT(path.read(port,output,16,true,true));
        EXPECT(!std::memcmp(&output.Gamepad,&idle,sizeof(idle)) && output.dwPacketNumber!=cache.dwPacketNumber);
        cache=output;
        port.publish(&idle,599,true);
        raw.dwPacketNumber=cache.dwPacketNumber; // its own number has caught up with ours
        output=raw;
        EXPECT(path.read(port,output,600,true,true));
        EXPECT(output.dwPacketNumber!=cache.dwPacketNumber);
        EXPECT(!std::memcmp(&output.Gamepad,&raw.Gamepad,sizeof(physical)));
        cache=output;
        for(unsigned t=601;t<605;++t){
            output=raw;
            EXPECT(path.read(port,output,t,true,true));
            EXPECT(output.dwPacketNumber==cache.dwPacketNumber);
            EXPECT(!std::memcmp(&output.Gamepad,&raw.Gamepad,sizeof(physical)));
        }
        raw.dwPacketNumber++;
        raw.Gamepad.wButtons=XINPUT_GAMEPAD_X;
        output=raw;
        path.read(port,output,605,true,true);
        EXPECT(output.dwPacketNumber!=cache.dwPacketNumber);
        EXPECT(!std::memcmp(&output.Gamepad,&raw.Gamepad,sizeof(physical)));
        cache=output;
        // The hands again, at once and in the middle of what the gamepad does.
        port.publish(&fire,606,true);
        output=raw;
        EXPECT(path.read(port,output,607,true,true));
        EXPECT(!std::memcmp(&output.Gamepad,&fire,sizeof(fire)) && output.dwPacketNumber!=cache.dwPacketNumber);
        EXPECT(path.recent(706) && !path.recent(707));
        port.publish(&idle,708,true);port.publish(&fire,709,true);
        output={raw.dwPacketNumber+1,{}};
        EXPECT(path.read(port,output,710,true,true));
        EXPECT(!std::memcmp(&output.Gamepad,&fire,sizeof(fire)));
        output=raw;
        EXPECT(!path.read(port,output,711,false,true) && !path.recent(711));
        EXPECT(output.dwPacketNumber==raw.dwPacketNumber);
        EXPECT(!path.read(port,output,1300,true,true) && path.recent(1300));
        output={};
        EXPECT(!path.read(port,output,1301,true,false) && !path.recent(1301));
        ++trials;
    }
    // Passive observations of an ordinary pad do not own its packet sequence.
    PadDelivery physical;
    SwitchPulse off;
    for(unsigned n=0;n<1024;++n){
        XINPUT_STATE input{n/2,{WORD(n&1?XINPUT_GAMEPAD_X:XINPUT_GAMEPAD_A)}};
        auto original=input;
        EXPECT(!physical.read(off,input,200+n,true,true));
        EXPECT(!std::memcmp(&input,&original,sizeof(original)));
    }
    physical.reset();
    EXPECT(!physical.recent(1223));
    // A poll before begin() may expire while the eyes are being rendered.
    XINPUT_STATE raw{25,{shoulders,255,255}};
    EXPECT(!physical.read(off,raw,1300,true,true));
    EXPECT(physical.recent(1399));
    EXPECT(!physical.publish(off,&idle,{},1,1400,true,true));
    EXPECT(!physical.read(off,raw,1401,true,true));
    EXPECT(raw.Gamepad.bLeftTrigger && raw.Gamepad.bRightTrigger && raw.Gamepad.wButtons==shoulders);
    EXPECT(!physical.publish(off,&idle,{},1,1402,true,false));
    EXPECT(!physical.recent(1402) && !physical.read(off,raw,1403,true,true));
    EXPECT(physical.publish(off,&idle,{},1,1403,true,true));
    EXPECT(physical.read(off,raw,1404,true,true));
    EXPECT(!raw.Gamepad.bLeftTrigger && !raw.Gamepad.bRightTrigger && !raw.Gamepad.wButtons);
    // A VR-only game poll has no physical controller to lose. The normal
    // traceBoundary blank must neither restart nor erase the last receipt.
    PadDelivery vr;
    SwitchPulse virtualPad;
    XINPUT_STATE empty{};
    EXPECT(!vr.read(virtualPad,empty,2000,true,false) && !vr.recent(2000));
    EXPECT(vr.publish(virtualPad,&idle,{},0,2001,true,true));
    EXPECT(vr.read(virtualPad,empty,2002,true,false) && vr.recent(2002));
    EXPECT(!vr.publish(virtualPad,nullptr,{},0,2010,true,true));
    empty={};
    EXPECT(!vr.read(virtualPad,empty,2011,true,false));
    EXPECT(vr.recent(2012) && !vr.recent(2102));
    EXPECT(vr.publish(virtualPad,&idle,{},1,2012,true,true));
    EXPECT(vr.read(virtualPad,empty,2013,true,false));
    std::printf("PASS %u hand-offs including packet wrap and shoulder/trigger release; 1024 physical states unchanged; freshness, focus loss, disconnect\n",trials);
}
