// The sticks of a cabin whose power is not on yet (BACKLOG 108): they can be held and moved, the hands go along, and nothing
// of it reaches the game. The real Display and Cockpit on the scripted OpenXR runtime of seat_runtime.cpp. No headset, no game.
//
//   start_sticks_test <cockpit.ac6mesh> <scratch dir> [options]
// options: the body and the way to hold, as VR MENU changes them (F7 and F10 are not for players).
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain
#include "player_keys.hpp"

namespace {
// The hands as they are drawn. Cockpit keeps them to itself, and an explicit instantiation may name what is private.
using Hands=GlovePose[2];
const Hands& drawn(const Cockpit&);
template<Hands Cockpit::*Member> struct Look {friend const Hands& drawn(const Cockpit& c){return c.*Member;}};
template struct Look<&Cockpit::poses>;

using scene::Edge;
constexpr scene::Step sortie{Edge::none,true,false},nothing{};
// The starter, pushed by nobody that is seen: the hands stay where they are. The picture is the short one.
void starter(const Cockpit& cabin){auto& i=const_cast<Cockpit&>(cabin).ignition;i.raise();i.reboot();}
Rot leaning{0,0,0,1};       // of the cabin, under PITCH LOCK
void frame(Run& r){
    auto t=r.xr.start(1);
    CHECK(t);
    if(t->recenter) r.seat.recenter();
    Limits limits;
    limits.home=t->home;
    limits.tilt=leaning;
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
bool still(const std::optional<XINPUT_GAMEPAD>& p){
    return p && !p->sThumbLX && !p->sThumbLY && !p->sThumbRX && !p->sThumbRY && !p->bLeftTrigger && !p->bRightTrigger && !p->wButtons;
}
bool sticks(const std::wstring& mesh,const std::filesystem::path& dir,bool chosen){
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
    ervr::LogInit((dir/L"sticks.log").wstring(),ervr::LogLevel::Info);
    head={{.2f,1.1f,-.3f},0};
    viewchoice::detail::values()[viewchoice::PitchLock]=1;      // the lever down from the first picture on, as a new player has it (186, tests/pitch_lever.cpp)
    Display xr;
    CHECK(xr.open(f,false,mesh));
    xr.simulatedSeat(dir/L"AC6VR.seat.ini");
    xr.simulateHands(true);
    Run r{xr,f};
    const auto& cabin=xr.cabin();
    const Vec free_[2]{{-.2f,.75f,0},{.2f,.75f,0}};
    const auto away=[&](float pressure=0){for(int i=0;i<2;++i) r.reach(i,free_[i],pressure);};
    const auto grab=[&](float pressure,Vec off={}){for(int i=0;i<2;++i){r.at(i,plus(grips[i],off),pressure);r.lean(i,off,cabin.levers.side[i].twist);}};
    const auto held=[&]{return cabin.levers.side[0].latched && cabin.levers.side[1].latched;};
    const auto shutNow=[&]{return forceGrip?.5f:.9f;};
    const auto buttons=[&](bool on){for(auto& h:hand){h.trigger=on?1.f:0.f;h.primary=h.secondary=on;}};
    if(chosen){
        CHECK(cabin.hasPilot() && xr.settings().there[options::Body] && xr.settings().there[options::Toggle]);
        const auto squeezed=[&]{       // once, and the hands open again
            away();frame(r);frame(r);grab(0);frame(r);grab(shutNow());frame(r);frame(r);
            CHECK(held());
            grab(0);frame(r);frame(r);
            return held();
        };
        CHECK(xr.change(options::Toggle,0) && !cabin.levers.toggle && xr.settings().on[options::Toggle]==0 && !squeezed());
        CHECK(xr.change(options::Toggle,1) && cabin.levers.toggle && xr.settings().on[options::Toggle]==1 && squeezed());
        CHECK(xr.change(options::Toggle,0) && !cabin.levers.toggle && !squeezed());
        for(const int on:{0,1,0,1}) CHECK(xr.change(options::Body,on) && cabin.showPilot==(on!=0) && xr.settings().on[options::Body]==on);
        for(const auto* name:{L"AC6VR_HMD_RECORD",L"AC6VR_TRIAL_KEYS"}){
            CHECK(!playerkeys::check() && SetEnvironmentVariableW(name,L"1") && playerkeys::check() && SetEnvironmentVariableW(name,nullptr));
        }
        ervr::LogShutdown();
        std::cout<<"PASS the body and the way to hold, from VR MENU\n";
        return true;
    }
    // PITCH LOCK: a closed hand moves it, and neither the stick above it nor the lever of the seat takes that hand (BACKLOG 114).
    const auto lever=[&](float shut){
        auto& setting=viewchoice::detail::values()[viewchoice::PitchLock];
        for(const int i:{1,0}){
            HandInput h{};
            h.tracked=h.oriented=true;h.hold=handhold::of({},i);
            constexpr XrPosef seat{{0,0,0,1},{0,0,0}};
            GlovePose g;
            g.update(h,seat);
            const Vec mid=minus(PitchGrip::between(g,i),h.inSeat(seat));       // from the controller to where its hand takes hold
            const auto put=[&](float angle,Vec d,float pressure){
                r.at(i,plus(minus(PitchGrip::middle(angle),mid),d),pressure);
                frame(r);
                if(const int on=xr.pitchPut();on>=0) setting=on;
                CHECK(!cabin.levers.side[i].latched && cabin.seat.owner!=i);
            };
            const auto on=[&]{const auto& glove=drawn(cabin)[i];return cabin.gripPick.pitch==i && glove.actuator[3]<0 &&
                [&](Vec v){return dot(v,v)<1e-8f;}(minus(PitchGrip::between(glove,i),PitchGrip::middle(cabin.pitchLever.angle())));};
            away();setting=1;frame(r);frame(r);
            CHECK(cabin.pitchLever.locked && cabin.pitchLever.angle()==0);
            for(int k=0;k<20;++k) put(0,{0,.03f*std::sin(k*.7f),.02f*std::cos(k*.9f)},0);
            CHECK(setting==1 && cabin.gripPick.pitch<0 && cabin.pitchLever.angle()==0);     // touched
            put(0,{},0);put(0,{},shut);
            CHECK(on() && cabin.pitchLever.angle()==0);
            for(int k=1;k<=12;++k){put(0,{0,.005f*k,0},shut);CHECK(on());}
            CHECK(setting==0 && cabin.pitchLever.angle()==PitchLever::over);
            put(0,{0,.06f,0},0);frame(r);
            CHECK(setting==0 && cabin.gripPick.pitch<0 && cabin.pitchLever.angle()==PitchLever::over && drawn(cabin)[i].actuator[3]==0);
            put(PitchLever::over,{},0);put(PitchLever::over,{},shut);
            CHECK(on());
            for(int k=1;k<=12;++k){put(PitchLever::over,{0,-.005f*k,0},shut);CHECK(on());}
            CHECK(setting==1 && cabin.pitchLever.angle()==0);
            // On to the stick with the hand still closed, and back: it keeps the lever, or has nothing.
            r.at(i,grips[i],shut);frame(r);
            CHECK(!cabin.levers.side[i].latched);
            away();frame(r);
        }
    };
    away();frame(r);frame(r);
    CHECK(xr.pad() && still(xr.pad()));
    press(r,6);
    CHECK(cabin.starting() && !cabin.ignition.powered);

    // Twice: the first sortie of all, and one that comes while the hands have been live. A force sensor, and the travel of a grip.
    for(int round=0;round<2;++round){
        forceGrip=!round;
        const float shut=forceGrip?.5f:.9f;
        away();buttons(false);frame(r);
        xr.follow(sortie);frame(r);frame(r);
        CHECK(cabin.starting() && !cabin.ignition.powered && !xr.pad());
        // Held, moved about, all of it, and not a word to the game.
        grab(0);frame(r);grab(shut);frame(r);
        CHECK(held());
        float furthest=0,along=0;
        Vec upright[2];
        for(int i=0;i<2;++i) upright[i]=drawn(cabin)[i].basis.position;
        for(int k=0;k<24;++k){
            const float a=k*.5f;
            grab(shut,{.05f*std::sin(a),0,.05f*std::cos(a)});
            buttons(k%6<3);
            xr.follow(nothing);frame(r);
            CHECK(held() && !xr.pad());
            for(int i=0;i<2;++i){
                const auto& glove=drawn(cabin)[i];
                CHECK(glove.visible && glove.actuator[3]>0);                        // the hand is on the stick
                const Vec way=minus(glove.basis.position,upright[i]);
                along=std::max(along,std::sqrt(dot(way,way)));
                const auto lean=cabin.levers.side[i].lean();
                furthest=std::max(furthest,std::hypot(lean.x,lean.y));              // which goes along
            }
        }
        CHECK(furthest>.4f && along>.01f);
        // Taken a little beside its middle. The controller lies flat here, so the fingertip is over the switches behind the right stick.
        for(const Vec off:{Vec{},Vec{.03f,0,0},Vec{-.03f,0,0},Vec{0,0,.03f},Vec{0,0,-.03f}}){
            grab(0);frame(r);grab(shut,off);frame(r);
            if(!held()) std::cerr<<"not held: "<<off.x<<" "<<off.z<<" beside\n";
            CHECK(held() && !xr.pad());
        }
        // However the controller is held: none of these hands is at a switch.
        for(int i=0;i<2;++i) for(const float up:{0.f,25.f,50.f,75.f}) for(const Vec off:{Vec{},Vec{.03f,0,0},Vec{-.03f,0,0},Vec{0,0,.03f},Vec{0,0,-.03f}}){
            HandInput h{};
            h.tracked=h.oriented=true;h.hold=handhold::of({},i);
            const float half=up*.0087266463f;
            h.rotation={std::sin(half),0,0,std::cos(half)};
            h.position=plus(Camera{}.fromXR(minus(plus(grips[i],off),eyePoint)),{0,0,2});
            CHECK(!Cockpit::atSwitch(h,XrPosef{{0,0,0,1},{0,0,0}},i));
        }
        lever(shut);
        // Let go and taken again, as often as one likes.
        grab(0);frame(r);CHECK(!cabin.levers.side[0].latched && !cabin.levers.side[1].latched);
        grab(shut);frame(r);CHECK(held());

        // A closed fist with the finger out works the switches beside the stick, and does not take hold of it.
        for(const int k:{int(Ignition::BattLeft),int(Ignition::BattLeft)+1,int(Ignition::BattRight),int(Ignition::Starter)}){
            const int i=1;
            HandInput h{};
            h.tracked=h.oriented=true;h.hold=handhold::of({},i);
            constexpr XrPosef seat{{0,0,0,1},{0,0,0}};
            GlovePose g;
            g.update(h,seat);
            g.index=.15f;
            const Vec tip=minus(Ignition::fingertip(g,i),h.inSeat(seat));    // from the grip pose, which reach() places
            const Vec to=minus(Ignition::buttons[k],tip);
            const Vec d=minus(to,grips[i]);
            if(k==Ignition::BattLeft) CHECK(dot(d,d)<.15f*.15f);        // near enough to the stick to be mistaken for a grip
            away();frame(r);
            for(int n=0;n<14;++n){
                r.at(i,plus(to,scale(Ignition::push[k],-.05f+.006f*n)),n<3?0:shut);
                frame(r);
                CHECK(!cabin.levers.side[i].latched);
            }
            if(k!=Ignition::Starter) CHECK(cabin.ignition.travel[k]==1);
            // Back to the stick with the fist still closed: not yet. Opened and closed there: yes.
            r.at(i,grips[i],shut);frame(r);CHECK(!cabin.levers.side[i].latched);
            r.at(i,grips[i],0);frame(r);r.at(i,grips[i],shut);frame(r);CHECK(cabin.levers.side[i].latched);
        }

        // The power comes while both sticks are held over, a trigger pulled only after they were taken.
        grab(0);buttons(false);frame(r);grab(shut);frame(r);
        const Vec over{.05f,0,.06f};
        grab(shut,over);buttons(true);frame(r);
        CHECK(held() && !xr.pad());
        starter(cabin);
        CHECK(cabin.ignition.powered);
        int wait=0;
        while(cabin.starting() && wait<300){frame(r);++wait;CHECK(held() && (cabin.starting()?!xr.pad():true));}
        CHECK(!cabin.starting() && wait>100);
        for(int k=0;k<6;++k){
            frame(r);
            CHECK(held());                      // nobody's hand comes off
            CHECK(!xr.pad() || still(xr.pad()));   // and nobody walks, turns or fires
        }
        CHECK(xr.pad() && xr.leverOutput());
        CHECK(std::hypot(cabin.levers.side[0].axis.x,cabin.levers.side[0].axis.y)>.5f);    // they do stand over
        // Back in the middle they are the sticks of the AC, and so is a trigger that was let go.
        grab(shut);frame(r);frame(r);
        CHECK(held() && xr.pad() && !xr.pad()->bLeftTrigger && !xr.pad()->bRightTrigger);
        buttons(false);frame(r);
        grab(shut,over);buttons(true);frame(r);frame(r);
        {
            const auto p=xr.pad();
            CHECK(p && p->sThumbLX>9000 && p->sThumbLY>9000 && p->sThumbRX>9000 && p->bLeftTrigger==255 && p->bRightTrigger==255);
        }
        buttons(false);lever(shut);
        // Taken anew after the start: at once, as ever.
        buttons(false);grab(0);frame(r);grab(shut);frame(r);grab(shut,over);frame(r);
        CHECK(held() && xr.pad()->sThumbLY>9000);
        // A real hand slides on a stick that gives it nothing to feel: 4 cm to the side by the time the power is on. Left alone it does
        // nothing. Pushed ahead from there the AC walks, though the stick never comes through the middle; twisted, it turns.
        for(const bool twist:{false,true}){
            away();buttons(false);frame(r);
            CHECK(xr.change(options::StickTurn,twist));
            xr.follow(sortie);frame(r);
            CHECK(cabin.starting());
            grab(0);frame(r);grab(shut);frame(r);
            const Vec aside{.04f,0,0};
            grab(shut,aside);frame(r);
            starter(cabin);
            for(int n=0;cabin.starting() && n<300;++n) frame(r);
            for(int k=0;k<6;++k) frame(r);
            CHECK(!cabin.starting() && held() && still(xr.pad()));
            for(int k=1;k<=6;++k){grab(shut,plus(aside,{0,0,.01f*k}));frame(r);}
            CHECK(held() && xr.pad() && xr.pad()->sThumbLY>15000 && std::abs(int(xr.pad()->sThumbRY))>15000);
            away();frame(r);
        }
        CHECK(xr.change(options::StickTurn,false));
        std::cout<<"PASS "<<(round?"grip travel, live since the last sortie":"force, the first sortie")<<"\n";
    }
    // The cabin leans with the AC, the pilot does not (BACKLOG 177). What the game gets is of the hands alone: the same with a cabin that is thrown about. Then
    // both hands take hold where the sticks are seen, and where they are when nothing leans.
    {
        const auto turned=[](float pitch,float roll){
            const float a=pitch*.0087266463f,b=roll*.0087266463f;
            return after(Rot{std::sin(a),0,0,std::cos(a)},Rot{0,0,std::sin(b),std::cos(b)});
        };
        const auto fly=[&](bool thrown){
            std::vector<XINPUT_GAMEPAD> got;
            leaning={0,0,0,1};
            away();buttons(false);frame(r);frame(r);
            grab(0);frame(r);grab(shutNow());frame(r);
            CHECK(held());
            for(int k=0;k<70;++k){
                const float a=k*.17f;
                if(k>=20) grab(shutNow(),{.05f*std::sin(a),.01f*std::sin(2*a),.06f*std::cos(a)});
                buttons(k>30 && k%14<5);
                leaning=thrown?k%9<4?turned(45*std::sin(a),30*std::cos(1.3f*a)):turned(-45*std::cos(a),0):Rot{0,0,0,1};
                frame(r);
                CHECK(held() && xr.pad());
                got.push_back(*xr.pad());
            }
            buttons(false);
            return got;
        };
        const auto one=fly(false),again=fly(false),thrown=fly(true);
        const auto same=[](const auto& a,const auto& b){return a.size()==b.size() && !std::memcmp(a.data(),b.data(),a.size()*sizeof a[0]);};
        CHECK(same(one,again));                 // else this says nothing
        CHECK(same(one,thrown));
        CHECK(std::any_of(one.begin(),one.end(),[](const auto& p){return p.sThumbLY>20000 && p.bRightTrigger==0;}) && std::any_of(one.begin(),one.end(),[](const auto& p){return p.bRightTrigger==255;}));
        for(const float pitch:{-45.f,-20.f,20.f,45.f}) for(const float roll:{-30.f,0.f,30.f}) for(const bool looks:{false,true}){
            leaning=turned(pitch,roll);
            away();frame(r);frame(r);
            for(const float pressure:{0.f,0.f,shutNow()}){
                grab(pressure);
                if(looks) for(int i=0;i<2;++i){     // to where the leaning cabin has carried them
                    const XrPosef a=Pair::shifted(r.panel,xr.seat().position),b=Pair::shifted(Pair::leaned(r.panel,leaning),xr.seat().position);
                    hand[i].position=plus(b.position,rotate(b.orientation,rotate(inverse(a.orientation),minus(hand[i].position,a.position))));
                }
                frame(r);
            }
            CHECK(held() && cabin.seat.owner<0 && cabin.eject.owner<0 && still(xr.pad()));
            // They let go: the gloves are back at the hands within a quarter of a second, and work nothing on the way.
            for(int i=0;i<2;++i) hand[i].pressure=0;
            for(int k=0;k<4;++k){frame(r);CHECK(!cabin.levers.side[0].latched && !cabin.levers.side[1].latched && still(xr.pad()));}
        }
        leaning={0,0,0,1};
        away();frame(r);
        std::cout<<"PASS a cabin that leans\n";
    }
    ervr::LogShutdown();
    std::cout<<"PASS sticks before the start\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    const bool chosen=argc==4 && !wcscmp(argv[3],L"options");
    if(argc!=3 && !chosen){std::cerr<<"usage: start_sticks_test <cockpit.ac6mesh> <scratch dir> [options]\n";return 2;}
    return sticks(argv[1],argv[2],chosen)?0:1;
}
