// The cabin alone on a sortie, no co-op room: the COM switch and its volume, and
// the arm trace from the rockers to the pad and the order for the AC's arms. The
// real Display, Cockpit, Exchange and armtrace::Solo, called in the add-on's order,
// on the scripted OpenXR runtime of seat_runtime.cpp. Only what the game shows
// (the AC, who controls it, its weapon keys and its arm bones) is played here.
//
//   solo_trace_test <cockpit.ac6mesh> <scratch dir>
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain
#include "arm_trace_solo.hpp"

namespace {
using V=VoicePanel;
struct Solo : Run {
    armtrace::Exchange channel{};
    armtrace::Solo source{channel};
    armtrace::Solo::Game game{0x7770,true,true};
    arms::Seen seen{0x7770,1};  // no arm can be written yet
    arms::Order order{};
    Vec finger[2]{};     // fingertip from the grip point of a pointing hand
    bool rides{};        // a cutscene from the seat: the channel of the arms is closed (addon.cpp)
    explicit Solo(Display& x,const ervr::Dx12Frame& b):Run{x,b}{source.prepare();}
    void bones(bool l,bool r){seen.valid={l,r};}
    void frame(){
        auto t=xr.start(1);
        CHECK(t);
        if(t->recenter) seat.recenter();
        channel.request(rides?0:t->time);
        const bool able=game.player==seen.player && game.control && game.weaponsKnown && (seen.valid[0] || seen.valid[1]);
        if(!rides) CHECK(source.stage(t->time,game,seen)==able);
        Limits limits;
        limits.home=t->home;
        pair=seat.locate(t->time,{},t->eyes,1,limits);
        CHECK(pair);
        auto ticket=channel.begin(xr,pair->time,[]{return true;});
        CHECK(xr.copy(f,*pair,0) && xr.copy(f,*pair,1) && xr.finish(&*pair));
        channel.finish(xr,ticket,xr.pad().has_value());
        order=source.order(t->time);
        source.prepare();
        panel=pair->panel;
        ++frames;
    }
    void frames_(int n){while(n--) frame();}
    // The headset does not know where it is: no picture is begun, and the channel closes.
    void lose(int n){
        headLost=true;
        while(n--){CHECK(!xr.start(1));channel.request(0);}
        headLost=false;
    }
    void rest(){
        reach(0,{-.2f,.84f,0},0);reach(1,{.2f,.84f,0},0);
        frame();
    }
    // The index fingertip at a point of the cabin.
    void point(int i,Vec p){at(i,minus(p,finger[i]),0);frame();}
    void rocker(int k){
        const Vec p=xr.cabin().armPanel.tip(k);
        for(float z:{.06f,.004f,-.009f,.06f}) point(1,plus(p,scale(V::out,z)));
        rest();
    }
    void key(int k){
        xr.simulatedKeys[k]=true;frame();
        xr.simulatedKeys[k]=false;frame();
    }
    // Everything a pilot could still be holding when a weapon must stay silent.
    void squeeze(bool on){
        for(auto& h:hand){h.trigger=on?1.f:0.f;h.secondary=on;}
    }
};
// Pixels of the finished left eye in the safe green of the centre monitor.
unsigned green(ID3D12CommandQueue* queue){
    using Microsoft::WRL::ComPtr;
    constexpr UINT n=128,pitch=512;
    static_assert(pitch%D3D12_TEXTURE_DATA_PITCH_ALIGNMENT==0);
    ComPtr<ID3D12Resource> read;ComPtr<ID3D12CommandAllocator> alloc;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Fence> fence;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC d{};
    d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=n*pitch;d.Height=1;
    d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read))));
    CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc))));
    CHECK(SUCCEEDED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))));
    const auto turn=[&](D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
        D3D12_RESOURCE_BARRIER bar{};bar.Transition={images[0].Get(),0,a,b};list->ResourceBarrier(1,&bar);
    };
    turn(D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION to{},from{};
    from.pResource=images[0].Get();
    to.pResource=read.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,n,n,1,pitch}};
    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    turn(D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
    CHECK(SUCCEEDED(list->Close()));
    ID3D12CommandList* lists[]={list.Get()};
    queue->ExecuteCommandLists(1,lists);
    CHECK(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))) && SUCCEEDED(queue->Signal(fence.Get(),1)) &&
          SUCCEEDED(fence->SetEventOnCompletion(1,nullptr)));
    const unsigned char* p{};
    CHECK(SUCCEEDED(read->Map(0,nullptr,(void**)&p)));
    unsigned count=0;
    for(UINT y=0;y<n;++y) for(UINT x=0;x<n;++x){
        const auto* c=p+y*pitch+4*x;
        count+=c[1]>60 && c[1]>c[0]*3/2 && c[1]>c[2]*5/4;
    }
    read->Unmap(0,nullptr);
    return count;
}
bool quiet(const XINPUT_GAMEPAD& p){
    return !p.bLeftTrigger && !p.bRightTrigger &&
           !(p.wButtons&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_DPAD_LEFT));
}
// Pictures that are lost: up to a quarter of a second (Display::pairGrace) lets go of nothing but ARM TRACE, longer of everything.
// Begins and ends with free hands, both arms ready, nothing selected.
void lostPictures(Solo& r){
    Display& xr=r.xr;
    const auto& cabin=xr.cabin();
    const auto autoKey=[&]{
        for(float z:{-.06f,-.012f,.012f,-.06f}) r.point(1,plus(AuxSwitches::keyFace[AuxSwitches::Auto],scale(AuxSwitches::keyPush[AuxSwitches::Auto],z)));
        r.rest();
    };
    const auto runs=[&]{ // AUTO asks for a scan every half second
        int n=0;
        for(int k=0;k<100;++k){r.frame();n+=xr.scanRequest().hand>=0;}
        return n>=2 && n<=3;
    };
    const auto held=[&]{
        const auto p=xr.pad();
        return p && cabin.levers.side[0].latched && p->sThumbLY>20000 && (p->wButtons&XINPUT_GAMEPAD_LEFT_THUMB);
    };
    const auto grip=[&]{
        for(float force:{0.f,.5f,.5f}){r.at(0,grips[0],force);r.frame();}
        r.at(0,plus(grips[0],{0,0,.09f}),.5f);r.lean(0,{0,0,.09f});hand[0].click=true;r.frame();
        CHECK(held());
    };
    const auto let=[&]{hand[0].click=false;r.at(0,grips[0],0);r.lean(0,{});r.frame();r.rest();};
    CHECK(cabin.traceSession && !xr.traceMask() && !cabin.scan.automatic);
    autoKey();
    CHECK(cabin.scan.automatic && runs());
    grip();
    for(int n:{1,2,20}){
        r.lose(n);
        CHECK(held());          // what the add-on would hand to the game before the next picture
        for(int k=0;k<5;++k){r.frame();CHECK(held() && cabin.scan.automatic);}
        CHECK(runs() && held());
    }
    let();
    // Both rockers want a fresh push, as after everything that closes the channel. AUTO is no matter of theirs.
    r.rocker(0);CHECK(xr.traceMask()==1);
    r.lose(1);r.frame();
    CHECK(!xr.traceMask() && !xr.pad() && cabin.scan.automatic);
    r.frame();CHECK(xr.pad() && !xr.traceMask());
    r.frames_(20);CHECK(!r.order.driven && runs());
    // A cutscene from the seat: a fresh grip after it, and AUTO goes on.
    grip();
    r.rides=true;r.frames_(30);r.rides=false;r.frames_(2);
    CHECK(cabin.scan.automatic && !cabin.levers.side[0].latched && !xr.traceMask());
    let();CHECK(runs());
    // Another sortie begins with everything off.
    grip();
    r.game.control=false;r.frames_(3);r.game.control=true;r.frames_(2);
    CHECK(!cabin.scan.automatic && !cabin.levers.side[0].latched && !runs());
    let();
    // And so does the cabin when nobody has seen it for longer. The stick stays in the hand that holds it.
    autoKey();grip();CHECK(cabin.scan.automatic);
    r.lose(40);r.frame();
    CHECK(!xr.pad() && !cabin.scan.automatic && cabin.levers.side[0].latched);
    let();r.key(4); // F11, by hand in this build
    CHECK(xr.pad() && !xr.traceMask() && !cabin.scan.automatic);
    // As a player has it: the levers go live by themselves with the first picture, and the sortie is known again only after that. Who has
    // held a stick all the time flies on without a new grip. A hand that has opened meanwhile holds nothing.
    xr.simulateHands(true);
    for(bool open:{false,true}){
        grip();
        const auto before=cabin.previousTrace;
        r.lose(40);
        CHECK(!xr.pad());
        if(open){hand[0].click=false;r.at(0,grips[0],0);}
        r.rides=true;r.frames_(3);                      // the cabin is there, the sortie not yet
        CHECK(!cabin.traceSession && xr.pad());
        r.rides=false;r.frames_(3);
        CHECK(cabin.traceSession && cabin.previousTrace.continues(before) && !cabin.previousTrace.matches(before));
        const auto p=xr.pad();
        CHECK(p && cabin.levers.side[0].latched==!open && (open?p->sThumbLY==0:p->sThumbLY>20000));
        CHECK(!(p->wButtons&XINPUT_GAMEPAD_LEFT_THUMB));    // and what it presses has to be pressed anew
        let();
    }
    xr.simulateHands(false);
}
bool solo(const std::wstring& mesh,const std::filesystem::path& dir){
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
    ervr::LogInit((dir/L"solo.log").wstring(),ervr::LogLevel::Info);
    head={{.2f,1.1f,-.3f},0};
    Display xr;
    CHECK(xr.open(f,false,mesh));
    xr.simulatedSeat(dir/L"AC6VR.seat.ini");
    Solo r{xr,f};
    const auto& cabin=xr.cabin();
    r.frame();r.rest();r.rest();
    for(int i=0;i<2;++i){
        HandInput h{};
        h.tracked=h.oriented=h.force=true;
        h.hold=handhold::of({},i);
        const XrPosef cabin_{{0,0,0,1},{0,0,-2}};
        GlovePose g;
        g.update(h,cabin_);
        CHECK(g.visible);
        r.finger[i]=minus(Ignition::fingertip(g,i),h.inSeat(cabin_));   // from the controller, not from the glove on it
    }
    r.key(4); // F11
    CHECK(xr.pad() && !cabin.traceSession);

    // COM and its volume: hardware of the cabin, nobody has to be listening.
    const auto flick=[&]{
        const float to=cabin.voice.enabled?-.015f:.015f;
        const Vec tip=cabin.voice.tip();
        for(auto p:{plus(tip,scale(V::out,.06f)),tip,plus(tip,scale(V::up,to))}) r.point(0,p);
        r.rest();
    };
    CHECK(!cabin.voice.enabled && cabin.voice.lampSignal()==0);
    flick();
    CHECK(cabin.voice.enabled && cabin.voice.lampSignal()==1);
    r.frames_(400); // 4.4 s: longer than the cut-off after a shutdown
    CHECK(cabin.voice.enabled);
    const float volume=cabin.voice.volume;
    // A bit more than a quarter of a circle on it, clockwise.
    r.point(0,plus(V::knob,scale(V::out,.06f)));
    for(float a=0;a<2;a+=.08f) r.point(0,plus(V::knob,plus(Vec{.010f*std::sin(a),0,0},scale(V::up,.010f*std::cos(a)))));
    CHECK(cabin.voice.volume>volume+.10f && cabin.voice.volume<=volume+.45f);
    r.rest();
    flick();
    CHECK(!cabin.voice.enabled && cabin.voice.lampSignal()==0);

    // The ACCESS key of the right desk: Y for as long as the finger is on it, 0.15 s at least, and no scan.
    const auto accessKey=[&]{
        const auto y=[&]{const auto p=xr.pad();CHECK(p && !(p->wButtons&XINPUT_GAMEPAD_DPAD_DOWN));return (p->wButtons&XINPUT_GAMEPAD_Y)!=0;};
        const auto at=[&](float depth){r.point(1,plus(AuxSwitches::keyFace[AuxSwitches::DeskAccess],scale(DeskKeys::push,depth)));};
        r.rest();
        CHECK(!y());
        at(-.06f);CHECK(!y());
        at(-.012f);CHECK(!y());
        at(.012f);CHECK(y());
        for(int k=0;k<90;++k){r.frame();CHECK(y());}
        r.rest();CHECK(y());
        int n=0;
        for(;y();++n){CHECK(n<30);r.frame();}
        CHECK(n>=9);
        for(int k=0;k<20;++k){r.frame();CHECK(!y());}
    };
    accessKey();

    // Nothing can move the arm: the rockers stay dead, the weapons stay live.
    for(int k=0;k<2;++k){r.rocker(k);CHECK(!xr.traceMask() && !cabin.armPanel.mask());}
    CHECK(xr.pad());

    // The arm can be driven: each rocker on its own, without a room.
    r.bones(true,true);r.rest();r.rest();
    CHECK(cabin.traceSession && !xr.traceMask() && xr.pad());
    const unsigned plain=green(queue.Get());
    r.rocker(0);
    const unsigned safe=green(queue.Get());
    std::cout<<"green pixels of the eye: "<<plain<<" -> "<<safe<<"\n";
    CHECK(safe>plain+200);
    CHECK(xr.traceMask()==1 && cabin.armPanel.red(0) && !cabin.armPanel.red(1));
    r.frames_(40);
    CHECK(r.order.driven==1 && r.order.generation==1 && r.channel.local().pose.enabled==1);
    // Let it reach the resting hand first.
    const auto settle=[&]{
        for(int k=0,still=0;k<900 && still<30;++k){
            const auto old=r.order.arm;
            r.frame();
            still=r.order.arm==old?still+1:0;
        }
    };
    settle();
    // The machine's arm follows the pilot's, 0.3 s late and no faster than its limit.
    const auto before=r.order.arm[0];
    r.reach(0,{-.45f,1.05f,.25f},0);
    r.frames_(15); // 0.17 s: the wait is 0.2 s, the smoothing makes the rest
    CHECK(r.order.arm[0]==before);
    float fastest=0,moved=0;
    auto last=before;
    for(int k=0;k<400;++k){
        r.frame();
        const auto now=r.order.arm[0];
        float sum=0;
        for(int j=0;j<4;++j) sum+=std::abs(now[j]-last[j]);
        fastest=std::max(fastest,sum/.011111111f);
        last=now;
    }
    for(int j=0;j<4;++j) moved+=std::abs(last[j]-before[j]);
    std::cout<<"arm: "<<moved*57.29578f<<" deg in all, at most "<<fastest*57.29578f<<" deg/s\n";
    CHECK(moved>.3f && fastest<=armtrace::speed*1.001f);
    r.rest();
    r.rocker(1);
    CHECK(xr.traceMask()==3);
    // The game's menu gets the whole pad, both switches stay on behind it.
    xr.menus(true);
    CHECK(xr.traceMask()==3 && xr.padTrace(true)==0 && xr.padTrace(false)==3);
    xr.menus(false);
    CHECK(xr.padTrace(true)==3);
    r.frames_(40);
    CHECK(r.order.driven==3);
    accessKey();
    CHECK(xr.traceMask()==3);

    // No weapon, no purge. The sticks walk and turn, the jump and the boost stay.
    r.squeeze(true);
    hand[0].stick={-.5f,.9f};hand[1].stick={.6f,-.4f};
    r.frame();
    CHECK(xr.pad() && quiet(*xr.pad()));
    // The hold begins a right pulse while the game still gets its full look axis.
    hand[1].stick={1,0};r.frame();
    CHECK(recenterPulse && xr.viewThumb() && xr.viewThumb()->x==1 && !xr.levelHand() && xr.pad()->sThumbRX==32767);
    hand[1].stick={.6f,-.4f};
    hand[0].primary=hand[1].primary=hand[0].click=true;
    r.frame();
    CHECK(!recenterPulse);
    auto pad=xr.pad();
    CHECK(pad && quiet(*pad));
    CHECK(pad->sThumbLX==-16384 || pad->sThumbLX==-16383);
    CHECK(pad->sThumbLY>29400 && pad->sThumbRX>19600 && pad->sThumbRY<-13000);
    CHECK((pad->wButtons&(XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_THUMB))==
          (XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_LEFT_THUMB));
    r.squeeze(false);
    for(auto& h:hand){h.stick={};h.primary=h.click=false;}
    r.frame();

    // Off again by the other end of the same rockers.
    r.rocker(0);CHECK(xr.traceMask()==2);
    r.rocker(1);CHECK(!xr.traceMask());
    CHECK(green(queue.Get())<plain+20);
    r.frames_(2);
    CHECK(xr.pad() && !r.order.driven);
    hand[1].stick={1,0};r.frame();
    CHECK(recenterPulse && xr.levelHand() && xr.levelHand()->x==1 && xr.viewThumb() && xr.viewThumb()->x==1 && !xr.pad()->sThumbRX);
    hand[1].stick={};r.frame();CHECK(!recenterPulse);
    // The weapons are back on the sticks: grip, release, fire.
    const auto grip=[&](float pressure){
        for(int i=0;i<2;++i) r.at(i,grips[i],pressure);
        r.frame();
    };
    grip(0);grip(.5f);grip(.5f);
    CHECK(cabin.levers.side[0].latched && cabin.levers.side[1].latched);
    r.squeeze(true);r.frame();
    pad=xr.pad();
    CHECK(pad && pad->bLeftTrigger==255 && pad->bRightTrigger==255);
    r.squeeze(false);r.frame();grip(0);r.rest();

    // One arm cannot be written: its rocker is dead, the other one works.
    r.bones(true,false);r.rest();r.rest();
    r.rocker(1);CHECK(!xr.traceMask() && xr.pad());
    r.rocker(0);CHECK(xr.traceMask()==1);
    r.rocker(1);CHECK(xr.traceMask()==1);
    r.rocker(0);CHECK(!xr.traceMask());
    r.bones(true,true);r.rest();r.rest();

    // Whatever ends the control ends the trace: a menu or a cut, another machine,
    // bones that can no longer be written, a weapon moved to a key the gate does
    // not hold. Never on again by itself.
    for(int why=0;why<4;++why){
        r.rocker(0);
        CHECK(xr.traceMask()==1);
        if(why==0) r.game.control=false;
        if(why==1){r.game.player=r.seen.player=0x8880;++r.seen.generation;}
        if(why==2) r.bones(false,false);
        if(why==3) r.game.weaponsKnown=false;
        r.frame();
        CHECK(!xr.traceMask() && !r.order.driven);
        if(why!=1){r.rocker(0);CHECK(!xr.traceMask() && xr.pad());}
        r.game.control=r.game.weaponsKnown=true;r.bones(true,true);
        r.rest();r.rest();
        CHECK(!xr.traceMask() && xr.pad() && cabin.traceSession);
    }
    lostPictures(r);
    ervr::LogShutdown();
    std::cout<<"PASS solo cabin: COM, volume, ACCESS is the Y, both rockers, green monitor, delay, speed, weapons held, sticks, off, one arm, four endings, lost pictures\n";
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3){std::cerr<<"usage: solo_trace_test <cockpit.ac6mesh> <scratch dir>\n";return 2;}
    return solo(argv[1],argv[2])?0:1;
}
