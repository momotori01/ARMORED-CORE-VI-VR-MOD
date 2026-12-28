// WARP only. verify_reticle_fixture.py checks the captured layer and final HUD.
// Signed integer offsets test exact texel coverage. This is no actor proof.
#include "lock_transfer.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>
#include <iomanip>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace fs=std::filesystem;
#define CHECK(test) do { if(!(test)){std::cerr<<"reticle test line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))
using Pixel=uint32_t;
constexpr UINT W=1920,H=1080,T=128,N=W*H,B=N*4;
#include "reticle_optics.hpp"
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
struct Entry {UINT index, rgba;};
static bool save(fs::path path,const Pixel* data){
    std::ofstream f(path,std::ios::binary);
    f<<"P6\n"<<W<<" "<<H<<"\n255\n";
    for(UINT i=0;i<N;++i)f.write(reinterpret_cast<const char*>(data+i),3);
    return bool(f);
}
int wmain(int argc,wchar_t** argv){
    const bool optics=argc>1 && std::wstring_view(argv[argc-1])==L"--optics";
    if(optics)--argc;
    const bool probe=argc>1 && std::wstring_view(argv[argc-1])==L"--distance-probe";
    if(probe)--argc;
    const bool replay=argc>=7 && std::wstring_view(argv[argc-2])==L"--seat";
    const wchar_t* seatFile=replay?argv[argc-1]:nullptr;
    if(replay)argc-=2;
    CHECK(argc>=3 && argc<=6);
    const bool srgb=argc==6;
    if(srgb) CHECK(std::wstring_view(argv[5])==L"--srgb");
    const auto eyeFormat=srgb?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:format;
    LockBlend blend{};
    unsigned first=560,secondCount=114,additive=304;
    const bool measured=argc>=5;
    if(measured){
        std::ifstream meta(argv[4]);
        CHECK(meta>>blend.frame>>blend.list>>blend.qpc>>first>>secondCount>>additive);
        for(auto& row:blend.draws){
            CHECK(meta>>row.ordinal>>row.pso>>row.indices>>row.mask>>row.enabled);
            for(int& x:row.rgb) CHECK(meta>>x);
            for(int& x:row.alpha) CHECK(meta>>x);
            CHECK(meta>>row.logic>>row.atoc);
        }
        CHECK((meta>>std::ws).eof() && blend.matches(blend.frame,blend.qpc));
        CHECK(!blend.matches(blend.frame+1,blend.qpc));
        CHECK(!blend.matches(blend.frame,blend.qpc-1));
        for(int i=0;i<3;++i){
            auto b=blend;b.draws[i].rgb[0]=-1; CHECK(!b.matches(b.frame,b.qpc));
            b=blend;b.draws[i].alpha[1]=-1; CHECK(!b.matches(b.frame,b.qpc));
            b=blend;b.draws[i].mask=1; CHECK(!b.matches(b.frame,b.qpc));
            b=blend;b.draws[i].logic=0; CHECK(!b.matches(b.frame,b.qpc));
            b=blend;b.draws[i].atoc=1; CHECK(!b.matches(b.frame,b.qpc));
        }
    }
    CHECK(first && secondCount && first<=16384 && secondCount<=16384 && first>additive);
    if(probe)CHECK(measured && replay && !srgb);
    const bool turning=blend.frame==10171 && blend.qpc==283439008370LL;
    if(optics){
        CHECK(!probe && measured && replay && !srgb);
        CHECK(turning || (blend.frame==10064 && blend.qpc==242964842303LL));
        CHECK(first==568 && secondCount==144 && additive==308);
        std::cout<<std::fixed<<std::setprecision(6);
    }
    unsigned entries=first+secondCount;
    Camera base{},reference[2]{};
    LONG pivotX=960,pivotY=540;
    if(replay){
        unsigned frame{},source{};
        int64_t qpc{},prior{};
        double cx{},cy{};
        std::ifstream seat(seatFile);
        CHECK(seat>>frame>>qpc>>source>>prior>>cx>>cy);
        CHECK(frame && frame==blend.frame && source==frame-1 && qpc==blend.qpc && prior>0 && prior<qpc);
        if(optics){
            CHECK(prior==(turning?283438720533LL:242964483938LL));
            CHECK(cx==(turning?960.5:959.5) && cy==548.5);
        }
        CHECK(cx>=64 && cy>=64 && cx<W-64 && cy<H-64);
        // Coordinates of the dot are inclusive pixel indices. Convert
        // texel centres into the nearest integer widget pivot for this
        // regression only. No in-game screen-space target inference.
        pivotX=LONG(std::floor(cx+1)); pivotY=LONG(std::floor(cy+1));
        for(auto c:{&base,&reference[0],&reference[1]}){
            for(auto v:{&c->position,&c->right,&c->up,&c->forward})CHECK(seat>>v->x>>v->y>>v->z);
            CHECK(c->usable());
        }
        CHECK((seat>>std::ws).eof());
        // The command's px differs from the measured F10171 readback by one ULP.
        // A stale command here can pass the looser subpixel geometry control.
        if(optics && turning)CHECK(base.position.x==-0.047196094f);
        std::cout<<"seat "<<source<<" -> "<<frame<<" pivot "<<pivotX<<","<<pivotY<<" raw "<<cx<<","<<cy<<"\n";
    }
    fs::path out=argv[2];
    fs::create_directories(out);
    std::ifstream input(argv[1],std::ios::binary);
    std::vector<Pixel> flat(N),tile(T*T),changed(N);
    std::vector<Entry> layer(entries);
    std::vector<bool> screen(T*T);
    CHECK(input.read(reinterpret_cast<char*>(flat.data()),B));
    CHECK(input.read(reinterpret_cast<char*>(layer.data()),entries*sizeof(Entry)));
    CHECK(input.peek()==EOF);
    std::vector<D3D12_RECT> rects;
    UINT prior=0,rawAlpha=0;
    for(auto [idx,rgba]:layer){
        CHECK(idx>prior && idx<N && flat[idx]==rgba && (rgba&255) && !(rgba&0xffff00));
        LONG x=idx%W,y=idx/W;
        LONG u=x-pivotX+64,v=y-pivotY+64;
        CHECK(u>=0&&u<LONG(T)&&v>=0&&v<LONG(T));
        // Without an independently matched PSO, keep the legacy emission.
        screen[v*T+u]=measured && (rgba>>24);
        tile[v*T+u]=rgba&0x00ffffffu;
        rawAlpha+=bool(rgba>>24);
        changed[idx]=1;
        if(!rects.empty() && rects.back().top==y && rects.back().right==x) ++rects.back().right;
        else rects.push_back({x,y,x+1,y+1});
        prior=idx;
    }
    CHECK(rawAlpha==entries-additive);
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> dev;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&dev)));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(dev->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    HR(dev->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));
    bool makeEye=false;
    auto create=[&](ID3D12Resource** out,D3D12_HEAP_TYPE heap,UINT w,UINT h,
                    D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
        bool tex=heap==D3D12_HEAP_TYPE_DEFAULT;
        D3D12_HEAP_PROPERTIES props{};
        props.Type=heap;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=tex?D3D12_RESOURCE_DIMENSION_TEXTURE2D:D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=w;d.Height=h;
        d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;
        d.Layout=tex?D3D12_TEXTURE_LAYOUT_UNKNOWN:D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Format=tex?(makeEye?eyeFormat:format):DXGI_FORMAT_UNKNOWN;
        d.Flags=flags;
        return dev->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(out));
    };
    std::vector<unsigned char> dual(2*B),second(entries);
    if(argc>=4){
        std::ifstream capture(argv[3],std::ios::binary);
        CHECK(capture.read(reinterpret_cast<char*>(dual.data()),2*B));
        CHECK(capture.read(reinterpret_cast<char*>(second.data()),entries));
        CHECK(capture.peek()==EOF && !memcmp(dual.data(),flat.data(),B));
    }
    // Test-only independent glyph command on a transparent strip of a
    // PRIVATE copy. Never acquire a glyph from the final HUD. Its actual
    // distance label and reticle, including zero-alpha RGB, stay protected.
    constexpr LONG dx=920,dy=638,dw=80,dh=24;
    const auto untouched=probe?flat:std::vector<Pixel>{};
    if(probe){
        std::fill(tile.begin(),tile.end(),0);
        std::fill(changed.begin(),changed.end(),0);
        rects.clear();
        entries=0;
        for(LONG y=0;y<dh;++y)for(LONG x=0;x<dw;++x){
            auto idx=(y+dy)*W+x+dx;
            CHECK(!untouched[idx]);
            // Irregular, asymmetric test strokes; gaps and single texels
            // exercise precise masks and catch mirroring of either eye.
            if(!((x<3 && y>=2) || (x>=60 && y==5) ||
                 (x==79 && y==23) || (x==0 && y==0) || (x==y+12) ||
                 (x>=33 && x<48 && y>=6 && y<=17 && (x+y)%3==0)))continue;
            Pixel c=x<32?0xffe3b14au:0xff67bac9u;
            tile[y*T+x]=flat[idx]=c;
            changed[idx]=1;
            ++entries;
            if(!rects.empty() && rects.back().top==y+dy && rects.back().right==x+dx) ++rects.back().right;
            else rects.push_back({x+dx,y+dy,x+dx+1,y+dy+1});
        }
        CHECK(entries && !rects.empty());
    }
    ComPtr<ID3D12Resource> hud,atlas,rt[3],up,read,whiteHud;
    HR(create(&whiteHud,D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(create(&hud,D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(create(&atlas,D3D12_HEAP_TYPE_DEFAULT,T,T,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(create(&up,D3D12_HEAP_TYPE_UPLOAD,2*B+4*T*T,1,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(create(&read,D3D12_HEAP_TYPE_READBACK,4*B,1,D3D12_RESOURCE_STATE_COPY_DEST));
    D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,3};
    ComPtr<ID3D12DescriptorHeap> heap;
    HR(dev->CreateDescriptorHeap(&desc,IID_PPV_ARGS(&heap)));
    D3D12_CPU_DESCRIPTOR_HANDLE handle[3]{};
    for(UINT i=0;i<3;++i){
        makeEye=i<2;
        HR(create(&rt[i],D3D12_HEAP_TYPE_DEFAULT,W,H,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
        handle[i]=heap->GetCPUDescriptorHandleForHeapStart();
        handle[i].ptr+=i*dev->GetDescriptorHandleIncrementSize(desc.Type);
        dev->CreateRenderTargetView(rt[i].Get(),nullptr,handle[i]);
    }
    void* mem=nullptr;
    HR(up->Map(0,nullptr,&mem));
    memcpy(mem,flat.data(),B);memcpy(static_cast<Pixel*>(mem)+N,tile.data(),T*T*4);
    memcpy(static_cast<Pixel*>(mem)+N+T*T,dual.data()+B,B);
    up->Unmap(0,nullptr);
    auto transition=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};b.Transition={tex,0,before,after};
        cmd->ResourceBarrier(1,&b);
    };
    auto copy=[&](ID3D12Resource* tex,UINT offset,UINT w,UINT h,bool upload){
        D3D12_TEXTURE_COPY_LOCATION texture{},buffer{};
        texture.pResource=tex;buffer.pResource=upload?up.Get():read.Get();
        buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        buffer.PlacedFootprint={offset,{tex->GetDesc().Format,w,h,1,w*4}};
        if(upload)cmd->CopyTextureRegion(&texture,0,0,0,&buffer,nullptr);
        else cmd->CopyTextureRegion(&buffer,0,0,0,&texture,nullptr);
    };
    copy(hud.Get(),0,W,H,true);
    copy(whiteHud.Get(),B+4*T*T,W,H,true);
    transition(whiteHud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    copy(atlas.Get(),B,T,T,true);
    transition(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(atlas.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ComPtr<ID3D12Fence> fence;
    HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    MarkerPass pass;
    enum Scenario { black,mid,white,red,green,blue,grey,oneEye,stale,unknown,interrupted,invalidBlend,legacy,count };
    enum Probe { normal,nearView,farView,hidden,oldDepth,unproven,partial,noDepth,conflict,
                 clipped,wrongId,wrongTile,menu,unsupportedBlend,probeCount };
    const std::span<const optics_test::Trial> controls=turning?
        std::span<const optics_test::Trial>(optics_test::turnTrials):
        std::span<const optics_test::Trial>(optics_test::trials);
    for(UINT step=0;step<(optics?controls.size():probe?unsigned(probeCount):unsigned(count));++step){
        if(step){HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));}
        Pair p{};p.time=100+step;
        const auto& trial=controls[optics?step:0];
        constexpr Scenario control[]={mid,oneEye,stale,unknown,interrupted,invalidBlend,mid};
        const UINT n=optics?UINT(control[trial.gate]):step;
        optics_test::Reference oracle;
        const float depth=probe?(n==nearView?2.f:n==farView?8.f:4.f):.032f*128.f/(8*.060f);
        if(replay){
            Seat seat;
            XrView views[2]{};
            for(int i=0;i<2;++i){
                views[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
                views[i].fov={-.7f,.7f,.7f,-.7f};
            }
            auto located=seat.locate(p.time,base,views,1);
            CHECK(located);
            p=*located;
        }
        for(int e=0;e<2;++e){
            auto& v=p.eye[e];
            if(replay){
                auto& a=v.optical;auto& b=reference[e];
                auto close=[](Vec m,Vec n){auto d=minus(m,n);return finite(d) && dot(d,d)<=1.e-12f;};
                CHECK(close(a.position,b.position) && close(a.forward,b.forward) &&
                      close(a.up,b.up) && close(a.right,b.right));
            }else v.optical.position={e?.032f:-.032f,0,0};
            v.r=v.u=.54f;v.l=v.d=-.54f;
        }
        D3D12_VIEWPORT viewport{-192,-612,2304,2304,0,1};
        if(optics){
            viewport={0,0,float(W),float(H),0,1};
            CHECK(oracle.setup(p,base,trial,turning));
            std::cout<<"optics "<<trial.name;
            CHECK(oracle.geometry(p,trial));
        }
        if(probe)viewport={420,0,1080,1080,0,1}; // 1000 px per tangent
        D3D12_RECT sc{0,0,W,H};
        cmd->RSSetViewports(1,&viewport);cmd->RSSetScissorRects(1,&sc);
        Rect uv{0,0,1,1};
        // The target is an explicit synthetic point on the measured seat
        // axis, not an inferred enemy. Choose exactly 8 pixels per eye.
        Vec aim=plus(base.position,scale(base.forward,depth));
        if(optics)aim=optics_test::target;
        WorldMarker mark{MarkerKind::enemyLock,1,aim,{p.time,uv,{true,n!=oneEye}}};
        if(probe){
            uv={0,0,float(dw)/T,float(dh)/T};
            // Synthetic target and angular offset. No in-game range or
            // visibility is inferred from screen-space glyph positions.
            Vec label=minus(aim,scale(base.up,.082f*depth));
            if(n==clipped)label=plus(label,scale(base.right,.5f*depth));
            mark={MarkerKind::distance,1,label,{p.time,uv,{true,n!=hidden}}};
        }
        MarkerFrame frame;
        frame.build(p,std::array{mark});
        if(!optics&&!probe&&replay&&n==mid)for(int i=0;i<2;++i){
            auto d=frame.draws(p.time,i);
            CHECK(d.size()==1);
            auto a=d.front().quad.anchor;
            CHECK(std::abs(2304*a.x-192-(i?952:968))<.002f && std::abs(2304*a.y-612-540)<.002f);
        }
        MarkerHud src{p.time,hud.Get(),W,H,true};
        MarkerInk ink{mark.kind,mark.id,uv,p.time-(n==stale),depth,n!=unknown,rects};
        if(!measured && (n==invalidBlend || n==legacy)) break;
        bool accepted=n<=grey || n==interrupted || n==legacy;
        bool moved=n<=grey || n==legacy;
        if(optics && trial.gate==optics_test::shared)accepted=moved=false;
        const bool observed=accepted;
        if(optics && trial.full!=3)accepted=moved=false;
        pass.begin(p.time);
        const int shift=n==nearView?16:n==farView?4:8;
        if(probe){
            accepted=n<=farView || n==partial;
            moved=n<=farView;
            if(accepted)for(int e=0;e<2;++e){
                auto draws=frame.draws(p.time,e);
                CHECK(draws.size()==1 && draws.front().kind==MarkerKind::distance);
                auto a=draws.front().quad.anchor;
                CHECK(std::abs(1080*a.x+420-(960+(e?-shift:shift)))<.002f &&
                      std::abs(1080*a.y-622)<.002f);
            }
            src.battle=n!=menu;
            ink={mark.kind,n==wrongId?2u:1u,uv,p.time-(n==oldDepth),n==noDepth?0.f:depth,
                 n!=unproven,rects,n==unsupportedBlend};
            if(n==wrongTile)ink.tile.right-=1.f/T;
            MarkerInk proofs[]{ink,{MarkerKind::enemyLock,1,uv,p.time,depth,true,rects}};
            CHECK(pass.setFromHud(dev.Get(),eyeFormat,frame,atlas.Get(),src,
                                  std::span(proofs,n==conflict?2:1))==accepted);
        }else if(argc==3){
            CHECK(pass.setFromHud(dev.Get(),eyeFormat,frame,atlas.Get(),src,std::span(&ink,1))==accepted);
        }else{
            // Recreate a fresh draft from the measured sparse payload for this test.
            // Revision, target, HUD pivot and depth are synthetic controls.
            using namespace actor_identity;
            liveLock.open(p.time);
            Revision stamp{3,1+step,p.time};
            Actor rows[2]{{stamp,2,4,8070,2,Relation::friendly},
                          {stamp,1,0,1010,2,Relation::hostile}};
            Snapshot snapshot{{stamp,4,2},rows,{stamp,2,1,n==unknown?State::unknown:State::locked}};
            MarkerKey key{{p.time,3,1+step},23,1,MarkerKind::enemyLock};
            MarkerAnchor anchor{key,mark.point,n==oneEye?1u:3u};
            const unsigned core=measured?blend.frame:10022u;
            const auto qpc=measured?blend.qpc:168828524199LL;
            LiveLock::Widget widget{key,core,qpc,pivotX,pivotY,true};
            if(optics && trial.gate==optics_test::shared)widget.exclusive=false;
            if(measured && n!=legacy)widget.blend=blend;
            if(n==invalidBlend)widget.blend->draws[1].rgb[0]=6;
            if(n==stale)--widget.key.stamp.time;
            ervr::HudFrame hf{true,hud.Get(),whiteHud.Get(),format,W,H};
            ervr::Dx12Frame dx{dev.Get(),queue.Get(),rt[0].Get(),W,H,format};
            huddelta::reticle::Draft draft;
            CHECK(draft.begin(core,qpc,W,H));
            draft.lines(core,W,H,0,H);
            for(UINT j=0;j<entries;++j){
                auto [i,px]=layer[j];
                draft.note(i%W,i/W,0,second[j]?0:px,px);
            }
            huddelta::reticle::Final end{core,W,H,4*W,qpc,B,dual};
            CHECK(liveLock.observe(stamp,snapshot,anchor,widget,queue.Get(),hf,draft,end,first,secondCount)==observed);
            auto lease=liveLock.take(p,dx,hf,false);
            CHECK(bool(lease)==accepted);
            if(optics)CHECK(!liveLock.take(p,dx,hf,false));
            if(lease){
                const auto& m=lease->packet;
                frame.build(p,m.targets);
                CHECK(pass.setFromHud(dev.Get(),eyeFormat,frame,m.atlas,m.source,m.ink,m.upload));
            }
        }
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(rt[2].Get(),hud.Get());
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        UINT bg=n==white?0xffffffffu:n==black?0xff000000u:n==red?0x7f0000ffu:
                n==green?0x7f00ff00u:n==blue?0x7fff0000u:n==grey?0x7f808080u:0x7f684830u;
        if(probe)bg=0xff221a15u;
        float clear[4]{};
        for(UINT i=0;i<4;++i)clear[i]=float((bg>>(8*i))&255)/255;
        for(UINT e=0;e<2;++e){
            cmd->ClearRenderTargetView(handle[e],clear,0,nullptr);
            if(!e||n!=(probe?unsigned(partial):unsigned(interrupted)))
                CHECK(pass.draw(dev.Get(),cmd.Get(),handle[e],int(e),e,nullptr)==accepted);
            if(!e) CHECK(!pass.suppressFlat(cmd.Get(),rt[2].Get(),handle[2],src));
        }
        CHECK(pass.suppressFlat(cmd.Get(),rt[2].Get(),handle[2],src)==moved);
        CHECK(!pass.suppressFlat(cmd.Get(),rt[2].Get(),handle[2],src));
        for(UINT i=0;i<3;++i){
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(rt[i].Get(),B*i,W,H,false);
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        copy(hud.Get(),B*3,W,H,false);
        HR(cmd->Close());
        ID3D12CommandList* lists[]={cmd.Get()};
        queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),step+1));
        HR(fence->SetEventOnCompletion(step+1,nullptr));
        HR(dev->GetDeviceRemovedReason());
        HR(read->Map(0,nullptr,&mem));
        auto pixels=static_cast<Pixel*>(mem);
        const UINT actualBg=pixels[0];
        CHECK((srgb || actualBg==bg) && actualBg==pixels[N] && (actualBg>>24)==(bg>>24));
        const double r0=(actualBg&255u)/255.;
        const double linear=!srgb?r0:r0<=.04045?r0/12.92:std::pow((r0+.055)/1.055,2.4);
        auto encode=[&](double v){return unsigned(std::lround(255*std::clamp(
            !srgb?v:v<=.0031308?12.92*v:1.055*std::pow(v,1/2.4)-.055,0.,1.)));};
        int maxError=0;
        double sum[2]{},wx[2]{},wy[2]{};
        UINT erased=0,retained=0,shifted[2]{},distinct=0,worst=0;
        for(UINT idx=0;idx<N;++idx){
            CHECK(pixels[idx+3*N]==flat[idx]);
            auto quad=pixels[idx+2*N];
            CHECK(quad==(changed[idx]&&moved?0:flat[idx]));
            erased+=quad!=flat[idx];retained+=quad!=0;
            for(int e=0;e<2;++e){
                if(optics){
                    const bool paint=accepted && (!e||n!=interrupted);
                    const Pixel actual=pixels[idx+e*N];
                    const int baseRed=int(actualBg&255);
                    const int expected=paint?oracle.red(e,idx,tile,screen,baseRed):baseRed;
                    const int error=std::abs(expected-int(actual&255));
                    maxError=std::max(maxError,error);
                    CHECK(!((actual^actualBg)&0xffffff00u));
                    CHECK(paint || actual==actualBg);
                    double weight=int(actual&255)-baseRed;
                    CHECK(weight>=0);
                    sum[e]+=weight;
                    wx[e]+=weight*(idx%W+.5);
                    wy[e]+=weight*(idx/W+.5);
                    if(error>3){
                        std::cerr<<trial.name<<" eye "<<e<<" index "<<idx<<" expected red "<<expected<<" got "<<(actual&255)<<"\n";
                        return 1;
                    }
                    shifted[e]+=actual!=actualBg;
                    continue;
                }
                if(probe){
                    int x=int(idx%W)-920+(e?shift:-shift),y=int(idx/W)-610;
                    Pixel c=accepted && (!e||n!=partial) && x>=0 && x<dw && y>=0 && y<dh ? tile[y*T+x]:0;
                    auto actual=pixels[idx+e*N];
                    CHECK(actual==(c?c:actualBg));
                    shifted[e]+=actual!=actualBg;
                    continue;
                }
                int u=int(idx%W)-896+(e?8:-8),v=int(idx/W)-476;
                bool paint=accepted && (!e||n!=interrupted);
                UINT add=paint && u>=0 && u<int(T) && v>=0 && v<int(T)?tile[v*T+u]:0;
                // Compare INV_DEST_COLOR,ONE in the render target linear space.
                const unsigned naive=encode(linear+add/255.);
                const unsigned result=add && screen[v*T+u] && n!=legacy?
                    encode(linear+(1-linear)*add/255.):naive;
                if(!e){distinct+=naive!=result;worst=std::max(worst,naive-result);}
                UINT expected=(actualBg&0xffffff00u)|result;
                Pixel actual=pixels[idx+e*N];
                int error=std::abs(int(result)-int(actual&255u));
                maxError=std::max(maxError,error);
                if(((expected^actual)&0xffffff00u) || error>(srgb?1:0) || (!add && actual!=actualBg)){
                    std::cerr<<"case "<<n<<" eye "<<e<<" pixel "<<idx<<" expected "<<expected<<" got "<<actual<<"\n";
                    return 1;
                }
                shifted[e]+=actual!=actualBg;
            }
        }
        CHECK(erased==(moved?entries:0));
        if(optics){
            CHECK((shifted[0]>0)==accepted && (shifted[1]>0)==moved && retained>0);
            if(moved){
                CHECK(sum[0]>0 && sum[1]>0);
                double spanX=wx[0]/sum[0]-wx[1]/sum[1],spanY=wy[0]/sum[0]-wy[1]/sum[1];
                double ex=spanX-(oracle.pos[0].x-oracle.pos[1].x);
                double ey=spanY-(oracle.pos[0].y-oracle.pos[1].y);
                std::cout<<"reticle disparity "<<spanX<<","<<spanY<<" residual "<<ex<<","<<ey<<"\n";
                if(optics_test::filtered)CHECK(std::abs(ex)<.08 && std::abs(ey)<.08);
            }
            for(int e=0;e<2;++e)if(shifted[e])
                CHECK(save(out/(std::string(trial.name)+(e?"-R.ppm":"-L.ppm")),pixels+e*N));
        }
        std::cout<<(srgb?"sRGB":"UNORM")<<" max error "<<maxError<<" case "<<n<<" eye RGB changes "<<shifted[0]<<'/'<<shifted[1]
                 <<" flat erased "<<erased<<" other nonzero "<<retained<<" original unchanged\n";
        if(probe){
            CHECK(shifted[0]==(accepted?entries:0) && shifted[1]==(moved?entries:0));
            if(moved)CHECK(!memcmp(pixels+2*N,untouched.data(),B));
            read->Unmap(0,nullptr);
            continue;
        }
        if(optics){read->Unmap(0,nullptr);continue;}
        if(measured && (n==mid || n==grey)) CHECK(distinct>0 && worst>0);
        std::cout<<"vs additive changed "<<distinct<<" max channel delta "<<worst<<"\n";
        if(n==mid){
            const char* names[]={"left.ppm","right.ppm","quad.ppm","hud.ppm"};
            for(int i=0;i<4;++i) CHECK(save(out/names[i],pixels+i*N));
        }
        read->Unmap(0,nullptr);
    }
    return 0;
}
