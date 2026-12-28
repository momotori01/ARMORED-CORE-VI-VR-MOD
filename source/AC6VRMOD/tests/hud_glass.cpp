// The game's HUD on the display of the cabin (hud_glass.hpp), as the headset shows it: the real Display and Cockpit on the
// scripted OpenXR runtime of seat_runtime.cpp, both eyes on WARP, and what is left as a layer laid over them. No headset, no
// game. Nothing here asks how the HUD got there, so the same test runs on an older tree, and has to fail there.
//
//   hud_glass_test <cockpit.ac6mesh> <scratch dir> [hud.ppm]     hud.ppm: a 16:9 picture of the game's HUD over black, for the
//                                                                pictures; AC6VR_GLASS_PICTURES=1: larger ones, and no checks
#define wmain seatRuntimeMain
#include "seat_runtime.cpp"
#undef wmain
#include "view_surround.hpp"
#include <fstream>
#include <functional>

namespace {
using Microsoft::WRL::ComPtr;
int failures;
#define EXPECT(x) do{if(!(x)){std::cout<<"FAILED line "<<__LINE__<<" "<<#x<<"\n";++failures;}}while(false)
constexpr uint32_t W=1280,H=720;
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
    void fill(ID3D12Resource* t,D3D12_RESOURCE_STATES state,const std::function<uint32_t(float,float)>& colour){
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
int part(uint32_t c,int k){return int(c>>(8*k)&255);}
int apart(uint32_t a,uint32_t b){int m=0;for(int k=0;k<3;++k) m=std::max(m,std::abs(part(a,k)-part(b,k)));return m;}
int bright(uint32_t c){return std::max({part(c,0),part(c,1),part(c,2)});}
constexpr uint32_t Black=0xff000000u,White=0xffffffffu;
using Paint=std::function<uint32_t(float,float)>;   // u, v of a picture
const Paint nothing_=[](float,float){return 0u;};

struct Stage {
    ComPtr<ID3D12Device> dev;ComPtr<ID3D12CommandQueue> queue;
    std::unique_ptr<Pixels> game,eye;
    ComPtr<ID3D12Resource> back,dark,light;
    ervr::Dx12Frame f{};ervr::HudFrame hud{};
    std::unique_ptr<Display> xr;
    Seat seat;
    std::optional<Pair> pair;
    std::optional<Camera> aim;              // the game's camera, against the seat; none: straight ahead
    std::optional<Vec> home;                // the seat's shift, right, up, forward; none: as the Display has it
    std::optional<Display::Shown> shown;    // as of the last frame, for its pose and size
    float nod{};                            // radians: the pilot looks up, and down with less than nothing
    bool layered{};                         // the HUD was a layer over the eyes
    struct Both {std::vector<uint32_t> of[2];};
    void open(const std::wstring& mesh){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;
        CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
              SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev))));
        D3D12_COMMAND_QUEUE_DESC q{};
        CHECK(SUCCEEDED(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))));
        device=dev.Get();drawing=queue.Get();
        game=std::make_unique<Pixels>(dev.Get(),queue.Get(),W,H);
        eye=std::make_unique<Pixels>(dev.Get(),queue.Get(),eyeSide,eyeSide);
        back=game->texture(D3D12_RESOURCE_STATE_PRESENT);
        dark=game->texture(D3D12_RESOURCE_STATE_RENDER_TARGET);light=game->texture(D3D12_RESOURCE_STATE_RENDER_TARGET);
        f={dev.Get(),queue.Get(),back.Get(),W,H,DXGI_FORMAT_R8G8B8A8_UNORM};
        hud={true,dark.Get(),light.Get(),f.format,W,H};
        xr=std::make_unique<Display>();
        CHECK(xr->open(f,true,mesh) && xr->hudEnabled() && xr->cabin().ready());
    }
    void world(const Paint& p){game->fill(back.Get(),D3D12_RESOURCE_STATE_PRESENT,p);}
    // The HUD by its own colours, opaque where it is not 0.
    void ink(const Paint& p){
        game->fill(dark.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,p);
        game->fill(light.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,[&](float u,float v){const auto c=p(u,v);return c?c:White;});
    }
    // One picture of the headset. `core`: the AC. With `look` both eyes are read back, a layer over them.
    Both frame(unsigned core,bool look=true){
        const auto t=xr->start(float(W)/H);
        CHECK(t);
        if(t->recenter) seat.recenter();
        Limits limits;
        limits.home=home.value_or(t->home);
        XrView eyes[2]{t->eyes[0],t->eyes[1]};
        for(auto& e:eyes){
            const Rot q=e.pose.orientation;
            const float s=std::sin(.5f*nod),c=std::cos(.5f*nod);
            e.pose.orientation={q.x*c+q.w*s,q.y*c+q.z*s,q.z*c-q.y*s,q.w*c-q.x*s};      // q * (s, 0, 0, c)
        }
        pair=seat.locate(t->time,{},eyes,float(W)/H,limits);
        CHECK(pair);
        if(aim) pair->gameBase=*aim;
        pair->gameFov=.7853982f;pair->gameAspect=float(W)/H;
        pair->lining.emplace();
        pair->lining->core=core;
        xr->instruments(hud);
        CHECK(xr->copy(f,*pair,0) && xr->copy(f,*pair,1) && xr->copyHud(f,hud));
        shown=xr->shown(*pair,0);
        CHECK(shown);
        layered=shown->panel!=nullptr;
        CHECK(xr->finish(&*pair));
        picture();
        Both out;
        if(!look) return out;
        std::vector<uint32_t> panel;
        if(layered) panel=game->read(images[2].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET);
        for(int i=0;i<2;++i){
            out.of[i]=eye->read(images[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET);
            if(!layered) continue;
            const auto at=viewsurround::board(pair->eye[i].view,shown->pose,shown->size);
            CHECK(at);
            const auto& m=at->warp;
            for(uint32_t y=0;y<eyeSide;++y) for(uint32_t x=0;x<eyeSide;++x){
                const float u=(x+.5f)/eyeSide,v=(y+.5f)/eyeSide;
                const float a=m[0]+u*m[4]+v*m[8],b=m[1]+u*m[5]+v*m[9],c=m[2]+u*m[6]+v*m[10];
                if(!(c>0) || std::abs(a)>=c || std::abs(b)>=c) continue;
                const uint32_t s=panel[size_t(std::min<int>(H-1,int((.5f-.5f*b/c)*H)))*W+std::min<int>(W-1,int((.5f+.5f*a/c)*W))];
                auto& to=out.of[i][size_t(y)*eyeSide+x];
                uint32_t sum=Black;
                for(int k=0;k<3;++k) sum|=uint32_t(std::min(255,part(s,k)+part(to,k)*(255-part(s,3))/255))<<(8*k);
                to=sum;
            }
        }
        return out;
    }
    void press(int key){xr->simulatedKeys[key]=true;frame(0,false);xr->simulatedKeys[key]=false;frame(0,false);}
};
void save(const std::filesystem::path& file,const std::vector<uint32_t>& c,uint32_t w){
    std::ofstream out(file,std::ios::binary);
    out<<"P6\n"<<w<<' '<<c.size()/w<<"\n255\n";
    for(uint32_t p:c) out.write(reinterpret_cast<const char*>(&p),3);
    CHECK(out.good());
}
// What the instruments read of the HUD, with a rim: no ink of these tests lies there.
bool gauge(float u,float v,float rim=14){
    for(const auto& r:PanelMask::source) if(u*1920>r.left-rim && u*1920<r.right+rim && v*1080>r.top-rim && v*1080<r.bottom+rim) return true;
    return false;
}
struct Area {float l,t,r,b;bool has(float u,float v) const {return u>l && u<r && v>t && v<b;}};   // shares of the stage
constexpr Area compass{.228f,.893f,.772f,.972f},alarm{.394f,.796f,.606f,.8236f};     // "ACS LOAD LIMIT", without the frame round the gauge
bool compassAt(float u,float v){return compass.has(u,v);}
constexpr float ringY=517.24f/1080,ringR=.09f;             // the FCS circle at rest; its radius, of the height
const Paint circle=[](float u,float v){const float x=(u-.5f)*W/H,y=v-ringY;return std::abs(std::sqrt(x*x+y*y)-ringR)<.004f?White:0u;};

struct Seen {size_t hidden{},through{},open{},inked{};};
// Behind the cabin nothing of the HUD is seen: where the world is hidden, so is a HUD that covers all of the board.
Seen seeThrough(Stage& s,unsigned core,const std::filesystem::path& picture={},Stage::Both* bare=nullptr){
    s.ink(nothing_);
    s.world([](float,float){return White;});const auto day=s.frame(core);
    s.world([](float,float){return Black;});const auto night=s.frame(core);
    s.ink([](float u,float v){return gauge(u,v)?0u:White;});const auto full=s.frame(core);
    Seen n;
    for(int i=0;i<2;++i){
        std::vector<uint32_t> map(full.of[i].size());
        for(size_t k=0;k<map.size();++k){
            const int world=apart(day.of[i][k],night.of[i][k]),hud=apart(full.of[i][k],night.of[i][k]);
            const bool hidden=world<64,through=hidden && hud>world+32;
            n.hidden+=hidden;n.through+=through;n.open+=world>240;n.inked+=world>240 && hud>200;
            map[k]=through?0xff0000ffu:hidden?0xff404040u:hud>200?0xff60c060u:0xffc0a080u;
        }
        if(!picture.empty()) save(picture.wstring()+(i?L"-R.ppm":L"-L.ppm"),map,eyeSide);
    }
    if(bare) *bare=night;
    return n;
}
float degrees(float a){return a*57.29578f;}
// The FCS circle: where each eye sees it, against a place 150 m ahead, and how large. As a disc, which 720 pixels show to a hundredth
// of a degree; the game's line is only two of them wide. And only what lies there counts: at the edges of the cabin some pixels differ in
// any two pictures, and ten of them far below moved the centre of all that differs by .2 degrees (12-24, the run of all of 42m).
const Paint disc=[](float u,float v){const float x=(u-.5f)*W/H,y=v-ringY;return x*x+y*y<ringR*ringR?White:0u;};
void circleAt(Stage& s,unsigned core){
    const auto rest=head;
    for(const Vec d:{Vec{},Vec{.0093f,-.0069f,.0051f},Vec{-.0124f,.0061f,-.0083f}}){
        head.position=plus(rest.position,d);
        s.world([](float,float){return Black;});
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink(disc);const auto with=s.frame(core);
        const auto& board=s.pair->panel;
        const Vec middle=plus(board.position,rotate(board.orientation,{0,0,2}));    // of the recentred head
        const float half=.7f*H/W,edge=std::tan(.9f),R=ringR*2*half;                 // of the board, as until 42l: 2.8 m wide, two metres away
        const float up=(1-2*ringY)*half;
        float x[2]{},most=0,off=0,size[2]{},least=1;
        for(int i=0;i<2;++i){
            const auto& e=s.pair->eye[i].view;
            const auto seen=[&](float metres){
                const Vec to=rotate(inverse(e.pose.orientation),minus(plus(middle,rotate(board.orientation,{0,up*metres,-metres})),e.pose.position));
                return std::array<float,2>{to.x/-to.z,to.y/-to.z};
            };
            const auto enemy=seen(150),place=seen(ac6::hudglass::kFar);
            double sx=0,sy=0,sum=0,part12[12]{};
            for(uint32_t y=0;y<eyeSide;++y) for(uint32_t k=0;k<eyeSide;++k){
                const int c=apart(with.of[i][size_t(y)*eyeSide+k],without.of[i][size_t(y)*eyeSide+k]);
                const float tx=((k+.5f)/eyeSide*2-1)*edge,ty=(1-(y+.5f)/eyeSide*2)*edge,ax=tx-enemy[0],ay=ty-enemy[1];
                if(c<24 || ax*ax+ay*ay>1.96f*R*R) continue;
                sx+=tx*c;sy+=ty*c;sum+=c;
                part12[int((std::atan2(ay,ax)/6.2831853f+1)*12)%12]+=c;
            }
            EXPECT(sum>0);
            if(!(sum>0)){head=rest;return;}
            const float at[2]{degrees(std::atan(float(sx/sum))),degrees(std::atan(float(sy/sum)))};
            x[i]=at[0]-degrees(std::atan(enemy[0]));
            most=std::max({most,std::abs(x[i]),std::abs(at[1]-degrees(std::atan(enemy[1])))});
            off=std::max({off,std::abs(at[0]-degrees(std::atan(place[0]))),std::abs(at[1]-degrees(std::atan(place[1])))});
            const float pixel=2*edge/eyeSide;
            size[i]=float(std::sqrt(sum/255/3.14159265*pixel*pixel)/R);
            for(double p:part12) least=std::min(least,float(p*12/sum));
        }
        std::cout<<"  circle against an enemy at 150 m, head "<<d.x<<' '<<d.y<<' '<<d.z<<": left eye "<<x[0]<<", right eye "<<x[1]<<" degrees, "<<off<<" from its place on the board; size "
                 <<size[0]<<" and "<<size[1]<<" of the one until 42l; the weakest twelfth of it "<<least<<"\n";
        EXPECT(std::abs(x[0]-x[1])<.08f && most<.06f && off<.02f);
        EXPECT(least>.85f);                                 // nothing stands before a part of it
        for(float k:size) EXPECT(k>.97f && k<1.04f);
    }
    head=rest;
}
// A part of the HUD: how much of its width shows its upper half and its lower half, eye by eye; and how high it is.
struct Strip {float shown[2]{},degreesWide[2]{},middle[2]{};bool whole() const {return std::min(shown[0],shown[1])>.97f;}};
// The compass, red over blue, and the warning, green over yellow. The cabin has lamps of its own in these colours: `bare` is the
// same place without a HUD, and only what the HUD changes there counts.
struct Strips {Strip compass,alarm;};
Strips strips(Stage& s,unsigned core,const Stage::Both* bare=nullptr,const std::filesystem::path& picture={}){
    s.world([](float,float){return Black;});
    Stage::Both own;
    if(!bare){s.ink(nothing_);own=s.frame(core);bare=&own;}
    s.ink([](float u,float v){
        for(const auto* a:{&compass,&alarm}) if(a->has(u,v) && !gauge(u,v,2)){   // what the instruments read, they show again; the warning ends where the ACS begins
            const bool upper=v<(a->t+a->b)*.5f;
            return a==&compass?upper?0xff0000ffu:0xffff0000u:upper?0xff00ff00u:0xff00ffffu;
        }
        return 0u;
    });
    const auto look=s.frame(core);
    if(!picture.empty()) for(int i=0;i<2;++i) save(picture.wstring()+(i?L"-R.ppm":L"-L.ppm"),look.of[i],eyeSide);
    Strips out;
    const float edge=std::tan(.9f);
    for(int i=0;i<2;++i) for(int k=0;k<2;++k){
        auto& to=k?out.alarm:out.compass;
        int whole=0,columns=0,first=-1,last=-1;
        double high=0;int n=0;
        std::vector<std::array<int,2>> of(eyeSide);
        for(uint32_t y=0;y<eyeSide;++y) for(uint32_t x=0;x<eyeSide;++x){
            const size_t at=size_t(y)*eyeSide+x;
            const auto c=look.of[i][at];
            if(apart(c,bare->of[i][at])<100) continue;
            const bool r=part(c,0)>150,g=part(c,1)>150,b=part(c,2)>150;
            const bool dark=(r || part(c,0)<90) && (g || part(c,1)<90) && (b || part(c,2)<90);
            const bool upper=dark && (k?g && !r && !b:r && !g && !b),lower=dark && (k?g && r && !b:b && !r && !g);
            if(!upper && !lower) continue;
            ++of[x][lower];
            high+=degrees(std::atan((1-(y+.5f)/eyeSide*2)*edge));++n;
        }
        for(uint32_t x=0;x<eyeSide;++x) if(of[x][0]>1){if(first<0) first=int(x);last=int(x);}
        for(int x=first;x>=0 && x<=last;++x){++columns;whole+=of[x][0]>1 && of[x][1]*10>=of[x][0]*7;}
        const auto tx=[&](int x){return degrees(std::atan(((x+.5f)/eyeSide*2-1)*edge));};
        to.shown[i]=columns?float(whole)/columns:0;
        to.degreesWide[i]=first<0?0:tx(last)-tx(first);
        to.middle[i]=n?float(high/n):0;
    }
    return out;
}
// The circle stands where the AC aims (hud_aim.hpp, BACKLOG 127), as large as ever and whole, and nothing else of the HUD moves. The compass
// gives way to the circle. Behind the instruments: behindThem() below.
Camera aiming(float side,float up){
    const float cs=std::cos(side),ss=std::sin(side),cu=std::cos(up),su=std::sin(up);
    return {{cs,0,-ss},{-ss*su,cu,-cs*su},{ss*cu,su,cs*cu},{}};
}
// The next picture comes after a gap: the circle is where the AC aims at once, and need not be waited for (hudaim::Follow::kGap).
void settle(Stage& s,unsigned core){
    period=300'000'000;
    s.frame(core,false);
    period=11'111'111;
    s.frame(core,false);
}
void aimsAt(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,rest=std::atan((1-2*ringY)*half),edge=std::tan(.9f),want=std::atan(ringR*2*half)/d;
    s.world([](float,float){return Black;});
    struct Case {float side,up;Vec home;};
    for(const Case& c:{Case{0,-5,{0,0,.10f}},Case{0,8,{0,0,.10f}},Case{0,30,{0,0,.10f}},Case{14,-4,{0,0,.10f}},Case{-30,12,{0,0,.10f}}}){
        s.home=c.home;
        s.aim=aiming(c.side*d,c.up*d);
        settle(s,core);
        const auto spot=hudaim::place({c.side*d,c.up*d},c.home);
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink(disc);const auto with=s.frame(core);
        // Plates of the board that have nothing to do with the circle: at the side, and where the game writes the second line of the COM
        // and the time limit.
        const auto plate=[](float u,float v){return u>.12f && u<.16f && v>.30f && v<.36f || u>.42f && u<.58f && v>.165f && v<.2115f?White:0u;};
        s.ink(plate);const auto third=s.frame(core);
        s.aim.reset();settle(s,core);
        s.ink(nothing_);const auto bare=s.frame(core);
        s.ink(plate);const auto plain=s.frame(core);
        float at[2]{},high[2]{},large[2]{};
        size_t marks=0,moved=0,inked=0;
        for(int i=0;i<2;++i){
            const auto& q=s.pair->eye[i].view.pose.orientation;
            double x=0,y=0,z=0,sum=0,solid=0;
            const float pixel=2*edge/eyeSide;
            for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
                const size_t k=size_t(v)*eyeSide+u;
                const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(q,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
                const float n=std::sqrt(dot(way,way));
                if(const int m=apart(with.of[i][k],without.of[i][k]);m>=24){x+=way.x/n*m;y+=way.y/n*m;z-=way.z/n*m;sum+=m;solid+=m/255.*pixel*pixel/(n*n*n);}
                // The marks are in the circle and where it is at rest. Lamps of the cabin change from picture to picture, too, but not there.
                const hudaim::Look l{std::atan2(way.x,-way.z),std::atan2(way.y,std::hypot(way.x,way.z))};
                const auto about=[&](hudaim::Look middle){return hudaim::size(hudaim::between({middle.side,middle.up+rest},l))<8*d;};
                if(about({}) || about(spot.at)) marks+=apart(without.of[i][k],bare.of[i][k])>60;
                const int a=apart(third.of[i][k],without.of[i][k]),b=apart(plain.of[i][k],bare.of[i][k]);
                moved+=std::abs(a-b)>40;inked+=b>200;
            }
            at[i]=float(std::atan2(x,z))/d;high[i]=float(std::atan2(y,std::hypot(x,z)))/d;
            large[i]=sum>0?float(std::sqrt(solid/3.14159265))/d:0;
        }
        std::cout<<"aim "<<c.side<<" to the side, "<<c.up<<" up, seat up "<<c.home.y<<": the circle at "<<at[0]<<" and "<<at[1]<<", "<<high[0]<<" and "<<high[1]<<" high (to be "<<spot.at.side/d<<", "<<(spot.at.up+rest)/d
                 <<"), "<<large[0]<<" and "<<large[1]<<" degrees large of "<<want<<"; "<<marks<<" pixels of marks, "<<hudaim::size(spot.beyond)/d<<" beyond, "<<hudaim::size(spot.ahead)/d<<" from ahead; a plate of "<<inked<<", "<<moved<<" of it changed\n";
        for(int i=0;i<2;++i){
            EXPECT(std::abs(at[i]-spot.at.side/d)<.35f && std::abs(high[i]-(spot.at.up+rest)/d)<.35f);
            EXPECT(large[i]>.95f*want && large[i]<1.05f*want);
        }
        // One mark is about 26 pixels of both eyes together.
        int told=0;
        for(const float from:{4*d,14*d,27*d}) told+=hudaim::size(spot.beyond)>from;
        for(const float from:{22*d,36*d,52*d}) told+=hudaim::size(spot.ahead)>from;
        EXPECT(told?marks>size_t(told)*18 && marks<size_t(told)*40:marks==0);
        EXPECT(inked>40 && moved<=inked/20);
    }
    // The compass, all of it ink, and the circle in it: nothing of the compass within the circle, and it is there on both sides.
    s.home=Vec{0,0,.10f};
    for(const float up:{0.f,18.f}){
        s.aim=aiming(0,up*d);
        settle(s,core);
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink([](float u,float v){return compassAt(u,v)?White:0u;});const auto with=s.frame(core);
        size_t inside=0,beside=0;
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            if(apart(with.of[i][size_t(v)*eyeSide+u],without.of[i][size_t(v)*eyeSide+u])<30) continue;
            const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            const hudaim::Look l{std::atan2(way.x,-way.z),std::atan2(way.y,std::hypot(way.x,way.z))};
            if(l.up<8*d) continue;                      // the instruments show some of the HUD again
            (hudaim::size(hudaim::between({0,rest+up*d},l))<7*d?inside:beside)++;
        }
        std::cout<<"compass with the circle "<<up<<" up: "<<inside<<" pixels in it, "<<beside<<" beside it\n";
        EXPECT(inside==0 && beside>2000);
    }
    s.home.reset();s.aim.reset();
    settle(s,core);
}
// What hangs on the circle goes with it in one piece: over it "LOWER AREA LIMIT" and the red arc of an attack from ahead, of which the glow
// stayed behind; under it the arc of an attack from behind and the ACCESS prompt, which no seat and no aim puts behind the instruments.
void hangsOn(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,edge=std::tan(.9f),pixel=2*edge/eyeSide;
    s.world([](float,float){return Black;});
    const std::array<Area,2> parts{Area{.42f,.215f,.58f,.284f},Area{.42f,.72f,.58f,.7819f}};
    double usual[2]{};
    struct Case {float side,up;Vec home;};
    for(const Case& c:{Case{0,0,{0,0,.10f}},Case{0,-5,{0,0,.10f}},Case{14,-4,{0,0,.10f}},Case{0,-40,{0,0,.10f}},Case{0,0,{0,-.078f,.11f}},Case{0,-40,{0,-.078f,.11f}}}){
        s.home=c.home;
        s.aim=aiming(c.side*d,c.up*d);
        settle(s,core);
        const auto spot=hudaim::place({c.side*d,c.up*d},c.home);
        s.ink(nothing_);const auto without=s.frame(core);
        for(int k=0;k<2;++k){
            s.ink([&](float u,float v){return parts[k].has(u,v)?White:0u;});const auto with=s.frame(core);
            const float middle=std::atan((1-(parts[k].t+parts[k].b))*half),low=std::atan((1-2*parts[k].b)*half);
            const float up=k?hudglass::lifts(c.home,spot).under:hudglass::lifts(c.home,spot).front;
            double x=0,y=0,z=0,sum=0,solid=0,stray=0;
            float bottom=90;
            for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
                const int m=apart(with.of[i][size_t(v)*eyeSide+u],without.of[i][size_t(v)*eyeSide+u]);
                if(m<24) continue;
                const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
                const float n=std::sqrt(dot(way,way));
                const hudaim::Look l{std::atan2(way.x,-way.z),std::atan2(way.y,std::hypot(way.x,way.z))};
                const double part=m/255.*pixel*pixel/(n*n*n);
                if(hudaim::size(hudaim::between({spot.at.side,middle+up},l))>9*d){stray+=part;continue;}
                x+=way.x/n*m;y+=way.y/n*m;z-=way.z/n*m;sum+=m;solid+=part;
                if(m>100) bottom=std::min(bottom,l.up/d);
            }
            const float side=float(std::atan2(x,z))/d,high=float(std::atan2(y,std::hypot(x,z)))/d;
            if(usual[k]==0) usual[k]=solid;
            std::cout<<(k?"under":"over")<<" the circle, aim "<<c.side<<" to the side, "<<c.up<<" up, seat up "<<c.home.y<<": at "<<side<<", "<<high<<" high (to be "<<spot.at.side/d<<", "<<(middle+up)/d
                     <<"), from "<<bottom<<" up, "<<solid/usual[k]<<" of it seen, "<<stray/usual[k]<<" elsewhere\n";
            EXPECT(sum>0 && std::abs(side-spot.at.side/d)<.35f && std::abs(high-(middle+up)/d)<.35f);
            EXPECT(solid>.96*usual[k] && solid<1.05*usual[k] && stray<.01*usual[k]);
            EXPECT(bottom>(low+up)/d-.3f);
        }
    }
    s.home.reset();s.aim.reset();
    settle(s,core);
}
// Behind the instruments and down to the pilot's feet the circle is still where the AC aims: seen wherever the world is seen there, and nowhere else.
// And marks on the edge of the instruments tell of it, while it is behind them (BACKLOG 151).
void behindThem(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,rest=std::atan((1-2*ringY)*half),edge=std::tan(.9f),want=std::atan(ringR*2*half);
    float before=9;
    for(const Vec home:{Vec{0,-.078f,.11f},Vec{0,0,.10f}}) for(const auto& [side,up,nod]:{std::array{0.f,-13.f,-12.f},std::array{0.f,-20.f,-18.f},std::array{0.f,-30.f,-25.f},std::array{0.f,-45.f,-35.f},
                                                                             std::array{0.f,-55.f,-40.f},std::array{0.f,-65.f,-45.f},std::array{0.f,-75.f,-50.f},std::array{18.f,-40.f,-30.f}}){
        s.home=home;s.nod=nod*d;
        s.ink(nothing_);
        s.world([](float,float){return White;});
        settle(s,core);const auto day=s.frame(core);
        s.world([](float,float){return Black;});
        const auto bare=s.frame(core);
        s.aim=aiming(side*d,up*d);settle(s,core);
        const auto without=s.frame(core);
        s.ink(disc);const auto with=s.frame(core);
        s.aim.reset();
        const auto spot=hudaim::place({side*d,up*d},home);
        size_t whole=0,open=0,seen=0,stray=0,marks=0,wrong=0;
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            const size_t k=size_t(v)*eyeSide+u;
            const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            // By the angle to the middle of the disc: near the pilot's feet the side says little.
            const auto to=[](hudaim::Look l){return Vec{std::sin(l.side)*std::cos(l.up),std::sin(l.up),-std::cos(l.side)*std::cos(l.up)};};
            const float off=std::acos(std::clamp(dot(way,to({spot.at.side,spot.at.up+rest}))/std::sqrt(dot(way,way)),-1.f,1.f));
            const bool world=apart(day.of[i][k],bare.of[i][k])>240,drawn=apart(with.of[i][k],without.of[i][k])>100;
            if(off<want-.35f*d){++whole;open+=world;seen+=world && drawn;}
            else if(off>want+.35f*d) stray+=apart(with.of[i][k],without.of[i][k])>60 && std::atan2(way.y,-way.z)>spot.at.up-20*d && world;
            // The ladder: over the edge, in the middle of the circle's side.
            const hudaim::Look l{std::atan2(way.x,-way.z),std::atan2(way.y,std::hypot(way.x,way.z))};
            if(apart(without.of[i][k],bare.of[i][k])<=60) continue;
            const float high=l.up-hudaim::horizon(home,spot.at.side);
            if(std::abs(hudaim::turn(l.side-spot.at.side))<1.6f*d && high>0 && high<5.5f*d) ++marks;
            else if(high>5.5f*d && world && std::hypot(l.side,l.up-rest)>9*d) ++wrong;       // straight ahead are the marks to a circle that is far away
        }
        const float share=whole?float(seen)/whole:0;
        std::cout<<"behind the instruments, aim "<<side<<" to the side, "<<up<<" up, seat up "<<home.y<<": "<<100*share<<" % of the circle seen, "<<seen<<" of "<<open<<" pixels where the world is, "<<stray<<" elsewhere; "
                 <<marks<<" pixels of marks on the edge ("<<spot.below/d<<" degrees over it), "<<wrong<<" further up\n";
        EXPECT(whole>1500 && seen>=.97*open && stray<whole/200);
        EXPECT(spot.below<-1*d?marks==0:spot.below<4*d?marks<150:marks>40 && marks<260);
        EXPECT(wrong<10);
        if(up==-30) EXPECT(share<.05f);
        if(up==-55) before=share;
    }
    std::cout<<"at the pilot's feet "<<100*before<<" % of it\n";
    EXPECT(before>.15f);
    s.nod=0;s.home.reset();s.aim.reset();
    settle(s,core);
}
// All of the circle goes, and in one piece: where the game has it beside its rest, up to 250 pixels (of 1920) as in the flight of 2026-12-25, and the arcs
// that fly out of it when the frame of the target assist goes. Until 42n the first was cut at its side, and the others stayed where they were (BACKLOG 153).
void inOnePiece(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,edge=std::tan(.9f);
    s.world([](float,float){return Black;});
    struct Case {float side,up,x,y,from,to;};               // the aim, the place in the game, the radii of a ring there, pixels of 1920x1080
    for(const Case& c:{Case{0,9,-250,40,120,166},Case{-9,6,250,-20,120,166},Case{12,8,-120,-60,120,166},Case{0,9,0,0,325,345},Case{-9,7,60,0,325,345},Case{9,12,0,0,420,440},Case{0,30,-60,0,420,440}}){
        s.home=Vec{0,0,.10f};s.aim=aiming(c.side*d,c.up*d);
        hudaim::tell({c.from>200,c.x,c.y});
        settle(s,core);settle(s,core);
        const auto spot=hudaim::place({c.side*d,c.up*d},*s.home);
        const auto inked=[&](float u,float v,float grow){
            const float r=std::hypot((u-.5f)*1920-c.x,v*1080-517.24f-c.y);
            return v>.2134f+.003f-grow && v<.713f-.003f+grow && r>c.from-grow*1500 && r<c.to+grow*1500;
        };
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink([&](float u,float v){return inked(u,v,0)?White:0u;});const auto with=s.frame(core);
        size_t due=0,seen=0,wrong=0;
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            const Vec r=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            if(std::atan2(r.y,-r.z)<-15*d) continue;        // the instruments, which show some of the HUD again
            const float cu=std::cos(spot.at.up),su=std::sin(spot.at.up),cs=std::cos(spot.at.side),ss=std::sin(spot.at.side),qx=r.x*cs+r.z*ss,qz=r.z*cs-r.x*ss,py=r.y*cu+qz*su,pz=qz*cu-r.y*su;
            const float bu=pz<-.1f?.5f+.5f*(qx/-pz)/.7f:-9.f,bv=pz<-.1f?.5f-.5f*(py/-pz)/half:-9.f;
            const int m=apart(with.of[i][size_t(v)*eyeSide+u],without.of[i][size_t(v)*eyeSide+u]);
            if(inked(bu,bv,-.0025f)){++due;seen+=m>100;}
            else if(!inked(bu,bv,.004f)) wrong+=m>24;
        }
        std::cout<<"in one piece, aim "<<c.side<<" to the side, "<<c.up<<" up, the circle "<<c.x<<", "<<c.y<<" px beside, a ring from "<<c.from<<" to "<<c.to<<": "<<double(seen)/due<<" of "<<due<<" pixels seen, "<<wrong<<" elsewhere\n";
        EXPECT(due>800 && seen>.97*due && wrong<.01*due);
    }
    hudaim::tell({});
    s.home.reset();s.aim.reset();
    settle(s,core);settle(s,core);
}
// The steps that a lesson lists on the left, with the ground under them, stay on the board in one piece while the circle goes with the aim (the check of
// 2026-12-25: a wider part for the circle took the ends of the lines along).
void listStays(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,edge=std::tan(.9f);
    const Area list{.09f,.545f,.30f,.712f};                    // right of the speed, over the AP
    s.world([](float,float){return Black;});
    struct Case {float side,up,x,y;};
    for(const Case& c:{Case{0,9,0,0},Case{8,5,-100,20},Case{-12,6,-125,60},Case{0,-40,0,0}}){
        s.home=Vec{0,0,.10f};s.aim=aiming(c.side*d,c.up*d);
        hudaim::tell({false,c.x,c.y});
        for(int k=0;k<4;++k) settle(s,core);                    // the frame of the assist takes its time to go
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink([&](float u,float v){return list.has(u,v)?White:0u;});const auto with=s.frame(core);
        size_t due=0,seen=0,wrong=0;
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            const Vec r=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            if(!(r.z<-.1f) || std::atan2(r.y,-r.z)<-22*d) continue;
            const float bu=.5f+.5f*(r.x/-r.z)/.7f,bv=.5f-.5f*(r.y/-r.z)/half;
            const int m=apart(with.of[i][size_t(v)*eyeSide+u],without.of[i][size_t(v)*eyeSide+u]);
            const auto in=[&](float grow){return bu>list.l-grow && bu<list.r+grow && bv>list.t-grow && bv<list.b+grow;};
            if(in(-.0025f)){++due;seen+=m>100;}
            else if(!in(.004f)) wrong+=m>24;
        }
        std::cout<<"the steps of a lesson, aim "<<c.side<<" to the side, "<<c.up<<" up, the circle "<<c.x<<", "<<c.y<<" px beside: "<<double(seen)/due<<" of "<<due<<" pixels at their place, "<<wrong<<" elsewhere\n";
        EXPECT(due>5000 && seen>.97*due && wrong<.001*due);
    }
    hudaim::tell({});
    s.home.reset();s.aim.reset();
    settle(s,core);settle(s,core);
}
// The frame of the target assist, four arcs round the circle, goes with it, also when the game has the circle beside its rest; without the assist what is
// there stays. For every pixel of both eyes: where on the board it looks, and whether the ink belongs there.
void frameGoes(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float half=.7f*H/W,edge=std::tan(.9f);
    const std::array<Area,4> arcs{Area{.2398f,.1736f,.2828f,.2958f},Area{.2422f,.6625f,.2852f,.7847f},Area{.7156f,.175f,.7617f,.2958f},Area{.7141f,.6611f,.757f,.7819f}};
    const Area warning{.345f,.40f,.36f,.60f};                   // of the circle itself
    s.world([](float,float){return Black;});
    // Far to the left and down an arc lies on the AP, which is on the instruments and left out of the board.
    struct Case {bool on;float side,up,x,y,least;};
    for(const Case& c:{Case{true,0,0,0,0,.97f},Case{true,0,6,0,0,.97f},Case{true,-9,5,0,0,.97f},Case{true,0,-4,0,0,.5f},Case{true,12,6,90,-60,.97f},Case{true,-5,5,-100,40,.9f},Case{false,0,6,0,0,.97f}}){
        s.home=Vec{0,0,.10f};
        s.aim=aiming(c.side*d,c.up*d);
        hudaim::tell({c.on,c.x,c.y});
        settle(s,core);settle(s,core);
        const auto spot=hudaim::place({c.side*d,c.up*d},*s.home);
        const float dx=c.x/1920,dy=c.y/1080;
        // `grow`: shares of the stage by which a part is larger here.
        const auto inked=[&](float u,float v,float grow){for(const auto& a:arcs) if(u>a.l+dx-grow && u<a.r+dx+grow && v>a.t+dy-grow && v<a.b+dy+grow) return true;return false;};
        const auto warned=[&](float u,float v,float grow){return u>warning.l-grow && u<warning.r+grow && v>warning.t-grow && v<warning.b+grow;};
        s.ink(nothing_);const auto without=s.frame(core);
        s.ink([&](float u,float v){return inked(u,v,0) || warned(u,v,0)?White:0u;});const auto with=s.frame(core);
        // Where on the board a look meets it, when that part is turned to `l`.
        const auto on=[&](Vec r,hudaim::Look l){
            const float cu=std::cos(l.up),su=std::sin(l.up),cs=std::cos(l.side),ss=std::sin(l.side),qx=r.x*cs+r.z*ss,qz=r.z*cs-r.x*ss,py=r.y*cu+qz*su,pz=qz*cu-r.y*su;
            return pz<-.1f?std::array{.5f+.5f*(qx/-pz)/.7f,.5f-.5f*(py/-pz)/half}:std::array{-9.f,-9.f};
        };
        size_t due=0,seen=0,wrong=0;
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            if(std::atan2(way.y,-way.z)<-22*d) continue;        // the instruments show some of the HUD again
            const auto f=on(way,c.on?spot.at:hudaim::Look{}),w=on(way,spot.at);
            const int m=apart(with.of[i][size_t(v)*eyeSide+u],without.of[i][size_t(v)*eyeSide+u]);
            if(inked(f[0],f[1],-.003f) || warned(w[0],w[1],-.003f)){++due;seen+=m>100;}
            else if(!inked(f[0],f[1],.004f) && !warned(w[0],w[1],.004f)) wrong+=m>24;
        }
        std::cout<<"assist "<<(c.on?"on":"off")<<", aim "<<c.side<<" to the side, "<<c.up<<" up, the circle "<<c.x<<", "<<c.y<<" px beside: "<<double(seen)/due<<" of "<<due<<" pixels seen, "<<wrong<<" elsewhere\n";
        EXPECT(due>1000 && seen>c.least*due && wrong<.005*due);
    }
    hudaim::tell({});
    s.home.reset();s.aim.reset();
    settle(s,core);settle(s,core);
}
// From the top: the bosses' gauges, the compass, what the game writes over the circle; none on another, seen by either eye. Two lines of the
// COM reached into the compass, and so did the time limit.
void overTheCircle(Stage& s,unsigned core){
    constexpr float d=hudaim::kDegree;
    const float edge=std::tan(.9f);
    s.home=Vec{0,0,.10f};
    s.world([](float,float){return Black;});
    s.ink(nothing_);const auto bare=s.frame(core);
    const std::array<Area,3> kinds{Area{.05f,.02f,.95f,.096f},compass,Area{.24f,.104f,.76f,.247f}};
    float low[3]{90,90,90},high[3]{-90,-90,-90};
    size_t n[3]{};
    for(int k=0;k<3;++k){
        s.ink([&](float u,float v){return kinds[k].has(u,v)?White:0u;});
        const auto look=s.frame(core);
        for(int i=0;i<2;++i) for(uint32_t v=0;v<eyeSide;++v) for(uint32_t u=0;u<eyeSide;++u){
            if(apart(look.of[i][size_t(v)*eyeSide+u],bare.of[i][size_t(v)*eyeSide+u])<100) continue;
            const Vec way=rotate(inverse(s.pair->panel.orientation),rotate(s.pair->eye[i].view.pose.orientation,{((u+.5f)/eyeSide*2-1)*edge,(1-(v+.5f)/eyeSide*2)*edge,-1}));
            const float up=std::atan2(way.y,-way.z)/d;         // of the row, as the board has it
            if(up<8) continue;                                  // the instruments show some of the HUD again
            low[k]=std::min(low[k],up);high[k]=std::max(high[k],up);++n[k];
        }
    }
    std::cout<<"over the circle: the bosses from "<<low[0]<<" to "<<high[0]<<", the compass from "<<low[1]<<" to "<<high[1]<<", what is to be read from "<<low[2]<<" to "<<high[2]<<" degrees\n";
    EXPECT(std::min({n[0],n[1],n[2]})>2000);
    EXPECT(low[0]>high[1]-.1f && low[1]>high[2]-.1f && low[2]>10 && high[0]<25.5f);
    s.home.reset();
}
// A picture of the game's HUD, 16:9 over black.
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
    uint32_t at(float u,float v) const {
        const auto* p=&data[(size_t(std::min(h-1,int(v*h)))*w+std::min(w-1,int(u*w)))*3];
        const int m=std::max({p[0],p[1],p[2]});
        return m<20?0u:Black|uint32_t(p[2])<<16|uint32_t(p[1])<<8|p[0];
    }
};
const Paint sky=[](float u,float v){
    const float g=std::clamp((v-.5f)*2,-1.f,1.f);
    const bool line=std::abs(u*24-std::round(u*24))<.02f || std::abs(v*14-std::round(v*14))<.02f;
    const auto c=[&](float a){return uint32_t(std::clamp(a+(line?22.f:0.f),0.f,255.f));};
    return g<0?Black|c(178+40*g)<<16|c(150+55*g)<<8|c(130+60*g):Black|c(60+20*g)<<16|c(76+20*g)<<8|c(86+20*g);
};
bool test(const std::wstring& mesh,const std::filesystem::path& dir,const std::filesystem::path& art){
    std::filesystem::create_directories(dir);
    ervr::LogInit((dir/L"glass.log").wstring(),ervr::LogLevel::Info);
    const bool pictures=GetEnvironmentVariableW(L"AC6VR_GLASS_PICTURES",nullptr,0)!=0;
    eyeSide=pictures?1400:720;
    Stage s;
    s.open(mesh);
    hand[0].position={-.25f,-.6f,0};hand[1].position={.25f,-.6f,0};
    s.world(sky);s.ink(nothing_);
    for(int i=0;i<3;++i) s.frame(0,false);
    if(pictures || !art.empty()){
        const Art hud{art};
        s.ink([&](float u,float v){
            if(hud.w) return hud.at(u,v);
            return compassAt(u,v) && v>.93f && v<.945f?0xff00a0ffu:alarm.has(u,v)?0xff0000ffu:circle(u,v)?0xffffe040u:0u;
        });
        for(unsigned core:{1010u,3010u,8040u}){
            const auto look=s.frame(core);
            for(int i=0;i<2;++i) save(dir/("look-"+std::to_string(core)+(i?"-R.ppm":"-L.ppm")),look.of[i],eyeSide);
        }
        // Where the AC aims: down and up with PITCH LOCK, at the edge of the instruments, and to the side of a seat that stays behind.
        struct Aim {const char* name;float side,up;Vec home;float nod{};hudaim::Assist game{};};
        for(const Aim& a:{Aim{"ahead",0,0,{0,0,.10f}},Aim{"down6",0,-6,{0,0,.10f}},Aim{"down30",0,-30,{0,0,.10f}},Aim{"down30-low",0,-30,{0,-.078f,.11f}},Aim{"up9",0,9,{0,0,.10f}},Aim{"up25",0,25,{0,0,.10f}},Aim{"right14",14,3,{0,0,.10f}},Aim{"behind",150,0,{0,0,.10f}},
                          // Down through the instruments to the pilot's feet, the head going along; and where the game has the circle beside its rest, with the
                          // frame of the target assist.
                          Aim{"under12",0,-12,{0,-.078f,.11f},-12},Aim{"under18",0,-18,{0,-.078f,.11f},-18},Aim{"under25",0,-25,{0,-.078f,.11f},-25},Aim{"under35",0,-35,{0,-.078f,.11f},-30},
                          Aim{"under45",0,-45,{0,-.078f,.11f},-35},Aim{"under55",0,-55,{0,-.078f,.11f},-40},Aim{"under65",0,-65,{0,-.078f,.11f},-45},Aim{"under75",0,-75,{0,-.078f,.11f},-50},
                          Aim{"under50-side",20,-50,{0,-.078f,.11f},-35},
                          Aim{"frame-left",-9,6,{0,0,.10f},0,{true,-115,30}},Aim{"frame-right",12,8,{0,0,.10f},0,{true,100,-90}},Aim{"game-left",0,9,{0,0,.10f},0,{false,-250,40}}}){
            s.home=a.home;s.aim=aiming(a.side*hudaim::kDegree,a.up*hudaim::kDegree);
            s.nod=a.nod*hudaim::kDegree;hudaim::tell(a.game);
            settle(s,1010);
            const auto look=s.frame(1010);
            for(int i=0;i<2;++i) save(dir/(std::string("aim-")+a.name+(i?"-R.ppm":"-L.ppm")),look.of[i],eyeSide);
        }
        s.nod=0;hudaim::tell({});
        s.home.reset();s.aim.reset();
        if(pictures) return true;
    }
    // 1010 has a display of flat plates, 3010 a curved one.
    for(unsigned core:{1010u,3010u}){
        const auto n=seeThrough(s,core,dir/("through-"+std::to_string(core)));
        std::cout<<"core "<<core<<": of "<<n.hidden<<" pixels of the cabin "<<n.through<<" show the HUD behind; of "<<n.open<<" of the world "<<n.inked<<" have it in front\n";
        EXPECT(n.hidden>eyeSide*eyeSide/3 && n.through*20000<n.hidden);
        // The board is .7 by .39 wide and high to either side, an eye 1.26: a sixth of the picture, less what the instruments show of it.
        const double edge=std::tan(.9),board=2.*eyeSide*eyeSide*.7*.7*H/W/(edge*edge);
        EXPECT(n.open>eyeSide*eyeSide/5 && n.inked>.75*board);
        circleAt(s,core);
    }
    aimsAt(s,1010);
    overTheCircle(s,1010);
    hangsOn(s,1010);
    behindThem(s,1010);
    inOnePiece(s,1010);
    listStays(s,1010);
    frameGoes(s,1010);
    // The compass is seen whole on the display of every core, from the pilot's place and when the head moves.
    float least=1;
    for(const auto& row:MonitorSeams::rows){
        const auto [c,red]=strips(s,row.core,nullptr,dir/("strips-"+std::to_string(row.core)));
        for(int i=0;i<2;++i) least=std::min(least,c.shown[i]);
        std::cout<<"core "<<row.core<<": compass whole over "<<100*c.shown[0]<<" and "<<100*c.shown[1]<<" % of its "<<c.degreesWide[0]<<" and "<<c.degreesWide[1]<<" degrees, "<<c.middle[0]<<" and "<<c.middle[1]<<" high; the warning "<<100*red.shown[0]<<" and "<<100*red.shown[1]<<" % of "<<red.degreesWide[0]<<" and "<<red.degreesWide[1]<<" degrees, "<<red.middle[0]<<" high\n";
        for(int i=0;i<2;++i){
            EXPECT(c.shown[i]>.97f && c.degreesWide[i]>38 && c.degreesWide[i]<46);
            // The game's warning keeps its place between the circle, which ends 5.5 degrees below, and the compass.
            EXPECT(red.shown[i]>.97f && red.degreesWide[i]>15.5f && red.degreesWide[i]<19 && red.middle[i]<-5.8f && red.middle[i]>-9);
            // And the compass stands over the lines of the COM, which end 17.5 degrees up.
            EXPECT(c.middle[i]>18.6f && c.middle[i]<19.9f);
        }
    }
    const auto rest=head;
    for(const Vec d:{Vec{0,.05f,0},Vec{0,-.05f,0},Vec{0,0,-.12f},Vec{.08f,0,0},Vec{-.08f,-.03f,0}}) for(unsigned core:{1010u,3010u}){
        head.position=plus(rest.position,d);
        Stage::Both bare;
        const auto n=seeThrough(s,core,{},&bare);
        const auto [c,red]=strips(s,core,&bare);
        std::cout<<"head moved "<<d.x<<' '<<d.y<<' '<<d.z<<", core "<<core<<": compass whole over "<<100*c.shown[0]<<" and "<<100*c.shown[1]<<" %, the warning "
                 <<100*red.shown[0]<<" and "<<100*red.shown[1]<<" %, "<<n.through<<" pixels show through\n";
        EXPECT(n.through*20000<n.hidden && c.whole() && c.degreesWide[0]>34 && c.degreesWide[1]>34 && red.whole() && std::min(red.degreesWide[0],red.degreesWide[1])>14);
    }
    // Leaning far forward, bent down, and stretched up: the compass is over all that the cabin has (BACKLOG 130).
    for(const Vec d:{Vec{0,0,-.30f},Vec{0,-.10f,0},Vec{0,-.10f,-.25f},Vec{0,.10f,-.20f}}) for(unsigned core:{1010u,8040u}){
        head.position=plus(rest.position,d);
        const auto c=strips(s,core).compass;
        std::cout<<"head moved "<<d.x<<' '<<d.y<<' '<<d.z<<", core "<<core<<": compass whole over "<<100*c.shown[0]<<" and "<<100*c.shown[1]<<" %, "<<c.middle[0]<<" high\n";
        EXPECT(c.whole() && std::min(c.degreesWide[0],c.degreesWide[1])>38 && c.middle[0]>18.6f && c.middle[0]<19.9f);
    }
    head=rest;
    // And with the seat elsewhere: ahead, where it is to be from 42m on, the head moved there too; lower; far ahead.
    struct Place {Vec home,head;};
    for(const Place& p:{Place{{0,0,.10f},{}},Place{{0,0,.10f},{0,.05f,0}},Place{{0,0,.10f},{0,-.05f,0}},Place{{0,0,.10f},{0,0,-.12f}},
                        Place{{0,-.05f,.10f},{}},Place{{0,-.05f,.10f},{0,.03f,0}},Place{{0,-.12f,.10f},{}},Place{{0,-.15f,.10f},{}},Place{{0,-.078f,.11f},{0,0,-.25f}},
                        Place{{0,.08f,.10f},{}},Place{{0,0,.19f},{}}}) for(unsigned core:{1010u,3010u}){
        s.home=p.home;
        head.position=plus(rest.position,p.head);
        Stage::Both bare;
        const auto n=seeThrough(s,core,{},&bare);
        const auto [c,red]=strips(s,core,&bare);
        std::cout<<"seat up "<<p.home.y<<" ahead "<<p.home.z<<", head up "<<p.head.y<<" ahead "<<-p.head.z<<", core "<<core<<": compass whole over "<<100*c.shown[0]<<" and "<<100*c.shown[1]
                 <<" %, "<<c.middle[0]<<" high, the warning "<<100*red.shown[0]<<" and "<<100*red.shown[1]<<" %, "<<n.through<<" pixels show through\n";
        EXPECT(n.through*20000<n.hidden && c.whole() && red.whole() && std::min(c.degreesWide[0],c.degreesWide[1])>34 && std::min(red.degreesWide[0],red.degreesWide[1])>14);
    }
    s.home.reset();
    head=rest;
    // The game's menu is a layer, whole, and ends over the instruments. Then the HUD is on the display again.
    s.ink([](float,float){return White;});
    s.world([](float,float){return Black;});
    s.frame(1010,false);
    s.xr->menus(true);
    s.frame(1010,false);s.frame(1010,false);
    EXPECT(s.layered);
    if(s.layered){
        const Vec eyes=plus(s.pair->panel.position,rotate(s.pair->panel.orientation,{0,0,2}));
        const auto& b=*s.shown;
        const auto angle=[&](float y){const Vec p=rotate(inverse(s.pair->panel.orientation),minus(plus(b.pose.position,rotate(b.pose.orientation,{0,y*b.size.height*.5f,0})),eyes));return degrees(std::atan2(p.y,-p.z));};
        std::cout<<"the game's menu: from "<<angle(-1)<<" to "<<angle(1)<<" degrees, "<<b.size.width<<" m wide\n";
        EXPECT(angle(-1)>-14.7f && angle(-1)<-14.f && angle(1)<30.f && std::abs(b.size.width-2.8f)<.001f);
    }
    s.xr->menus(false);
    s.frame(1010,false);s.frame(1010,false);
    EXPECT(!s.layered);
    // In a cabin without power and in one that is shot down there is no HUD; a scene has its own, two metres ahead.
    const auto inked=[&]{
        s.ink([](float,float){return 0xff00ff00u;});
        const auto a=s.frame(1010);
        size_t n=0;
        for(const auto& e:a.of) for(uint32_t c:e) n+=part(c,1)>200 && part(c,0)<60 && part(c,2)<60;
        return n;
    };
    EXPECT(inked()>eyeSide*eyeSide/8);
    s.press(9);s.press(9);
    EXPECT(s.xr->damageLevel()==2 && inked()==0 && !s.layered);
    s.press(9);
    EXPECT(s.xr->damageLevel()==0 && inked()>eyeSide*eyeSide/8);
    s.press(8);
    s.frame(0,false);
    EXPECT(s.xr->cinemaActive() && s.layered && std::abs(s.shown->size.width-2.8f)<.001f);
    s.press(8);
    EXPECT(!s.xr->cinemaActive() && inked()>eyeSide*eyeSide/8 && !s.layered);
    s.xr->simulatedIgnition(true);
    s.xr->follow({scene::Edge::none,true,false});
    for(int i=0;i<3;++i) s.frame(1010,false);
    EXPECT(s.xr->cabin().starting() && inked()==0 && !s.layered);
    // Memory and pictures handed over cleanly: nothing was lost on the way.
    EXPECT(!s.xr->failed() && SUCCEEDED(s.dev->GetDeviceRemovedReason()));
    s.xr.reset();
    ervr::LogShutdown();
    if(!failures) std::cout<<"PASS hud_glass: compass whole over "<<100*least<<" % and more\n";
    return !failures;
}
}
int wmain(int argc,wchar_t** argv){
    if(argc!=3 && argc!=4){std::cerr<<"usage: hud_glass_test <cockpit.ac6mesh> <scratch dir> [hud.ppm]\n";return 2;}
    return test(argv[1],argv[2],argc==4?argv[3]:L"")?0:1;
}
