// The side decks that go with the hands (BACKLOG 141), through the real Display and Cockpit on the scripted OpenXR runtime of
// seat_runtime.cpp: the lever at the lower left, the sticks that take their decks along, what stands on them where it is seen, nothing
// to the game meanwhile, and the same places after the next start. No headset, no game.
//
//   deck_hands_test <cockpit.ac6mesh> <scratch dir>
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain

namespace {
// The hands as they are drawn. Cockpit keeps them to itself, and an explicit instantiation may name what is private.
using Hands=GlovePose[2];
const Hands& drawn(const Cockpit&);
template<Hands Cockpit::*Member> struct Look {friend const Hands& drawn(const Cockpit& c){return c.*Member;}};
template struct Look<&Cockpit::poses>;

using scene::Edge;
constexpr scene::Step sortie{Edge::none,true,false};
constexpr XrPosef seat0{{0,0,0,1},{0,0,0}};
void frame(Run& r){
    auto t=r.xr.start(1);
    CHECK(t);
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
void frames(Run& r,int n){while(n--) frame(r);}
bool still(const std::optional<XINPUT_GAMEPAD>& p){
    return p && !p->sThumbLX && !p->sThumbLY && !p->sThumbRX && !p->sThumbRY && !p->bLeftTrigger && !p->bRightTrigger && !p->wButtons;
}
// Before the eyes: a glove further off than an arm is long is not shown, and its fingers are not laid.
HandInput open(int i){HandInput h{};h.tracked=h.oriented=true;h.hold=handhold::of({},i);h.position={0,-.3f,1.6f};return h;}
// From the controller to where its hand takes hold of something, and to the tip of its index finger.
Vec palm(int i){const auto h=open(i);GlovePose g;g.update(h,seat0);return minus(PitchGrip::between(g,i),h.inSeat(seat0));}
Vec finger(int i){const auto h=open(i);GlovePose g;g.update(h,seat0);return minus(Ignition::fingertip(g,i),h.inSeat(seat0));}
Vec wrist(int i){const auto h=open(i);GlovePose g;g.update(h,seat0);return minus(g.basis.position,h.inSeat(seat0));}
bool about(float a,float b,float by=.0015f){if(std::abs(a-b)<=by) return true;std::cerr<<a<<" is not "<<b<<"\n";return false;}

#define CHECK_(c) check((c),#c,__LINE__)
struct Desk {
    Run r;
    const Cockpit& cabin;
    float shut;
    static constexpr Vec free_[2]{{-.16f,.80f,0},{.16f,.80f,0}};
    Desk(Display& x,const ervr::Dx12Frame& f):r{x,f},cabin(x.cabin()),shut(forceGrip?.5f:.9f){}
    void away(){for(int i=0;i<2;++i) r.reach(i,free_[i],0);frame(r);}
    // At the lever as it would stand with that angle.
    void lever(int i,float angle,float pressure,Vec d={}){
        r.at(i,plus(minus(DeckLever::turned(DeckLever::knob,angle),palm(i)),d),pressure);
        frame(r);
    }
    bool hasLever(int i) const {
        const Vec d=minus(PitchGrip::between(drawn(cabin)[i],i),cabin.deckLever.tip());
        return cabin.deckPick.hand==i && !cabin.levers.side[i].latched && cabin.seat.owner!=i && dot(d,d)<1e-8f;
    }
    void put(int i,bool on){
        const float a=on?0:DeckLever::over,b=on?DeckLever::over:0;
        lever(i,a,0);lever(i,a,shut);
        CHECK_(hasLever(i));
        for(int k=1;k<=10;++k){lever(i,a+(b-a)*k*.1f,shut);CHECK_(hasLever(i));}
        frames(r,12);
        lever(i,b,0);
        CHECK_(cabin.deckLever.on==on && cabin.deckPick.hand<0 && cabin.deckLever.angle()==b);
        r.reach(i,free_[i],0);frame(r);
    }
    void stick(int i,Vec d,float pressure){r.at(i,plus(plus(grips[i],{cabin.decks.off[i],0,0}),d),pressure);r.lean(i,d,cabin.levers.side[i].twist);frame(r);}
    bool good=true;
    void check(bool c,const char* what,int line){if(!c && good){good=false;std::cerr<<"deck_hands line "<<line<<": "<<what<<"\n";}}
};
// All that is wrong is told, up to two dozen: one run takes minutes.
int wrong{};
#define D(c) do{const bool ok_=bool(c);if(!ok_ || !d.good){if(!ok_) std::cerr<<"deck_hands line "<<__LINE__<<": "<<#c<<"\n";d.good=true;if(++wrong>=24) return false;}}while(0)

bool decks(const std::wstring& mesh,const std::filesystem::path& dir){
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();
    ComPtr<ID3D12Resource> back;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;desc.Width=desc.Height=256;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&back))));
    const ervr::Dx12Frame f{dev.Get(),queue.Get(),back.Get(),256,256,DXGI_FORMAT_R8G8B8A8_UNORM};
    std::filesystem::create_directories(dir);
    const auto file=dir/L"AC6VR.decks.ini";
    std::filesystem::remove(file);std::filesystem::remove(dir/L"AC6VR.seat.ini");
    ervr::LogInit((dir/L"decks.log").wstring(),ervr::LogLevel::Info);
    float kept[2]{};
    Vec stood[4][7]{};      // of each purge rocker: how far beside the real hand it was drawn over the stock deck, on the same way down
    float worst=0;
    // Two starts of the game: a force sensor, then the travel of a grip.
    for(int start=0;start<2;++start){
        forceGrip=!start;
        for(auto& i:images) i.Reset();
        allocated=0;inFrame=false;
        eventState=XR_SESSION_STATE_READY;
        head={{.2f,1.1f,-.3f},0};
        hand[0]=hand[1]={};
        Display xr;
        CHECK(xr.open(f,false,mesh));
        xr.simulatedSeat(dir/L"AC6VR.seat.ini");
        xr.simulatedDecks(file);
        xr.simulateHands(true);
        Desk d{xr,f};
        const auto& cabin=d.cabin;
        const auto& off=cabin.decks.off;
        const float shut=d.shut;
        d.away();d.away();
        D(cabin.deckMapped && xr.pad() && still(xr.pad()) && !cabin.adjusting());
        D(about(off[0],kept[0]) && about(off[1],kept[1]));
        // Fingers and an open hand about the lever move nothing.
        for(int i=0;i<2;++i){
            for(int k=0;k<24;++k) d.lever(i,0,0,{.03f*std::sin(k*.7f),.03f*std::cos(k*.5f),.04f*std::sin(k*.9f)});
            D(cabin.deckLever.angle()==0 && cabin.deckPick.hand<0);
            d.away();
        }
        // Locked, a stick is a stick: it leans, and its deck stays.
        const float before[2]{off[0],off[1]};
        for(int i=0;i<2;++i){d.stick(i,{},0);d.stick(i,{},shut);for(int k=0;k<6;++k) d.stick(i,{.008f*k,0,.008f*k},shut);}
        D(cabin.levers.side[0].latched && cabin.levers.side[1].latched && xr.pad()->sThumbLY>9000 && xr.pad()->sThumbLX>9000);
        D(off[0]==before[0] && off[1]==before[1]);
        d.away();
        // The purge rockers: under the finger where they are seen, and nothing at the old place. The hand comes straight down from where
        // nothing is in its way. The stick and the wall hold it up on the last of it, and that goes with the deck: `way` is how far
        // the hand is drawn from the real one at each of these places.
        static constexpr float deeps[]{-.050f,-.030f,-.015f,-.004f,.006f,.012f,-.050f};
        static constexpr AuxSwitches::Slot rockers[]{AuxSwitches::LeftArm,AuxSwitches::RightArm,AuxSwitches::LeftShoulder,AuxSwitches::RightShoulder};
        Vec way[std::size(deeps)]{};
        bool clear=false;           // above, the hand is drawn where it is
        std::string told;
        const auto over=[&](int i,Vec at,Vec push,auto&& hit){
            bool any=false;
            char line[400];
            told.clear();
            const Vec off_=minus(wrist(i),finger(i));
            const auto go=[&](float deep){
                const Vec tip=plus(at,scale(push,deep));
                d.r.at(i,minus(tip,finger(i)),0);
                frame(d.r);
                return minus(drawn(cabin)[i].basis.position,plus(tip,off_));
            };
            clear=false;
            for(int k=0;k<60 && !clear;++k){const Vec w=go(-.200f);clear=k>2 && dot(w,w)<.0005f*.0005f;}
            // As a hand goes: 1.6 m/s through the air, half of that at the switch. The drawn one follows at its own speed (HandStop).
            float now=-.200f;
            const auto on_to=[&](float to){
                for(;;){
                    const float most=now<-.055f || to<-.055f?.018f:.009f;
                    now=std::abs(to-now)<=most?to:now+std::copysign(most,to-now);
                    const Vec w=go(now);
                    any|=hit();
                    if(now==to) return w;
                }
            };
            for(size_t n=0;n<std::size(deeps);++n){
                way[n]=on_to(deeps[n]);
                const Vec tip=plus(at,scale(push,deeps[n]));
                std::snprintf(line,sizeof(line),"    %+3.0f mm: tip %.4f %.4f %.4f takes %.4f, drawn %+.1f %+.1f %+.1f mm beside, hover %d%d%d%d travel %.1f %.1f %.1f %.1f, hand %d%d%d%d adjusting %d trace %u\n",
                    double(deeps[n]*1000),double(tip.x),double(tip.y),double(tip.z),double(cabin.decks.at(tip)),double(way[n].x*1000),double(way[n].y*1000),double(way[n].z*1000),
                    cabin.aux.hover[1],cabin.aux.hover[2],cabin.aux.hover[3],cabin.aux.hover[4],double(cabin.aux.travel[1]),double(cabin.aux.travel[2]),double(cabin.aux.travel[3]),double(cabin.aux.travel[4]),
                    cabin.levers.side[i].latched,cabin.gripPick.pitch,cabin.deckPick.hand,cabin.seat.owner,cabin.adjusting(),cabin.armPanel.mask());
                told+=line;
            }
            on_to(-.200f);
            d.away();
            return any;
        };
        // On a deck that has moved the drawn hand is where it is on one that has not, and moved with it: 4 mm at most between the two.
        const auto as_ever=[&](size_t k){
            float most=0;
            for(size_t n=0;n<std::size(deeps);++n){const Vec e=minus(way[n],stood[k][n]);most=std::max(most,std::sqrt(dot(e,e)));}
            worst=std::max(worst,most);
            if(most>.004f) std::cerr<<"rocker "<<int(rockers[k])<<": the hand is drawn "<<most*1000<<" mm from where it was over the deck in its stock place\n"<<told;
            if(most>.004f) for(size_t n=0;n<std::size(deeps);++n) std::cerr<<"    stock deck, "<<deeps[n]*1000<<" mm: "<<stood[k][n].x*1000<<" "<<stood[k][n].y*1000<<" "<<stood[k][n].z*1000<<" mm beside\n";
            return most<=.004f;
        };
        // The fingers of a hand that has just let go of a stick are still opening (GlovePose::close, 30 ms), and a hand that is half shut
        // is held up elsewhere. Both ways down are of an open one.
        const auto opened=[&]{d.away();frames(d.r,30);};
        // Where the decks stand at the start: the first time in their stock place.
        opened();
        for(size_t k=0;k<4;++k){
            const auto s=rockers[k];
            const bool seen=over(0,plus(AuxSwitches::buttons[s],{off[0],0,0}),AuxSwitches::push[s],[&]{return cabin.aux.travel[s]>.5f;});
            if(!seen || !clear) std::cerr<<"rocker "<<int(s)<<" before\n"<<told;
            D(seen && clear);
            if(!start){D(off[0]==0);std::copy(std::begin(way),std::end(way),stood[k]);}
            else D(as_ever(k));
        }
        for(int from=0;from<2;++from){          // the left hand has the lever, then the right one
            d.put(from,true);
            D(cabin.adjusting() && still(xr.pad()));
            for(int side=0;side<2;++side){
                const float inwards=side?-1.f:1.f,was=off[side],other=off[1-side];
                d.stick(side,{},0);d.stick(side,{},shut);
                D(cabin.levers.side[side].latched && off[side]==was);
                const Vec hold=hand[side].position;
                const float x0=drawn(cabin)[side].basis.position.x;
                // In by 15 mm, with everything a hand does besides: it shakes, pushes and pulls the trigger.
                for(auto& h:hand){h.trigger=1;h.primary=true;}
                for(int k=1;k<=15;++k){
                    hand[side].position=plus(hold,rotate(d.r.panel.orientation,{inwards*.001f*k,.004f*std::sin(k*.8f),.030f*std::sin(k*.5f)}));
                    frame(d.r);
                    D(cabin.levers.side[side].latched && still(xr.pad()));
                    D(cabin.levers.side[side].axis.x==0 && cabin.levers.side[side].axis.y==0);
                }
                for(auto& h:hand){h.trigger=0;h.primary=false;}
                D(about(off[side],was+inwards*.015f,.0002f) && off[1-side]==other);
                D(about(drawn(cabin)[side].basis.position.x,x0+inwards*.015f));     // the glove is on the stick where that is seen
                // Far past the end and out again.
                for(int k=1;k<=20;++k){hand[side].position=plus(hold,rotate(d.r.panel.orientation,{inwards*(.015f+.005f*k),0,0}));frame(d.r);}
                D(about(off[side],inwards*DeckSlide::in,1e-5f));
                for(int k=20;k>=0;--k){hand[side].position=plus(hold,rotate(d.r.panel.orientation,{inwards*(.075f+.002f*k),0,0}));frame(d.r);}
                D(about(off[side],inwards*(DeckSlide::in-.040f),.0002f));
                // Let go where it is, and once more from there to a place that is not round.
                hand[side].pressure=0;frame(d.r);
                d.away();
                d.stick(side,{},0);d.stick(side,{},shut);
                const Vec again=hand[side].position;
                for(int k=1;k<=10;++k){hand[side].position=plus(again,rotate(d.r.panel.orientation,{inwards*.0023f*k,0,0}));frame(d.r);}
                D(about(off[side],inwards*(DeckSlide::in-.040f+.023f),.0002f));
                hand[side].pressure=0;frame(d.r);
                D(about(off[side],inwards*(DeckSlide::in-.040f+.023f),.0002f));
                d.away();
            }
            d.put(1-from,false);                // the other one puts it back
            D(!cabin.adjusting());
            d.away();
            for(int k=0;k<2;++k) kept[k]=off[k];
            // The stick where it now is, and nobody finds it at the old place any better than 83 mm beside it.
            for(int side=0;side<2;++side){
                d.stick(side,{},0);d.stick(side,{},shut);
                D(cabin.levers.side[side].latched && still(xr.pad()));
                for(int k=1;k<=6;++k) d.stick(side,{0,0,.010f*k},shut);
                const auto pad=xr.pad();
                D(pad && (side?std::abs(int(pad->sThumbRY))>9000 && !pad->sThumbLY:pad->sThumbLY>9000 && !pad->sThumbRY));
                D(off[side]==kept[side]);
                d.away();
                // A hand has a stick within 15 cm of where that is seen, on either side: 13 cm further in it does, and 16 cm further out it
                // does not, though the old place is nearer there by the way of the deck.
                const float inwards=side?-1.f:1.f;
                D(std::abs(off[side])>.080f);
                d.stick(side,{inwards*.125f,.05f,0},0);d.stick(side,{inwards*.125f,.05f,0},shut);
                D(cabin.levers.side[side].latched);
                d.away();
                d.stick(side,{-inwards*.150f,.05f,0},0);d.stick(side,{-inwards*.150f,.05f,0},shut);
                D(!cabin.levers.side[side].latched);
                d.away();
            }
            // The lever of the seat is under the right deck now. A hand that closes over the slab, near enough to it, does not take it; from
            // below the slab it is as ever.
            if(!start && !from){
                const auto palmAt=[&](Vec p,float pressure){d.r.at(1,p,pressure);frame(d.r);};
                const Vec bar=SeatHome::nearest({.28f,.42f,.15f}),over{bar.x,.478f,bar.z},under{.25f,bar.y,bar.z};
                const Vec gap=minus(over,SeatHome::nearest(over));
                D(cabin.decks.covers(over) && !cabin.decks.covers(under) && dot(gap,gap)<SeatHome::capture*SeatHome::capture);
                palmAt(over,0);palmAt(over,shut);palmAt(over,shut);
                D(cabin.seat.owner<0);
                d.away();
                palmAt(under,0);palmAt(under,shut);
                D(cabin.seat.owner==1);
                // Down and up again: let go at once it would be the recentre.
                const Vec raw=minus(under,xr.seat().position);
                for(const float down:{.010f,.020f,.010f,0.f}){d.r.reach(1,minus(raw,{0,down,0}),shut);frame(d.r);}
                d.away();d.away();
                D(cabin.seat.owner<0);
            }
            if(start && from) continue;         // seen three times by then, and every picture takes its time
            opened();
            for(size_t k=0;k<4;++k){
                const auto s=rockers[k];
                const auto hit=[&]{return cabin.aux.travel[s]>.5f;};
                const Vec at=AuxSwitches::buttons[s];
                const bool seen=over(0,plus(at,{off[0],0,0}),AuxSwitches::push[s],hit);
                const std::string first=told;
                D(clear);
                D(as_ever(k));
                const bool old=!from && over(0,at,AuxSwitches::push[s],hit);   // once is enough: every picture takes its time
                if(!seen || old) std::cerr<<"rocker "<<int(s)<<": where it is seen "<<seen<<"\n"<<first<<"  at the old place "<<old<<"\n"<<told;
                D(seen && !old);
            }
        }
        // The whole body of 190 cm: the decks wait before its legs, with a hand on the stick that notices nothing of it, and where the
        // player has put them is not forgotten. With a smaller body, and with the hands alone, they are there again.
        if(!start){
            const auto body=[&]{xr.simulatedKeys[5]=true;frame(d.r);xr.simulatedKeys[5]=false;frames(d.r,2);};
            const auto stand=[&](float most){
                bool same=true;
                for(int k=0;k<2;++k) same&=about(off[k],std::clamp(kept[k],-most,most),1e-5f) && cabin.decks.want[k]==kept[k];
                return same;
            };
            const int size=viewchoice::get(viewchoice::BodySize);        // the cabin reads it once a frame
            D(cabin.hasPilot() && !cabin.showPilot && kept[0]>.082f && kept[1]<-.082f && stand(DeckSlide::in));
            viewchoice::choose(viewchoice::BodySize,6);
            frames(d.r,2);
            D(stand(DeckSlide::in));
            d.stick(0,{},0);d.stick(0,{},shut);
            D(cabin.levers.side[0].latched);
            body();
            D(cabin.showPilot && stand(.080f) && cabin.levers.side[0].latched && still(xr.pad()));
            d.away();
            viewchoice::choose(viewchoice::BodySize,size);
            frames(d.r,2);
            D(cabin.showPilot && stand(DeckSlide::in));
            viewchoice::choose(viewchoice::BodySize,6);
            frames(d.r,2);
            D(stand(.080f));
            body();
            D(!cabin.showPilot && stand(DeckSlide::in));
            viewchoice::choose(viewchoice::BodySize,size);
            frames(d.r,2);
        }
        // MAIN POWER before the start, at the right deck; the tabs at the left panel stay.
        xr.simulatedKeys[6]=true;frame(d.r);xr.simulatedKeys[6]=false;frame(d.r);
        xr.follow(sortie);frames(d.r,2);
        D(cabin.starting() && !cabin.ignition.powered);
        const auto flip=[&](int i,int k,float beside){
            const float was=cabin.ignition.travel[k];
            for(const float deep:{-.060f,-.040f,-.020f,-.006f,.006f,.017f,.017f,-.010f,-.060f}){
                d.r.at(i,minus(plus(plus(Ignition::buttons[k],{beside,0,0}),scale(Ignition::push[k],deep)),finger(i)),0);
                frame(d.r);
            }
            d.away();frames(d.r,20);
            if(cabin.ignition.travel[k]==was) std::cerr<<"switch "<<k<<" stays\n";
            return cabin.ignition.travel[k]!=was;
        };
        for(const int k:{0,1,2}) D(flip(0,k,0));
        for(const int k:{5,6,7}) D(flip(1,k,off[1]));
        // Before the start the lever works as well, and nothing goes to the game.
        d.put(0,true);
        D(cabin.adjusting() && !xr.pad());
        d.put(0,false);
        xr.follow(sortie);frames(d.r,2);
        D(!cabin.adjusting() && about(off[0],kept[0]) && about(off[1],kept[1]));
        D(std::filesystem::exists(file));
        std::cout<<"PASS "<<(start?"grip travel, the second start":"force, the first start")<<" left "<<off[0]*1000<<" right "<<off[1]*1000<<" mm\n";
    }
    ervr::LogShutdown();
    std::cout<<"the drawn hand over a moved deck: "<<worst*1000<<" mm at most from the same over the stock one\n";
    if(!wrong) std::cout<<"PASS side decks\n";
    return !wrong;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::cerr<<"usage: deck_hands_test <cockpit.ac6mesh> <scratch dir>\n";return 2;}
    return decks(argv[1],argv[2])?0:1;
}
