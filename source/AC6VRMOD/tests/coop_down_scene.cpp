// An AC that was down when its sortie ended, and the cabin of the next one: through the real Display::follow and
// Cockpit::track, on the scripted OpenXR runtime of seat_runtime.cpp. That the AC is down (Cockpit::liveDamage) is set by
// hand, because the voice room that says so is not in a build for the simulated headset. No headset, no game.
//
//   coop_down_scene_test <cockpit.ac6mesh> <scratch dir>          the shutdown, the rescue and the next sortie
//   coop_down_scene_test <cockpit.ac6mesh> <scratch dir> power    REBOOT, the pilot's own (BACKLOG 145): cabin_power_scene
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain

namespace {
using Phase=EmergencyCamera::Phase;
constexpr scene::Step cold{scene::Edge::none,true,false},onward{scene::Edge::none,true,false,false};
// Goes on, so that one run shows everything that is not right.
unsigned wrong=0;
#define STAGE(x) do{if(!(x)){std::cerr<<"down scene line "<<__LINE__<<" "<<#x<<"\n";++wrong;}}while(false)

// Down since `lies` seconds. The time between the pictures passes at once.
void shutDown(Run& r,Cockpit& cabin,double lies){
    cabin.liveDamage=2;r.frame();
    CHECK(cabin.emergency.phase==Phase::Blackout && cabin.damageState()==2 && cabin.ignition.ready());      // the switches stay up
    predicted+=XrTime(lies*1e9);r.frame();
    CHECK(cabin.emergency.phase==(lies>10?Phase::Camera:Phase::Blackout));
}
// The mission ends like that: a load and the garage are on the flat panel, half a minute without a pair of eyes.
void ends(Cockpit& cabin){cabin.liveDamage=0;predicted+=30'000'000'000;}

// The pad of the hands rests by a word of its own (Cockpit::handsRest): with it the ring is answered in the dark as well.
template<class C> constexpr bool kRests=requires(C& c){c.handsRest;};
// The cabin forgets the last sortie in Cockpit::sortie() (ws-cabin/s67). Without it there is nothing to look at here.
template<class C> constexpr bool kSettles=requires(C& c){c.sortie();};

bool scenes(const std::wstring& mesh,const std::filesystem::path& dir,bool power){
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();
    ComPtr<ID3D12Resource> back;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=256;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&back))));
    const ervr::Dx12Frame f{dev.Get(),queue.Get(),back.Get(),256,256,DXGI_FORMAT_R8G8B8A8_UNORM};
    std::filesystem::create_directories(dir);
    ervr::LogInit((dir/L"down.log").wstring(),ervr::LogLevel::Info);
    head={{.2f,1.1f,-.3f},0};
    Display xr;
    CHECK(xr.open(f,false,mesh));
    xr.simulatedSeat(dir/L"AC6VR.seat.ini");
    Run r{xr,f};
    r.reach(0,{-.2f,.6f,0},0);r.reach(1,{.2f,.6f,0},0);r.frame();
    auto& cabin=const_cast<Cockpit&>(xr.cabin());
    xr.simulatedIgnition(true);
    CHECK(cabin.ignitionEnabled());
    xr.follow(onward);r.frame();
    CHECK(!cabin.starting() && cabin.ignition.powered && cabin.ignition.ready());

    // Helped in the same sortie: black for 1.2 s, then the short start with all switches up.
    int frames=0;
    if(!power){
        shutDown(r,cabin,13);
        const auto sounds=xr.powerUps(),colds=xr.coldStarts();
        cabin.liveDamage=0;r.frame();
        CHECK(cabin.emergency.phase==Phase::Reboot && cabin.damageState()==2);
        while(cabin.emergency.phase!=Phase::Normal && frames<200){r.frame();++frames;}
        CHECK(frames>100 && frames<115 && cabin.starting() && cabin.ignition.powered && cabin.ignition.ready());
        while(cabin.starting() && frames<600){r.frame();++frames;}
        CHECK(!cabin.starting() && xr.powerUps()==sounds+1 && xr.coldStarts()==colds);       // with the sound of the start, once (BACKLOG 172)
    }

    // The seat ring and SYSTEM open the menu, wherever the pilot sits in his cabin (BACKLOG 197): they are the one control that is
    // answered before the start, while the picture comes up, and down, alone or with a squad.
    {
        const auto key=[&](int k){xr.simulatedKeys[k]=true;r.frame();xr.simulatedKeys[k]=false;r.frame();};
        const auto away=[&]{r.reach(0,{-.2f,.6f,0},0);r.reach(1,{.2f,.6f,0},0);r.frame();};
        const auto pulls=[&]{
            int presses=0;
            away();
            r.reach(0,ringAt(xr),0);r.frame();r.frame();
            r.reach(0,ringAt(xr),1);r.frame();
            for(int i=1;i<=30;++i){
                r.reach(0,plus(ringAt(xr),{0,.0025f*i,0}),1);r.frame();
                const auto pad=xr.pad();
                presses+=pad && (pad->wButtons&XINPUT_GAMEPAD_START);
                STAGE(!pad || !(pad->wButtons&~XINPUT_GAMEPAD_START));
            }
            away();
            return presses;
        };
        // SYSTEM, by the finger of the left hand, through its stroke.
        const auto pushes=[&]{
            int presses=0;
            const Vec from{-.2f,.6f,0};
            away();r.frame();r.frame();
            const Vec tip=cabin.previewFinger(0);
            for(float d=-.08f;d<.012f;d+=.004f){
                r.reach(0,plus(from,minus(plus(PanelButtons::face(PanelButtons::System),scale(PanelButtons::push,d)),tip)),0);r.frame();
                const auto pad=xr.pad();
                presses+=pad && (pad->wButtons&XINPUT_GAMEPAD_START);
                STAGE(!pad || !(pad->wButtons&~XINPUT_GAMEPAD_START));
            }
            away();
            return presses;
        };
        const auto pause=[&]{for(int i=0;i<30;++i) r.frame();};      // more than the quarter of a second that the pad is kept for the game
        // Everything a pilot has, but for the two: what of it goes out.
        const auto noise=[&](int n){
            int heard=0;
            for(int i=0;i<n;++i){
                const float s=std::sin(float(i)*.21f),c=std::cos(float(i)*.13f);
                for(int h=0;h<2;++h){r.at(h,plus(grips[h],{.05f*s,0,.05f*c}),1);r.lean(h,{.05f*s,0,.05f*c});hand[h].primary=i%7<3;hand[h].trigger=i%5<2?1.f:0.f;}
                r.frame();
                const auto p=xr.pad();
                heard+=p && (p->wButtons || p->bLeftTrigger || p->bRightTrigger || p->sThumbLX || p->sThumbLY || p->sThumbRX || p->sThumbRY);
            }
            for(auto& h:hand){h.primary=false;h.trigger=0;}
            for(int h=0;h<2;++h) r.at(h,grips[h],0);
            r.frame();away();
            return heard;
        };
        if(!xr.pad()) key(4);                          // F11
        CHECK(xr.pad());
        STAGE(pulls()==1);STAGE(pushes()==1);
        if(!power) for(const double lies:{2.,13.}){
            cabin.inputPaused=true;
            shutDown(r,cabin,lies);
            STAGE(!xr.pad());STAGE(pulls()==1);STAGE(pushes()==1);     // alone
            pause();STAGE(!xr.pad() && noise(60)==0);
            cabin.reboot.active=true;r.frame();
            STAGE(xr.pad() && !xr.pad()->wButtons);
            for(int i=0;i<2;++i) r.at(i,grips[i],1);
            r.frame();                                 // a closed hand is on the stick, which gives way and does nothing
            for(int i=0;i<2;++i){r.at(i,plus(grips[i],{.05f,0,.05f}),1);r.lean(i,{.05f,0,.05f});}
            r.frame();
            STAGE(cabin.levers.side[0].latched && cabin.levers.side[1].latched && cabin.levers.side[0].lean().x>.3f && cabin.levers.side[0].lean().y>.3f);
            STAGE(xr.pad() && !xr.pad()->bLeftTrigger && !xr.pad()->bRightTrigger && !xr.pad()->sThumbLX && !xr.pad()->sThumbLY);
            STAGE(pulls()==1);STAGE(pulls()==1);
            pause();
            cabin.reboot.queued=true;r.frame();        // it comes round already
            STAGE(!xr.pad());STAGE(pulls()==1);
            pause();
            cabin.liveDamage=0;cabin.inputPaused=false;cabin.reboot={};r.frame();
            STAGE(!xr.pad() && cabin.emergency.phase==Phase::Reboot);          // the dark moment of the restart
            STAGE(pushes()==1 && cabin.emergency.phase==Phase::Reboot);
            for(frames=0;cabin.emergency.phase!=Phase::Normal && frames<200;++frames) r.frame();
            STAGE(cabin.starting() && cabin.ignition.powered && pulls()==1 && cabin.starting());   // and while the picture comes back
            pause();
            STAGE(!xr.pad());
            for(frames=0;!xr.pad() && frames<600;++frames) r.frame();
            STAGE(frames>20 && frames<600);STAGE(pulls()==1);
        }
        // Before the start of a sortie: the same, from the first dark picture on. Nothing else of the hands goes out, nothing starts by
        // it, and none of the switches moves.
        if(!power){
            constexpr scene::Step play{scene::Edge::none,false,true};
            constexpr scene::Step window{.play=true,.window=true};
            const auto dark=[&]{return cabin.starting() && !cabin.ignition.powered && std::ranges::all_of(cabin.ignition.travel,[](float v){return v==0;}) && xr.disarmed();};
            xr.simulateHands(true);                                     // as in the game: they are there by themselves
            xr.follow(cold);xr.follow(play);r.frame();
            STAGE(dark() && !xr.pad() && xr.powerless());
            STAGE(pulls()==1);STAGE(pushes()==1);STAGE(pushes()==1);
            pause();
            STAGE(!xr.pad() && noise(200)==0 && dark() && xr.powerless());
            // The menu that he has asked for is seen, and the hands work it; both close it again. What stands while a sortie is made is not that.
            xr.menus(true,false);hand[1].primary=false;r.frame();r.frame();
            hand[1].primary=true;r.frame();r.frame();STAGE(!xr.pad());
            hand[1].primary=false;xr.menus(false);r.frame();r.frame();
            xr.menus(true,true);r.frame();r.frame();
            STAGE(!xr.powerless() && xr.pad() && !xr.pad()->wButtons);
            hand[1].primary=true;r.frame();r.frame();
            STAGE(xr.pad() && xr.pad()->wButtons==XINPUT_GAMEPAD_A);
            hand[1].primary=false;r.frame();r.frame();
            STAGE(pulls()==1);STAGE(pushes()==1);
            xr.menus(false);r.frame();r.frame();
            pause();
            STAGE(dark() && xr.powerless() && !xr.pad());
            // Mission 2010 alone, as somebody plays it first: a tutorial window opens in the dark. SYSTEM brings it, and SYSTEM closes it.
            xr.follow(window);r.frame();
            STAGE(dark() && xr.windowWaits() && xr.powerless());
            STAGE(noise(60)==0 && xr.windowWaits());
            STAGE(pushes()==0);STAGE(!xr.windowWaits() && !xr.powerless() && dark());
            pause();STAGE(!xr.pad());
            STAGE(pushes()==1);STAGE(dark());
            xr.follow(play);r.frame();
            STAGE(dark() && xr.powerless() && !xr.windowWaits());
            STAGE(pulls()==1);                                          // the menu again
            // Another one that he does not ask for: the hands start the cabin behind it, and it is there with the picture.
            xr.follow(window);pause();
            STAGE(xr.windowWaits() && !xr.pad());
            // Not in a film, not with the controllers given up, nor with another window in front.
            auto ride=scene::Step{};ride.riding=true;
            xr.follow(ride);r.frame();STAGE(pulls()==0);STAGE(pushes()==0);
            xr.follow(window);r.frame();
            key(4);STAGE(pulls()==0);key(4);
            xr.simulatedKeys[0]=false;r.frame();STAGE(pulls()==0);STAGE(xr.windowWaits());xr.simulatedKeys[0]=true;r.frame();r.frame();
            pause();
            cabin.ignition.raise();cabin.ignition.reboot();r.frame();
            STAGE(cabin.starting() && cabin.ignition.powered && xr.windowWaits() && noise(30)==0 && cabin.starting());
            xr.follow(play);r.frame();
            STAGE(cabin.starting() && pulls()==1 && cabin.starting());  // while it comes up
            pause();
            STAGE(cabin.starting() && !xr.pad() && noise(10)==0);
            xr.follow(window);
            for(frames=0;cabin.starting() && frames<600;++frames) r.frame();
            STAGE(!cabin.starting() && !xr.windowWaits() && !xr.powerless() && !xr.disarmed());
            xr.follow(play);r.frame();
            for(int i=0;i<3;++i) r.frame();
            STAGE(xr.pad() && noise(60)>30);                            // the AC is his
            xr.follow(onward);r.frame();
            // The friends are still in their film (BACKLOG 203). In a cold cabin SYSTEM is answered, the switches stay up, and nothing
            // that is asked of the starter counts, neither while they are awaited nor when it is held on to the end of it.
            // The lamps as the picture before this has them: what the drawing makes of startLamp() is part of it.
            const auto lamps=[&](float at){for(int k=0;k<Ignition::switches;++k) if(cabin.lampDrawn(k)!=at) return false;return true;};
            const auto idle=[&](int n){bool still=true;for(int i=0;i<n;++i){r.frame();still&=cabin.starting() && !cabin.ignition.powered && !xr.handsFollow();}return still;};
            const auto starter=[&](float d){                            // the finger of the right hand, that far into its stroke
                const Vec from{.2f,.6f,0};
                static Vec tip;
                if(d<-.07f){away();r.frame();r.frame();tip=cabin.previewFinger(1);}
                r.reach(1,plus(from,minus(plus(Ignition::buttons[Ignition::Starter],scale(Ignition::push[Ignition::Starter],d)),tip)),0);r.frame();
            };
            const auto pushStarter=[&]{for(float d=-.08f;d<.018f;d+=.004f) starter(d);};
            starthold::set(true);
            xr.follow(cold);xr.follow(play);r.frame();r.frame();
            STAGE(dark() && !xr.pad() && xr.powerless() && xr.awaits() && lamps(Cockpit::faint));
            STAGE(pulls()==1);STAGE(pushes()==1);
            pause();
            STAGE(!xr.pad() && noise(60)==0 && dark());
            for(const bool z:{false,true}){
                const auto set=[&](bool on){if(z) xr.simulatedStartKey=on;else xr.simulatedPad.wButtons=on?XINPUT_GAMEPAD_A:0;};
                set(true);STAGE(idle(20));set(false);STAGE(idle(40) && dark());
            }
            cabin.startWithoutHands();STAGE(dark());
            cabin.ignition.raise();
            bool out=true;
            for(int i=0;i<60;++i){r.frame();for(double t=0;t<1;t+=.05) out&=cabin.ignition.starterLamp(t)==0;}
            STAGE(out && lamps(1) && cabin.ignition.ready() && !cabin.ignition.startEnabled);
            pushStarter();
            STAGE(idle(10));
            starthold::set(false);STAGE(idle(40) && cabin.ignition.startEnabled && !xr.awaits());     // still on it
            out=false;
            for(double t=0;t<1;t+=.05) out|=cabin.ignition.starterLamp(t)>.9f;
            STAGE(out);
            pushStarter();
            STAGE(cabin.ignition.powered && cabin.starting());
            away();
            for(frames=0;cabin.starting() && frames<600;++frames) r.frame();
            for(int i=0;i<3;++i) r.frame();
            STAGE(xr.pad() && noise(60)>30);
            // A, held from the wait into the time after it. Then a new press.
            starthold::set(true);
            xr.follow(cold);xr.follow(play);r.frame();r.frame();
            xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;STAGE(idle(20));
            starthold::set(false);
            r.frame();STAGE(cabin.gathered>0 && cabin.gathered<1 && !lamps(Cockpit::faint) && !lamps(.22f));    // the red comes up
            STAGE(idle(90) && dark() && lamps(.22f));
            xr.simulatedPad.wButtons=0;r.frame();r.frame();
            xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;r.frame();xr.simulatedPad.wButtons=0;r.frame();
            STAGE(xr.handsFollow());
            for(frames=0;(!cabin.ignition.powered || cabin.starting()) && frames<900;++frames) r.frame();
            STAGE(frames<900);
            // An AC that has its power from the first picture on: it neither moves nor shoots, its menu opens, and the hands work that.
            starthold::set(true);
            xr.follow(onward);r.frame();r.frame();
            STAGE(!cabin.starting() && xr.awaits() && !xr.powerless() && lamps(-.36f));
            STAGE(noise(90)==0);STAGE(pulls()==1);STAGE(pushes()==1);
            xr.menus(true,true);r.frame();r.frame();
            STAGE(!xr.awaits());
            hand[1].primary=true;r.frame();r.frame();
            STAGE(xr.pad() && xr.pad()->wButtons==XINPUT_GAMEPAD_A);
            hand[1].primary=false;r.frame();r.frame();
            xr.menus(false);r.frame();r.frame();
            STAGE(xr.awaits() && noise(30)==0);
            // A stick that leans when the last friend is there: first back to the middle.
            for(int i=0;i<2;++i) r.at(i,grips[i],0);
            r.frame();
            for(int i=0;i<2;++i) r.at(i,grips[i],1);
            r.frame();r.frame();
            for(int i=0;i<2;++i){r.at(i,plus(grips[i],{.05f,0,.05f}),1);r.lean(i,{.05f,0,.05f});}
            r.frame();r.frame();
            STAGE(cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            starthold::set(false);
            bool quiet=true;
            for(int i=0;i<30;++i){r.frame();const auto p=xr.pad();quiet&=p && !p->sThumbLX && !p->sThumbLY && !p->sThumbRX && !p->sThumbRY;}
            STAGE(quiet && !xr.awaits() && lamps(1));
            away();
            STAGE(noise(60)>30);
            xr.follow(onward);r.frame();
        }
        // Alone. The hands keep the sticks they hold when the AC goes down, and let go when they open. Nothing comes back but the
        // lamp. The menu of the game is worked in the dark: not by what is pressed in the first two seconds, nor by what is held then.
        if(!power){
            xr.simulateHands(true);
            for(int i=0;i<2;++i) r.at(i,grips[i],0);
            r.frame();
            for(int i=0;i<2;++i) r.at(i,grips[i],1);
            r.frame();r.frame();
            STAGE(cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            cabin.alone=cabin.inputPaused=true;cabin.liveDamage=2;r.frame();
            STAGE(cabin.emergency.phase==Phase::Blackout && cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            xr.menus(true,true);
            hand[1].primary=true;r.frame();r.frame();
            STAGE(!xr.pad());
            predicted+=2'000'000'000;r.frame();r.frame();
            STAGE(xr.pad() && !xr.pad()->wButtons);            // held since the dark
            hand[1].primary=false;r.frame();r.frame();
            hand[1].primary=true;r.frame();r.frame();
            STAGE(xr.pad() && xr.pad()->wButtons==XINPUT_GAMEPAD_A);
            hand[1].primary=false;r.frame();r.frame();
            STAGE(xr.pad() && !xr.pad()->wButtons);
            STAGE(cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            r.at(0,grips[0],0);r.frame();
            STAGE(!cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            predicted+=40'000'000'000;r.frame();
            STAGE(cabin.emergency.phase==Phase::Blackout && cabin.ignition.asleep==(1u<<Ignition::switches)-1 && cabin.ignition.ready());
            for(int k=0;k<Ignition::switches;++k) STAGE(cabin.emergency.lampOf(k,predicted,true)==0);
            STAGE(cabin.emergency.supply(predicted)==1 && cabin.damageState()==2);
            xr.menus(false);
            cabin.liveDamage=0;cabin.alone=cabin.inputPaused=false;
            for(frames=0;(cabin.emergency.phase!=Phase::Normal || cabin.starting()) && frames<900;++frames) r.frame();
            STAGE(frames>100 && frames<900 && !cabin.levers.side[1].latched);      // back again: a fresh grip
            away();
        }
        // REBOOT, the pilot's own (BACKLOG 145). Whatever the hands do, before the starter and until the picture stands: the game gets
        // nothing of it but the way to its menu, and there he has his hands.
        if(power){
            xr.simulateHands(true);
            const auto silent=[&]{
                const auto p=xr.pad();
                return !p || (!(p->wButtons&~XINPUT_GAMEPAD_START) && !p->bLeftTrigger && !p->bRightTrigger && !p->sThumbLX && !p->sThumbLY &&
                              !p->sThumbRX && !p->sThumbRY);
            };
            const auto fight=[&](int n){            // both sticks over and back, every finger at work
                unsigned heard=0;
                for(int i=0;i<n;++i){
                    const float s=std::sin(float(i)*.21f),c=std::cos(float(i)*.13f);
                    for(int h=0;h<2;++h){
                        r.at(h,plus(grips[h],{.05f*s,0,.05f*c}),1);r.lean(h,{.05f*s,0,.05f*c});
                        hand[h].primary=i%7<3;
                    }
                    r.frame();
                    heard+=!silent();
                }
                for(auto& h:hand) h.primary=false;
                return heard;
            };
            xr.follow(onward);r.frame();
            for(int i=0;i<2;++i) r.at(i,grips[i],0);
            r.frame();
            for(int i=0;i<2;++i) r.at(i,grips[i],1);
            r.frame();r.frame();
            STAGE(xr.pad() && cabin.levers.side[0].latched && cabin.levers.side[1].latched);
            STAGE(fight(60)>30);                    // the AC runs: they are heard
            for(int round=0;round<2;++round){
                cabin.cutPower();
                STAGE(cabin.starting() && xr.powerless());          // at once, for the player's own pad as well
                if(round) cabin.cut.seconds=4;                      // the first four seconds were looked at once
                STAGE(fight(round?40:400)==0);
                STAGE(xr.powerless() && cabin.starting() && !cabin.ignition.powered && cabin.cut.lit());
                if constexpr(kRests<Cockpit>) STAGE(pulls()==1);    // the way home is open
                // The menu of the game: seen, worked by the hands, and the dark goes on after it.
                const float was=cabin.cut.seconds;
                xr.menus(true);r.frame();r.frame();
                STAGE(!xr.powerless());
                hand[1].primary=false;r.frame();r.frame();
                if constexpr(kRests<Cockpit>){
                    hand[1].primary=true;r.frame();r.frame();
                    STAGE(xr.pad() && xr.pad()->wButtons==XINPUT_GAMEPAD_A);
                    hand[1].primary=false;r.frame();r.frame();
                }
                STAGE(cabin.cut.seconds-was<.1f);
                xr.menus(false);r.frame();r.frame();
                STAGE(xr.powerless() && cabin.cut.on && fight(30)==0);
                // The mission asks in the dark (choice_pad.hpp), in real time. A thumb of either hand answers, and that is all that goes
                // out: both sticks are pushed and both weapons fired all the while.
                if constexpr(kRests<Cockpit>){
                    constexpr WORD sides=XINPUT_GAMEPAD_DPAD_LEFT|XINPUT_GAMEPAD_DPAD_RIGHT;
                    struct Said{WORD given{};unsigned more{};};
                    const auto wait=[&](DWORD ms){
                        Said s;
                        const auto end=GetTickCount64()+ms;
                        for(int n=0;n<4 || GetTickCount64()<end;++n){
                            r.frame();
                            auto p=xr.pad().value_or(XINPUT_GAMEPAD{});
                            s.given|=p.wButtons&sides;
                            p.wButtons&=WORD(~sides);
                            s.more+=p.wButtons || p.bLeftTrigger || p.bRightTrigger || p.sThumbLX || p.sThumbLY || p.sThumbRX || p.sThumbRY;
                        }
                        return s;
                    };
                    for(int i=0;i<2;++i){
                        const bool left=i==round;
                        for(int h=0;h<2;++h){r.at(h,plus(grips[h],{.05f,0,.05f}),1);r.lean(h,{.05f,0,.05f});hand[h].trigger=1;hand[h].primary=true;}
                        hand[i].stick={left?-1.f:1.f,0};r.frame();
                        xr.question(true);
                        auto said=wait(60);
                        STAGE(!said.given && !said.more && xr.questioned() && !xr.powerless());      // held since before; his own pad may answer
                        hand[i].stick={};said=wait(620);
                        STAGE(!said.given && !said.more);
                        hand[i].stick={left?-1.f:1.f,0};said=wait(150);
                        STAGE(said.given==(left?XINPUT_GAMEPAD_DPAD_LEFT:XINPUT_GAMEPAD_DPAD_RIGHT) && !said.more);
                        xr.question(false);r.frame();r.frame();said=wait(40);
                        STAGE(!said.given && !said.more && !xr.questioned() && xr.powerless());
                        hand[i].stick={};
                        for(auto& h:hand){h.trigger=0;h.primary=false;}
                        wait(70);
                    }
                    STAGE(cabin.cut.on && !cabin.ignition.powered && fight(30)==0);
                }
                // The controllers are given up and taken again (F11).
                key(4);STAGE(silent());key(4);r.frame();r.frame();
                STAGE(cabin.cut.on && silent());
                if constexpr(kRests<Cockpit>) STAGE(pulls()==1);
                // The gamepad: what was down before the bar was full does not count.
                xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;
                cabin.cut.seconds=12.9f;
                for(int i=0;i<60;++i) r.frame();
                STAGE(cabin.cut.ready() && !cabin.ignition.powered && xr.powerless());
                const auto sounds=xr.powerUps(),colds=xr.coldStarts();
                xr.simulatedPad.wButtons=0;r.frame();r.frame();
                xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;r.frame();
                STAGE(cabin.ignition.powered && cabin.starting() && xr.powerless());
                xr.simulatedPad.wButtons=0;
                unsigned heard=0;
                for(frames=0;cabin.starting() && frames<600;++frames) heard+=fight(1);
                STAGE(!heard && frames>100 && frames<300 && !cabin.cut.on && !xr.powerless() && xr.powerUps()==sounds+1 && xr.coldStarts()==colds);
                for(int i=0;i<2;++i) r.at(i,grips[i],0);
                r.frame();
                for(int i=0;i<2;++i) r.at(i,grips[i],1);
                r.frame();r.frame();
                STAGE(xr.pad() && fight(60)>30);    // and the AC is the pilot's again
            }
            // The next mission, out of the middle of it: as every one.
            if constexpr(kSettles<Cockpit>){
                cabin.cutPower();fight(20);
                xr.follow(cold);
                for(int i=0;i<30;++i) r.frame();
                STAGE(!cabin.cut.on && cabin.starting() && !cabin.ignition.powered && !cabin.ignition.ready() && !xr.powerless());
                xr.follow(onward);r.frame();
                STAGE(!cabin.starting() && cabin.ignition.powered);
            }
            // Home by the pause menu: from the load on it is an ordinary cabin.
            cabin.cutPower();fight(20);
            xr.menus(true);r.frame();r.frame();
            xr.leaves();r.frame();
            STAGE(!cabin.cut.on && !cabin.starting() && cabin.ignition.powered && !xr.powerless());
            xr.menus(false);r.frame();
            away();
        }
        if(xr.pad()) key(4);
        STAGE(!xr.pad());
    }
    if(power){
        ervr::LogShutdown();
        if(wrong){std::cerr<<"down scene: "<<wrong<<" things wrong with REBOOT\n";return false;}
        std::cout<<"PASS down scene: REBOOT, the pilot's own\n";
        return true;
    }

    // In the dark, and in the picture of the emergency camera.
    if constexpr(!kSettles<Cockpit>) std::cout<<"down scene: the next sortie is left out, no Cockpit::sortie()\n";
    else for(const double lies:{2.,13.}){
        // The next mission begins cold: it stays dark until a hand is at the switches, and nothing comes up by itself.
        xr.follow(onward);r.frame();
        shutDown(r,cabin,lies);ends(cabin);
        xr.follow(cold);
        bool waits=true,normal=true;
        for(int i=0;i<150;++i){
            r.frame();
            waits&=cabin.starting() && !cabin.ignition.powered && !cabin.ignition.ready();
            normal&=cabin.damageState()!=2;
        }
        STAGE(waits);STAGE(normal);
        // One that begins with the AC up: no black, and no second start.
        xr.follow(onward);r.frame();
        shutDown(r,cabin,lies);ends(cabin);
        xr.follow(onward);r.frame();
        STAGE(cabin.damageState()!=2 && !cabin.starting() && cabin.ignition.powered);
        for(int i=0;i<150 && cabin.emergency.phase!=Phase::Normal;++i) r.frame();
    }
    // Shot down before the cold start was done: dark at once, the switches stay down, and the hands of the restart are heard
    // (Display::submittedSeat asks for a cabin that is not starting). Then the ordinary short start.
    xr.follow(cold);
    for(int i=0;i<30;++i) r.frame();
    STAGE(cabin.starting() && !cabin.ignition.powered);
    cabin.liveDamage=2;r.frame();
    STAGE(cabin.emergency.phase==Phase::Blackout && !cabin.starting() && !cabin.ignition.ready());
    predicted+=13'000'000'000;r.frame();
    STAGE(cabin.emergency.phase==Phase::Camera && !cabin.starting());
    cabin.liveDamage=0;frames=0;
    while(cabin.emergency.phase!=Phase::Normal && frames<200){r.frame();++frames;}
    STAGE(cabin.starting() && cabin.ignition.powered && cabin.ignition.ready());
    while(cabin.starting() && frames<600){r.frame();++frames;}
    STAGE(!cabin.starting());
    // Nobody is woken by the clock or by a hit (BACKLOG 161), so an AC can go down in a cabin that was never started. With a squad: the
    // emergency camera, the meter, and at 100 % one new press of A or Z. The hands put all eight up and push the starter.
    // 30 pictures a second from here on: a software renderer draws them.
    constexpr scene::Step play{scene::Edge::none,false,true};
    period=33'333'333;
    for(const bool z:{false,true}){
        const auto set=[&](bool on){if(z) xr.simulatedStartKey=on;else xr.simulatedPad.wButtons=on?XINPUT_GAMEPAD_A:0;};
        xr.follow(cold);xr.follow(play);
        for(int i=0;i<10;++i) r.frame();
        STAGE(cabin.starting() && !cabin.ignition.powered && xr.powerless() && xr.disarmed());
        cabin.inputPaused=true;cabin.liveDamage=2;r.frame();
        STAGE(cabin.emergency.phase==Phase::Blackout && !cabin.starting() && !cabin.ignition.ready() && !xr.powerless() && xr.disarmed());
        predicted+=13'000'000'000;r.frame();
        STAGE(cabin.emergency.phase==Phase::Camera);
        cabin.reboot.active=true;cabin.reboot.progress=.5f;
        for(int i=0;i<4;++i) r.frame();
        set(true);
        bool still=true;
        const auto rest=[&](int n){for(int i=0;i<n;++i){predicted+=960'000'000;r.frame();still&=!xr.handsFollow() && !cabin.ignition.ready() && cabin.emergency.phase==Phase::Camera && xr.disarmed();}};
        rest(8);
        cabin.reboot.ready=true;cabin.reboot.progress=1;    // the button has been down since before: not that press
        rest(8);set(false);rest(75);       // more than the minute after which it once came up by itself
        STAGE(still);
        set(true);r.frame();set(false);
        // How far the finger is on the starter's face, along its stroke, and beside it.
        const auto onStarter=[&]{
            const Vec way=Ignition::push[Ignition::Starter],off=minus(cabin.drawnFinger(1),Ignition::buttons[Ignition::Starter]);
            const float in=off.x*way.x+off.y*way.y+off.z*way.z;
            const Vec beside=minus(off,scale(way,in));
            return in>-.004f && std::hypot(beside.x,beside.y,beside.z)<.008f;
        };
        int n=1;
        bool early=false;
        for(;n<200 && !onStarter();++n){r.frame();early|=onStarter() && !cabin.ignition.ready();}
        std::cout<<"down in the dark, "<<(z?"Z":"A")<<": the starter "<<n<<" pictures after the press\n";
        STAGE(n<150 && !early && cabin.ignition.ready() && xr.handsFollow());
        cabin.reboot.queued=true;r.frame();
        const auto sounds=xr.powerUps(),colds=xr.coldStarts();
        cabin.liveDamage=0;cabin.inputPaused=false;cabin.reboot={};
        for(n=0;(cabin.emergency.phase!=Phase::Normal || cabin.starting()) && n<400;++n){r.frame();STAGE(xr.disarmed() || !cabin.starting());}
        STAGE(n<400 && cabin.ignition.powered && xr.powerUps()==sounds+1 && xr.coldStarts()==colds);
        for(n=0;n<20;++n) r.frame();
        STAGE(!xr.powerless() && !xr.disarmed() && !xr.handsFollow());
    }
    // Alone: nothing comes back, the menu of the game is worked by the hands, and the mission begins again as dark as before.
    xr.simulateHands(true);                             // F11 above had switched them off
    xr.follow(cold);xr.follow(play);
    for(int i=0;i<10;++i) r.frame();
    cabin.alone=cabin.inputPaused=true;cabin.liveDamage=2;r.frame();
    predicted+=40'000'000'000;r.frame();
    STAGE(cabin.emergency.phase==Phase::Blackout && !cabin.starting() && !xr.powerless() && xr.disarmed());
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;for(int i=0;i<20;++i) r.frame();xr.simulatedPad={};r.frame();
    STAGE(cabin.emergency.phase==Phase::Blackout && !cabin.ignition.ready() && !xr.handsFollow());
    xr.menus(true);
    for(int i=0;i<4;++i) r.frame();
    STAGE(!xr.powerless());
    hand[1].primary=true;r.frame();r.frame();
    STAGE(xr.pad() && xr.pad()->wButtons==XINPUT_GAMEPAD_A);
    hand[1].primary=false;r.frame();r.frame();
    xr.menus(false);xr.leaves();
    cabin.liveDamage=0;cabin.alone=cabin.inputPaused=false;
    predicted+=30'000'000'000;
    xr.follow(cold);xr.follow(play);
    for(int i=0;i<50;++i) r.frame();
    STAGE(cabin.starting() && !cabin.ignition.powered && !cabin.ignition.ready() && cabin.damageState()!=2 && xr.powerless() && xr.disarmed());
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;r.frame();xr.simulatedPad={};
    for(frames=0;(!cabin.ignition.powered || cabin.starting()) && frames<500;++frames) r.frame();
    STAGE(frames<500 && !xr.powerless() && !xr.disarmed());
    ervr::LogShutdown();
    if(wrong){std::cerr<<"down scene: "<<wrong<<" things left over from the last sortie\n";return false;}
    std::cout<<"PASS down scene: a restart, and the next sortie after a shutdown\n";
    return true;
}
// What is seen on the panel of the HUD over a cabin that is dark, in the headset (Display::hudStands).
bool panels(const std::wstring& mesh,const std::filesystem::path& dir){
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();
    ComPtr<ID3D12Resource> back,black,white;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=d.Height=256;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&back))));
    for(auto* t:{std::addressof(black),std::addressof(white)}) CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,nullptr,IID_PPV_ARGS(t->GetAddressOf()))));
    const ervr::Dx12Frame f{dev.Get(),queue.Get(),back.Get(),256,256,DXGI_FORMAT_R8G8B8A8_UNORM};
    const ervr::HudFrame hud{true,black.Get(),white.Get(),f.format,256,256};
    ervr::LogInit((dir/L"panel.log").wstring(),ervr::LogLevel::Info);
    for(auto& i:images) i.Reset();
    allocated=0;inFrame=false;eventState=XR_SESSION_STATE_READY;period=33'333'333;
    head={{.2f,1.1f,-.3f},0};
    Display xr;
    CHECK(xr.open(f,true,mesh) && xr.hudEnabled());
    xr.simulatedSeat(dir/L"AC6VR.seat.ini");
    auto& cabin=const_cast<Cockpit&>(xr.cabin());
    Seat seat;
    const auto seen=[&](int frames){
        int n=0;
        for(int i=0;i<frames;++i){
            const auto t=xr.start(1);
            CHECK(t);
            if(t->recenter) seat.recenter();
            Limits limits;
            limits.home=t->home;
            const auto pair=seat.locate(t->time,{},t->eyes,1,limits);
            CHECK(pair && xr.copy(f,*pair,0) && xr.copy(f,*pair,1) && xr.copyHud(f,hud));
            const auto s=xr.shown(*pair,0);
            CHECK(s);
            n+=s->panel!=nullptr;
            CHECK(xr.finish(&*pair));
        }
        return n;
    };
    constexpr scene::Step play{scene::Edge::none,false,true};
    constexpr scene::Step window{.play=true,.window=true};
    xr.simulatedIgnition(true);
    xr.follow(onward);
    STAGE(seen(3)==3);                                      // the picture stands: the HUD
    xr.follow(cold);
    auto open=scene::Step{};open.riding=open.opening=true;
    xr.follow(open);xr.menus(true,false);STAGE(seen(3)==0); // the opening of a sortie
    xr.menus(true,true);STAGE(seen(3)==0);
    xr.menus(false);xr.follow(play);STAGE(cabin.starting() && seen(3)==0);
    xr.menus(true,false);STAGE(seen(3)==0);                 // no menu of the player's
    xr.menus(true,true);STAGE(seen(3)==3);                  // the pause menu, whoever has opened it
    xr.menus(false);STAGE(seen(3)==0);
    xr.follow(window);STAGE(seen(3)==0 && xr.windowWaits());
    xr.showWindow();STAGE(seen(3)==3 && !xr.windowWaits() && cabin.starting());
    xr.follow(play);STAGE(seen(3)==0);
    xr.follow(window);STAGE(seen(3)==0 && xr.windowWaits());   // the next one waits again
    cabin.ignition.raise();cabin.ignition.reboot();
    int dark=0,n=0;
    for(;cabin.starting() && n<400;++n) dark+=seen(1)!=0 && cabin.starting();
    STAGE(n>20 && n<400 && !dark && seen(3)==3 && !xr.windowWaits());
    xr.follow(play);STAGE(seen(2)==2);
    cabin.liveDamage=2;STAGE(seen(3)==0);
    // Shot down, and no menu yet (page_wait.hpp): nothing. The page of the game: that. The pause menu waits for nothing.
    xr.awaitsPage(true);xr.menus(true,false);STAGE(seen(30)==0);
    xr.awaitsPage(false);STAGE(seen(3)==3);
    xr.menus(false);STAGE(seen(3)==0);
    xr.menus(true,true);STAGE(seen(3)==3);
    // The whole squad: the same, also when the shutdown itself is no longer told. Its host gets the page.
    xr.menus(false);cabin.reboot.lost=true;cabin.liveDamage=0;xr.awaitsPage(true);STAGE(seen(3)==0);
    xr.menus(true,false);STAGE(seen(30)==0);
    xr.awaitsPage(false);STAGE(seen(3)==3);
    cabin.reboot.obeys=true;STAGE(seen(3)==0);
    cabin.reboot={};cabin.liveDamage=2;xr.menus(false);STAGE(seen(3)==0);
    xr.menus(true,true);STAGE(seen(3)==3);
    xr.menus(false);STAGE(seen(3)==0);
    cabin.liveDamage=0;
    for(n=0;(cabin.emergency.phase!=Phase::Normal || cabin.starting()) && n<400;++n) seen(1);
    STAGE(n<400 && seen(120)==120);                        // up, and the instruments as well, some three seconds later
    // Cold, but not for a sortie: the menus of the garage are not to be seen behind its start.
    xr.follow({});xr.leaves();xr.simulatedIgnition(false);xr.simulatedIgnition(true);
    STAGE(cabin.starting());
    xr.menus(true,true);STAGE(seen(3)==0);
    xr.menus(true,false);STAGE(cabin.starting() && seen(3)==0);
    ervr::LogShutdown();
    if(wrong){std::cerr<<"down scene: "<<wrong<<" things wrong on the panel of a dark cabin\n";return false;}
    std::cout<<"PASS down scene: the panel over a dark cabin\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    const bool power=argc==4 && std::wstring_view(argv[3])==L"power";
    if(argc!=3 && !power){std::cerr<<"usage: coop_down_scene_test <cockpit.ac6mesh> <scratch dir> [power]\n";return 2;}
    return scenes(argv[1],argv[2],power) && (power || panels(argv[1],argv[2]))?0:1;
}
