// Markers placed from game memory. CPU checks first, then the atlas on WARP.
// No game process, no hook, no XR runtime. Optional: --preview <folder> writes
// the painted tile as a PPM for a human to look at.
#include "test_eyes_plan.hpp"
#include "marker_native.hpp"
#include "marker_fake_sight.hpp"
#include <dxgi1_4.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace nm=ac6::nativemarker;
// AC6_TEST_GO_ON=1: name every check that fails, not only the first (what follows one may fail because of it).
static const bool goOn=GetEnvironmentVariableW(L"AC6_TEST_GO_ON",nullptr,0)>0;
#define CHECK(x) do{if(!(x)){std::cerr<<"marker_native line "<<__LINE__<<": "<<#x<<"\n";if(!goOn) return 1;}}while(false)
#define HR(call) CHECK(SUCCEEDED(call))

namespace {
using Tile=std::array<uint32_t,nm::tile*nm::tile>;
struct Rgba { unsigned r,g,b,a; };
Rgba at(const Tile& t,int x,int y){
    const auto p=t[size_t(y)*nm::tile+size_t(x)];
    return {p&255u,(p>>8)&255u,(p>>16)&255u,p>>24};
}
std::unique_ptr<Tile> painted(nm::Widget w){
    auto t=std::make_unique<Tile>();
    nm::paint(std::span<uint32_t,nm::tile*nm::tile>(*t),w);
    return t;
}
Pair pairAt(XrTime time){
    Pair pair{time};
    for(unsigned i=0;i<2;++i){
        Eye& eye=pair.eye[i];
        eye.optical.position.x=i?.032f:-.032f;
        eye.l=eye.d=-1;
        eye.r=eye.u=1;
        eye.sampledAt=time;
    }
    return pair;
}
struct FakeDisplay {
    unsigned calls{};
    ID3D12Resource* atlas{};
    std::vector<WorldMarker> seen;
    bool accept{true};
    bool draws{true};       // the eye pass records it into both eyes, as MarkerPass::draw does
    const char* turnedDown{}; // or says why not, as MarkerPass::set does
    bool prepareMarkers(const Pair&,ID3D12Resource* a,std::span<const WorldMarker> targets){
        ++calls;atlas=a;seen.assign(targets.begin(),targets.end());
        if(accept && draws) markerTally.eyes+=2;
        else if(accept) markerTally.refused=turnedDown;
        return accept;
    }
};
uintptr_t fakeResolver(const mem::Memory& m,uint64_t handle) noexcept {
    return targets::confirmed(m,markertest::Fake::enemyChr,handle);
}
std::vector<std::string> logged,moments; // moments: the "now" lines, written when the lock or the sight changes
void keepLine(const char* line) noexcept { (std::string(line).starts_with("markers: now ")?moments:logged).emplace_back(line); }
int64_t wall=0; // the log's clock, in milliseconds
int64_t wallClock() noexcept { return wall; }
}

int wmain(int argc,wchar_t** argv){
    // ---- the picture
    {
        auto bare=painted({});
        auto full=painted({1000,165});
        auto half=painted({500,165});
        auto empty=painted({0,-1});
        const int c=int(nm::tile)/2;
        for(const auto* t:{bare.get(),full.get(),half.get(),empty.get()}){
            for(unsigned i=0;i<nm::tile;++i){ // transparent border for bilinear filtering
                CHECK(!(*t)[i] && !(*t)[(nm::tile-1)*nm::tile+i] && !(*t)[i*nm::tile] && !(*t)[i*nm::tile+nm::tile-1]);
            }
            for(auto p:*t){ // premultiplied: no channel above alpha
                const unsigned a=p>>24;
                CHECK((p&255u)<=a && ((p>>8)&255u)<=a && ((p>>16)&255u)<=a);
            }
            // Only the small centre dot sits on the world point: the target is not covered.
            CHECK(at(*t,c,c).a>200 && at(*t,c,c).r>200 && at(*t,c-1,c-1).a>200);
            for(int y=c-18;y<c+18;++y) for(int x=c-18;x<c+18;++x)
                CHECK((std::abs(x-c)<4 && std::abs(y-c)<4) || !(*t)[size_t(y)*nm::tile+size_t(x)]);
            // Lock ring like the game's: red arcs on the diagonals, a tick across each axis, gaps beside the ticks.
            const int r=int(nm::ringRadius);
            const int d=int(nm::ringRadius*.7071f);
            for(auto [x,y]:{std::pair{c+d,c-d},{c-d-1,c+d},{c+d,c+d},{c-d-1,c-d-1},
                            {c+r,c},{c-r-1,c},{c,c+r},{c,c-r-1},{c+r+5,c},{c,c-r+5}}){
                const auto px=at(*t,x,y);
                CHECK(px.a>200 && px.r>200 && px.g<90 && px.b<90);
            }
            for(auto [x,y]:{std::pair{c+r,c-6},{c+r,c+5},{c-6,c-r},{c+5,c+r},{c+r+12,c},{c+r-11,c}})
                CHECK(!at(*t,x,y).a);
        }
        // AP arc above the ring: hidden when unknown, a faint rail when empty,
        // filled from the left in proportion.
        const int top=c-int(nm::armorRadius)-1;
        CHECK(!at(*bare,c,top).a);
        CHECK(at(*empty,c,top).a>40 && at(*empty,c,top).a<110);
        CHECK(at(*full,c,top).a>220 && at(*full,c,top).b>220);
        for(int beside:{-3,3}){ const auto px=at(*full,c,top+beside);CHECK(px.a>60 && px.a<140 && px.r<40 && px.b<40); }  // a dark rim on both sides
        // The texel that contains the arc's centre line, 37 degrees left or right of straight up.
        auto arc=[&](const Tile& t,float sign){
            return at(t,int(std::floor(float(c)+sign*nm::armorRadius*.6f)),int(std::floor(float(c)-nm::armorRadius*.8f)));
        };
        CHECK(arc(*half,-1).a>200 && arc(*half,1).a<110 && arc(*half,1).a>40);
        CHECK(arc(*full,1).a>200 && arc(*empty,-1).a<110 && arc(*empty,-1).a>40 && !arc(*bare,-1).a);
        unsigned lit[4]{};
        int n=0;
        for(int permille:{0,250,500,1000}){
            auto t=painted({permille,-1});
            for(int y=1;y<c;++y) for(int x=1;x<int(nm::tile)-1;++x) lit[n]+=at(*t,x,y).a>200 && at(*t,x,y).b>200;
            ++n;
        }
        CHECK(lit[0]==0 && lit[0]<lit[1] && lit[1]<lit[2] && lit[2]<lit[3]);
        // Distance digits under the ring, only when known.
        auto ink=[&](const Tile& t){
            unsigned count=0;
            for(int y=c+46;y<int(nm::tile)-1;++y) for(int x=1;x<int(nm::tile)-1;++x){
                const auto px=at(t,x,y);
                count+=px.a>200 && px.r>200 && px.g>200 && px.b>200;
            }
            return count;
        };
        CHECK(!ink(*bare) && !ink(*empty) && ink(*full)>80);
        CHECK(*painted({1000,165})==*full && *painted({1000,166})!=*full && *painted({999,165})!=*full);
        CHECK(ink(*painted({-1,99999}))==ink(*painted({-1,123456789})));
        {   // stagger outside the AP arc, pulse armour inside it, each only when known
            auto with=[](int stagger,int pulse,bool down=false){ nm::Widget w{1000,-1};w.stagger=stagger;w.pulse=pulse;w.down=down;return painted(w); };
            const auto none=with(-1,-1),charged=with(500,-1),calm=with(0,-1),down=with(300,-1,true),pulse=with(-1,1000);
            CHECK(*none==*painted({1000,-1}));
            auto left=[&](const Tile& t,float r,float sign){ return at(t,int(std::floor(float(c)+sign*r*.6f)),int(std::floor(float(c)-r*.8f))); };
            const float s=nm::staggerRadius,p=nm::pulseRadius;
            CHECK(!left(*none,s,-1).a && !left(*none,p,-1).a);
            CHECK(left(*charged,s,-1).a>200 && left(*charged,s,-1).r>left(*charged,s,-1).b+100 && left(*charged,s,1).a<90 && left(*charged,s,1).a>30);
            CHECK(left(*calm,s,-1).a<90 && left(*calm,s,-1).a>30);
            CHECK(left(*down,s,-1).a>200 && left(*down,s,1).a>200 && left(*down,s,1).g>200); // staggered: all of it lit
            CHECK(left(*pulse,p,1).a>200 && left(*pulse,p,1).g>left(*pulse,p,1).r+100);
            for(const auto* t:{charged.get(),calm.get(),down.get(),pulse.get()}){
                CHECK(left(*t,nm::armorRadius,-1).b>220 && left(*t,nm::armorRadius,1).b>220);        // the AP arc is untouched
                CHECK(at(*t,c,c-int(nm::ringRadius)-1).r>200 && at(*t,c,c-int(nm::ringRadius)-1).g<90); // so is the ring
                for(unsigned i=0;i<nm::tile;++i) CHECK(!(*t)[i] && !(*t)[i*nm::tile] && !(*t)[i*nm::tile+nm::tile-1]);
            }
            hudlist::Marker g;
            nm::Widget w{500,-1};
            nm::addGauge(w,g);
            CHECK(w==(nm::Widget{500,-1}));                                            // nothing known: nothing added
            g.ratio=.9f;g.stagger=.001f;g.pulse=.996f;g.down=true;
            nm::addGauge(w,g);
            CHECK(w.armor==500 && w.stagger==10 && w.pulse==1000 && w.down);           // the first hit shows; AP from the character stays
            w={};nm::addGauge(w,g);
            CHECK(w.armor==900);                                                       // the gauge's own AP where the character is unknown
        }
        if(argc==3 && std::wstring(argv[1])==L"--preview"){
            {   // what a tile costs
                nm::Widget lock{720,-1};lock.stagger=300;lock.pulse=600;
                const nm::Widget each[]{lock,{720,-1,nm::Look::other,300},{-1,1240,nm::Look::goal},{-1,-1,nm::Look::strike}};
                for(const auto& w:each){
                    const auto from=std::chrono::steady_clock::now();
                    for(int i=0;i<200;++i) (void)painted(w);
                    std::cout<<"paint look "<<int(w.look)<<": "<<std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-from).count()/200<<" us\n";
                }
            }
            {   // what the lock looks like in a fight: calm, charged, staggered, pulse armour; four times the texels
                auto tileOf=[](int ap,int stagger,int pulse,bool down){ nm::Widget w{ap,-1};w.stagger=stagger;w.pulse=pulse;w.down=down;return painted(w); };
                const std::unique_ptr<Tile> row[]{tileOf(1000,0,-1,false),tileOf(720,550,-1,false),tileOf(400,1000,-1,true),tileOf(720,300,600,false)};
                constexpr int zoom=4;
                std::ofstream sheet(std::wstring(argv[2])+L"/marker-native-arcs.ppm",std::ios::binary);
                sheet<<"P6\n"<<nm::tile*zoom*4<<" "<<nm::tile*zoom<<"\n255\n";
                for(unsigned y=0;y<nm::tile*zoom;++y) for(unsigned x=0;x<nm::tile*zoom*4;++x){
                    const auto px=at(*row[x/(nm::tile*zoom)],int(x/zoom%nm::tile),int(y/zoom));
                    const unsigned back[3]{70,90,120},rgb[3]{px.r,px.g,px.b};
                    for(int k=0;k<3;++k) sheet.put(char(std::min(255u,rgb[k]+back[k]*(255u-px.a)/255u)));
                }
                CHECK(sheet.good());
            }
            {   // multi-locks: on enemies that are not locked, and on the locked one
                const auto tileOf=[](nm::Look look,int locks,int next){ nm::Widget w{720,-1,look,300};w.locks=locks;w.next=next;return painted(w); };
                const std::unique_ptr<Tile> row[]{tileOf(nm::Look::other,0,400),tileOf(nm::Look::other,3,700),tileOf(nm::Look::other,12,-1),tileOf(nm::Look::lock,4,300),tileOf(nm::Look::lock,12,-1)};
                constexpr unsigned zoom=4,wide=5;
                std::ofstream sheet(std::wstring(argv[2])+L"/marker-native-multi.ppm",std::ios::binary);
                sheet<<"P6\n"<<nm::tile*zoom*wide<<" "<<nm::tile*zoom*2<<"\n255\n";
                for(unsigned y=0;y<nm::tile*zoom*2;++y) for(unsigned x=0;x<nm::tile*zoom*wide;++x){
                    const auto px=at(*row[x/(nm::tile*zoom)],int(x/zoom%nm::tile),int(y/zoom%nm::tile));
                    const bool bright=y>=nm::tile*zoom;
                    const unsigned back[3]{bright?225u:40u,bright?215u:45u,bright?195u:55u},rgb[3]{px.r,px.g,px.b};
                    for(int k=0;k<3;++k) sheet.put(char(std::min(255u,rgb[k]+back[k]*(255u-px.a)/255u)));
                }
                CHECK(sheet.good());
            }
            {   // enemies that are not locked, waypoints and the warning; the lower row over a bright sky
                const std::unique_ptr<Tile> row[]{painted({720,-1,nm::Look::other,300}),painted({-1,1240,nm::Look::target}),painted({-1,87,nm::Look::place}),painted({-1,500,nm::Look::caution}),painted({-1,1240,nm::Look::object}),painted({-1,87,nm::Look::friendly}),painted({-1,1240,nm::Look::goal}),painted({-1,-1,nm::Look::strike})};
                constexpr unsigned zoom=4,wide=8;
                std::ofstream sheet(std::wstring(argv[2])+L"/marker-native-ways.ppm",std::ios::binary);
                sheet<<"P6\n"<<nm::tile*zoom*wide<<" "<<nm::tile*zoom*2<<"\n255\n";
                for(unsigned y=0;y<nm::tile*zoom*2;++y) for(unsigned x=0;x<nm::tile*zoom*wide;++x){
                    const auto px=at(*row[x/(nm::tile*zoom)],int(x/zoom%nm::tile),int(y/zoom%nm::tile));
                    const bool bright=y>=nm::tile*zoom;
                    const unsigned back[3]{bright?225u:40u,bright?215u:45u,bright?195u:55u},rgb[3]{px.r,px.g,px.b};
                    for(int k=0;k<3;++k) sheet.put(char(std::min(255u,rgb[k]+back[k]*(255u-px.a)/255u)));
                }
                CHECK(sheet.good());
            }
            std::ofstream out(std::wstring(argv[2])+L"/marker-native-tile.ppm",std::ios::binary);
            constexpr int zoom=4;
            out<<"P6\n"<<nm::tile*zoom*2<<" "<<nm::tile*zoom<<"\n255\n";
            for(unsigned y=0;y<nm::tile*zoom;++y) for(unsigned x=0;x<nm::tile*zoom*2;++x){
                const auto& t=x<nm::tile*zoom?*half:*empty;
                const auto px=at(t,int(x/zoom%nm::tile),int(y/zoom));
                // Over a mid grey-blue sky so both the red and the pale arc read.
                const unsigned back[3]{70,90,120};
                const unsigned rgb[3]{px.r,px.g,px.b};
                for(int k=0;k<3;++k) out.put(char(std::min(255u,rgb[k]+back[k]*(255u-px.a)/255u)));
            }
            CHECK(out.good());
            std::ofstream raw(std::wstring(argv[2])+L"/marker-native-tile.rgba",std::ios::binary);
            raw.write(reinterpret_cast<const char*>(painted({1000,-1})->data()),sizeof(Tile));
            CHECK(raw.good());
        }
    }
    // ---- a waypoint: its tip is the place, nothing below it, the range above; the warning is red and has no range
    {
        const int c=int(nm::tile)/2;
        const auto ways=painted({-1,1240,nm::Look::goal}),bare=painted({-1,-1,nm::Look::goal}),strike=painted({-1,-1,nm::Look::strike}),longest=painted({-1,99990,nm::Look::goal});
        for(const auto* t:{ways.get(),bare.get(),strike.get(),longest.get()}){
            for(unsigned i=0;i<nm::tile;++i) CHECK(!(*t)[i] && !(*t)[(nm::tile-1)*nm::tile+i] && !(*t)[i*nm::tile] && !(*t)[i*nm::tile+nm::tile-1]);
            for(auto p:*t){
                const unsigned a=p>>24;
                CHECK((p&255u)<=a && ((p>>8)&255u)<=a && ((p>>16)&255u)<=a);
            }
            for(int y=c+5;y<int(nm::tile);++y) for(int x=0;x<int(nm::tile);++x) CHECK(!at(*t,x,y).a);
            CHECK(at(*t,c,c-3).a>200 && at(*t,c-1,c-3).a>200);                // the tip
        }
        CHECK(at(*ways,c,c-22).r>220 && at(*ways,c,c-22).b<90 && at(*ways,c,c-14).a<100);   // an outline
        CHECK(at(*strike,c-6,c-26).r>200 && at(*strike,c-6,c-26).g<80 && at(*strike,c,c-20).g>200);
        // Every icon of the game has a look of its own: its foot is the place, the range fits above it, and no two are alike.
        const std::pair<int,nm::Look> kinds[]{{1,nm::Look::target},{101,nm::Look::place},{102,nm::Look::caution},{103,nm::Look::friendly},{104,nm::Look::object},{50,nm::Look::strike},{3,nm::Look::goal},{0,nm::Look::goal}};
        for(const auto& [icon,look]:kinds) CHECK(nm::goalLook(icon)==look && waypoints::pictured(icon)==(look!=nm::Look::goal));
        for(int i=0;i<5;++i){
            const auto t=painted({-1,1240,kinds[i].second}),none=painted({-1,-1,kinds[i].second});
            for(int y=c+5;y<int(nm::tile);++y) for(int x=0;x<int(nm::tile);++x) CHECK(!at(*t,x,y).a);
            for(auto p:*t) CHECK((p&255u)<=p>>24 && ((p>>8)&255u)<=p>>24 && ((p>>16)&255u)<=p>>24);
            CHECK(at(*t,c,c-3).a>200 && at(*t,c-1,c-3).a>200);
            for(int y=0;y<34;++y) for(int x=0;x<int(nm::tile);++x) CHECK(!at(*none,x,y).a);     // the range's own rows
            for(int k=0;k<i;++k) CHECK(*none!=*painted({-1,-1,kinds[k].second}));
            const auto foot=at(*none,c,c-3);
            if(kinds[i].second==nm::Look::target) CHECK(foot.r>200 && foot.g<90 && foot.b<90);
            if(kinds[i].second==nm::Look::place || kinds[i].second==nm::Look::object) CHECK(foot.r<90 && foot.g>200 && foot.b>200);
            if(kinds[i].second==nm::Look::caution) CHECK(foot.r>200 && foot.g>180 && foot.b<130);
        }
        const auto inked=[&](const Tile& t){ int n=0;for(int y=10;y<34;++y) for(int x=0;x<int(nm::tile);++x) n+=at(t,x,y).a>230;return n; };
        CHECK(inked(*ways)>400 && !inked(*bare) && !inked(*strike));
    }
    // ---- size with range: game size up close, smaller far away, never larger
    {
        CHECK(nm::span(0)==.060f && nm::span(-1)==.060f && nm::span(std::numeric_limits<float>::infinity())==.060f);
        CHECK(nm::span(20)==.060f && nm::span(120)==.060f && nm::span(5000)==.040f);
        float last=1;
        for(float d=5;d<4000;d*=1.3f){
            const float s=nm::span(d);
            CHECK(s<=last && s>=.040f && s<=.060f);
            last=s;
        }
        CHECK(nm::span(165)<.060f && nm::span(165)>.050f && nm::span(400)<nm::span(165));
    }
    // ---- game memory -> one world marker
    markertest::Fake game;
    game.game();
    const uint64_t enemy=0x0A0A000010500003ull;
    {
        CHECK(!nm::marker(targets::snapshot(game),42));
        game.lockOn(enemy,{0,.2f,165});
        game.player({0,.2f,0});
        const auto shot=targets::snapshot(game);
        CHECK(!nm::marker(shot,0));
        auto mark=nm::marker(shot,42);
        CHECK(mark && mark->kind==MarkerKind::enemyLock && mark->id && mark->image.time==42 &&
              mark->point.x==0 && mark->point.y==.2f && mark->point.z==165 &&
              mark->image.visible[0] && mark->image.visible[1] && mark->span.x==nm::span(165) && mark->span.y==mark->span.x);
        // Both eyes aim at the same world point: the marker converges on the
        // target (disparity of a 165 m point, not of a HUD plane).
        auto pair=pairAt(42);
        MarkerFrame frame;
        frame.build(pair,std::span(&*mark,1));
        auto left=frame.draws(42,0),right=frame.draws(42,1);
        CHECK(left.size()==1 && right.size()==1);
        const float disparity=left[0].quad.anchor.x-right[0].quad.anchor.x;
        CHECK(std::abs(disparity-(.064f/165.f)/2.f)<1e-6f); // UV is half of tangent on a +-1 eye
        CHECK(std::abs(left[0].quad.anchor.y-right[0].quad.anchor.y)<1e-7f);
        const auto box=left[0].quad.destinationUV;
        CHECK(std::abs((box.right-box.left)-nm::span(165)/2)<1e-6f && std::abs((box.bottom-box.top)-nm::span(165)/2)<1e-6f);
        CHECK(std::abs(.5f*(box.left+box.right)-left[0].quad.anchor.x)<1e-6f); // centred on the point
        // The default for the kind is unchanged for sources that do not set a span.
        auto plain=*mark;
        plain.span={};
        frame.build(pair,std::span(&plain,1));
        const auto fixed=frame.draws(42,0)[0].quad.destinationUV;
        CHECK(std::abs((fixed.right-fixed.left)-enemyLockRing.width/2)<1e-6f);
        // AP and range for the picture.
        auto w=nm::widget(shot,targets::Armor{4540,9080},true);
        CHECK(w.armor==500 && w.distance==165);
        CHECK(nm::widget(shot,{},true)==(nm::Widget{-1,165}));
        CHECK(nm::widget(shot,targets::Armor{4540,9080})==(nm::Widget{500,-1})); // range stays on the FCS by default
        game.release();
        CHECK(nm::widget(targets::snapshot(game),{},true)==nm::Widget{});
        game.lockOn(enemy,{0,.2f,165});
    }
    // ---- capture on the game thread, use on the present thread
    {
        markertest::Fake other; // not AC6 1.09: never captured, decided once per process
        {
            auto foreign=std::make_unique<nm::Source>();
            foreign->capture(other,100);
            other.game();
            other.lockOn(enemy,{1,2,3});
            foreign->capture(other,101);
            CHECK(!foreign->take(100) && !foreign->take(101));
        }
        auto source=std::make_unique<nm::Source>();
        source->capture(game,0);
        CHECK(!source->take(0));
        source->capture(game,100);
        auto e=source->take(100);
        CHECK(e && e->shot.lock && e->shot.lock->owner==enemy && !e->armor); // no resolver yet
        CHECK(!source->take(101));
        game.character(enemy,2270,9080);
        source->resolveWith(fakeResolver);
        source->capture(game,101);
        e=source->take(101);
        CHECK(e && e->armor && e->armor->now==2270);
        game.poke<uint64_t>(markertest::Fake::enemyChr+targets::off::Chr_Handle,enemy+1); // stale character
        source->capture(game,102);
        CHECK(source->take(102) && !source->take(102)->armor);
        game.poke<uint64_t>(markertest::Fake::enemyChr+targets::off::Chr_Handle,enemy);
        // A released lock is captured as "no marker", it does not keep the old one.
        game.release();
        source->capture(game,103);
        CHECK(source->take(103) && !source->take(103)->shot.lock);
        FakeDisplay display;
        CHECK(!source->prepare(display,pairAt(103),nullptr,nullptr) && !display.calls);
        CHECK(!source->prepare(display,pairAt(999),nullptr,nullptr) && !display.calls); // no capture for this frame
        CHECK(!source->prepare(display,pairAt(101),nullptr,nullptr) && !display.calls); // no device: nothing drawn
        for(XrTime t=200;t<220;++t) source->capture(game,t); // old frames fall out
        CHECK(!source->take(101) && source->take(219));
        CHECK(game.writes==0 && other.writes==0);
    }
    // ---- the atlas on WARP
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
    HR(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    HR(list->Close());
    HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    uint64_t signal=0;
    auto drain=[&]{
        if(FAILED(queue->Signal(fence.Get(),++signal))) return false;
        HANDLE event=CreateEventW(nullptr,FALSE,FALSE,nullptr);
        if(!event || FAILED(fence->SetEventOnCompletion(signal,event))) return false;
        const bool done=WaitForSingleObject(event,10000)==WAIT_OBJECT_0;
        CloseHandle(event);
        return done;
    };
    ComPtr<ID3D12Resource> readback;
    {
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC b{};
        b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width=nm::tile*nm::tile*nm::tiles*4;
        b.Height=b.DepthOrArraySize=b.MipLevels=1;
        b.SampleDesc.Count=1;
        b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&readback)));
    }
    // Reads a texture that is in the shader-resource state, as the eye pass finds it.
    auto shows=[&](ID3D12Resource* texture,const nm::Sheet& w){
        if(FAILED(allocator->Reset()) || FAILED(list->Reset(allocator.Get(),nullptr))) return false;
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition={texture,0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&barrier);
        D3D12_TEXTURE_COPY_LOCATION from{},to{};
        from.pResource=texture;
        to.pResource=readback.Get();
        to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM,nm::tile*nm::columns,nm::tile*nm::rows,1,nm::tile*nm::columns*4}};
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
        list->ResourceBarrier(1,&barrier);
        if(FAILED(list->Close())) return false;
        ID3D12CommandList* lists[]{list.Get()};
        queue->ExecuteCommandLists(1,lists);
        if(!drain()) return false;
        void* memory{};
        if(FAILED(readback->Map(0,nullptr,&memory))) return false;
        bool same=true; // every tile, the empty ones too
        for(unsigned i=0;i<nm::tiles;++i){
            const auto want=painted(w.tile[i]);
            const auto* texels=static_cast<const uint32_t*>(memory)+size_t(i/nm::columns)*nm::tile*nm::tile*nm::columns+size_t(i%nm::columns)*nm::tile;
            for(unsigned y=0;y<nm::tile;++y) same=same && !std::memcmp(texels+size_t(y)*nm::tile*nm::columns,want->data()+size_t(y)*nm::tile,nm::tile*4);
        }
        D3D12_RANGE none{};
        readback->Unmap(0,&none);
        return same;
    };
    {
        nm::Atlas atlas;
        CHECK(!atlas.update(nullptr,queue.Get(),{}) && !atlas.update(device.Get(),nullptr,{}));
        const nm::Widget a{1000,165},b{990,164},c{-1,-1};
        auto* first=atlas.update(device.Get(),queue.Get(),a);
        CHECK(first && first->GetDesc().Width==nm::tile*nm::columns && first->GetDesc().Height==nm::tile*nm::rows && first->GetDesc().Format==DXGI_FORMAT_R8G8B8A8_UNORM);
        CHECK(shows(first,a));
        CHECK(atlas.update(device.Get(),queue.Get(),a)==first); // unchanged: no new work
        // The eye pass still holds the first picture: it is never rewritten.
        ComPtr<ID3D12Resource> held=first;
        auto* second=atlas.update(device.Get(),queue.Get(),b);
        CHECK(second && second!=first && shows(second,b) && shows(first,a));
        std::vector<ComPtr<ID3D12Resource>> holders{held};
        ID3D12Resource* latest=second;
        nm::Widget shown=b;
        // Hold every texture: with nothing free the last picture stays up.
        for(int i=0;i<8;++i){
            holders.emplace_back(latest);
            const nm::Widget w{500+i,100+i};
            auto* next=atlas.update(device.Get(),queue.Get(),w);
            CHECK(next);
            if(next!=latest){latest=next;shown=w;}
            CHECK(shows(latest,shown));
        }
        CHECK(holders.size()>4 && shown!=(nm::Widget{507,107}));
        CHECK(shows(first,a)); // still intact after all that
        holders.clear();held.Reset();
        CHECK(drain());
        // Released again: slots are reused, in the right resource state.
        for(int i=0;i<12;++i){
            const nm::Widget w{i*50,i*7};
            auto* next=atlas.update(device.Get(),queue.Get(),w);
            CHECK(next && shows(next,w));
        }
        auto* cleared=atlas.update(device.Get(),queue.Get(),c);
        CHECK(cleared && shows(cleared,c));
        // A queue of another device is refused instead of mixing devices.
        ComPtr<ID3D12Device> otherDevice;
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&otherDevice)));
        if(otherDevice.Get()!=device.Get()){
            nm::Atlas mixed;
            CHECK(!mixed.update(otherDevice.Get(),queue.Get(),a) && !mixed.update(device.Get(),queue.Get(),a));
        }
        CHECK(drain());
    }
    {   // Taken down while the queue has not come to its copy yet. A gate holds the queue, so that this does not depend on luck.
        ComPtr<ID3D12Fence> gate;
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&gate)));
        const auto owners=[](ID3D12Resource* r){ r->AddRef();return r->Release(); };
        for(const bool opens:{true,false}){
            const UINT64 turn=opens?1:2;
            nm::Atlas atlas;
            HR(queue->Wait(gate.Get(),turn));
            ComPtr<ID3D12Resource> texture=atlas.update(device.Get(),queue.Get(),nm::Widget{321,45});
            {
                std::jthread opener;
                if(opens) opener=std::jthread([&]{ Sleep(120);(void)gate->Signal(turn); });
                atlas.reset();
                const auto reached=gate->GetCompletedValue();
                const auto left=texture?owners(texture.Get()):0;
                if(!opens) (void)gate->Signal(turn);                              // whatever comes of the checks: the queue goes on
                CHECK(texture && reached==(opens?turn:turn-1));                   // not back before the copy could run; not for ever
                CHECK(left==(opens?1u:2u));                                       // finished: let go. Not finished: kept
            }
            CHECK(drain());
            const nm::Widget again{654,32};                                       // and it can be used again
            auto* next=atlas.update(device.Get(),queue.Get(),again);
            CHECK(next && shows(next,again));
        }
    }
    // ---- the whole path: capture -> pair -> atlas -> display
    {
        auto source=std::make_unique<nm::Source>();
        source->resolveWith(fakeResolver);
        game.lockOn(enemy,{0,.2f,165});
        game.character(enemy,4540,9080);
        source->capture(game,300);
        FakeDisplay display;
        CHECK(source->prepare(display,pairAt(300),device.Get(),queue.Get()));
        CHECK(display.calls==1 && display.atlas && display.seen.size()==1 &&
              display.seen[0].kind==MarkerKind::enemyLock && display.seen[0].point.z==165 && display.seen[0].image.time==300);
        CHECK(shows(display.atlas,nm::Widget{500,-1}));
        display.accept=false; // the display refused (cinema, start-up...): reported, not forced
        source->capture(game,301);
        CHECK(!source->prepare(display,pairAt(301),device.Get(),queue.Get()) && display.calls==2);
        game.release();
        source->capture(game,302);
        CHECK(!source->prepare(display,pairAt(302),device.Get(),queue.Get()) && display.calls==2);
        source->reset();
        CHECK(drain());
    }
    CHECK(game.writes==0);
    // ---- the log says what was drawn, and the test marker needs no enemy
    {
        const XrTime t=9'000'000'000,frame=10'000'000;
        const auto pair=pairAt(t);
        CHECK(!nm::testPoint(pairAt(0),30) && !nm::testPoint(pair,0) && !nm::testPoint(pair,1) && !nm::testPoint(pair,5001));
        auto crooked=pair;
        crooked.eye[1].optical.forward={0,0,2};
        CHECK(!nm::testPoint(crooked,30));
        const auto spot=nm::testPoint(pair,30);
        CHECK(spot);
        const std::optional<WorldMarker> test=nm::testMarker(pair,*spot,30);
        CHECK(test && test->id==nm::testId && test->kind==MarkerKind::enemyLock && test->image.time==t &&
              test->point.x==0 && test->point.y==0 && test->point.z==30 && test->span.x==nm::span(30) &&
              test->image.visible[0] && test->image.visible[1]);
        {   // in both eyes: on their common axis, with the parallax of a point 30 m away
            MarkerFrame built;
            built.build(pair,std::span(&*test,1));
            auto left=built.draws(t,0),right=built.draws(t,1);
            CHECK(left.size()==1 && right.size()==1);
            CHECK(std::abs(left[0].quad.anchor.x-right[0].quad.anchor.x-(.064f/30.f)/2.f)<1e-6f);
            CHECK(std::abs(.5f*(left[0].quad.anchor.x+right[0].quad.anchor.x)-.5f)<1e-6f && std::abs(left[0].quad.anchor.y-.5f)<1e-6f);
            const auto where=nm::placed(pair,*test,nm::Drawn::test);
            CHECK(where.any && where.kind==nm::Drawn::test && where.uv[0] && where.uv[1] && std::abs(where.depth-30)<1e-4f &&
                  where.uv[0]->x==left[0].quad.anchor.x && where.uv[1]->x==right[0].quad.anchor.x);
            auto turned=pair; // looking the other way: behind both eyes
            for(auto& eye:turned.eye){eye.optical.forward={0,0,-1};eye.optical.right={-1,0,0};}
            const auto behind=nm::placed(turned,*test,nm::Drawn::test);
            CHECK(!behind.uv[0] && !behind.uv[1] && behind.depth<0);
            CHECK(nm::inView(pair,*spot) && !nm::inView(turned,*spot) && !nm::inView(pair,{100,0,30}));
            char text[200]{};
            nm::firstLine(text,sizeof text,behind);
            CHECK(std::string(text)=="markers: first draw kind=test left=off right=off depth=-30.0m span=0.060");
        }
        CHECK(nm::testWidget(30)==(nm::Widget{500,30}) && nm::testWidget(29.6f)==(nm::Widget{500,30}));
        {   // a tile no lock shows by default: the distance in digits under the ring
            const int c=int(nm::tile/2);
            unsigned digits=0;
            const auto shown=painted(nm::testWidget(30)),lock=painted({500,-1});
            for(int y=c+47;y<c+61;++y) for(int x=1;x<int(nm::tile)-1;++x) digits+=at(*shown,x,y).a>200 && !at(*lock,x,y).a;
            CHECK(digits>60);
        }

        auto source=std::make_unique<nm::Source>();
        source->resolveWith(fakeResolver);
        source->logTo(keepLine,wallClock);
        FakeDisplay display;
        game.release();
        // Off: nothing is drawn without a lock, and no line claims a draw.
        source->showTestMarker(0);
        source->capture(game,t);
        CHECK(!source->prepare(display,pairAt(t),device.Get(),queue.Get()) && !display.calls && logged.empty());
        // On: drawn whether or not the game thread captured the frame.
        source->showTestMarker(30);
        CHECK(source->prepare(display,pairAt(t+frame),device.Get(),queue.Get()));
        CHECK(display.calls==1 && display.seen.size()==1 && display.seen[0].id==nm::testId && display.seen[0].point.z==30 &&
              display.seen[0].image.time==t+frame);
        CHECK(shows(display.atlas,nm::Widget{500,30}));
        CHECK(logged.empty()); // taken is not drawn: the line waits until the eyes were copied
        source->capture(game,t+2*frame);
        CHECK(source->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()) && display.seen[0].id==nm::testId);
        CHECK(logged.size()==1 && logged[0]=="markers: first draw kind=test left=0.5005,0.5000 right=0.4995,0.5000 depth=30.0m span=0.060");
        // A lock: the real marker, never the test one.
        game.lockOn(enemy,{0,.2f,165});
        source->capture(game,t+3*frame);
        CHECK(source->prepare(display,pairAt(t+3*frame),device.Get(),queue.Get()));
        CHECK(display.seen.size()==1 && display.seen[0].id!=nm::testId && display.seen[0].point.z==165);
        CHECK(shows(display.atlas,nm::Widget{500,-1}));
        display.accept=false; // turned down by the display
        source->capture(game,t+4*frame);
        CHECK(!source->prepare(display,pairAt(t+4*frame),device.Get(),queue.Get()));
        CHECK(logged.size()==2 && logged[1]=="markers: first draw kind=lock left=0.5001,0.4994 right=0.4999,0.4994 depth=165.0m span=0.053");
        display.accept=true;
        source->capture(game,t+5*frame);
        CHECK(!source->prepare(display,pairAt(t+5*frame),nullptr,nullptr)); // no device: no texture to offer
        CHECK(logged.size()==2);
        // The counts, once per five seconds of display time while a marker is wanted.
        // Real time, not display time: the simulated headset's display clock ticks once a frame.
        game.release();
        const XrTime later=t+6*frame;
        wall+=nm::Source::busy;
        source->capture(game,later);
        CHECK(source->prepare(display,pairAt(later),device.Get(),queue.Get()) && display.seen[0].id==nm::testId);
        CHECK(logged.size()==3 && logged[2]=="markers: 5.0s frames=7 captured=6 locked=3 matched=6 lock=3 test=3 others=0 drawn=3 lost=0 waiting=1 refused=1 "
              "drawn_total=3 last=lock left=0.5001,0.4994 right=0.4999,0.4994 depth=165.0m");
        // Nothing wanted: one line a minute, so a play session does not fill the log.
        source->showTestMarker(0);
        source->capture(game,later+frame);
        CHECK(!source->prepare(display,pairAt(later+frame),device.Get(),queue.Get()));
        wall+=nm::Source::busy;
        source->capture(game,later+2*frame);
        CHECK(!source->prepare(display,pairAt(later+2*frame),device.Get(),queue.Get()) && logged.size()==3);
        wall+=nm::Source::quiet-nm::Source::busy;
        source->capture(game,later+3*frame);
        CHECK(!source->prepare(display,pairAt(later+3*frame),device.Get(),queue.Get()));
        CHECK(logged.size()==4 && logged[3]=="markers: 60.0s frames=3 captured=3 locked=0 matched=3 lock=0 test=0 others=0 drawn=1 lost=0 waiting=0 refused=0 "
              "drawn_total=4 last=test left=0.5005,0.5000 right=0.4995,0.5000 depth=30.0m");
        source->logTo(nullptr); // no sink: counted, never said
        source->showTestMarker(30);
        wall+=2*nm::Source::quiet;
        CHECK(source->prepare(display,pairAt(later+4*frame),device.Get(),queue.Get()) && logged.size()==4);
        {   // it stands in the world: the head turns and moves, the point does not
            const Vec stood=display.seen[0].point;
            auto turned=pairAt(later+5*frame);
            const float yaw=.33f;
            for(auto& eye:turned.eye){
                eye.optical.forward={std::sin(yaw),0,std::cos(yaw)};
                eye.optical.right={std::cos(yaw),0,-std::sin(yaw)};
                eye.optical.position.x+=.1f;
            }
            CHECK(source->prepare(display,turned,device.Get(),queue.Get()));
            CHECK(display.seen[0].point.x==stood.x && display.seen[0].point.y==stood.y && display.seen[0].point.z==stood.z);
            const auto moved=nm::placed(turned,display.seen[0],nm::Drawn::test);
            CHECK(moved.uv[0] && moved.uv[0]->x<.4f); // it went left in the picture as the head went right
            auto away=pairAt(later+6*frame); // out of both pictures: a new point, ahead again
            for(auto& eye:away.eye){eye.optical.forward={0,0,-1};eye.optical.right={-1,0,0};}
            CHECK(source->prepare(display,away,device.Get(),queue.Get()) && display.seen[0].point.z==-30);
        }
        source->reset();
        CHECK(drain());

        {   // The display takes them and the eye pass turns them down (as in the game up to 41g, where every
            // frame was counted as drawn): no line may claim a draw, and the reason is said.
            logged.clear();
            auto blind=std::make_unique<nm::Source>();
            blind->logTo(keepLine,wallClock);
            blind->showTestMarker(30);
            FakeDisplay unseen;
            unseen.draws=false;
            unseen.turnedDown="atlas on another device";
            for(int i=0;i<3;++i) CHECK(blind->prepare(unseen,pairAt(t+i*frame),device.Get(),queue.Get()));
            wall+=nm::Source::busy;
            CHECK(blind->prepare(unseen,pairAt(t+3*frame),device.Get(),queue.Get()));
            CHECK(logged.size()==1 && logged[0]=="markers: 5.0s frames=4 captured=0 locked=0 matched=0 lock=0 test=4 others=0 drawn=0 lost=3 waiting=0 refused=0 "
                  "drawn_total=0 last=none lost_because=atlas on another device");
            unseen.turnedDown=nullptr; // the cockpit never tried: start-up, cinema, shutdown
            CHECK(blind->prepare(unseen,pairAt(t+4*frame),device.Get(),queue.Get()));
            wall+=nm::Source::busy;
            CHECK(blind->prepare(unseen,pairAt(t+5*frame),device.Get(),queue.Get()));
            CHECK(logged.size()==2 && logged[1].find(" drawn=0 lost=2 ")!=std::string::npos &&
                  logged[1].find("lost_because=the cockpit did not take them")!=std::string::npos);
            blind->reset();
            CHECK(drain());
        }
        // The switch is the environment variable, read once: metres, or 1 for 30 m.
        struct Case { const wchar_t* value; float metres; const char* said; };
        const Case cases[]{
            {L"45",45,"markers: test marker on, 45 m ahead of the eyes (AC6VR_TEST_MARKER)"},
            {L"1",30,"markers: test marker on, 30 m ahead of the eyes (AC6VR_TEST_MARKER)"},
            {L"0",0,nullptr},{L"yes",0,nullptr},{L"99999",0,nullptr},{L"-30",0,nullptr},{nullptr,0,nullptr},
        };
        for(const auto& c:cases){
            CHECK(SetEnvironmentVariableW(L"AC6VR_TEST_MARKER",c.value) || !c.value);
            logged.clear();
            nm::Source asked;
            asked.logTo(keepLine,wallClock);
            FakeDisplay seen;
            const bool drawn=asked.prepare(seen,pairAt(t),device.Get(),queue.Get());
            CHECK(drawn==(c.metres>0) && seen.calls==(c.metres>0 ? 1u : 0u));
            if(c.metres>0){
                CHECK(seen.seen[0].point.z==c.metres && logged.size()==1 && logged[0]==c.said);
                CHECK(asked.prepare(seen,pairAt(t+frame),device.Get(),queue.Get()) && logged.size()==2 &&
                      logged[1].rfind("markers: first draw kind=test ",0)==0);
                CHECK(asked.prepare(seen,pairAt(t+2*frame),device.Get(),queue.Get()) && logged.size()==2); // said once
            } else CHECK(logged.empty());
            asked.reset();
            CHECK(drain());
        }
        SetEnvironmentVariableW(L"AC6VR_TEST_MARKER",nullptr);
        logged.clear();
    }
    CHECK(game.writes==0); // neither the counts nor the test marker write to the game
    // ---- enemies that are not locked: those the HUD's own gauge list still has, and those in sight
    {
        using markertest::Tree;
        const XrTime t=20'000'000'000,frame=10'000'000;
        markertest::Fake field=game;
        field.release();
        (void)field.hud();
        markertest::code(field);
        field.player({0,0,0});
        const uint64_t near1=0x7FF411000010,near2=0x7FF411000020,locked=markertest::Fake::object;
        Tree gauge{field,hudlist::Kind::gauge,0x7FF420000000};
        gauge.set({{locked,{0,.2f,165},1,1.f,.9f},{near1,{-20,1,100},1,1.f,.25f},{near2,{30,2,200},1,1.f,1.5f}});
        field.lockOn(enemy,{0,.2f,165});
        gauge.stagger(0,.6f);gauge.stagger(1,.3f);
        auto source=std::make_unique<nm::Source>();
        source->hideFlatSight(false);                                         // only reads here
        source->resolveWith(fakeResolver);
        source->logTo(keepLine,wallClock);
        logged.clear();
        FakeDisplay display;
        source->showOthers(false); // the locked target only
        source->capture(field,t);
        CHECK(source->prepare(display,pairAt(t),device.Get(),queue.Get()) && display.seen.size()==1);
        source->showOthers(true);
        source->capture(field,t+frame);
        CHECK(source->prepare(display,pairAt(t+frame),device.Get(),queue.Get()));
        CHECK(display.seen.size()==3); // the locked one is not drawn twice
        const auto& seen=display.seen;
        CHECK(seen[0].kind==MarkerKind::enemyLock && seen[1].kind==MarkerKind::health && seen[2].kind==MarkerKind::health);
        CHECK(seen[1].point.x==-20 && seen[1].point.z==100 && seen[2].point.x==30 && seen[2].point.z==200);
        CHECK(seen[1].span.x>seen[2].span.x && std::abs(seen[2].span.x-.75f*nm::span(std::sqrt(30.f*30+2*2+200*200)))<1e-6f && seen[1].span.x<=.75f*.060f+1e-6f); // smaller than a locked one
        nm::Sheet want{nm::Widget{500,-1}};
        want.tile[0].stagger=600;
        want.tile[1]={250,-1,nm::Look::other,300}; // the bar in steps of 1 %
        want.tile[2]={-1,-1,nm::Look::other}; // a gauge value that makes no sense: no arc
        CHECK(shows(display.atlas,want));
        MarkerFrame built; // all three reach both eyes, each from its own tile
        const auto pair=pairAt(t+frame);
        built.build(pair,display.seen);
        CHECK(built.draws(t+frame,0).size()==3 && built.draws(t+frame,1).size()==3);
        for(const auto& d:built.draws(t+frame,0)){
            const unsigned i=d.point.z==165?0u:d.point.z==100?1u:2u;
            const Rect r=nm::tileRect(i);
            CHECK(d.tile.left==r.left && d.tile.top==r.top && d.tile.right==r.right && d.tile.bottom==r.bottom);
            const Rect box=d.quad.destinationUV; // the dot of the gauge is on the enemy, not half an image above it
            CHECK(std::abs(.5f*(box.left+box.right)-d.quad.anchor.x)<1e-6f && std::abs(.5f*(box.top+box.bottom)-d.quad.anchor.y)<1e-6f);
        }
        {   // one that was shot down, as long as the HUD still lists it: no empty gauge at the wreck
            markertest::Fake after=field;
            Tree list{after,hudlist::Kind::gauge,0x7FF420000000};
            list.set({{locked,{0,.2f,165},1,1.f,.9f},{near1,{-20,1,100},1,1.f,0.f},{near2,{30,2,200},1,1.f,1.5f}});
            FakeDisplay shown;
            auto own=std::make_unique<nm::Source>();
            own->hideFlatSight(false);own->resolveWith(fakeResolver);own->logTo(nullptr);own->showOthers(true);
            own->capture(after,t);
            CHECK(own->prepare(shown,pairAt(t),device.Get(),queue.Get()) && shown.seen.size()==2 && shown.seen[1].point.x==30);
            own->reset();
            CHECK(drain());
        }
        // Lock gone: the others stay, the test marker does not push in, and the log says what was drawn.
        source->showTestMarker(30);
        field.release();
        source->capture(field,t+2*frame);
        CHECK(source->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()) && display.seen.size()==3 &&
              display.seen[0].kind==MarkerKind::health && display.seen[0].point.z==165);
        CHECK(logged.size()==1 && logged[0].rfind("markers: first draw kind=lock ",0)==0);
        wall+=nm::Source::busy;
        source->capture(field,t+3*frame);
        CHECK(source->prepare(display,pairAt(t+3*frame),device.Get(),queue.Get()));
        CHECK(logged.size()==3 && logged[1].rfind("markers: first draw kind=other ",0)==0 &&
              logged[2].find(" lock=2 test=0 others=3 drawn=3 lost=0 ")!=std::string::npos);
        // More than fit: the nearest ones, and an enemy keeps its tile while the set stays.
        std::vector<markertest::Item> many;
        for(uint64_t k=0;k<12;++k) many.push_back({0x7FF411000100+16*k,{0,0,float(400-20*int(k))},1,1.f,.5f});
        gauge.set(many);
        source->capture(field,t+4*frame);
        CHECK(source->prepare(display,pairAt(t+4*frame),device.Get(),queue.Get()) && display.seen.size()==nm::maxOthers);
        for(size_t i=0;i<display.seen.size();++i){
            CHECK(display.seen[i].id==((0x7FF411000100+16*(i+5))|1u)); // 300 m .. 180 m, in the order of their identity
            CHECK(display.seen[i].image.crop.left==nm::tileRect(unsigned(i+1)).left);
        }
        // Another build of the game: the list is never touched.
        field.bytes[field.image+hudlist::rva::GaugeEntry+3]=0x28;
        auto other=std::make_unique<nm::Source>();
        other->hideFlatSight(false);                                         // only reads here
        other->showOthers(true);
        other->logTo(nullptr);
        other->capture(field,t+5*frame);
        CHECK(!other->prepare(display,pairAt(t+5*frame),device.Get(),queue.Get()));
        {   // in sight, though the HUD has no gauge for them
            markertest::Fake view=game;
            view.release();
            (void)view.hud();
            markertest::code(view);
            view.player({0,0,0});
            view.character(enemy,800,1000);
            markertest::Candidates sight{view};
            sight.set({{enemy,{0,1,150},150},{enemy,{0,3,152},152},{0x10000777,{5,1,90},90}});
            auto eager=std::make_unique<nm::Source>();
            eager->hideFlatSight(false);
            eager->resolveWith(fakeResolver);
            eager->logTo(nullptr);
            eager->capture(view,t);
            CHECK(eager->prepare(display,pairAt(t),device.Get(),queue.Get()) && display.seen.size()==1); // on by default; no AP, no gauge
            CHECK(display.seen[0].point.z==150 && display.seen[0].kind==MarkerKind::health && display.seen[0].span.x<.046f);
            nm::Sheet only;
            only.tile[1]={800,-1,nm::Look::other};
            CHECK(shows(display.atlas,only));
            view.character(enemy,0,1000);                                    // shot down
            eager->capture(view,t+frame);
            CHECK(!eager->prepare(display,pairAt(t+frame),device.Get(),queue.Get()));
            view.character(enemy,800,1000);
            view.lockOn(enemy,{0,1,150});                                    // locked: once, and as the lock
            eager->capture(view,t+2*frame);
            CHECK(eager->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()) && display.seen.size()==1 && display.seen[0].kind==MarkerKind::enemyLock);
            CHECK(view.writes==0);
            eager->reset();
            CHECK(drain());
        }
        {   // the tile of an enemy that is not locked: no ring, a dot and the bar
            const auto shown=painted({500,-1,nm::Look::other}),empty=painted({-1,-1,nm::Look::none});
            const int c=int(nm::tile/2);
            CHECK(at(*shown,c,c).a>200 && !at(*shown,c+25,c+25).a && !at(*shown,c+36,c).a && at(*shown,c-20,c-47).a>200);
            CHECK(std::all_of(empty->begin(),empty->end(),[](uint32_t p){return !p;}));
        }
        CHECK(field.writes==0);
        source->reset();
        other->reset();
        CHECK(drain());
    }
    // ---- the game's waypoints
    // ---- a warning at an enemy that has a sign on its arcs: the sign goes above it; a place, another enemy and a sign below it stay
    {
        const auto eyes=pairAt(1);
        const auto put=[&](float x,float y,float z,int icon){ return nm::marker(waypoints::Waypoint{uintptr_t(icon*8),{x,y,z},icon,0,true},0,eyes); };
        const auto warning=put(0,1,150,50);
        auto sign=put(0,5,150,1),beside=put(20,5,150,1),above=put(0,30,150,1),bare=put(0,1,150,1);
        for(auto* m:{&sign,&beside,&above,&bare}) nm::standAbove(*m,warning,eyes);
        const float air=(sign.point.y-warning.point.y)/150-nm::strikeSpan*30/nm::tile;
        CHECK(air>0 && air<.004f && sign.point.x==0 && sign.point.z==150);
        CHECK(beside.point.y==5 && above.point.y==30 && bare.point.y==1);
        markertest::Fake field=game;
        field.writable=true;
        field.lockOn(enemy,{0,.2f,165});
        (void)field.hud();
        markertest::code(field);
        markertest::wayCode(field);
        field.player({0,0,0});
        markertest::Tree list{field,hudlist::Kind::waypoint,0x7FF440000000};
        const float nan=std::numeric_limits<float>::quiet_NaN();
        list.set({{1,{nan,nan,nan}},{2,{nan,nan,nan}},{3,{0,.2f,165}}});
        markertest::Way tag{field,list.entry(0),1,1,1,0},strike{field,list.entry(1),50,0,0,0},place{field,list.entry(2),101,1,1,0};
        markertest::followed={0,.2f,165};
        auto source=std::make_unique<nm::Source>();
        source->placeWith(markertest::fakePlace);
        source->logTo(keepLine,wallClock);
        FakeDisplay display;
        source->capture(field,1);
        CHECK(source->prepare(display,pairAt(1),device.Get(),queue.Get()) && display.seen.size()==4 && display.seen[0].kind==MarkerKind::enemyLock);
        const auto up=[&](size_t i){ return (display.seen[i].point.y-.2f)/165; };
        CHECK(std::abs(up(2)-nm::strikeLift)<.002f && std::abs(up(1)-up(2)-nm::strikeSpan*34/nm::tile)<.002f && std::abs(up(3)-nm::clearance(display.seen[0]))<.002f);
    }
    {
        using markertest::Tree;
        using markertest::Way;
        const float nan=std::numeric_limits<float>::quiet_NaN();
        const XrTime t=30'000'000'000,frame=10'000'000;
        markertest::Fake field=game;
        field.writable=true;
        field.release();
        (void)field.hud();
        markertest::code(field);
        markertest::wayCode(field);
        field.player({0,0,0});
        Tree list{field,hudlist::Kind::waypoint,0x7FF440000000};
        list.set({{1,{30,4,1240}},{2,{nan,nan,nan}},{3,{-500,4,10}}});
        Way ahead{field,list.entry(0),101,1,1,0},strike{field,list.entry(1),50,0,0,0},beside{field,list.entry(2),101,1,1,0};
        beside.arrow(true);                                                   // out of the game's view: an arrow on the edge
        markertest::followed={0,1,150};
        auto source=std::make_unique<nm::Source>();
        source->placeWith(markertest::fakePlace);
        source->logTo(keepLine,wallClock);
        logged.clear();
        FakeDisplay display;
        source->capture(field,t);
        CHECK(field.writes==0 && ahead.shownX()==900.f);                      // nothing drawn so far
        CHECK(source->prepare(display,pairAt(t),device.Get(),queue.Get()) && display.seen.size()==3);
        CHECK(std::all_of(display.seen.begin(),display.seen.end(),[](const WorldMarker& m){ return m.kind==MarkerKind::goal; }));
        CHECK(display.seen[0].point.z==1240 && display.seen[0].point.y==4 && display.seen[0].span.x==nm::goalSpan);
        CHECK(display.seen[1].point.z==150 && std::abs(display.seen[1].point.y-(1+150*nm::strikeLift))<.05f && display.seen[1].span.x==nm::strikeSpan); // clear of the lock's arcs
        {   // the wedge's tip, which is the image's centre, on the place, at the full size
            MarkerFrame built;
            built.build(pairAt(t),std::span(&display.seen[0],1));
            for(unsigned eye=0;eye<2;++eye){
                CHECK(built.draws(t,eye).size()==1);
                const auto& q=built.draws(t,eye)[0].quad;
                CHECK(std::abs(.5f*(q.destinationUV.top+q.destinationUV.bottom)-q.anchor.y)<1e-6f && std::abs(.5f*(q.destinationUV.left+q.destinationUV.right)-q.anchor.x)<1e-6f);
                CHECK(std::abs((q.destinationUV.bottom-q.destinationUV.top)-nm::goalSpan/2)<1e-6f);
            }
        }
        nm::Sheet want;
        want.tile[nm::goalTile]={-1,1240,nm::Look::place};
        want.tile[nm::goalTile+1]={-1,-1,nm::Look::strike};
        want.tile[nm::goalTile+2]={-1,500,nm::Look::place};
        CHECK(shows(display.atlas,want));
        for(size_t i=0;i<3;++i) CHECK(display.seen[i].image.crop.top==nm::tileRect(unsigned(nm::goalTile+i)).top && display.seen[i].image.crop.left==nm::tileRect(unsigned(nm::goalTile+i)).left);
        CHECK(logged.size()==1 && logged[0].rfind("markers: waypoints n=3 off=0 ",0)==0 && logged[0].find("[icon=101 kind=-1 range=1 arrow=0 at=30.0,4.0,1240.0 dist=1240]")!=std::string::npos &&
              logged[0].find("[icon=50 kind=0 range=0 arrow=0 ")!=std::string::npos);
        source->capture(field,t+frame);                                       // not known to be drawn yet
        CHECK(source->prepare(display,pairAt(t+frame),device.Get(),queue.Get()));
        source->capture(field,t+2*frame);
        CHECK(std::isnan(ahead.shownX()) && std::isnan(strike.shownX()));     // drawn: off the flat HUD
        CHECK(beside.shownX()==900.f && beside.shownArrow());                 // the arrow stays while the marker is not in view
        CHECK(source->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()));
        const auto left=[&](XrTime time){ // the head turned to it
            auto p=pairAt(time);
            for(auto& e:p.eye){ e.optical.right={0,0,1};e.optical.forward={-1,0,0}; }
            return p;
        };
        source->capture(field,t+2*frame+1);
        CHECK(source->prepare(display,left(t+2*frame+1),device.Get(),queue.Get()));
        source->capture(field,t+3*frame);
        CHECK(std::isnan(beside.shownX()) && !beside.shownArrow());           // seen by an eye: no arrow either
        CHECK(source->prepare(display,pairAt(t+3*frame),device.Get(),queue.Get()));
        source->capture(field,t+4*frame);
        CHECK(beside.shownX()==900.f && beside.shownArrow() && std::isnan(ahead.shownX()));
        {   // in the eyes' picture but behind the instrument panel: the arrow stays, until the pilot gets a clear view
            const auto high=[&](XrTime time,float up){
                auto p=left(time);
                for(auto& e:p.eye){
                    e.cabin={{1,0,0},{0,1,0},{0,0,1},{}};
                    const float s=std::sin(up),c=std::cos(up);
                    e.optical.forward={-c,s,0};e.optical.up={s,c,0};
                }
                return p;
            };
            auto step=[&](XrTime time,float up)->bool{
                CHECK(source->prepare(display,high(time,up),device.Get(),queue.Get()));
                source->capture(field,time+1);
                return beside.shownArrow();
            };
            CHECK(nm::inView(high(t,.35f),{-500,4,10}) && !nm::seen(high(t,.35f),{-500,4,10},false));
            CHECK(step(t+4*frame,.35f));                                      // 20 degrees below: behind the panel
            CHECK(!step(t+4*frame+1,.15f));                                   // 9 degrees: in the open
            CHECK(!step(t+4*frame+2,.28f) && step(t+4*frame+3,.32f) && step(t+4*frame+4,.275f)); // the rim, with some play
            source->capture(field,t+4*frame);
        }
        {   // at the lower edge the game's arrow is behind the instruments: it stands under the circle, until the marker is seen
            const auto y=[&]{ uint64_t to{};float v{};(void)field.read(beside.at+waypoints::off::ToScreen,&to,8);(void)field.read(uintptr_t(to)+4,&v,4);return v; };
            field.poke<float>(beside.at+waypoints::off::Screen+4,930.f);
            CHECK(source->prepare(display,pairAt(t+4*frame+5),device.Get(),queue.Get()));
            logged.clear();
            source->capture(field,t+4*frame+6);
            CHECK(beside.shownArrow() && beside.shownX()==900.f && y()>680 && y()<692.1f);
            CHECK(logged.size()==1 && logged[0].find(" off=3 ")!=std::string::npos && logged[0].find(" raised=1 [")!=std::string::npos);
            CHECK(source->prepare(display,left(t+4*frame+6),device.Get(),queue.Get()));
            source->capture(field,t+4*frame+7);
            CHECK(!beside.shownArrow() && std::isnan(beside.shownX()));
            CHECK(source->prepare(display,pairAt(t+4*frame+7),device.Get(),queue.Get()));
            source->capture(field,t+4*frame+8);
            CHECK(beside.shownArrow() && y()<692.1f);
            field.poke<float>(beside.at+waypoints::off::Screen+4,400.f);
            source->capture(field,t+4*frame);
            CHECK(beside.shownArrow() && y()==400.f);
        }
        wall+=nm::Source::busy;
        CHECK(source->prepare(display,pairAt(t+4*frame),device.Get(),queue.Get()));
        CHECK(!logged.empty() && std::any_of(logged.begin(),logged.end(),[](const std::string& l){ return l.find(" goals=")!=std::string::npos; }));
        source->capture(field,t+5*frame+2*ac6::lockhud::Gate::grace);          // the present side goes quiet: all back
        CHECK(ahead.shownX()==900.f && strike.shownX()==900.f && beside.shownX()==900.f);
        for(XrTime x:{t+300*frame,t+301*frame}){ source->capture(field,x);CHECK(source->prepare(display,pairAt(x),device.Get(),queue.Get())); }
        source->capture(field,t+302*frame);
        CHECK(std::isnan(ahead.shownX()));
        {   // a number without a picture: back on the flat HUD and not drawn, until it has one again
            int n=302;
            const auto turn=[&](int icon)->size_t{
                field.poke<int>(ahead.at+waypoints::off::Icon,icon);
                for(int i=0;i<3;++i){ CHECK(source->prepare(display,pairAt(t+n*frame),device.Get(),queue.Get()));++n;source->capture(field,t+n*frame); }
                display.seen.clear();
                CHECK(source->prepare(display,pairAt(t+n*frame),device.Get(),queue.Get()));
                return display.seen.size();
            };
            CHECK(turn(0)==2 && ahead.shownX()==900.f && std::isnan(strike.shownX()));
            CHECK(turn(101)==3 && std::isnan(ahead.shownX()) && std::isnan(strike.shownX()));
        }
        source->showGoals(false);                                             // switched off: they go back, and nothing is drawn
        source->capture(field,t+310*frame);
        CHECK(ahead.shownX()==900.f && !source->prepare(display,pairAt(t+310*frame),device.Get(),queue.Get()));
        source->reset();
        CHECK(drain());
        logged.clear();
    }
    // ---- the locks of multi-lock weapons
    {
        using markertest::Tree;
        using markertest::Multi;
        {   // the pictures: a number under the dot, for the locked target in the corner; a circle that fills
            const int c=int(nm::tile/2);
            nm::Widget lock{500,-1},other{500,-1,nm::Look::other};
            const auto plainLock=painted(lock),plainOther=painted(other);
            lock.locks=other.locks=8;
            const auto countedLock=painted(lock),countedOther=painted(other);
            const auto differs=[&](const Tile& a,const Tile& b){ // the box of what changed
                std::array<int,4> box{int(nm::tile),int(nm::tile),-1,-1};
                for(int y=0;y<int(nm::tile);++y) for(int x=0;x<int(nm::tile);++x) if(a[size_t(y)*nm::tile+x]!=b[size_t(y)*nm::tile+x])
                    box={std::min(box[0],x),std::min(box[1],y),std::max(box[2],x),std::max(box[3],y)};
                return box;
            };
            const auto inLock=differs(*plainLock,*countedLock),inOther=differs(*plainOther,*countedOther);
            CHECK(inLock[0]>c+25 && inLock[1]>c+30 && inLock[2]<int(nm::tile)-1 && inLock[3]<int(nm::tile)-1); // clear of the ring
            CHECK(inOther[1]>c+10 && inOther[3]<int(nm::tile)-1 && std::abs(inOther[0]+inOther[2]+1-int(nm::tile))<=1); // centred under the dot
            CHECK(inOther[3]-inOther[1]>=35);
            lock.locks=other.locks=99;
            for(const auto& t:{painted(lock),painted(other)})
                for(unsigned i=0;i<nm::tile;++i) CHECK(!(*t)[i] && !(*t)[(nm::tile-1)*nm::tile+i] && !(*t)[i*nm::tile] && !(*t)[i*nm::tile+nm::tile-1]);
            const auto lit=[&](int next){
                nm::Widget w{-1,-1,nm::Look::other};
                w.next=next;
                const auto t=painted(w);
                int right=0,left=0;
                for(int y=c-10;y<c+10;++y) for(int x=c-10;x<c+10;++x) if(const auto p=at(*t,x,y);p.a>200 && p.r>200 && p.b<120) ++(x<c?left:right);
                return std::array<int,2>{right,left};
            };
            CHECK(lit(-1)[0]==0 && lit(100)[0]>0 && lit(100)[1]==0);
            CHECK(lit(500)[0]>lit(100)[0] && lit(500)[1]<lit(500)[0]/4 && lit(900)[1]>lit(500)[1]+10); // clockwise from the top
        }
        const XrTime t=60'000'000'000,frame=10'000'000;
        markertest::Fake field=game;
        field.writable=true;
        field.release();
        (void)field.hud();
        markertest::code(field);
        markertest::multiCode(field);
        field.player({0,0,0});
        field.character(enemy,800,1000);
        markertest::Candidates sight{field};
        sight.set({{enemy,{0,1,150},150}});
        const uint64_t seenKey=markertest::Candidates::object(0),farKey=0x7FF4A0000000;
        Tree list{field,hudlist::Kind::multiLock,0x7FF450000000};
        list.set({{seenKey,{0,1,150}},{farKey,{40,1,300}}});
        Multi a{field,list.entry(0)},b{field,list.entry(1)};
        a.weapon(0,2,0);a.weapon(1,1,.35f);
        auto source=std::make_unique<nm::Source>();
        source->resolveWith(fakeResolver);
        source->logTo(keepLine,wallClock);
        logged.clear();
        FakeDisplay display;
        source->capture(field,t);
        CHECK(field.writes==0 && source->prepare(display,pairAt(t),device.Get(),queue.Get()) && display.seen.size()==1); // the second has nothing to show
        CHECK(display.seen[0].kind==MarkerKind::distance);                               // its number is off the flat HUD: a wall must not take the mark too
        nm::Sheet want;
        want.tile[1]={800,-1,nm::Look::other};
        want.tile[1].locks=3;want.tile[1].next=300;
        CHECK(shows(display.atlas,want));
        CHECK(!logged.empty() && logged[0].rfind("markers: multi-lock n=1 off=0 ",0)==0 && logged[0].find("[locks=3 next=0.35 at=0.0,1.0,150.0]")!=std::string::npos);
        b.weapon(2,4,0);                                                      // one the fire control's list does not hold: a mark of its own
        source->capture(field,t+frame);
        CHECK(source->prepare(display,pairAt(t+frame),device.Get(),queue.Get()) && display.seen.size()==2);
        CHECK(display.seen[1].point.z==300 && display.seen[1].point.x==40 && display.seen[1].kind==MarkerKind::distance);
        want.tile[2]={-1,-1,nm::Look::other};
        want.tile[2].locks=4;
        CHECK(shows(display.atlas,want));
        source->capture(field,t+2*frame);
        CHECK(!a.shown() && !b.shown());                                      // drawn: off the flat HUD
        CHECK(source->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()));
        field.lockOn(enemy,{0,1,150});                                        // the same enemy locked: the number moves to the lock's mark
        list.set({{markertest::Fake::object,{0,1,150}},{farKey,{40,1,300}}});
        Multi c{field,list.entry(0)},d{field,list.entry(1)};
        c.weapon(3,6,0);d.weapon(2,4,0);
        source->capture(field,t+3*frame);
        CHECK(source->prepare(display,pairAt(t+3*frame),device.Get(),queue.Get()) && display.seen.size()>=2 && display.seen[0].kind==MarkerKind::enemyLock);
        CHECK(!c.shown() && !d.shown() && std::none_of(display.seen.begin(),display.seen.end(),[](const WorldMarker& w){ return w.kind==MarkerKind::health; }));
        CHECK(std::count_if(logged.begin(),logged.end(),[](const std::string& l){ return l.rfind("markers: multi-lock ",0)==0; })>=3);
        source->capture(field,t+4*frame+2*ac6::lockhud::Gate::grace);          // the present side goes quiet: all back
        CHECK(c.shown() && d.shown());
        for(XrTime x:{t+300*frame,t+301*frame}){ source->capture(field,x);CHECK(source->prepare(display,pairAt(x),device.Get(),queue.Get())); }
        source->capture(field,t+302*frame);
        CHECK(!c.shown() && !d.shown());
        source->showLocks(false);                                             // switched off: they go back, and no number is drawn
        source->capture(field,t+303*frame);
        CHECK(c.shown() && d.shown() && source->prepare(display,pairAt(t+303*frame),device.Get(),queue.Get()) && display.seen[0].kind==MarkerKind::enemyLock);
        CHECK(std::all_of(display.seen.begin()+1,display.seen.end(),[](const WorldMarker& w){ return w.kind==MarkerKind::health; }));
        {   // more enemies than tiles: the one with a lock has a place, the farthest without one gives way
            std::array<nm::Other,nm::maxOthers> crowd{};
            for(size_t i=0;i<crowd.size();++i) crowd[i]={uint64_t(0x100+16*i),{0,0,float(100+10*i)},float(100+10*i),{}};
            const std::array<multilock::Lock,1> far1{{{0x900,1,{0,0,500},2,0}}};
            targets::Snapshot shot{};
            shot.player=mem::Vec3{0,0,0};
            CHECK(nm::withLocks(far1,shot,crowd,crowd.size())==crowd.size());
            CHECK(crowd.back().id==0x900 && crowd.back().distance==500 && std::none_of(crowd.begin(),crowd.end(),[](const nm::Other& o){ return o.distance==160; }));
        }
        source->reset();
        CHECK(drain());
        logged.clear();
    }
    // ---- a projectile or an object of the map is locked: no character, and the mark stands at it while the game's sight is away
    {
        markertest::Fake shot=game;
        shot.writable=true;
        (void)shot.hud();
        markertest::code(shot);
        auto own=std::make_unique<nm::Source>();
        own->resolveWith(fakeResolver);
        own->hideFlatSight(true);
        own->logTo(nullptr);
        FakeDisplay seen;
        const XrTime frame=11'000'000;
        XrTime at=900'000'000'000;
        shot.lockOn(enemy,{0,.2f,165});
        for(int i=0;i<3;++i,at+=frame){own->capture(shot,at);CHECK(own->prepare(seen,pairAt(at),device.Get(),queue.Get()));}
        CHECK(own->flatSight()==ac6::lockhud::State::hidden);
        for(const uint64_t owner:{0x0A0A000030500003ull,0x0A0A000060500003ull}){
            shot.lockOn(owner,{0,.2f,120});
            own->capture(shot,at);
            CHECK(own->prepare(seen,pairAt(at),device.Get(),queue.Get()) && seen.seen.size()==1);
            CHECK(seen.seen[0].kind==MarkerKind::enemyLock && seen.seen[0].point.z==120);
            at+=frame;
        }
        own->reset();
        CHECK(drain());
    }
    // ---- the game's own sight leaves the flat HUD only while this one is drawn
    {
        using ac6::lockhud::State;
        markertest::Fake flat=game; // the same world, plus the HUD data of a mission
        flat.writable=true;
        flat.release();
        (void)flat.hud();
        markertest::code(flat);
        const XrTime t=5'000'000'000,frame=11'000'000;
        {   // not asked for: the game's HUD data is never written, whatever is drawn
            auto plain=std::make_unique<nm::Source>();
            plain->hideFlatSight(false);
            FakeDisplay shown;
            plain->capture(flat,t);
            CHECK(!plain->prepare(shown,pairAt(t),device.Get(),queue.Get()));
            plain->capture(flat,t+frame);
            CHECK(plain->flatSight()==State::shown && flat.writes==0 && ac6::lockhud::state(flat)==State::shown);
        }
        auto source=std::make_unique<nm::Source>();
        source->resolveWith(fakeResolver);
        source->hideFlatSight(true);
        FakeDisplay display;
        source->capture(flat,t);
        CHECK(source->flatSight()==State::shown && flat.writes==0);          // nothing has been drawn yet
        CHECK(!source->prepare(display,pairAt(t),device.Get(),queue.Get())); // nothing locked
        source->capture(flat,t+frame);
        CHECK(source->flatSight()==State::shown && flat.writes==0);          // and nothing proven: no marker has reached an eye
        {   // the test marker changes nothing about the game's sight: same states, same writes
            markertest::Fake twin=game;
            twin.writable=true;
            twin.release();
            (void)twin.hud();
            markertest::code(twin);
            auto tested=std::make_unique<nm::Source>();
            tested->showTestMarker(30);                                      // the default: hide while drawing
            tested->logTo(nullptr);
            FakeDisplay drawn;
            tested->capture(twin,t);
            CHECK(tested->flatSight()==State::shown && twin.writes==0);
            CHECK(tested->prepare(drawn,pairAt(t),device.Get(),queue.Get()) && drawn.seen[0].id==nm::testId);
            tested->capture(twin,t+frame);
            CHECK(tested->flatSight()==State::shown && twin.writes==0);      // taken, not known to be drawn
            CHECK(tested->prepare(drawn,pairAt(t+frame),device.Get(),queue.Get()));
            tested->capture(twin,t+2*frame);
            CHECK(tested->flatSight()==State::hidden);                       // the test marker proves the way to the eyes too
            tested->reset();
            CHECK(drain());
        }
        // The display takes them and the eye pass turns them down: the game's own sight must stay.
        flat.lockOn(enemy,{0,.2f,165});
        display.draws=false;
        XrTime soon=t+frame+1;
        for(const char* reason:{"atlas on another device",markerOutside}){
            display.turnedDown=reason;
            for(int i=0;i<4;++i,++soon){
                source->capture(flat,soon);
                CHECK(source->prepare(display,pairAt(soon),device.Get(),queue.Get()));
            }
            CHECK(source->flatSight()==State::shown && flat.writes==0);
        }
        // From here on the eye pass draws them, as in the game: after prepare(), not inside it.
        source->capture(flat,soon);
        CHECK(source->prepare(display,pairAt(soon),device.Get(),queue.Get()));
        markerTally.eyes+=2;
        source->capture(flat,soon+1);
        CHECK(source->flatSight()==State::shown && flat.writes==0);           // known one frame later
        CHECK(source->prepare(display,pairAt(soon+1),device.Get(),queue.Get()));
        markerTally.eyes+=2;
        source->capture(flat,soon+2);
        CHECK(source->flatSight()==State::hidden);
        display.draws=true;
        flat.release();                                                       // the lock ends, and another begins
        source->capture(flat,soon+3);
        CHECK(!source->prepare(display,pairAt(soon+3),device.Get(),queue.Get()));
        flat.lockOn(enemy,{0,.2f,165});
        source->capture(flat,t+2*frame);
        CHECK(flat.hudFrame(true,960,545,165)==0);                            // the flat sight does not flash
        CHECK(source->prepare(display,pairAt(t+2*frame),device.Get(),queue.Get()));
        source->capture(flat,t+3*frame);
        CHECK(source->flatSight()==State::hidden && flat.hudFrame(true,961,545,165)==0);
        // The present side goes quiet (HUD switched off, headset idle): the game's sight returns.
        source->capture(flat,t+2*frame+ac6::lockhud::Gate::grace);
        CHECK(source->flatSight()==State::hidden);
        source->capture(flat,t+2*frame+ac6::lockhud::Gate::grace+1);
        CHECK(source->flatSight()==State::shown && flat.hudFrame(true,960,545,165)==1);
        // Drawing again hides it again; a device that cannot draw gives it back at once.
        const XrTime later=t+2*ac6::lockhud::Gate::grace;
        const auto twice=[&](XrTime at){ // drawn, and known to be: the second frame reports the first
            bool ok=true;
            for(XrTime x:{at,at+1}){ source->capture(flat,x);ok=source->prepare(display,pairAt(x),device.Get(),queue.Get()) && ok; }
            return ok;
        };
        CHECK(twice(later));
        source->capture(flat,later+frame);
        CHECK(source->flatSight()==State::hidden);
        CHECK(!source->prepare(display,pairAt(later+frame),nullptr,nullptr));
        source->capture(flat,later+2*frame);
        CHECK(source->flatSight()==State::shown && flat.hudFrame(true,960,545,165)==1);
        CHECK(twice(later+2*frame));
        source->capture(flat,later+3*frame);
        CHECK(source->flatSight()==State::hidden);
        // A target out of view is no fault: the sight stays off the flat HUD. A marker that gets lost is one.
        display.draws=false;display.turnedDown=markerOutside;
        XrTime at=later+3*frame;
        for(int i=0;i<60;++i,at+=frame){ CHECK(source->prepare(display,pairAt(at),device.Get(),queue.Get()));source->capture(flat,at+frame); }
        CHECK(source->flatSight()==State::hidden);
        display.turnedDown="no pipeline";
        for(int i=0;i<60;++i,at+=frame){ CHECK(source->prepare(display,pairAt(at),device.Get(),queue.Get()));source->capture(flat,at+frame); }
        CHECK(source->flatSight()==State::shown);
        display.draws=true;
        // The same, as the headset's display does it: the head turned away from the target, all of it turned down.
        CHECK(twice(at));at+=2;
        display.accept=false;
        const auto away=[&](XrTime time){ // both eyes look 70 degrees to the left
            auto p=pairAt(time);
            for(auto& e:p.eye){ e.optical.right={.342f,0,.940f};e.optical.forward={-.940f,0,.342f}; }
            return p;
        };
        for(int i=0;i<60;++i,at+=frame){ CHECK(!source->prepare(display,away(at),device.Get(),queue.Get()));source->capture(flat,at+frame); }
        CHECK(source->flatSight()==State::hidden);
        for(int i=0;i<60;++i,at+=frame){ CHECK(!source->prepare(display,pairAt(at),device.Get(),queue.Get()));source->capture(flat,at+frame); }
        CHECK(source->flatSight()==State::shown);                             // in view and turned down: a fault
        display.accept=true;
        const XrTime last=at;
        CHECK(twice(last));
        source->capture(flat,last+frame);
        CHECK(source->flatSight()==State::hidden);
        source->reset();
        source->capture(flat,last+2*frame);
        CHECK(source->flatSight()==State::shown);
        // Switched off while hidden: put back once, then the game is left alone.
        CHECK(twice(last+3*frame));
        source->capture(flat,last+4*frame);
        CHECK(source->flatSight()==State::hidden);
        source->hideFlatSight(false);
        source->capture(flat,last+5*frame);
        CHECK(ac6::lockhud::state(flat)==State::shown);
        const unsigned settled=flat.writes;
        CHECK(twice(last+5*frame));
        source->capture(flat,last+6*frame);
        CHECK(flat.writes==settled && ac6::lockhud::state(flat)==State::shown);
        source->reset();
        CHECK(drain());
    }
    // ---- every part of the sight that this marker replaces goes; the target's gauge stays
    {
        using ac6::lockhud::State; using ac6::lockhud::Part;
        markertest::Fake flat=game;
        flat.writable=true;
        (void)flat.hud();
        markertest::Sight sight(flat);
        flat.lockOn(enemy,{0,.2f,165});
        auto source=std::make_unique<nm::Source>();
        logged.clear();moments.clear();wall=0;
        source->logTo(keepLine,wallClock);
        FakeDisplay display;
        for(XrTime t=1000;t<1004;++t){
            source->capture(flat,t);
            CHECK(source->prepare(display,pairAt(t),device.Get(),queue.Get()));
        }
        CHECK(source->flatSight(Part::box)==State::hidden && source->flatSight(Part::ring)==State::hidden &&
              source->flatSight(Part::arcs)==State::hidden && source->flatSight(Part::cross)==State::hidden &&
              source->flatSight(Part::gauge)==State::shown);
        CHECK(sight.crossLook()==2 && sight.gaugeSeen(0) && sight.frame(ac6::lockhud::off::View_Ring,true)>=4);
        wall=nm::Source::busy;
        CHECK(source->prepare(display,pairAt(1003),device.Get(),queue.Get()));
        CHECK(!logged.empty() && logged.back().ends_with(" flat=hhhhs"));
        // One line for each change, with the time: the lock, the sight taken off, the target's own arcs.
        CHECK(moments.size()==2 && moments[0].starts_with("markers: now lock=1 flat=sssss gauge=1 ap=1000 acs=-1 pulse=-1 down=0 tick=") &&
              moments[1].starts_with("markers: now lock=1 flat=hhhhs gauge=1 "));
        const auto tells=[&](XrTime when,int stagger,int pulse,bool down){
            nm::Widget w{1000,-1};w.stagger=stagger;w.pulse=pulse;w.down=down;
            const auto e=source->take(when);
            return e && nm::Source::lockTile(*e)==w;
        };
        sight.gauges.stagger(0,.42f);sight.gauges.stagger(1,.9f);              // the second gauge is another enemy's
        source->capture(flat,1010);
        CHECK(tells(1010,420,-1,false) && moments.size()==2);                     // a value that moves is not a line
        CHECK(source->prepare(display,pairAt(1010),device.Get(),queue.Get()));
        sight.gauges.stagger(0,1.f,true);sight.gauges.pulse(0,.5f);
        source->capture(flat,1011);
        CHECK(tells(1011,1000,500,true) && moments.size()==3 && moments[2].find(" acs=1000 pulse=500 down=1 ")!=std::string::npos);
        sight.gauges.stagger(0,0.f);sight.gauges.pulse(0,0.f,0);
        source->capture(flat,1012);
        CHECK(tells(1012,0,-1,false) && moments.size()==4);
        source->reset();
        source->capture(flat,1015);
        CHECK(source->flatSight(Part::ring)==State::shown && sight.crossLook()==1);
        CHECK(drain());
        // The rehearsal: off unless asked for, then in turns while something is locked.
        auto trial=std::make_unique<nm::Source>();
        logged.clear();wall=100;
        trial->logTo(keepLine,wallClock);
        const unsigned before=flat.writes;
        trial->rehearsal(false);trial->rehearse(flat);
        wall+=nm::Source::turn;trial->rehearse(flat);
        CHECK(flat.writes==before && logged.empty());
        trial->rehearsal(true);trial->rehearse(flat);
        CHECK(flat.writes==before && sight.crossLook()==1);
        wall+=nm::Source::turn;trial->rehearse(flat);
        CHECK(sight.crossLook()==2 && sight.frame(ac6::lockhud::off::View_Ring,true)>=4 && sight.gaugeSeen(0));
        CHECK(logged.size()==1 && logged[0].starts_with("markers: flat sight test hide=1 flat=hhhhs tick="));
        wall+=nm::Source::turn;trial->rehearse(flat);
        CHECK(sight.crossLook()==1 && logged.size()==2 && logged[1].starts_with("markers: flat sight test hide=0 flat=sssss tick="));
        wall+=nm::Source::turn;trial->rehearse(flat);
        CHECK(sight.crossLook()==2);
        flat.release();trial->rehearse(flat);
        CHECK(sight.crossLook()==1 && logged.size()==4);                      // the lock ends: given back at once
    }
    // ---- the FCS circle is held near the front, and all is given back when the headset is no longer fed
    {
        using ac6::lockhud::State; using ac6::lockhud::Part;
        namespace o=ac6::lockhud::off;
        markertest::Fake flat=game;
        flat.writable=true;
        (void)flat.hud();
        markertest::Sight sight(flat);
        sight.circle();
        flat.lockOn(enemy,{0,.2f,165});
        // 1: the white circle and the small sight both follow, 0: neither does
        const auto follows=[&]{ const int a=sight.get<uint8_t>(sight.view+o::View_Follows),b=sight.get<uint8_t>(sight.display+o::Circle_Follows);return a==b?a:-1; };
        auto source=std::make_unique<nm::Source>();
        logged.clear();wall=0;
        source->logTo(keepLine,wallClock);
        source->hideFlatSight(true);source->holdCircle(true);
        FakeDisplay display;
        XrTime t=1000;
        const auto turn=[&](float to){
            for(float x=960;x<to;x+=40,++t){
                wall+=16;
                sight.aim({x,549.f});
                source->rehearse(flat);
                source->capture(flat,t);
                CHECK(source->prepare(display,pairAt(t),device.Get(),queue.Get()));
            }
            return 0;
        };
        CHECK(turn(1600)==0);
        CHECK(source->circle()==State::hidden && follows()==0 && sight.aim({1700,549.f}).x<1070.f && source->flatSight(Part::ring)==State::hidden);
        wall+=400;source->rehearse(flat);
        CHECK(follows()==0 && sight.crossLook()==2);                          // a slow moment is not the end
        wall+=200;source->rehearse(flat);
        CHECK(follows()==1 && sight.crossLook()==1 && source->flatSight(Part::ring)==State::shown && source->circle()==State::shown);
        const unsigned settled=flat.writes;
        for(int i=0;i<5;++i){ wall+=300;source->rehearse(flat); }
        CHECK(flat.writes==settled);                                          // and then it is left alone
        wall+=nm::Source::busy;sight.aim({960,549.f});source->capture(flat,++t);
        CHECK(source->prepare(display,pairAt(t),device.Get(),queue.Get()));
        CHECK(!logged.empty() && logged.back().find(" flat=")!=std::string::npos && logged.back().find(" held=")!=std::string::npos);
        CHECK(turn(1600)==0 && follows()==0);
        source->holdCircle(false);source->capture(flat,++t);
        CHECK(follows()==1);
        CHECK(turn(1600)==0 && follows()==1);                                            // switched off
        // The rehearsal holds it too, without any capture, and says when.
        auto trial=std::make_unique<nm::Source>();
        logged.clear();
        trial->logTo(keepLine,wallClock);
        trial->holdCircle(true);trial->rehearsal(true);
        for(float x=960;x<1400;x+=40){ wall+=16;sight.aim({x,549.f});trial->rehearse(flat); }
        CHECK(follows()==0 && logged.size()==1 && logged[0].starts_with("markers: circle test held=1 front=(960,517) tick="));
        for(float x=1400;x>=960;x-=40){ wall+=16;sight.aim({x,549.f});trial->rehearse(flat); }
        CHECK(follows()==1 && logged.size()==2 && logged[1].starts_with("markers: circle test held=0 "));
        source->reset();
        CHECK(drain());
    }
    // ---- the made-up head of an unattended AC TEST (test_eyes.hpp)
    {
        namespace te=ac6::testeyes;
        CHECK(te::mode(L"1",1)==te::Mode::still && te::mode(L"3",1)==te::Mode::look && te::mode(L"0",1)==te::Mode::off &&
              te::mode(L"4",1)==te::Mode::arm && te::mode(L"5",1)==te::Mode::off && te::mode(L"",0)==te::Mode::off && te::mode(L"12",2)==te::Mode::off);
        const auto forward=[](const te::Head& h){ return ac6::rotate(h.rotation,{0,0,-1}); };
        CHECK(std::abs(forward(te::head(te::Mode::still,1234)).z+1)<1e-6f);
        CHECK(te::at(-5)==0 && te::at(1999)==0 && te::at(2000)==1 && te::at(2000*int64_t(te::looks.size()))==0);
        const auto left=forward(te::head(te::Mode::look,2500)),right=forward(te::head(te::Mode::look,4500)),
                   down=forward(te::head(te::Mode::look,6500)),up=forward(te::head(te::Mode::look,8500));
        CHECK(std::abs(left.x+std::sin(.698132f))<1e-4f && std::abs(right.x-std::sin(.698132f))<1e-4f && down.y<-.5f && up.y>.4f);
        const auto arm=forward(te::head(te::Mode::arm,0)),later=forward(te::head(te::Mode::arm,20000));
        CHECK(arm.x<-.7f && arm.y<-.1f && arm.x==later.x && arm.y==later.y);
        for(int64_t ms=0;ms<16000;ms+=37) for(auto m:{te::Mode::still,te::Mode::sweep,te::Mode::look,te::Mode::arm}){
            const auto h=te::head(m,ms);
            const auto e=te::eyes(h);
            const auto apart=ac6::minus(e[1].pose.position,e[0].pose.position);
            const auto side=ac6::rotate(h.rotation,{1,0,0});
            CHECK(ac6::valid(e[0]) && ac6::valid(e[1]) && std::abs(ac6::dot(apart,side)-.064f)<1e-5f);
        }
    }
    std::cout<<"marker_native ok\n";
    return 0;
}
