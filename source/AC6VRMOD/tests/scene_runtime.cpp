// What the game's state asks of the cabin (scene_step.hpp), through the real Display and
// Cockpit on the scripted OpenXR runtime of seat_runtime.cpp: cinema on and off at a cut,
// a cold cabin at every sortie, and the one press that starts it. No headset, no game.
//
//   scene_runtime_test <cockpit.ac6mesh> <scratch dir>
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain

namespace {
using scene::Edge;
constexpr scene::Step cut{Edge::on,false,false},cutOver{Edge::off,false,false},
                      sortie{Edge::none,true,false},onward{Edge::none,true,false,false},play{Edge::none,false,true},nothing{};      // `play`: the AC is the player's
// The starter, pushed by nobody that is seen: the hands stay where they are. The picture is the short one.
void starter(const Cockpit& cabin){auto& i=const_cast<Cockpit&>(cabin).ignition;i.raise();i.reboot();}
// Run::frame with the game's own framing, which the camera hook adds and the cinema frame needs.
void frame(Run& r,bool riding=false){
    auto t=r.xr.start(1);
    CHECK(t && t->cinema==r.xr.cinemaActive() && t->riding==riding);
    if(t->recenter) r.seat.recenter();
    Limits limits;
    limits.home=t->home;
    r.pair=r.seat.locate(t->time,{},t->eyes,1,limits);
    CHECK(r.pair);
    r.pair->gameFov=1;
    r.pair->gameAspect=1.77778f;
    CHECK(r.xr.copy(r.f,*r.pair,0) && r.xr.copy(r.f,*r.pair,1) && r.xr.finish(&*r.pair));
    r.panel=r.pair->panel;
}
void press(Run& r,int key){
    r.xr.simulatedKeys[key]=true;frame(r);
    r.xr.simulatedKeys[key]=false;frame(r);
}
// Seconds of the scripted 90 Hz until the cabin is up, or 0.
float powerUp(Run& r){
    for(int i=1;i<=300;++i){
        frame(r);
        if(!r.xr.cabin().starting()) return i/90.f;
    }
    return 0;
}
// The two rules of cabin_ride.hpp without a device.
void rideRules(){
    CabinRide a;
    a.step(.1f,true);CHECK(a.outside==0);          // no cutscene
    a.on=true;
    a.step(.1f,false);CHECK(a.outside==0);         // started: nothing to add
    float last=0;
    for(int i=0;i<30;++i){a.step(1/90.f,true);CHECK(a.shown()>=last && a.shown()-last<.06f);last=a.shown();}
    CHECK(a.outside==1 && a.shown()==1);
    a.step(0,true);CHECK(a.outside==1);            // a pair without a time
    a.on=false;
    for(int i=0;i<13;++i) a.step(1/90.f,true);
    CHECK(a.outside>.4f && a.outside<.6f);
    for(int i=0;i<20;++i) a.step(1/90.f,true);
    CHECK(a.shown()==0);
    a.on=a.dark=true;                              // the opening of a sortie: a cabin before its start stays as it is
    for(int i=0;i<60;++i){a.step(1/90.f,true);CHECK(a.outside==0);}
    CHECK(!a.writes(true) && a.writes(false));     // started: what the game writes is seen
    a.dark=false;CHECK(a.writes(true) && a.writes(false));
    a.on=false;CHECK(!a.writes(true) && !a.writes(false));
    // Two copies, a second apart; the older one is always one to two seconds old.
    std::int64_t at[2]{};
    CHECK(KeptHud::older(at)==-1 && KeptHud::due(at,0)==-1);
    constexpr std::int64_t second=KeptHud::every,frame=second/90;
    int taken=0;
    for(std::int64_t now=second;now<20*second;now+=frame){
        if(const int k=KeptHud::due(at,now);k>=0){CHECK(k!=KeptHud::older(at) || (at[0] && at[1]));at[k]=now;++taken;}
        const auto age=now-at[KeptHud::older(at)];
        CHECK(age<=2*second+2*frame && (now<3*second || age>=second));
    }
    CHECK(taken>=18 && taken<=20);
    // The pause: the newer copy when it is surely from before it, else the one before that.
    constexpr std::int64_t ms=1'000'000;
    const std::int64_t both[2]{5000*ms,6000*ms},one[2]{6000*ms,0},none[2]{};
    CHECK(KeptHud::before(both,6900*ms)==1 && KeptHud::before(both,6150*ms)==1 && KeptHud::before(both,6149*ms)==0 && KeptHud::before(both,6000*ms)==0);
    CHECK(KeptHud::before(one,6900*ms)==0 && KeptHud::before(one,6010*ms)==0 && KeptHud::before(none,6900*ms)==-1);
    PageHold p;
    CHECK(p.step(false,1000*ms)==0 && p.step(true,1010*ms)==1010*ms && p.step(true,1010*ms)==1010*ms && p.step(true,9000*ms)==1010*ms);
    CHECK(p.step(false,9010*ms)==1010*ms && p.step(false,9300*ms)==1010*ms && p.step(false,9310*ms)==0 && p.step(false,9320*ms)==0);
    CHECK(p.step(true,9400*ms)==9400*ms && p.step(false,9410*ms)==9400*ms && p.step(true,9500*ms)==9400*ms && p.step(false,9900*ms)==9400*ms);     // open again at once: still the picture from before
    CHECK(p.step(false,100*ms)==0);                                                                                                             // another clock
}
bool scenes(const std::wstring& mesh,const std::filesystem::path& dir){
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
    rideRules();
    ervr::LogInit((dir/L"scene.log").wstring(),ervr::LogLevel::Info);
    head={{.2f,1.1f,-.3f},0};
    Display xr;
    CHECK(xr.open(f,false,mesh));
    xr.simulatedSeat(dir/L"AC6VR.seat.ini");
    Run r{xr,f};
    const auto away=[&]{r.reach(0,{-.2f,.6f,0},0);r.reach(1,{.2f,.6f,0},0);};
    away();frame(r);away();frame(r);
    const auto& cabin=xr.cabin();
    press(r,4);                                   // F11
    CHECK(xr.pad() && !cabin.starting() && !xr.cinemaActive());

    // Hands on the levers. A load drops single pairs: the hands stay on them, and hold again at once.
    // After a longer gap nothing goes to the game any more until the levers are live again, but a closed hand is still on its stick:
    // only a hand that opens lets go (BACKLOG 137). One frame of a flat screen, or F11, lets everything go, and then a hand that never
    // opened takes nothing.
    const auto grab=[&](float pressure){for(int i=0;i<2;++i) r.at(i,grips[i],pressure);};
    const auto miss=[&](int frames){for(int i=0;i<frames;++i){CHECK(xr.start(1) && !xr.finish(nullptr));}};
    const auto held=[&]{return cabin.levers.side[0].latched && cabin.levers.side[1].latched;};
    const auto loose=[&]{return !cabin.levers.side[0].latched && !cabin.levers.side[1].latched;};
    grab(0);frame(r);grab(1);frame(r);
    CHECK(held() && xr.pad());
    for(int gap:{1,3,10}){
        miss(gap);
        CHECK(held() && xr.leverOutput());
        frame(r);
        CHECK(held() && xr.pad());
    }
    miss(40);
    CHECK(held() && !xr.leverOutput() && !xr.pad());
    frame(r);frame(r);
    CHECK(held() && !xr.leverOutput() && !xr.pad());
    // Opened while nobody saw it, it has let go; and the other one has not.
    r.at(0,grips[0],0);miss(40);
    CHECK(!xr.leverOutput() && !xr.pad());
    frame(r);
    CHECK(!cabin.levers.side[0].latched && cabin.levers.side[1].latched && !xr.leverOutput() && !xr.pad());
    grab(1);frame(r);
    CHECK(held() && !xr.pad());
    press(r,4);
    CHECK(xr.pad() && loose());
    frame(r);frame(r);
    CHECK(xr.pad() && loose());
    // As in the game, where the levers go live by themselves: closed hands fly on after the gap, without a fresh grip.
    xr.simulateHands(true);
    grab(0);frame(r);grab(1);frame(r);
    CHECK(held() && xr.pad());
    miss(40);
    CHECK(held() && !xr.leverOutput() && !xr.pad());
    frame(r);frame(r);
    CHECK(held() && xr.leverOutput() && xr.pad());
    xr.simulateHands(false);
    grab(0);frame(r);grab(1);frame(r);
    CHECK(held() && xr.pad());
    CHECK(xr.start(1) && !xr.finish(nullptr,&f));
    CHECK(loose() && !xr.leverOutput() && !xr.pad());
    frame(r);press(r,4);
    CHECK(loose() && xr.pad());
    grab(0);frame(r);grab(1);frame(r);
    CHECK(held());
    away();frame(r);
    CHECK(loose() && xr.pad());
    std::cout<<"PASS levers through 1, 3, 10 and 40 lost pairs, silent after 40, let go by an open hand, F11 and a flat screen\n";

    // A cut: the cinema frame, no input. After it the same controls, still armed.
    xr.follow(nothing);xr.follow(cutOver);
    CHECK(xr.pad() && !xr.cinemaActive());
    xr.follow(cut);
    CHECK(xr.cinemaActive() && !xr.pad());
    for(int i=0;i<5;++i){xr.follow(nothing);frame(r);}
    CHECK(xr.cinemaActive());
    xr.follow(cutOver);
    CHECK(!xr.cinemaActive());
    frame(r);
    CHECK(xr.pad());
    // F4 inside a cut wins, and the end of the cut does not turn it round.
    xr.follow(cut);frame(r);press(r,8);
    CHECK(!xr.cinemaActive());
    xr.follow(cutOver);frame(r);
    CHECK(!xr.cinemaActive());
    press(r,4);                                   // F4 had disarmed
    CHECK(xr.pad());

    // A cutscene seen from the seat: the cabin stays, the hands move, the levers let go and nothing reaches the game.
    // After it the same controls, still armed, but only with a fresh grip.
    {
        auto ride=nothing;
        ride.riding=true;
        away();frame(r);grab(0);frame(r);grab(1);frame(r);
        CHECK(held() && xr.pad());
        xr.follow(ride);
        CHECK(!xr.cinemaActive() && !xr.pad() && loose());
        for(int i=0;i<5;++i){xr.follow(ride);frame(r,true);}
        CHECK(!xr.cinemaActive() && !xr.pad() && xr.leverOutput() && !cabin.starting());
        xr.follow(nothing);
        frame(r);
        CHECK(xr.pad() && loose());
        away();frame(r);grab(0);frame(r);grab(1);frame(r);
        CHECK(held() && xr.pad());
        away();frame(r);
        // Into one without the own AC and back: cinema, then the seat again.
        xr.follow(ride);frame(r,true);
        xr.follow(cut);frame(r);
        CHECK(xr.cinemaActive());
        auto back=ride;
        back.cinema=Edge::off;
        xr.follow(back);frame(r,true);
        CHECK(!xr.cinemaActive() && !xr.pad());
        xr.follow(nothing);frame(r);
        CHECK(xr.pad());
        // The seat ring, which opens the menu, rests as well; a hand still on it has to let go first.
        const auto ring=[&]{
            r.reach(0,ringAt(xr),0);frame(r,cabin.ride.on);frame(r,cabin.ride.on);
            r.reach(0,ringAt(xr),1);frame(r,cabin.ride.on);
            return cabin.eject.owner==0;
        };
        CHECK(ring());
        xr.follow(ride);frame(r,true);
        CHECK(cabin.eject.owner<0);
        CHECK(!ring());
        xr.follow(nothing);frame(r);
        CHECK(cabin.eject.owner<0 && ring());
        away();frame(r);
        std::cout<<"PASS a cutscene from the seat\n";
    }

    // The cold start is the user's choice (F6 or the launcher): off, a sortie changes nothing.
    CHECK(!cabin.ignitionEnabled());
    const auto free=[&]{        // AC6VR_STARTUP=0: weapons and controls are the player's from the first picture on, and A and Z are the game's
        for(int i=0;i<60;++i){
            const_cast<Cockpit&>(cabin).liveDamage=i%9==0;
            xr.simulatedPad.wButtons=i/10%2?XINPUT_GAMEPAD_A:0;
            xr.simulatedStartKey=i/15%2;
            xr.follow(play);frame(r);
            CHECK(!cabin.starting() && !xr.powerless() && !xr.disarmed() && !xr.handsFollow() && xr.pad());
        }
        const_cast<Cockpit&>(cabin).liveDamage=0;
        xr.simulatedPad={};xr.simulatedStartKey=false;
        frame(r);
    };
    xr.follow(sortie);
    CHECK(!cabin.starting() && !xr.powerless() && !xr.disarmed());
    free();
    std::cout<<"PASS no procedure, nothing held back\n";
    // On: dark by F6 itself. Not a sortie: nothing of the game is held back.
    press(r,6);
    CHECK(cabin.ignitionEnabled() && cabin.starting() && !xr.pad());
    xr.follow(play);
    CHECK(powerUp(r)==0 && !cabin.ignition.powered && !xr.powerless() && !xr.disarmed());

    // A sortie: dark, and dark it stays (BACKLOG 161). Not the time, not hits, not the A or the trigger of a VR controller, whether one
    // has ever been seen or not, and whoever played last.
    {
        float& handless=const_cast<Cockpit&>(cabin).handless;      // what Display::track() says of the controllers
        const float before=handless;
        const auto rate=period;
        for(const float hands:{-1.f,0.f,70.f}) for(const bool pads:{false,true}){
            xr.follow(sortie);
            handless=hands;
            xr.simulatedPadPlays=pads;
            period=100'000'000;
            for(int i=0;i<70;++i){             // seven seconds each. Ten minutes: start_press_test, ac6_scene_test
                xr.follow(play);
                for(auto& h:hand){h.primary=i/2%2;h.trigger=i/3%2?1.f:0.f;}
                const_cast<Cockpit&>(cabin).liveDamage=i%9==0;
                frame(r);
                CHECK(cabin.starting() && !cabin.ignition.powered && !xr.pad() && xr.powerless() && xr.disarmed());
                CHECK(std::ranges::all_of(cabin.ignition.travel,[](float v){return v==0;}));
            }
            for(auto& h:hand){h.primary=false;h.trigger=0;}
            const_cast<Cockpit&>(cabin).liveDamage=0;
        }
        period=rate;
        xr.simulatedPadPlays=false;
        handless=before;
        std::cout<<"PASS nothing starts it by itself\n";
    }
    // One press of A on the gamepad, or of Z: the pilot's hands do all of it, also for a player who has VR controllers in his.
    // 30 pictures a second: a software renderer draws them.
    const auto quick=period;
    period=33'333'333;
    for(const bool z:{false,true}){
        const auto set=[&](bool on){if(z) xr.simulatedStartKey=on;else xr.simulatedPad.wButtons=on?XINPUT_GAMEPAD_A:0;};
        const auto dark=[&](int n){for(int i=0;i<n;++i){frame(r);CHECK(cabin.starting() && !cabin.ignition.powered && !xr.handsFollow());}};
        // Down since the scene before: not that press. In the menu: neither, and not the one that closes it.
        set(true);xr.follow(nothing);xr.follow(sortie);frame(r);
        xr.follow(play);dark(40);
        set(false);dark(3);
        xr.menus(true);dark(2);
        CHECK(!xr.powerless() && xr.disarmed());        // the menu has its buttons
        set(true);dark(2);
        xr.menus(false);dark(30);
        set(false);dark(20);
        CHECK(xr.powerless());
        // A tutorial window waits until the cabin is up: nobody sees it before (BACKLOG 197). Asked for by START or SYSTEM it is seen,
        // and then it is closed with a button: it gets that, and the cabin does not take it. No weapon answers all the same.
        auto window=play;
        window.window=true;
        xr.follow(window);dark(20);
        CHECK(xr.powerless() && xr.disarmed() && xr.windowWaits());
        xr.showWindow();dark(20);
        CHECK(!xr.powerless() && xr.disarmed() && !xr.windowWaits());
        set(true);dark(3);
        xr.follow(play);dark(20);
        CHECK(xr.powerless() && !xr.windowWaits());
        set(false);dark(20);
        // The next one is not asked for: the press is the cabin's, which starts as it does without a window. At the end that is seen.
        if(z) xr.follow(window);
        dark(20);
        CHECK(xr.powerless() && xr.windowWaits()==z);
        set(true);frame(r);set(false);
        CHECK(xr.handsFollow());
        int n=1;
        for(;!cabin.ignition.powered && n<200;++n){
            if(n==14){                                  // the menu in the middle of it: the hands wait
                const auto at=std::to_array(cabin.ignition.travel);
                xr.menus(true);for(int i=0;i<20;++i) frame(r);
                CHECK(!cabin.ignition.powered && !xr.handsFollow() && std::ranges::count(cabin.ignition.travel,1.f)>=std::ranges::count(at,1.f));
                xr.menus(false);
            }
            frame(r);
            CHECK(cabin.ignition.powered || (xr.powerless() && xr.disarmed()));
        }
        std::cout<<(z?"Z":"A")<<": the starter "<<n/30.f<<" s after the press\n";
        CHECK(cabin.ignition.powered && cabin.ignition.ready() && n<150);
        // Nothing for the AC before the picture stands, and then the hands are the player's own again.
        for(n=0;cabin.starting() && n<400;++n){CHECK(xr.powerless() && xr.disarmed() && !xr.pad());frame(r);}
        CHECK(!cabin.starting() && n>33 && !xr.powerless() && !xr.disarmed() && !xr.handsFollow() && !xr.windowWaits());
        for(n=0;n<20;++n){frame(r);CHECK(!xr.handsFollow());}
        xr.follow(play);
        // It runs: the same button is the game's.
        set(true);for(n=0;n<20;++n){frame(r);CHECK(!xr.handsFollow() && !xr.powerless() && !cabin.starting());}
        set(false);frame(r);
    }
    {   // The hands do not get to the switches: after six seconds without them.
        auto& hidden=const_cast<Cockpit&>(cabin);
        period=100'000'000;
        xr.follow(sortie);xr.follow(play);
        for(int i=0;i<8;++i) frame(r);
        xr.simulatedPad.wButtons=XINPUT_GAMEPAD_A;frame(r);xr.simulatedPad={};
        const auto sounds=xr.powerUps(),colds=xr.coldStarts();
        int n=1;
        for(;!cabin.ignition.powered && n<100;++n){for(float& v:hidden.ignition.travel) v=0;frame(r);}
        CHECK(cabin.ignition.powered && n>58 && n<64);
        for(n=0;cabin.starting() && n<200;++n) frame(r);
        CHECK(!cabin.starting() && cabin.ignition.ready());
        for(n=0;n<30;++n) frame(r);
        CHECK(xr.powerUps()==sounds+1 && xr.coldStarts()==colds+1);        // the sound of the start: once
        period=quick;
    }
    // Home from a dark cabin: the garage has its buttons.
    xr.follow(sortie);xr.follow(play);frame(r);
    CHECK(xr.powerless() && xr.disarmed());
    xr.follow(nothing);xr.leaves();
    CHECK(cabin.starting() && !xr.powerless() && !xr.disarmed());
    xr.follow(play);CHECK(!xr.powerless());
    xr.follow(sortie);starter(cabin);
    CHECK(powerUp(r)>0);
    std::cout<<"PASS one press starts the cabin\n";

    // The way into the mission is a cutscene: the monitor of the cold cabin shows it, everything else waits for the
    // starter. After it the monitor is dark again.
    {
        auto ride=nothing;
        ride.riding=true;
        xr.follow(sortie);frame(r);
        CHECK(cabin.ride.outside==0);
        xr.follow(ride);
        for(int i=0;i<40;++i) frame(r,true);
        CHECK(cabin.ride.outside==1 && cabin.starting() && !cabin.ignition.powered && !xr.pad());
        xr.follow(nothing);
        for(int i=0;i<40;++i) frame(r);
        CHECK(cabin.ride.outside==0 && cabin.starting());
        // An open left hand goes to a switch of the start and through its stroke, then away.
        const auto stroke=[&](int k,const scene::Step& s){
            const Vec from{-.2f,.6f,0};
            r.reach(0,from,0);
            for(int i=0;i<3;++i){xr.follow(s);frame(r,s.riding);}
            const Vec tip=cabin.previewFinger(0);
            for(float d=-.08f;d<.03f;d+=.004f){
                r.reach(0,plus(from,minus(plus(Ignition::buttons[k],scale(Ignition::push[k],d)),tip)),0);
                xr.follow(s);frame(r,s.riding);
            }
            r.reach(0,from,0);
            for(int i=0;i<3;++i){xr.follow(s);frame(r,s.riding);}
            return cabin.ignition.travel[k];
        };
        // The opening of a sortie: dark all through, but its start may begin at once, and the next cutscene is shown again.
        auto open=ride;
        open.opening=true;
        xr.follow(open);
        for(int i=0;i<40;++i){frame(r,true);CHECK(cabin.ride.outside==0 && cabin.starting() && !cabin.ignition.powered);}
        CHECK(stroke(Ignition::TabPilot,open)==1);
        for(int i=0;i<40;++i){xr.follow(ride);frame(r,true);}   // straight on into a cutscene of the story
        CHECK(cabin.ride.outside==1);
        for(int i=0;i<40;++i){xr.follow(open);frame(r,true);}
        CHECK(cabin.ride.outside==0);
        xr.follow(nothing);
        for(int i=0;i<40;++i){frame(r);CHECK(cabin.ride.outside==0);}
        xr.follow(ride);
        for(int i=0;i<40;++i) frame(r,true);
        CHECK(cabin.ride.outside==1);
        CHECK(stroke(Ignition::TabRight,ride)==0);
        xr.follow(nothing);
        for(int i=0;i<40;++i) frame(r);
        CHECK(stroke(Ignition::TabRight,nothing)==1);
        // Started while it runs: the start has its own picture.
        xr.follow(ride);
        for(int i=0;i<40;++i) frame(r,true);
        starter(cabin);
        CHECK(cabin.ignition.powered);
        int left=0;
        while(cabin.starting() && left<300){frame(r,true);++left;}
        CHECK(!cabin.starting() && cabin.ride.outside==0);
        xr.follow(nothing);frame(r);
        std::cout<<"PASS a cutscene over a cold cabin\n";
    }

    // Armed in the last mission: silent while dark, live again as soon as the cabin is up.
    if(!xr.pad()) press(r,4);
    CHECK(xr.pad());
    xr.follow(sortie);frame(r);
    CHECK(cabin.starting() && !xr.pad());
    starter(cabin);
    CHECK(powerUp(r)>0 && xr.pad());

    // F6 in a dark sortie skips it. The next sortie then asks for nothing.
    xr.follow(sortie);frame(r);press(r,6);
    CHECK(!cabin.ignitionEnabled() && !cabin.starting());
    CHECK(!xr.powerless() && !xr.disarmed());
    if(!xr.pad()) press(r,4);
    xr.follow(play);frame(r);xr.follow(sortie);frame(r);
    CHECK(!cabin.starting());
    free();

    // A cut over a dark cabin, then the cabin as it was: still dark, still this sortie's.
    press(r,6);
    xr.follow(sortie);frame(r);
    xr.follow(cut);frame(r);
    CHECK(xr.cinemaActive());
    xr.follow(cutOver);frame(r);
    CHECK(cabin.starting() && !cabin.ignition.powered);
    starter(cabin);
    CHECK(powerUp(r)>0);
    // The mission goes on (a retry, the next area): the cabin stays up and the pad armed.
    if(!xr.pad()) press(r,4);
    CHECK(xr.pad());
    xr.follow(onward);frame(r);
    CHECK(cabin.ignitionEnabled() && !cabin.starting() && cabin.ignition.powered && xr.pad());
    xr.follow(play);frame(r);
    CHECK(!cabin.starting() && xr.pad() && !xr.powerless() && !xr.disarmed());     // it began with the power on: nothing is held back
    // Taken out in the dark, before the switches were done: up as well, and the next one is dark again.
    xr.follow(sortie);frame(r);
    CHECK(cabin.starting());
    xr.follow(onward);frame(r);
    CHECK(!cabin.starting() && cabin.ignition.ready());
    xr.follow(sortie);frame(r);
    CHECK(cabin.starting() && !cabin.ignition.powered);
    ervr::LogShutdown();
    std::cout<<"PASS scene runtime: cuts, F4, cold sorties, emergency, F6, a cut over a cold cabin\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::cerr<<"usage: scene_runtime_test <cockpit.ac6mesh> <scratch dir>\n";return 2;}
    return scenes(argv[1],argv[2])?0:1;
}
