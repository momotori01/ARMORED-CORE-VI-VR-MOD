// The cockpit on the monitor through the real Display and Cockpit (viewmode::desktop()): no OpenXR call at all, one eye
// and the HUD into the game's window, the sticks with the player's own pad. The camera hook and addon.cpp's
// showWindow() are mirrored in frame(). Leaves pictures in the scratch folder.
//
//   desktop_runtime_test <cockpit.ac6mesh> <scratch dir> [width height [hud.ppm]]   AC6VR_DESKTOP_VIEW: the framing
//   hud.ppm: a 16:9 picture of the game's HUD over black, put where the game has it in a window of another shape
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain
#include "window_mirror.hpp"

namespace {
using Microsoft::WRL::ComPtr;
struct Pixels {
    ID3D12Device* dev;ID3D12CommandQueue* queue;uint32_t w,h;
    ComPtr<ID3D12CommandAllocator> pool;ComPtr<ID3D12GraphicsCommandList> list;ComPtr<ID3D12Resource> up,down;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT at{};
    Pixels(ID3D12Device* d,ID3D12CommandQueue* q,uint32_t w,uint32_t h):dev(d),queue(q),w(w),h(h){
        CHECK(SUCCEEDED(dev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&pool))) &&
              SUCCEEDED(dev->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,pool.Get(),nullptr,IID_PPV_ARGS(&list))) && SUCCEEDED(list->Close()));
        const auto pitch=(w*4+255)&~255u;
        at.Footprint={DXGI_FORMAT_R8G8B8A8_UNORM,w,h,1,pitch};
        D3D12_RESOURCE_DESC b{};
        b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=UINT64(pitch)*h;b.Height=1;b.DepthOrArraySize=b.MipLevels=b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&up))));
        heap.Type=D3D12_HEAP_TYPE_READBACK;
        CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&down))));
    }
    ComPtr<ID3D12Resource> texture(D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=d.SampleDesc.Count=1;
        d.Format=DXGI_FORMAT_R8G8B8A8_UNORM;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> t;
        CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&t))));
        return t;
    }
    // Between the memory and a texture that rests in `state`.
    void copy(ID3D12Resource* t,D3D12_RESOURCE_STATES state,bool out){
        CHECK(SUCCEEDED(pool->Reset()) && SUCCEEDED(list->Reset(pool.Get(),nullptr)));
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={t,0,state,out?D3D12_RESOURCE_STATE_COPY_SOURCE:D3D12_RESOURCE_STATE_COPY_DEST};
        list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION tex{t,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},mem{out?down.Get():up.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        tex.SubresourceIndex=0;mem.PlacedFootprint=at;
        list->CopyTextureRegion(out?&mem:&tex,0,0,0,out?&tex:&mem,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        CHECK(SUCCEEDED(list->Close()));
        ID3D12CommandList* one[]{list.Get()};
        queue->ExecuteCommandLists(1,one);
        picture();
    }
    template<class F> void fill(ID3D12Resource* t,D3D12_RESOURCE_STATES state,F colour){
        uint8_t* p{};D3D12_RANGE none{};
        CHECK(SUCCEEDED(up->Map(0,&none,reinterpret_cast<void**>(&p))));
        for(uint32_t y=0;y<h;++y) for(uint32_t x=0;x<w;++x){
            const auto c=colour((x+.5f)/w,(y+.5f)/h);
            memcpy(p+size_t(y)*at.Footprint.RowPitch+x*4,&c,4);
        }
        up->Unmap(0,nullptr);
        copy(t,state,false);
    }
    std::vector<uint32_t> read(ID3D12Resource* t,D3D12_RESOURCE_STATES state){
        copy(t,state,true);
        std::vector<uint32_t> out(size_t(w)*h);
        uint8_t* p{};
        CHECK(SUCCEEDED(down->Map(0,nullptr,reinterpret_cast<void**>(&p))));
        for(uint32_t y=0;y<h;++y) memcpy(&out[size_t(y)*w],p+size_t(y)*at.Footprint.RowPitch,size_t(w)*4);
        down->Unmap(0,nullptr);
        return out;
    }
};
// A recorded picture of the HUD, 16:9.
struct Art {
    int w{},h{};std::vector<uint8_t> data;
    explicit Art(const std::filesystem::path& file){
        if(file.empty()) return;
        std::ifstream in(file,std::ios::binary);
        std::string kind;int most{};
        CHECK(in>>kind>>w>>h>>most && kind=="P6" && most==255 && in.get() && w>0 && h>0);
        data.resize(size_t(w)*h*3);
        CHECK(in.read(reinterpret_cast<char*>(data.data()),std::streamsize(data.size())));
    }
    uint32_t at(float u,float v) const {   // between four pixels; nothing outside
        if(!(u>=0 && u<1 && v>=0 && v<1)) return 0;
        const float x=std::max(0.f,u*w-.5f),y=std::max(0.f,v*h-.5f);
        const int i=int(x),j=int(y),i1=std::min(i+1,w-1),j1=std::min(j+1,h-1);
        uint32_t out=0xff000000u;
        for(int k=0;k<3;++k){
            const auto c=[&](int a,int b){return float(data[(size_t(b)*w+a)*3+k]);};
            const float up=c(i,j)+(c(i1,j)-c(i,j))*(x-i),low=c(i,j1)+(c(i1,j1)-c(i,j1))*(x-i);
            const float s=up+(low-up)*(y-j);
            out|=uint32_t(s<6?0:s)<<(8*k);   // what JPEG leaves in the black is not ink
        }
        return out;
    }
};
bool desk(const std::wstring& mesh,const std::filesystem::path& dir,uint32_t w,uint32_t h,const std::filesystem::path& hudFile){
    CHECK(viewmode::desktop() && viewmode::cockpit());
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
    D3D12_COMMAND_QUEUE_DESC q{};
    CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
    device=dev.Get();drawing=queue.Get();
    std::filesystem::create_directories(dir);
    ervr::LogInit((dir/L"desktop.log").wstring(),ervr::LogLevel::Info);
    // The window of the game and what it holds, in one size.
    struct Screen {
        Pixels px;ComPtr<ID3D12Resource> back,dark,light;float aspect;ervr::Dx12Frame f;ervr::HudFrame hud;
        Screen(ID3D12Device* d,ID3D12CommandQueue* q,uint32_t w,uint32_t h,const Art& art):px(d,q,w,h),back(px.texture(D3D12_RESOURCE_STATE_PRESENT)),
            dark(px.texture(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)),light(px.texture(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE)),
            aspect(float(w)/h),f{d,q,back.Get(),w,h,DXGI_FORMAT_R8G8B8A8_UNORM},hud{true,dark.Get(),light.Get(),f.format,w,h}{
            // The HUD: a cyan ring in its middle, where the game draws the sight, a frame at its edge, and magenta where the
            // game has the AP, which belongs to the instrument panel. Or a recorded one.
            const auto srv=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
            const auto stage=HudStage::of(w,h);
            const auto ink=[&](float u,float v)->uint32_t{
                if(art.w) return art.at((u*w-stage.left)/stage.width,(v*h-stage.top)/stage.height);
                const float x=(u-.5f)*aspect,y=v-517.24f/1080,r=std::sqrt(x*x+y*y);
                const float left=(u*w-stage.left)/stage.width,top=(v*h-stage.top)/stage.height;
                if(left>.35f && left<.65f && top>.93f && top<.945f) return 0xff00a0ffu;     // the compass
                if(left>.075f && left<.24f && top>.79f && top<.815f) return 0xffff00ffu;
                return std::abs(r-.09f)<.0025f || std::min({u*aspect,(1-u)*aspect,v,1-v})<.003f?0xffffe040u:0u;
            };
            px.fill(dark.Get(),srv,ink);
            px.fill(light.Get(),srv,[&](float u,float v){
                const uint32_t c=ink(u,v),a=std::max({c&255,c>>8&255,c>>16&255});
                uint32_t out=0xff000000u;
                for(int k:{0,8,16}) out|=std::min(255u,(c>>k&255)+255-a)<<k;
                return out;
            });
        }
    };
    const Art art{hudFile};
    Screen first{dev.Get(),queue.Get(),w,h,art};
    Screen quick{dev.Get(),queue.Get(),256,144,art};    // for the long waits: a software renderer on a busy PC takes 0.7 s for a big picture
    Screen* on=&first;

    Display xr;
    CHECK(xr.open(first.f,true,mesh) && xr.hudEnabled() && xr.cabin().ready() && xr.fits(first.f));
    Seat seat;
    mirror::Window window;
    std::optional<Pair> pair;
    std::vector<uint32_t> world,eye,shot;
    // One presented frame: what camera.cpp and addon.cpp do. The seat leans by `lean` up; the game aims `aim` up.
    bool asksWindow=false;      // a tutorial window over the dark cabin, asked for
    const auto frame=[&](float lean,float aim,const char* name){
        auto& [px,back,dark,light,aspect,f,hud]=*on;
        const uint32_t w=f.width,h=f.height;
        const auto up=[](float a){Camera c;c.up={0,std::cos(a),-std::sin(a)};c.forward={0,std::sin(a),std::cos(a)};return c;};
        const Camera base=up(lean);
        const Vec target=desktop::sight(up(aim));   // one degree above the middle of the game's camera
        const auto t=xr.start(aspect);
        CHECK(t && t->time>0);
        XrView eyes[2]{t->eyes[0],t->eyes[1]};
        const auto turn=desktop::look(base,target,desktop::framing().below(aspect));
        CHECK(turn);
        desktop::place(eyes,*turn,aspect);
        seat.settle();
        Limits limits;
        limits.home=t->home;
        pair=seat.locate(t->time,base,eyes,aspect,limits);
        CHECK(pair);
        // The game's picture: the sky, the ground, a line every 10 degrees and a yellow cross where it aims.
        const auto& e=pair->eye[0];
        const auto mark=e.project(plus(e.optical.position,scale(target,1000)));
        CHECK(mark);
        if(name) px.fill(back.Get(),D3D12_RESOURCE_STATE_PRESENT,[&,aspect=aspect](float u,float v){
            const Vec d=plus(plus(scale(e.optical.right,(2*u-1)*pair->tanX),scale(e.optical.up,(1-2*v)*pair->tanY)),e.optical.forward);
            const float high=57.2958f*std::asin(d.y/std::sqrt(dot(d,d))),wide=57.2958f*std::atan2(d.x,d.z);
            const float x=std::abs(u-mark->x)*aspect,y=std::abs(v-mark->y);
            if((x<.03f && y<.0015f) || (y<.03f && x<.0015f)) return 0xff20ffffu;
            const auto line=[](float a){return std::abs(a-10*std::round(a/10))<.06f;};
            const float g=std::clamp(high/60,-1.f,1.f);
            uint32_t r=uint32_t(high>0?150-70*g:88+30*g),gr=uint32_t(high>0?165-60*g:80+28*g),b=uint32_t(high>0?178-40*g:70+25*g);
            if(line(high) || line(wide)){r+=22;gr+=22;b+=22;}
            return 0xff000000u|b<<16|gr<<8|r;
        });
        if(name) world=px.read(back.Get(),D3D12_RESOURCE_STATE_PRESENT);
        xr.instruments(hud);
        CHECK(!xr.copy(f,*pair,1) && xr.copy(f,*pair,0) && !xr.copy(f,*pair,0) && xr.copyHud(f,hud));
        const auto shown=xr.shown(*pair,0);
        // The HUD is off in a dark cabin; only the game's own menu is still seen over it (Display::hudStands()).
        CHECK(shown && shown->eye && (shown->panel!=nullptr)==(!xr.cabin().starting() || xr.menuOpen() || asksWindow));
        const auto pins=desktop::pins(xr.hudWhole(),aspect);
        CHECK(window.draw({f.device,f.queue,f.backBuffer,f.format},{shown->eye,shown->panel,shown->format},
                          desktop::eyeGrid(),desktop::hudGrid(xr.hudWhole(),aspect,.7853982f),pins));
        CHECK(xr.finish(&*pair));
        picture();
        if(!name) return;
        shot=px.read(back.Get(),D3D12_RESOURCE_STATE_PRESENT);
        std::ofstream out(dir/(std::string(name)+".ppm"),std::ios::binary);
        out<<"P6\n"<<w<<' '<<h<<"\n255\n";
        for(uint32_t c:shot) out.write(reinterpret_cast<const char*>(&c),3);
        CHECK(out.good());
        // What is seen in the window at the aim is the yellow cross, at its place.
        CHECK(std::abs(mark->x-.5f)<1e-3f && std::abs(mark->y-desktop::framing().aim)<1e-3f);
        size_t outside=0,cabin=0;
        for(size_t i=0;i<shot.size();++i){
            int most=0;
            for(int k:{0,8,16}) most=std::max(most,std::abs(int(shot[i]>>k&255)-int(world[i]>>k&255)));
            (most<=3?outside:cabin)++;
        }
        std::cout<<name<<": outside "<<100*outside/shot.size()<<"%, cabin and HUD "<<100*cabin/shot.size()<<"%\n";
        CHECK(cabin>shot.size()/10 && (xr.cabin().starting() || outside>shot.size()/20));
        // The circle's middle is the cross, and the compass is a line above the desk, not on the instruments.
        if(!art.w && h>=360 && pins.count && shown->panel){
            const auto at=[&](uint32_t y){return shot[size_t(y)*w+w/2];};
            uint32_t upper=h,lower=0;    // the line is one or two pixels in a small window: its two crossings
            const uint32_t mid=uint32_t(desktop::framing().aim*h);
            for(uint32_t y=mid-h/9;y<mid+h/9;++y) if((at(y)&255)<130 && (at(y)>>8&255)>170 && (at(y)>>16&255)>200){upper=std::min(upper,y);lower=y;}
            CHECK(lower>upper+h/12 && std::abs((upper+lower+1)*.5f-desktop::framing().aim*h)<1.5f);
            const auto& compass=pins.part[pins.count-1];
            int high=0,elsewhere=0;
            for(uint32_t y=0;y<h;++y) if((at(y)&255)>200 && (at(y)>>8&255)>120 && (at(y)>>8&255)<200 && (at(y)>>16&255)<60){
                const float v=(y+.5f)/h;
                (v>compass[1]-pins.lift && v<compass[3]-pins.lift?high:elsewhere)++;
            }
            CHECK(pins.lift>.1f && high>h/100 && !elsewhere);
        }
        // The AP is on the panel alone, not in the air to its left as well: there only while the game's menu wants the whole HUD.
        if(!art.w && h>=360){       // no window of a player is smaller
            size_t air=0;
            for(size_t i=0;i<shot.size();++i) air+=i%w<w*.35f && (shot[i]&255)>140 && (shot[i]>>8&255)<100 && (shot[i]>>16&255)>140;
            CHECK(xr.menuOpen()?air>shot.size()/2000:air==0);
        }
    };
    // Another size of the window, as when the player drags it.
    const auto size=[&](Screen& to){
        if(on==&to) return;
        CHECK(!xr.fits(to.f));
        xr.disconnect();
        CHECK(xr.connect(to.f,{}) && xr.fits(to.f) && !xr.failed());
        on=&to;
    };
    for(int i=0;i<4;++i) frame(0,0,nullptr);
    frame(0,0,"ahead");
    frame(.35f,.35f,"up");
    frame(-.35f,-.35f,"down");
    if(GetEnvironmentVariableW(L"AC6VR_DESKTOP_PICTURES",nullptr,0)){std::cout<<"pictures "<<w<<'x'<<h<<"\n";return true;}  // of this size only
    // Without the MOD's pad the game has its own: nothing is sent, but the sticks in the cabin go along.
    CHECK(!xr.pad() && xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched);
    xr.simulatedPad.sThumbLY=32767;xr.simulatedPad.sThumbRX=-32768;
    frame(0,0,nullptr);
    CHECK(xr.cabin().levers.side[0].axis.y>.95f && xr.cabin().levers.side[1].axis.x<-.95f && !xr.pad());
    frame(0,0,"sticks");
    xr.simulatedPad={};
    frame(0,0,nullptr);
    CHECK(xr.cabin().levers.side[0].axis.y==0 && xr.cabin().levers.side[0].latched);
    // A menu, a load, a film: no picture of ours, and the hands are back on the sticks two frames later.
    for(int i=0;i<3;++i){CHECK(xr.start(on->aspect));CHECK(!xr.finish(nullptr,&on->f));}
    frame(0,0,nullptr);frame(0,0,nullptr);frame(0,0,nullptr);
    CHECK(xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched);
    // A cold sortie: dark until the player holds the button, then switch by switch, and the hands are back on the sticks.
    xr.simulatedIgnition(true);
    xr.follow({scene::Edge::none,true,false});
    for(int i=0;i<3;++i) frame(0,0,nullptr);
    CHECK(xr.cabin().starting() && !xr.cabin().ignition.powered);
    frame(0,0,"cold");
    // The game's menu over the dark cabin is seen, and it keeps the button.
    const auto alone=shot;
    xr.menus(true);
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;
    size(quick);
    for(int i=0;i<60;++i) frame(0,0,nullptr);
    CHECK(xr.cabin().starting() && std::ranges::all_of(xr.cabin().ignition.travel,[](float v){return v==0;}));
    size(first);
    for(int i=0;i<2;++i) frame(0,0,nullptr);
    frame(0,0,"cold-menu");
    size_t menu=0;
    for(size_t i=0;i<shot.size();++i) menu+=shot[i]!=alone[i];
    CHECK(menu>shot.size()/400);
    xr.simulatedPad={};
    xr.menus(false);
    size(quick);
    frame(0,0,nullptr);
    xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;
    int shots=0;
    for(int i=0;i<900 && !xr.cabin().ignition.powered;++i){
        const int in=int(std::count(std::begin(xr.cabin().ignition.travel),std::end(xr.cabin().ignition.travel),1.f));
        if(in>=3 && !shots++) frame(0,0,"switches");
        else frame(0,0,nullptr);
    }
    CHECK(xr.cabin().ignition.powered && shots);
    xr.simulatedPad={};
    for(int i=0;i<900 && xr.cabin().starting();++i) frame(0,0,nullptr);
    CHECK(!xr.cabin().starting());
    for(int i=0;i<4;++i) frame(0,0,nullptr);
    CHECK(xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched);
    frame(0,0,"started");
    // The next sortie (BACKLOG 161): dark for as long as nobody presses, also with A down since the scene before it. Then one press of
    // A, or of Z, for all of it. Nothing of the player's gets to the AC in between.
    for(const bool z:{false,true}){
        const auto set=[&](bool on){if(z) xr.simulatedStartKey=on;else xr.simulatedPad.wButtons=on?XINPUT_GAMEPAD_A:0;};
        size(quick);
        set(true);
        xr.follow({scene::Edge::none,true,true});xr.follow({scene::Edge::none,false,true});
        const auto dark=[&](int n){
            for(int i=0;i<n;++i){
                frame(0,0,nullptr);
                CHECK(xr.cabin().starting() && std::ranges::all_of(xr.cabin().ignition.travel,[](float v){return v==0;}) && xr.powerless() && xr.disarmed());
            }
        };
        dark(90);set(false);dark(90);
        // The friends are still in their film (BACKLOG 203): no button starts anything, nor one that is held on to the end of the wait.
        starthold::set(true);dark(4);
        CHECK(xr.awaits() && !xr.cabin().ignition.startEnabled);
        set(true);dark(20);set(false);dark(4);
        if(!z){
            xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;dark(60);
            starthold::set(false);dark(60);
            xr.simulatedPad={};
        }
        starthold::set(false);dark(30);
        CHECK(!xr.awaits() && xr.cabin().ignition.startEnabled);
        // Mission 2010 alone, as somebody plays it first (BACKLOG 197): a tutorial window opens before the start. It waits, and nothing
        // of it is seen. Asked for it is there, and gone when it is closed; and one that nobody asks for is there with the picture.
        constexpr scene::Step window{.play=true,.window=true};
        xr.follow(window);dark(30);
        CHECK(xr.windowWaits());
        if(z){
            xr.showWindow();
            asksWindow=true;
            for(int i=0;i<30;++i) frame(0,0,nullptr);
            CHECK(xr.cabin().starting() && !xr.powerless() && xr.disarmed());
            asksWindow=false;
            xr.follow({scene::Edge::none,false,true});dark(30);
            xr.follow(window);dark(30);
        }
        set(true);frame(0,0,nullptr);set(false);
        int n=1;
        for(;n<600 && !xr.cabin().ignition.powered;++n) frame(0,0,nullptr);
        CHECK(xr.cabin().ignition.powered && xr.powerless() && xr.disarmed());
        std::cout<<(z?"Z":"A")<<": the starter "<<n<<" pictures after the press\n";
        for(int i=0;i<900 && xr.cabin().starting();++i) frame(0,0,nullptr);
        CHECK(!xr.cabin().starting() && !xr.powerless() && !xr.disarmed() && !xr.windowWaits());
        for(int i=0;i<30;++i) frame(0,0,nullptr);
        xr.follow({scene::Edge::none,false,true});
        CHECK(xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched && !allylock::board().on());
    }
    size(first);
    for(int i=0;i<4;++i) frame(0,0,nullptr);
    // The same button held for longer, once let go of: the left hand on IFF OVERRIDE, one push for a hold. The right one stays.
    CHECK(!allylock::board().on());
    const auto hold=[&](int frames,const char* name){
        bool right=true;
        xr.simulatedPad.wButtons=XINPUT_GAMEPAD_BACK;
        for(int i=0;i<frames;++i){
            const bool was=allylock::board().on();
            frame(0,0,nullptr);
            right&=xr.cabin().levers.side[1].latched;
            if(was!=allylock::board().on()){
                if(name) frame(0,0,name);
                frames=std::min(frames,i+60);           // one second more: still the one push
            }
        }
        xr.simulatedPad={};
        for(int i=0;i<200 && !(i>1 && xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched);++i) frame(0,0,nullptr);
        CHECK(right && xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched && !xr.cabin().starting());
    };
    hold(300,"iff-push");
    CHECK(allylock::board().on());
    frame(0,0,"iff-open");
    hold(300,nullptr);
    CHECK(!allylock::board().on());
    // The scan button held: the right hand on AUTO SCAN, which then asks every half second; and off again.
    const auto scan=[&](const char* name){
        int asked=0;
        xr.simulatedPad.wButtons=XINPUT_GAMEPAD_DPAD_DOWN;
        for(int i=0;i<150;++i){
            const bool was=xr.cabin().scan.automatic;
            frame(0,0,nullptr);
            CHECK(xr.cabin().levers.side[0].latched);
            if(name && was!=xr.cabin().scan.automatic){frame(0,0,name);name=nullptr;}
        }
        xr.simulatedPad={};
        for(int i=0;i<120;++i){frame(0,0,nullptr);asked+=xr.scanRequest().hand>=0;}
        CHECK(xr.cabin().levers.side[1].latched && !xr.cabin().starting());
        return asked;
    };
    CHECK(!xr.cabin().scan.automatic);
    int asked=scan("auto-scan");
    CHECK(xr.cabin().scan.automatic && asked>=3 && asked<=4 && !allylock::board().on());
    asked=scan(nullptr);
    CHECK(!xr.cabin().scan.automatic && !asked);
    // Another size of the window in the middle of a sortie: the pictures and the cabin's depth go along, the cabin stays on.
    {
        Screen other{dev.Get(),queue.Get(),w*3/4&~7u,h*3/4&~7u,art};
        size(other);
        for(int i=0;i<4;++i) frame(0,0,nullptr);
        frame(0,0,"resized");
        CHECK(!xr.cabin().starting() && xr.cabin().levers.side[0].latched && xr.cabin().levers.side[1].latched);
        size(first);
        for(int i=0;i<4;++i) frame(0,0,nullptr);
    }
    // The normal view: the game's own picture, and over it the lines that the headset has in its HUD panel.
    {
        auto& [px,back,dark,light,aspect,f,hud]=*on;
        const auto lines=[&](bool play,bool skip,const char* name){  // ink in the bar under the reticle, in the corner, elsewhere
            std::array<size_t,3> ink{};
            const auto began=GetTickCount64();
            for(int i=0;i<200 || GetTickCount64()-began<60000;++i){ // the letters are made on a thread of their own, a slow one when the PC is full
                px.fill(back.Get(),D3D12_RESOURCE_STATE_PRESENT,[](float,float){return 0xff404040u;});
                CHECK(xr.start(aspect));
                CHECK(!xr.finish(nullptr,&f));
                xr.showReboot({true,true,false,1.f,0.f});
                xr.skipNote(skip);
                xr.pagesOnWindow(f,play);
                ink={};
                const auto got=px.read(back.Get(),D3D12_RESOURCE_STATE_PRESENT);
                const auto stage=HudStage::of(f.width,f.height);
                for(size_t k=0;k<got.size();++k){
                    if(got[k]==0xff404040u) continue;
                    const float x=(k%f.width-stage.left)/stage.width*1920,y=(k/f.width-stage.top)/stage.height*1080;
                    ++ink[y>640 && y<700 && x>560 && x<1360?0:y>56 && y<108 && x>1552 && x<1868?1:2];
                }
                if(name && (ink[0]>0)==play && (ink[1]>0)==skip){
                    std::ofstream out(dir/(std::string(name)+".ppm"),std::ios::binary);
                    out<<"P6\n"<<f.width<<' '<<f.height<<"\n255\n";
                    for(uint32_t c:got) out.write(reinterpret_cast<const char*>(&c),3);
                    break;
                }
                if(!name && i>5) break;
                Sleep(20);
            }
            return ink;
        };
        auto ink=lines(true,true,"window-lines");
        CHECK(ink[0]>f.width*f.height/400 && ink[1]>f.width*f.height/400 && !ink[2]);
        ink=lines(false,true,nullptr);CHECK(!ink[0] && ink[1] && !ink[2]);      // a cutscene
        // The co-op has taken it on, and the AC stands again: READY stays a moment, then the picture is the game's alone.
        const auto after=[&](Cockpit::Reboot now,int frames){
            size_t ink=0;
            for(int i=0;i<frames;++i){
                if(i+1==frames || !(i%30)) px.fill(back.Get(),D3D12_RESOURCE_STATE_PRESENT,[](float,float){return 0xff404040u;});
                CHECK(xr.start(aspect));
                CHECK(!xr.finish(nullptr,&f));
                xr.showReboot(now);
                xr.skipNote(false);
                xr.pagesOnWindow(f,true);
            }
            for(uint32_t c:px.read(back.Get(),D3D12_RESOURCE_STATE_PRESENT)) ink+=c!=0xff404040u;
            return ink;
        };
        // Out of a cutscene there is no line before this one: its letters are waited for, however long a busy PC takes for them.
        const auto soon=[&](Cockpit::Reboot now){
            for(int i=0;i<200;++i){
                if(after(now,1)) return true;
                Sleep(20);
            }
            return false;
        };
        CHECK(soon({true,true,true,1.f,0.f}));
        for(int i=0;i<5;++i){                                    // and that one stays until READY has its letters
            CHECK(after({},1));
            Sleep(20);
        }
        CHECK(after({},60));                                     // about a second
        CHECK(!after({},150));                                   // 60 pictures a second here: 2.5 s are over
        ink=lines(false,false,nullptr);CHECK(!ink[0] && !ink[1] && !ink[2]);
        xr.showReboot({});
        frame(0,0,nullptr);
        // HDR is switched: the picture has another format, and the line comes again with letters of its own, or not at all.
        desktop::WindowNotes notes;
        const auto comes=[&](ID3D12Resource* to,std::wstring_view text,size_t parts){
            for(int i=0;i<200;++i){
                notes.draw(f.device,f.queue,to,D3D12_RESOURCE_STATE_PRESENT,text,false);
                picture();
                if(notes.count()) return notes.count()==parts;
                Sleep(20);
            }
            return false;
        };
        auto d=back->GetDesc();
        d.Format=DXGI_FORMAT_R10G10B10A2_UNORM;
        const D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        ComPtr<ID3D12Resource> hdr;
        CHECK(SUCCEEDED(dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_PRESENT,nullptr,IID_PPV_ARGS(&hdr))));
        CHECK(comes(back.Get(),L"READY",2));                     // the bar and its text
        CHECK(comes(hdr.Get(),L"REBOOT 70%",5));                 // the bar, REBOOT, 7, 0, %
        // The lamp of the microphone, alone and as the headset's flat screen has it: its plate, its edge, the words, four bars while it is open.
        const auto lamp=[&](const voicemark::Face& face,size_t parts){
            for(int i=0;i<200;++i){
                notes.draw(f.device,f.queue,hdr.Get(),D3D12_RESOURCE_STATE_PRESENT,{},false,face);
                picture();
                if(notes.count()) return notes.count()==parts;
                Sleep(20);
            }
            return false;
        };
        CHECK(lamp({voicemark::Mic::Open,false,2,true},7));
        CHECK(lamp({voicemark::Mic::Muted,false,0,false},3));
        const auto had=notes.count();
        notes.draw(f.device,f.queue,hdr.Get(),D3D12_RESOURCE_STATE_PRESENT,{},false,{});      // no lobby: nothing is touched
        CHECK(notes.count()==had);
    }
    // A cut is the game's own picture there (addon.cpp disarms the camera), never the cinema frame.
    xr.follow({scene::Edge::on,false,false});
    CHECK(!xr.cinemaActive());
    frame(0,0,nullptr);
    CHECK(!xr.failed());
    // And not one word with an OpenXR runtime.
    CHECK(!allocated && !predicted && !inFrame && paths.empty() && !poseAction && !forceAction);
    std::cout<<"PASS desktop runtime "<<w<<'x'<<h<<": one eye, HUD at the aim, sticks, menus, no OpenXR\n";
    ervr::LogShutdown();
    return true;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3 && argc!=5 && argc!=6){std::cerr<<"usage: desktop_runtime_test <cockpit.ac6mesh> <scratch dir> [width height [hud.ppm]]\n";return 2;}
    _putenv_s("AC6VR_DISPLAY","1");
    return desk(argv[1],argv[2],argc>4?_wtoi(argv[3]):960,argc>4?_wtoi(argv[4]):540,argc>5?argv[5]:L"")?0:1;
}
