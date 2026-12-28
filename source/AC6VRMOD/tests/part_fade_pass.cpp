// The band over a part that leaves or comes back (part_fade_pass.hpp), drawn without a window by the software adapter. The scene is made up: two arms, a
// weapon and legs that stand still against the seat, over a ground with pillars that the AC flies through, seen by a turning
// head. Each picture is compared with the true one with the part and the true one without it.
//   part_fade_pass_test [folder]   writes the pictures of both eyes there as well
#include "part_fade_pass.hpp"
#include <dxgi1_6.h>
#include <cstdarg>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>
namespace ervr { void Log(LogLevel,const char* f,...){va_list a;va_start(a,f);std::vprintf(f,a);std::puts("");va_end(a);} }
using namespace ac6;
static int failures;   // all of them are told
#define CHECK(c) do{if(!(c)){std::printf("line %d: %s\n",__LINE__,#c);if(++failures>400) return 1;}}while(0)
namespace {
using Microsoft::WRL::ComPtr;
constexpr UINT kSide=400,kWide=640,kHigh=480;
constexpr float kNear=.2f;
struct Box { Vec low,high; unsigned part; Vec ink; };
// Against the seat.
const Box own[]={
    {{-2.0f,.3f,-.6f},{-1.3f,1.0f,.2f},partfade::Arms,{.42f,.44f,.47f}},{{-1.9f,-.1f,.0f},{-1.4f,.4f,3.2f},partfade::Arms,{.50f,.50f,.46f}},
    {{1.3f,.3f,-.6f},{2.0f,1.0f,.2f},partfade::Arms,{.42f,.44f,.47f}},{{1.4f,-.1f,.0f},{1.9f,.4f,3.2f},partfade::Arms,{.50f,.50f,.46f}},
    {{1.45f,.4f,2.2f},{1.75f,.75f,5.6f},partfade::Weapons,{.20f,.21f,.24f}},
    {{-1.1f,-3.4f,.6f},{-.4f,-1.4f,2.2f},partfade::Legs,{.36f,.39f,.36f}},{{.4f,-3.4f,.6f},{1.1f,-1.4f,2.2f},partfade::Legs,{.36f,.39f,.36f}}};
bool beside;   // a wall that comes into the picture from the right while the AC turns, nearer than a long weapon reaches
bool hit(const Box& b,Vec from,Vec d,float& t,Vec& normal){
    float a=0,z=1e9f;
    int axis=0;
    const float o[]{from.x,from.y,from.z},r[]{d.x,d.y,d.z},l[]{b.low.x,b.low.y,b.low.z},h[]{b.high.x,b.high.y,b.high.z};
    for(int i=0;i<3;++i){
        const float inv=1/(std::abs(r[i])>1e-9f?r[i]:1e-9f);
        float p=(l[i]-o[i])*inv,q=(h[i]-o[i])*inv;
        if(p>q) std::swap(p,q);
        if(p>a){a=p;axis=i;}
        z=std::min(z,q);
    }
    if(a>=z || a<=.01f || a>=t) return false;
    t=a;
    normal={axis==0?1.f:0.f,axis==1?1.f:0.f,axis==2?1.f:0.f};
    return true;
}
// Along the ray, in its own lengths; colour in `ink`, the part that was hit in `part`.
float trace(Vec seatFrom,Vec seatRay,Vec worldFrom,Vec worldRay,unsigned without,Vec& ink,unsigned& part){
    float t=5000;
    Vec n{0,1,0};
    ink={.52f,.60f,.70f};part=0;
    for(const auto& b:own) if(!(b.part&without) && hit(b,seatFrom,seatRay,t,n)){
        const Vec p=plus(seatFrom,scale(seatRay,t));
        const float line=std::abs(std::sin(p.z*6))>.12f?1.f:.55f;
        ink=scale(b.ink,(.55f+.45f*n.y+.2f*n.x)*line);part=b.part;
    }
    if(worldRay.y<-1e-4f){
        const float g=-worldFrom.y/worldRay.y;
        if(g>0 && g<t){
            t=g;part=0;
            const Vec p=plus(worldFrom,scale(worldRay,t));
            const bool dark=(int(std::floor(p.x*.25f))+int(std::floor(p.z*.25f)))&1;
            ink=scale(dark?Vec{.30f,.26f,.20f}:Vec{.42f,.37f,.29f},1.f);
        }
    }
    for(int k=-1;k<=1;++k) for(int j=k?0:2;j<4;++j){
        const Box pillar{{k*19.f-1.5f,0,j*21.f-1.5f},{k*19.f+1.5f,14.f+float((k+j)&3)*5,j*21.f+1.5f},0,{.45f,.33f,.24f}};
        if(hit(pillar,worldFrom,worldRay,t,n)){ink=scale(pillar.ink,.6f+.5f*n.x+.2f*n.y);part=0;}
    }
    const Box wall{{10,0,-6},{12,25,1},0,{.50f,.49f,.47f}};
    if(beside && hit(wall,worldFrom,worldRay,t,n)){ink=scale(wall.ink,.6f+.5f*n.x+.2f*n.y);part=0;}
    return t;
}
struct Shown { std::vector<uint32_t> colour; std::vector<float> depth; std::vector<uint8_t> part; };
uint32_t pack(Vec c){
    const auto b=[](float v){return uint32_t(std::clamp(v,0.f,1.f)*255+.5f);};
    return b(c.x)|b(c.y)<<8|b(c.z)<<16|255u<<24;
}
// What the game draws for this eye: the picture after the warp, and the depth in the game's own picture.
Shown render(const Pair& pair,int i,unsigned without,bool deep){
    Shown s;
    const Eye& e=pair.eye[i];
    const Vec seat=plus(scale(e.cabin.position,e.units),{0,1.05f,-.28f});   // in the metres of the AC
    s.colour.resize(kSide*kSide);s.part.resize(kSide*kSide);s.depth.resize(kWide*kHigh);
    for(UINT y=0;y<kSide;++y) for(UINT x=0;x<kSide;++x){
        const float a=e.l+(e.r-e.l)*(x+.5f)/kSide,b=e.u+(e.d-e.u)*(y+.5f)/kSide;
        const auto along=[&](const Camera& c){return plus(c.forward,plus(scale(c.right,a),scale(c.up,b)));};
        Vec ink;unsigned part;
        trace(seat,along(e.cabin),e.optical.position,along(e.optical),without,ink,part);
        s.colour[y*kSide+x]=pack(ink);s.part[y*kSide+x]=uint8_t(part);
    }
    if(!deep) return s;
    // The game's camera against the seat: as its axes lie in those of the eye.
    const auto turned=[&](Vec v){return plus(plus(scale(e.cabin.right,dot(v,e.optical.right)),scale(e.cabin.up,dot(v,e.optical.up))),scale(e.cabin.forward,dot(v,e.optical.forward)));};
    for(UINT y=0;y<kHigh;++y) for(UINT x=0;x<kWide;++x){
        const float a=(2*(x+.5f)/kWide-1)*pair.tanX,b=(1-2*(y+.5f)/kHigh)*pair.tanY;
        const Vec r=plus(e.camera.forward,plus(scale(e.camera.right,a),scale(e.camera.up,b)));
        Vec ink;unsigned part;
        s.depth[y*kWide+x]=kNear/trace(seat,turned(r),e.camera.position,r,without,ink,part);
    }
    return s;
}
struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12DescriptorHeap> rtv;
    ComPtr<ID3D12Resource> eye,depth,copy,colourUp,depthUp,back;
    UINT64 value{};
    static D3D12_RESOURCE_DESC flat(UINT w,UINT h,DXGI_FORMAT f,D3D12_RESOURCE_FLAGS flags){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;
        d.Format=f;d.SampleDesc.Count=1;d.Flags=flags;
        return d;
    }
    bool make(const D3D12_RESOURCE_DESC& d,D3D12_HEAP_TYPE type,D3D12_RESOURCE_STATES state,ComPtr<ID3D12Resource>& out){
        D3D12_HEAP_PROPERTIES p{type};
        return SUCCEEDED(device->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&out)));
    }
    bool buffer(UINT64 bytes,D3D12_HEAP_TYPE type,ComPtr<ID3D12Resource>& out){
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=bytes;d.Height=1;d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return make(d,type,type==D3D12_HEAP_TYPE_UPLOAD?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,out);
    }
    static constexpr UINT pitch(UINT w){return (w*4+255)&~255u;}
    bool open(){
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
#ifdef _DEBUG
        ComPtr<ID3D12Debug> debug;
        if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
#endif
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) ||
           FAILED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)))) return false;
        D3D12_COMMAND_QUEUE_DESC q{};
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
        if(FAILED(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue))) ||
           FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator))) ||
           FAILED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list))) ||
           FAILED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))) || FAILED(device->CreateDescriptorHeap(&h,IID_PPV_ARGS(&rtv)))) return false;
        if(!make(flat(kSide,kSide,DXGI_FORMAT_R8G8B8A8_UNORM,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,eye) ||
           !make(flat(kSide,kSide,DXGI_FORMAT_R8G8B8A8_UNORM,D3D12_RESOURCE_FLAG_NONE),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,copy) ||
           !make(flat(kWide,kHigh,DXGI_FORMAT_R32_TYPELESS,D3D12_RESOURCE_FLAG_NONE),D3D12_HEAP_TYPE_DEFAULT,D3D12_RESOURCE_STATE_COPY_DEST,depth) ||
           !buffer(UINT64(pitch(kSide))*kSide,D3D12_HEAP_TYPE_UPLOAD,colourUp) || !buffer(UINT64(pitch(kWide))*kHigh,D3D12_HEAP_TYPE_UPLOAD,depthUp) ||
           !buffer(UINT64(pitch(kSide))*kSide,D3D12_HEAP_TYPE_READBACK,back)) return false;
        device->CreateRenderTargetView(eye.Get(),nullptr,rtv->GetCPUDescriptorHandleForHeapStart());
        return true;
    }
    static void fill(ID3D12Resource* to,const void* from,UINT w,UINT h){
        char* p{};
        D3D12_RANGE none{};
        if(FAILED(to->Map(0,&none,reinterpret_cast<void**>(&p)))) return;
        for(UINT y=0;y<h;++y) std::memcpy(p+size_t(y)*pitch(w),static_cast<const char*>(from)+size_t(y)*w*4,size_t(w)*4);
        to->Unmap(0,nullptr);
    }
    void move(ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
        D3D12_RESOURCE_BARRIER x{};
        x.Transition={r,0,a,b};
        list->ResourceBarrier(1,&x);
    }
    void put(ID3D12Resource* to,ID3D12Resource* from,UINT w,UINT h,DXGI_FORMAT f){
        D3D12_TEXTURE_COPY_LOCATION a{to,D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX},b{from,D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
        b.PlacedFootprint={0,{f,w,h,1,pitch(w)}};
        list->CopyTextureRegion(&a,0,0,0,&b,nullptr);
    }
    // The game's picture in place, `work` on it, and what it is then.
    std::vector<uint32_t> run(const Shown& s,const std::function<void(ID3D12Resource*)>& work){
        fill(colourUp.Get(),s.colour.data(),kSide,kSide);fill(depthUp.Get(),s.depth.data(),kWide,kHigh);
        put(eye.Get(),colourUp.Get(),kSide,kSide,DXGI_FORMAT_R8G8B8A8_UNORM);
        put(copy.Get(),colourUp.Get(),kSide,kSide,DXGI_FORMAT_R8G8B8A8_UNORM);
        put(depth.Get(),depthUp.Get(),kWide,kHigh,DXGI_FORMAT_R32_TYPELESS);
        move(eye.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        move(copy.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        const D3D12_VIEWPORT v{0,0,float(kSide),float(kSide),0,1};
        const D3D12_RECT r{0,0,LONG(kSide),LONG(kSide)};
        list->RSSetViewports(1,&v);list->RSSetScissorRects(1,&r);
        work(copy.Get());
        move(eye.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        D3D12_TEXTURE_COPY_LOCATION a{back.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT},b{eye.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
        a.PlacedFootprint={0,{DXGI_FORMAT_R8G8B8A8_UNORM,kSide,kSide,1,pitch(kSide)}};
        list->CopyTextureRegion(&a,0,0,0,&b,nullptr);
        move(eye.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        move(copy.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        list->Close();
        ID3D12CommandList* lists[]={list.Get()};
        queue->ExecuteCommandLists(1,lists);
        queue->Signal(fence.Get(),++value);
        while(fence->GetCompletedValue()<value) Sleep(0);
        std::vector<uint32_t> out(kSide*kSide);
        char* p{};
        if(SUCCEEDED(back->Map(0,nullptr,reinterpret_cast<void**>(&p)))){
            for(UINT y=0;y<kSide;++y) std::memcpy(&out[size_t(y)*kSide],p+size_t(y)*pitch(kSide),kSide*4);
            back->Unmap(0,nullptr);
        }
        allocator->Reset();list->Reset(allocator.Get(),nullptr);
        return out;
    }
};
int apart(uint32_t a,uint32_t b){
    int m=0;
    for(int s:{0,8,16}) m=std::max(m,std::abs(int(a>>s&255)-int(b>>s&255)));
    return m;
}
float light(uint32_t c){return .21f*float(c&255)+.72f*float(c>>8&255)+.07f*float(c>>16&255);}
void write(const std::string& folder,const char* name,int k,const std::vector<uint32_t> (&eyes)[2]){
    char file[64];
    std::snprintf(file,sizeof(file),"/%s-%02d.ppm",name,k);
    std::FILE* f{};
    if(fopen_s(&f,(folder+file).c_str(),"wb") || !f) return;
    std::fprintf(f,"P6 %u %u 255\n",kSide*2,kSide);
    for(UINT y=0;y<kSide;++y) for(const auto& e:eyes) for(UINT x=0;x<kSide;++x) std::fwrite(&e[size_t(y)*kSide+x],1,3,f);
    std::fclose(f);
}
float larger=1,aside=0; // the world is shown so many times as large (world_scale.hpp), and the pilot leans far aside
// The AC flies ahead, climbs and turns while the head looks about.
std::optional<Pair> at(Seat& seat,XrTime time,float s,float speed){
    const float yaw=(beside?2.5f:.9f*speed/60)*s,head=.10f*std::sin(s*4),pitch=-.42f+.2f*s;
    Camera base;
    base.right={std::cos(yaw),0,-std::sin(yaw)};base.forward={std::sin(yaw),0,std::cos(yaw)};
    base.position={2+speed*s*std::sin(yaw),7.5f+speed*.25f*s,-6+speed*s};
    XrView v[2]{};
    for(int i=0;i<2;++i){
        const Rot y{0,std::sin(-head*.5f),0,std::cos(-head*.5f)},p{std::sin(pitch*.5f),0,0,std::cos(pitch*.5f)};
        v[i].type=XR_TYPE_VIEW;
        v[i].pose.orientation={y.w*p.x,y.y*p.w,-y.y*p.x,y.w*p.w};
        const auto o=rotate(v[i].pose.orientation,{i?.032f:-.032f,0,0});
        v[i].pose.position={o.x+aside+.03f*s,o.y,o.z-.05f*s};
        v[i].fov=i?XrFovf{-.80f,.90f,.85f,-.90f}:XrFovf{-.90f,.80f,.85f,-.90f};
    }
    Limits limits;
    limits.world=larger;
    return seat.locate(time,base,v,float(kWide)/kHigh,limits);
}
}
int main(int argc,char** argv){
    const std::string folder=argc>1?argv[1]:"";
    Gpu gpu;
    CHECK(gpu.open());
    PartFadePass pass;
    CHECK(pass.open(gpu.device.Get(),DXGI_FORMAT_R8G8B8A8_UNORM));
    const auto rtv=gpu.rtv->GetCPUDescriptorHandleForHeapStart();
    const auto picture=[&](const Pair& p,int i){return PartFadePass::Picture{gpu.eye.Get(),gpu.depth.Get(),kNear,1,1,&p.eye[i]};};
    struct Case { const char* name; unsigned parts; float speed; } cases[]={
        {"arms",partfade::Arms,60},{"arms-weapons",partfade::Arms|partfade::Weapons,60},{"weapons",partfade::Weapons,60},{"legs",partfade::Legs,90},{"arms-still",partfade::Arms,0},{"arms-larger",partfade::Arms|partfade::Weapons,60},{"by-a-wall",partfade::Arms|partfade::Weapons,5},{"all",partfade::Arms|partfade::Legs|partfade::Weapons,140}};
    for(const auto& c:cases) for(bool leaving:{true,false}){
        beside=c.name==std::string("by-a-wall");
        larger=c.name==std::string("arms-larger")?1.15f:1.f;
        aside=0;
        Seat seat;
        CHECK(at(seat,1,0,c.speed));                                   // upright: the middle of the seat
        if(larger>1) aside=-.15f;
        const auto begin=at(seat,1,0,c.speed);
        CHECK(begin);
        for(int i=0;i<2;++i){
            bool kept=false;
            const auto s=render(*begin,i,leaving?0:c.parts,true);
            const auto same=gpu.run(s,[&](ID3D12Resource*){kept=pass.keep(gpu.device.Get(),gpu.list.Get(),unsigned(i),picture(*begin,i),1);});
            CHECK(kept && same==s.colour);                              // keeping changes nothing
        }
        constexpr int n=16;
        float shownBefore=2;
        double worst=0;
        for(int k=0;k<=n;++k){
            const float progress=k?float(k-1)/(n-1)*.98f:0;             // 0 twice: the change is not in the first picture yet
            if(larger>1) aside=-.15f+.02f*k;                            // and he goes on to the other side meanwhile
            const auto pair=at(seat,2+k,.011f*(k+1)*2,c.speed);
            CHECK(pair);
            std::vector<uint32_t> eyes[2];
            size_t of=0,showing=0;
            for(int i=0;i<2;++i){
                const bool there=(k==0)==leaving;
                const auto with=render(*pair,i,0,there),without=render(*pair,i,c.parts,!there);
                const auto& game=there?with:without;
                bool drawn=false;
                partfade::Fade::Step step;
                step.draw=true;step.leaving=leaving;step.parts=c.parts;step.progress=progress;
                eyes[i]=gpu.run(game,[&](ID3D12Resource* copy){
                    drawn=pass.draw(gpu.device.Get(),gpu.list.Get(),rtv,k%3,unsigned(i),step,picture(*pair,i),leaving?nullptr:copy,false,2+uint64_t(k));});
                CHECK(drawn);
                size_t part=0,shown=0,open=0,spoilt=0,torn=0;
                double sum=0,sumWith=0,sumWithout=0;
                for(UINT y=2;y+2<kSide;++y) for(UINT x=2;x+2<kSide;++x){
                    const size_t q=size_t(y)*kSide+x;
                    bool edge=false;
                    for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx) edge=edge || (with.part[q+ptrdiff_t(dy)*kSide+dx]&c.parts)!=(with.part[q]&c.parts);
                    if(edge) continue;
                    if(!(with.part[q]&c.parts)){++open;spoilt+=apart(eyes[i][q],game.colour[q])>2;continue;}
                    if(x<kSide/6 || x>kSide*5/6 || y>kSide*5/6) continue;       // the head turns: the kept picture ends somewhere
                    ++part;
                    const int a=apart(eyes[i][q],with.colour[q]),b=apart(eyes[i][q],without.colour[q]);
                    shown+=a<b;torn+=std::min(a,b)>40;
                    sum+=light(eyes[i][q]);sumWith+=light(with.colour[q]);sumWithout+=light(without.colour[q]);
                }
                CHECK(part>400);
                of+=part;showing+=shown;
                const float now=float(sum/double(part));
                worst=std::max(worst,double(spoilt)/double(open));
                CHECK(double(spoilt)<=.004*double(open));                  // nothing else is touched
                const float share=float(shown)/float(part);
                // One pixel at an edge is left alone, and these pictures are small: the weapon is a dozen pixels high.
                const float thin=c.parts==partfade::Weapons?.22f:.07f;
                if(progress==0) CHECK(leaving?share>1-thin:share<thin);         // no hole and no flash before the band
                if(k==n) CHECK(leaving?share<.03f:share>.97f);
                CHECK(float(torn)<.35f*float(part));                        // torn, never white
                // As bright as the part or what is behind it, or between them: nothing flashes.
                const float a=float(sumWith/double(part)),b=float(sumWithout/double(part));
                CHECK(now>std::min(a,b)-8 && now<std::max(a,b)+8);
            }
            const float share=float(showing)/float(of);
            if(larger>1 && leaving && progress<.21f) CHECK(share>.975f);  // the kept picture lies where the part is
            if(k>1) CHECK(leaving?share<=shownBefore+.03f:share>=shownBefore-.03f);     // goes once, comes once
            shownBefore=share;
            if(!folder.empty()) write(folder,(std::string(c.name)+(leaving?"-leave":"-come")).c_str(),k,eyes);
            std::printf("%-10s %s %.2f shown %.3f\n",c.name,leaving?"leaves":"comes ",progress,share);
        }
        std::printf("%-10s %s: at most %.4f of the rest touched\n",c.name,leaving?"leaves":"comes ",worst);
    }
    if(failures) return 1;
    std::puts("part_fade_pass ok");
    return 0;
}
