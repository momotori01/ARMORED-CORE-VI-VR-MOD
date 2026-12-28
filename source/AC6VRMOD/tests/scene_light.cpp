// The light that the cabin takes from the game's picture (src/scene_light.hpp), on WARP: no window, no HMD, no game.
#include "scene_light.hpp"
#include "suit_texture.hpp"
#include "cabin_short.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <vector>
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define CHECK(c) do{if(!(c)){std::cerr<<"scene light line "<<__LINE__<<" "<<#c<<"\n";std::exit(1);}}while(0)
#define HR(c) CHECK(SUCCEEDED(c))
namespace {
constexpr UINT width=320,height=180;
struct Gpu {
    ComPtr<ID3D12Device> d;ComPtr<ID3D12CommandQueue> q;ComPtr<ID3D12Fence> fence;UINT64 value{};
    ComPtr<ID3D12CommandAllocator> alloc;ComPtr<ID3D12GraphicsCommandList> l;
    ComPtr<ID3D12InfoQueue> info;
    Gpu(){
        ComPtr<ID3D12Debug> debug; // where the graphics tools of Windows are installed
        if(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> f;ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&f)));HR(f->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d)));
        d.As(&info);
        D3D12_COMMAND_QUEUE_DESC desc{};HR(d->CreateCommandQueue(&desc,IID_PPV_ARGS(&q)));
        HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    }
    void begin(){
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&l)));
    }
    void end(){
        HR(l->Close());ID3D12CommandList* c[]={l.Get()};q->ExecuteCommandLists(1,c);
        HR(q->Signal(fence.Get(),++value));HR(fence->SetEventOnCompletion(value,nullptr));HR(d->GetDeviceRemovedReason());
        if(info) for(UINT64 i=0,n=info->GetNumStoredMessages();i<n;++i){
            SIZE_T size{};info->GetMessage(i,nullptr,&size);std::vector<char> b(size);
            auto* m=reinterpret_cast<D3D12_MESSAGE*>(b.data());info->GetMessage(i,m,&size);
            if(m->Severity<=D3D12_MESSAGE_SEVERITY_ERROR){std::cerr<<m->pDescription<<"\n";std::exit(1);}
        }
        l.Reset();
    }
    ComPtr<ID3D12Resource> buffer(UINT64 n,D3D12_HEAP_TYPE type){
        D3D12_HEAP_PROPERTIES p{type};D3D12_RESOURCE_DESC t{};t.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;t.Width=n;
        t.Height=t.DepthOrArraySize=t.MipLevels=1;t.SampleDesc.Count=1;t.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> r;
        HR(d->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&t,type==D3D12_HEAP_TYPE_UPLOAD?D3D12_RESOURCE_STATE_GENERIC_READ:D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r)));
        return r;
    }
    template<class F> ComPtr<ID3D12Resource> picture(F colour){
        D3D12_HEAP_PROPERTIES p{D3D12_HEAP_TYPE_DEFAULT};D3D12_RESOURCE_DESC t{};
        t.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;t.Width=width;t.Height=height;t.DepthOrArraySize=t.MipLevels=t.SampleDesc.Count=1;
        t.Format=DXGI_FORMAT_R32G32B32A32_FLOAT;
        ComPtr<ID3D12Resource> r;HR(d->CreateCommittedResource(&p,D3D12_HEAP_FLAG_NONE,&t,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&r)));
        constexpr UINT pitch=width*16;
        static_assert(pitch%256==0);
        auto up=buffer(pitch*height,D3D12_HEAP_TYPE_UPLOAD);
        float* at{};HR(up->Map(0,nullptr,reinterpret_cast<void**>(&at)));
        for(UINT y=0;y<height;++y) for(UINT x=0;x<width;++x,at+=4){const Vec c=colour((x+.5f)/width,(y+.5f)/height);at[0]=c.x;at[1]=c.y;at[2]=c.z;at[3]=1;}
        up->Unmap(0,nullptr);
        begin();
        D3D12_TEXTURE_COPY_LOCATION s{},to{};s.pResource=up.Get();s.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        s.PlacedFootprint={0,{t.Format,width,height,1,pitch}};to.pResource=r.Get();
        l->CopyTextureRegion(&to,0,0,0,&s,nullptr);
        D3D12_RESOURCE_BARRIER b{};b.Transition={r.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        l->ResourceBarrier(1,&b);
        end();
        return r;
    }
};
// The game's picture 107 degrees wide, straight ahead of the seat; the AC turned by `yaw`.
Eye eye(float yaw){
    Eye e{};
    e.l=e.d=-1;e.r=e.u=1;
    const float s=std::sin(yaw),c=std::cos(yaw),wide=1.35f,high=wide*9/16;
    e.optical.right={c,0,-s};e.optical.forward={s,0,c};
    e.warp={.5f-.5f/wide,.5f-.5f/high,1,0, 1/wide,0,0,0, 0,1/high,0,0};
    return e;
}
struct Result { std::vector<Vec> all[4];Vec mean,to,key,burst,from;float share{}; };
float half(uint16_t h){
    const unsigned e=(h>>10)&31,m=h&1023;
    const float v=e?std::ldexp(1.f+m/1024.f,int(e)-15):std::ldexp(m/1024.f,-14);
    return h&0x8000?-v:v;
}
Result read(Gpu& g,SceneLight& light){
    constexpr UINT side=SceneLight::cubeSide,pitch=256;
    static_assert(side*8<=pitch);
    auto down=g.buffer(pitch*side*24+256,D3D12_HEAP_TYPE_READBACK);
    g.begin();
    auto move=[&](ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){D3D12_RESOURCE_BARRIER t{};t.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};g.l->ResourceBarrier(1,&t);};
    constexpr auto pixel=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,copy=D3D12_RESOURCE_STATE_COPY_SOURCE;
    move(light.directions(),pixel,copy);move(light.facts(),pixel,copy);
    for(UINT i=0;i<24;++i){
        D3D12_TEXTURE_COPY_LOCATION s{},t{};s.pResource=light.directions();s.SubresourceIndex=i;
        t.pResource=down.Get();t.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;t.PlacedFootprint={UINT64(i)*pitch*side,{DXGI_FORMAT_R16G16B16A16_FLOAT,side,side,1,pitch}};
        g.l->CopyTextureRegion(&t,0,0,0,&s,nullptr);
    }
    g.l->CopyBufferRegion(down.Get(),pitch*side*24,light.facts(),0,128);
    move(light.directions(),copy,pixel);move(light.facts(),copy,pixel);
    g.end();
    Result r;
    char* p{};HR(down->Map(0,nullptr,reinterpret_cast<void**>(&p)));
    for(UINT i=0;i<24;++i) for(UINT y=0;y<side;++y) for(UINT x=0;x<side;++x){
        auto* v=reinterpret_cast<uint16_t*>(p+(i*side+y)*pitch+x*8);
        r.all[i/6].push_back({half(v[0]),half(v[1]),half(v[2])});
    }
    auto* f=reinterpret_cast<float*>(p+pitch*side*24);
    r.mean={f[0],f[1],f[2]};r.to={f[4],f[5],f[6]};r.share=f[7];r.key={f[8],f[9],f[10]};r.burst={f[28],f[29],f[30]};r.from={f[23],f[27],f[31]};
    down->Unmap(0,nullptr);
    return r;
}
// The middle of a face: 0 right, 1 left, 2 up, 3 down, 4 ahead, 5 behind.
// The four pieces around it: one alone looks a little ahead on the left face and a little behind on the right one.
Vec middle(const Result& r,int layer,int face){
    const UINT s=SceneLight::cubeSide,h=s/2;Vec v{};
    for(UINT i=0;i<4;++i){const auto& c=r.all[layer][face*s*s+(h-i/2)*s+h-i%2];v.x+=c.x/4;v.y+=c.y/4;v.z+=c.z/4;}
    return v;
}
bool near_(float a,float b,float part){return std::abs(a-b)<=part*std::max(std::abs(b),1e-3f);}
#define CLOSE(a,b,part) do{const float v_=(a);if(!near_(v_,b,part)){std::cerr<<"scene light line "<<__LINE__<<" "<<#a<<" = "<<v_<<", wanted "<<(b)<<"\n";std::exit(1);}}while(0)
}
int main(){
    {   // cabin_short.hpp: the hour and the thing written into the text of the whole shader
        const std::string head="float power_(){return power.y;}\n",
            whole=head+"float4 ps(Varying v):SV_Target{\n    if(v.part==25){return power.w;}\n    if(v.part>=36 && v.part<=38) c=suitAtlas.Sample(s,float3(v.uv,v.part-36)).rgb;\n"
            "    if(forwardAxis.w>1.5) c=0;else if(forwardAxis.w<1.5 && power.x<1) c=power.z;\n    if(forwardAxis.w<.5 && cabin[0].w>0) c*=cabin[0].w;if(forwardAxis.w>.5) c=1;\n}\n";
        using Short=ac6::CabinShort;
        for(unsigned k=0;k<Short::kinds;++k){
            const bool dark=k>=Short::things;const unsigned thing=k%Short::things;
            const auto s=ac6::CabinShort::text(whole,ac6::CabinShort::Kind(k));
            CHECK(s.rfind(head+"float4 ps(Varying v):SV_Target{\n",0)==0);
            CHECK(s.find("power.x")==std::string::npos && s.find("power.z")==std::string::npos);
            // Low AP turns the panels red while the AC runs, so that stays open; in the dark nothing of the hour does.
            CHECK((s.find("forwardAxis.w")!=std::string::npos)==!dark && s.find("forwardAxis.w>1.5")==std::string::npos);
            CHECK(s.find(dark?"&& 0.0<1) c=0.0;":"&& 1.0<1) c=0.0;")!=std::string::npos && (s.find("if(true && true) c*=cabin[0].w;")!=std::string::npos)==dark);
            CHECK((s.find("slice)")!=std::string::npos)==(thing==Short::suit));
            CHECK((s.find("v.part=25u;")!=std::string::npos)==(thing==Short::monitor));
            CHECK((s.find("if(false){return")!=std::string::npos)==(thing==Short::shell));
            CHECK(ac6::CabinShort::text(whole+whole,ac6::CabinShort::Kind(k)).empty()); // another text: the whole one stays
            CHECK(ac6::CabinShort::text(head,ac6::CabinShort::Kind(k)).empty());
        }
        float view[60]{};
        view[48]=view[51]=1;
        CHECK(ac6::CabinShort::runs(view));
        view[11]=1;CHECK(ac6::CabinShort::runs(view));  // low AP: the panels turn red, nothing else
        view[11]=2;CHECK(!ac6::CabinShort::runs(view));
        view[11]=0;view[48]=.999f;CHECK(!ac6::CabinShort::runs(view));
        view[48]=1;view[50]=.1f;CHECK(!ac6::CabinShort::runs(view));
        view[50]=0;view[51]=.5f;CHECK(!ac6::CabinShort::runs(view));
        // Before the start, and only then: not while the power comes up, not with a scene of the game on the monitor, not at low AP.
        view[48]=view[50]=view[51]=0;CHECK(Short::sleeps(view) && !Short::runs(view));
        for(const auto& [at,to]:{std::pair{48,.01f},{50,.1f},{51,.01f},{11,1.f},{11,2.f},{11,-1.f}}){
            const float was=view[at];
            view[at]=to;CHECK(!Short::sleeps(view));view[at]=was;
        }
        CHECK(Short::sleeps(view));
        // The holes of the panels as a shader of their own, for the depth that is drawn first
        const std::string ps="float4 ps(Varying v):SV_Target{\n",cut="    if((v.part>=8 && v.part<=11) || (false))\n        clip(v.pos.y);\n",rest="    float3 n=normalize(v.normal);\n    return 1;\n}\n";
        CHECK(ac6::CabinShort::holes(head+ps+"    if(false){discard;}\n"+cut+rest)==head+"void ps(Varying v){\n"+cut+"}\n");
        CHECK(ac6::CabinShort::holes(head+ps+cut+rest+"clip(1);").empty() && ac6::CabinShort::holes(head+ps+rest).empty() && ac6::CabinShort::holes(cut).empty());
    }
    const auto set=[](const wchar_t* n,const wchar_t* v){SetEnvironmentVariableW(n,v);};
    set(L"AC6VR_GAME_LIGHT",nullptr);CHECK(scenelight::requested()==100);
    set(L"AC6VR_GAME_LIGHT",L"0");CHECK(scenelight::requested()==0);
    set(L"AC6VR_GAME_LIGHT",L"1");CHECK(scenelight::requested()==100);
    set(L"AC6VR_GAME_LIGHT",L"60");CHECK(scenelight::requested()==60);
    set(L"AC6VR_GAME_LIGHT",L"9000");CHECK(scenelight::requested()==100);
    set(L"AC6VR_GAME_LIGHT",L"x");CHECK(scenelight::requested()==100);
    Gpu g;
    constexpr XrTime ms=1'000'000;
    {   // Off: nothing is made, nothing can be bound.
        set(L"AC6VR_GAME_LIGHT",L"0");
        SceneLight off;CHECK(!off.open(g.d.Get(),L"none"));CHECK(!off.ready());CHECK(!off.live());
        set(L"AC6VR_GAME_LIGHT",nullptr);
    }
    // How a grey is followed: the shares of the time are those of pressed(), what the cabin makes of the light.
    const auto follow=[](float from,float to,float seconds,float hold){
        const float p=from/(1+14*from),q=to/(1+14*to),x=p+(q-p)*(1-std::exp(-seconds/hold));
        return x/(1-14*x);
    };
    auto run=[&](SceneLight& s,ID3D12Resource* p,float yaw,XrTime t,int slot,bool encoded=false){
        g.begin();s.upload(g.l.Get());s.take(g.l.Get(),slot,p,encoded,eye(yaw),t);g.end();
    };
    {   // suit_texture.hpp: the fine pictures of the suit, all levels of BC7 from the file. A short file is refused.
        const auto file=std::filesystem::temp_directory_path()/("ac6vr-cloth-"+std::to_string(GetCurrentProcessId())+".ac6cloth");
        const auto write=[&](size_t missing){
            std::ofstream o(file,std::ios::binary);
            const uint32_t count=3,head[3]{2048,12,98};
            const float uv[6]{0,0,1,0,0,1};
            o.write("AC6UV002",8);o.write(reinterpret_cast<const char*>(&count),4);o.write(reinterpret_cast<const char*>(uv),sizeof(uv));
            o.write(reinterpret_cast<const char*>(head),sizeof(head));
            size_t bytes=0;
            for(unsigned i=0;i<12;++i){const size_t b=std::max(1u,(2048u>>i)/4);bytes+=3*16*b*b;}
            const std::vector<char> none(bytes-missing);
            o.write(none.data(),std::streamsize(none.size()));
        };
        std::vector<XrVector2f> uv;
        SuitTexture cloth;
        write(16);CHECK(!cloth.open(g.d.Get(),file,uv,3) && !cloth.texture && uv.empty());
        write(0);CHECK(!cloth.open(g.d.Get(),file,uv,4));
        CHECK(cloth.open(g.d.Get(),file,uv,3) && cloth.levels()==12 && cloth.pixels()==DXGI_FORMAT_BC7_UNORM_SRGB && uv.size()==3 && uv[1].x==1);
        g.begin();cloth.copy(g.l.Get());g.end();
        for(int i=0;i<60;++i) cloth.trim();
        CHECK(cloth.upload);cloth.trim();CHECK(!cloth.upload && cloth.texture);
        std::error_code e;std::filesystem::remove(file,e);
    }
    {   // One colour everywhere: every direction, every roughness and the average have that colour. No light of its own.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));CHECK(!s.hasMaps());CHECK(!s.live());
        auto p=g.picture([](float,float){return Vec{.12f,.05f,.02f};});
        run(s,p.Get(),0,1000*ms,0);CHECK(s.live());
        const auto r=read(g,s);
        for(auto& layer:r.all) for(auto& c:layer) CHECK(near_(c.x,.12f,.02f) && near_(c.y,.05f,.02f) && near_(c.z,.02f,.02f));
        CHECK(near_(r.mean.x,.12f,.02f) && near_(r.mean.z,.02f,.02f));
        CHECK(r.share<.03f);
        // Stored with gamma: the same colour once it is decoded.
        SceneLight e;CHECK(e.open(g.d.Get(),L"none"));
        auto q=g.picture([](float,float){return Vec{std::pow(.12f,1/2.2f),std::pow(.05f,1/2.2f),std::pow(.02f,1/2.2f)};});
        run(e,q.Get(),0,1000*ms,0,true);
        CHECK(near_(read(g,e).mean.x,.12f,.02f));
    }
    {   // Red on the left, blue on the right, brighter above. The faces of the cabin that look there get that light.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto p=g.picture([](float x,float y){const float k=y<.5f?.2f:.05f;return x<.5f?Vec{k,0,0}:Vec{0,0,k};});
        run(s,p.Get(),0,1000*ms,0);
        auto r=read(g,s);
        const Vec left=middle(r,3,1),right=middle(r,3,0),up=middle(r,3,2),down=middle(r,3,3);
        // The same rule written a second time and integrated over 400000 directions (build/tmp/ws-light/tools/reference.py).
        CLOSE(left.x,.0915f,.08f);CLOSE(left.z,.0342f,.08f);CLOSE(right.z,.0902f,.08f);CLOSE(right.x,.0355f,.08f);
        CLOSE(up.x,.0801f,.08f);CLOSE(down.x,.0468f,.08f);CLOSE(middle(r,3,5).x,.0635f,.08f);
        CHECK(near_(left.x,right.z,.05f) && near_(up.x,up.z,.05f)); // the picture is the same from both sides
        // The AC turns right by 90 degrees in a tenth of a second: what was ahead now lies on the left and is kept.
        auto dark=g.picture([](float,float){return Vec{0,.02f,0};});
        const Vec ahead=middle(r,0,4);
        run(s,dark.Get(),1.5708f,1100*ms,1);
        r=read(g,s);
        const Vec kept=middle(r,0,1);
        CHECK(ahead.x+ahead.z>.02f && kept.x+kept.z>.5f*(ahead.x+ahead.z));
        CHECK(middle(r,0,4).y>.008f);
        // After a long look at the dark nothing of it is left.
        for(int i=0;i<60;++i) run(s,dark.Get(),1.5708f,(1100+(i+1)*500)*ms,i%3);
        r=read(g,s);
        CHECK(middle(r,3,1).x<.004f && near_(r.mean.y,.02f,.05f));
    }
    {   // A flash of one frame hardly shows, a new scene is there within half a second and fades slower than it comes.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto low=g.picture([](float,float){return Vec{.02f,.02f,.02f};}),high=g.picture([](float,float){return Vec{.5f,.5f,.5f};});
        run(s,low.Get(),0,1000*ms,0);
        run(s,high.Get(),0,1011*ms,1);
        // Seen: 0.12 s up, 0.30 s down. Unseen, behind the seat: 6 s, but as this is another place, 0.30 s.
        auto r=read(g,s);
        CLOSE(middle(r,0,4).x,follow(.02f,.5f,.011f,.12f),.03f);
        CLOSE(middle(r,0,5).x,follow(.02f,.5f,.011f,.30f),.03f);
        CHECK(r.mean.x<.04f);
        for(int i=0;i<45;++i) run(s,high.Get(),0,(1022+i*11)*ms,i%3);
        r=read(g,s);
        const float lit=middle(r,0,4).x;
        CLOSE(lit,follow(.02f,.5f,.506f,.12f),.03f);
        CHECK(middle(r,0,5).x>.06f && middle(r,0,5).x<lit);
        for(int i=0;i<11;++i) run(s,low.Get(),0,(1528+i*11)*ms,i%3);
        CLOSE(middle(read(g,s),0,4).x,follow(lit,.02f,.132f,.30f),.03f);
        for(int i=0;i<80;++i) run(s,low.Get(),0,(1649+i*11)*ms,i%3);
        CHECK(middle(read(g,s),0,5).x<.035f);
        // After a pause of more than a second the first picture counts at once.
        run(s,low.Get(),0,4000*ms,0);
        CHECK(near_(read(g,s).mean.x,.02f,.02f));
    }
    {   // A fifth more light is the same place: behind the seat it stays as it is remembered.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto one=g.picture([](float,float){return Vec{.10f,.10f,.10f};}),more=g.picture([](float,float){return Vec{.12f,.12f,.12f};});
        run(s,one.Get(),0,1000*ms,0);
        for(int i=0;i<46;++i) run(s,more.Get(),0,(1011+i*11)*ms,i%3);
        const auto r=read(g,s);
        CHECK(middle(r,0,4).x>.118f && middle(r,0,5).x<.104f);
    }
    {   // From the snow into a black picture: a second later nothing of the snow is left on the consoles (until 42c .42 of .65).
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto snow=g.picture([](float,float){return Vec{.65f,.65f,.65f};}),black=g.picture([](float,float){return Vec{0,0,0};});
        run(s,snow.Get(),0,1000*ms,0);
        for(int i=0;i<91;++i) run(s,black.Get(),0,(1011+i*11)*ms,i%3);
        CHECK(read(g,s).mean.x<.006f);
    }
    {   // The bright half of a place, and the AC turns away from it in half a second: it is not another place, what lies behind
        // is remembered.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        const auto border=[&](float yaw){return g.picture([yaw](float x,float){
            const float k=std::cos(std::atan((x-.5f)*2.7f)+yaw)>0?.30f:.006f;return Vec{k,k,k};});};
        auto front=border(0),back=border(3.14159f);
        for(int i=0;i<90;++i) run(s,front.Get(),0,(1000+i*11)*ms,i%3);
        for(int i=0;i<45;++i){const float yaw=3.14159f*(i+1)/45;auto p=border(yaw);run(s,p.Get(),yaw,(1990+i*11)*ms,i%3);}
        for(int i=0;i<91;++i) run(s,back.Get(),3.14159f,(2485+i*11)*ms,i%3);
        const auto r=read(g,s);
        CHECK(middle(r,0,4).x<.012f && middle(r,0,5).x>.10f);
    }
    {   // An explosion on the right in the snow lights the cabin once more, from there and in its colour, and is over soon after.
        // What is only new because the AC turns to it is none, and the way out into the snow is one for a moment at most.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        // The snow as bright as in the game's own picture of it (the mean of what the eyes are shown).
        auto snow=g.picture([](float,float){return Vec{.23f,.29f,.33f};});
        auto fire=g.picture([](float x,float){return x>.5f?Vec{1,.75f,.35f}:Vec{.23f,.29f,.33f};});
        const auto glow=[](const Result& r){return .2126f*r.burst.x+.7152f*r.burst.y+.0722f*r.burst.z;};
        for(int i=0;i<180;++i) run(s,snow.Get(),0,(1000+i*11)*ms,i%3);
        CHECK(glow(read(g,s))<.001f);
        for(int i=0;i<27;++i) run(s,fire.Get(),0,(2980+i*11)*ms,i%3);
        auto r=read(g,s);
        if(!(glow(r)>.6f && r.burst.x>1.5f*r.burst.z && r.from.x>.2f && r.from.z>.2f))
            std::cerr<<"burst "<<r.burst.x<<" "<<r.burst.y<<" "<<r.burst.z<<" from "<<r.from.x<<" "<<r.from.y<<" "<<r.from.z<<"\n";
        CHECK(glow(r)>.6f && glow(r)<11 && r.burst.x>1.5f*r.burst.z && r.from.x>.2f && r.from.z>.2f);
        for(int i=0;i<250;++i) run(s,snow.Get(),0,(3277+i*11)*ms,i%3); // it dies away in a second or two
        CHECK(glow(read(g,s))<.05f);
        SceneLight half;CHECK(half.open(g.d.Get(),L"none"));
        const auto border=[&](float yaw){return g.picture([yaw](float x,float){
            const float k=std::cos(std::atan((x-.5f)*2.7f)+yaw)>0?.45f:.12f;return Vec{k,k,k};});};
        auto front=border(0);
        for(int i=0;i<180;++i) run(half,front.Get(),0,(1000+i*11)*ms,i%3);
        for(int i=0;i<90;++i){const float yaw=6.28318f*(i+1)/90;auto p=border(yaw);run(half,p.Get(),yaw,(2980+i*22)*ms,i%3);if(i%15==14) CHECK(glow(read(g,half))<.4f);}
        SceneLight out;CHECK(out.open(g.d.Get(),L"none"));
        auto hall=g.picture([](float,float){return Vec{.076f,.034f,.015f};});
        for(int i=0;i<180;++i) run(out,hall.Get(),0,(1000+i*11)*ms,i%3);
        for(int i=0;i<273;++i) run(out,snow.Get(),0,(2980+i*11)*ms,i%3);
        CHECK(glow(read(g,out))<.8f);
        // In a blue night as well a fire is orange and not red; what is red itself stays red.
        for(int kind=0;kind<2;++kind){
            SceneLight blue;CHECK(blue.open(g.d.Get(),L"none"));
            const Vec night{.14f,.20f,.38f},hot=kind?Vec{.90f,.10f,.14f}:Vec{.90f,.55f,.25f};
            auto dark=g.picture([=](float,float){return night;});
            auto hit=g.picture([=](float x,float y){return x>.36f && x<.64f && y>.30f && y<.70f?hot:night;});
            for(int i=0;i<45;++i) run(blue,dark.Get(),0,(1000+i*33)*ms,i%3);
            CHECK(glow(read(g,blue))<.001f);
            for(int i=0;i<12;++i) run(blue,hit.Get(),0,(2485+i*11)*ms,i%3);
            const auto q=read(g,blue);
            const float ratio=q.burst.x/std::max(q.burst.y,1e-6f);
            const bool good=q.burst.x>.02f && (kind?ratio>4:ratio<2.8f && ratio>1);
            if(!good) std::cerr<<"fire "<<kind<<": "<<q.burst.x<<" "<<q.burst.y<<" "<<q.burst.z<<"\n";
            CHECK(good);
        }
        // Five explosions a second, at the right and the left in turn: the light goes down twice a second at most.
        SceneLight many;CHECK(many.open(g.d.Get(),L"none"));
        auto left=g.picture([](float x,float){return x<.5f?Vec{1,.75f,.35f}:Vec{.23f,.29f,.33f};});
        for(int i=0;i<180;++i) run(many,snow.Get(),0,(1000+i*11)*ms,i%3);
        float low=0,high=0,best=0;int ups=0,falls=0,last=0;
        for(int i=0;i<180;++i){
            const int k=i/9;
            run(many,k%2?snow.Get():k%4?left.Get():fire.Get(),0,(2980+i*11)*ms,i%3);
            const float v=glow(read(g,many));
            CHECK(v>=0 && v<11);
            low=std::min(low,v);high=std::max(high,v);best=std::max(best,v);
            if(last!=1 && v-low>=.1f){last=1;high=v;++ups;}
            else if(last!=-1 && high-v>=.1f){last=-1;low=v;++falls;}
        }
        if(!(best>.6f && ups>=1 && ups<=5 && falls<=4)) std::cerr<<"explosions: "<<best<<", up "<<ups<<", down "<<falls<<"\n";
        CHECK(best>.6f && ups>=1 && ups<=5 && falls<=4);
        // The same in a dark hall, where the light of the place itself follows: it goes down twice a second at most as well.
        SceneLight cave;CHECK(cave.open(g.d.Get(),L"none"));
        const auto ball=[&](float power){return g.picture([power](float x,float y){
            return std::abs(x-.55f)<.22f && std::abs(y-.4f)<.25f && power>0?Vec{power,power*.75f,power*.35f}:Vec{.013f*(1+2*power),.010f*(1+power),.008f};});};
        auto night=ball(0),blast=ball(1);
        const auto level=[](const Result& r){const float m=.2126f*r.mean.x+.7152f*r.mean.y+.0722f*r.mean.z;return 34*m/(1+14*m);};
        for(int i=0;i<180;++i) run(cave,night.Get(),0,(1000+i*11)*ms,i%3);
        const float dark=level(read(g,cave));
        low=high=dark;best=0;ups=falls=last=0;
        for(int i=0;i<180;++i){
            run(cave,i/9%2?night.Get():blast.Get(),0,(2980+i*11)*ms,i%3);
            const float v=level(read(g,cave));
            low=std::min(low,v);high=std::max(high,v);best=std::max(best,v);
            if(last!=1 && v-low>=.12f*dark+.1f*low){last=1;high=v;++ups;}
            else if(last!=-1 && high-v>=.12f*dark+.1f*high){last=-1;low=v;++falls;}
        }
        if(!(best>1.3f*dark && ups>=1 && ups<=5 && falls<=4)) std::cerr<<"in the dark: "<<dark<<" to "<<best<<", up "<<ups<<", down "<<falls<<"\n";
        CHECK(best>1.3f*dark && ups>=1 && ups<=5 && falls<=4);
        // A single one leaves nothing behind.
        for(int i=0;i<360;++i) run(cave,night.Get(),0,(4960+i*11)*ms,i%3);
        CHECK(level(read(g,cave))<1.15f*dark);
    }
    {   // One bright lamp at the upper left: most of the light comes from there, but it does not carry the whole cabin.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto p=g.picture([](float x,float y){const bool lamp=x>.25f && x<.42f && y>.05f && y<.35f;return lamp?Vec{4,3,2}:Vec{.01f,.01f,.01f};});
        run(s,p.Get(),0,1000*ms,0);
        const auto r=read(g,s);
        if(!(r.to.x<-.2f && r.to.y>.1f && r.to.z>.3f && r.share>.2f)) std::cerr<<"lamp "<<r.to.x<<" "<<r.to.y<<" "<<r.to.z<<" "<<r.share<<"\n";
        CHECK(r.to.x<-.2f && r.to.y>.1f && r.to.z>.3f && r.share>.2f);
        CHECK(r.key.x>r.key.y && r.key.y>r.key.z);
        CLOSE(r.mean.x,.0302f,.12f);CLOSE(r.mean.z,.0197f,.12f);
    }
    {   // The white shoulders of the AC, in the glare of its boosters, at the sides that no eye is shown: a dark orange place
        // stays dark and orange (41w: every cabin was grey and bright).
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        const auto wall=[](float,float){return Vec{.030f,.014f,.006f};};
        auto p=g.picture([&](float x,float y){return (x<.13f || x>.87f) && y>.2f && y<.8f?Vec{.8f,.9f,1}:wall(x,y);});
        run(s,p.Get(),0,1000*ms,0);
        const auto r=read(g,s);
        CLOSE(r.mean.x,.0320f,.08f);CLOSE(r.mean.y,.0163f,.10f);CLOSE(r.mean.z,.0086f,.15f);
        for(int face=0;face<6;++face){const Vec c=middle(r,3,face);CHECK(c.x<.036f && c.x>2.6f*c.z);}
        // Turned away from them, and with a head that leans: the place in the picture and its direction belong together.
        Eye e=eye(.4f);e.cabin.right={std::cos(.3f),std::sin(.3f),0};e.cabin.up={-std::sin(.3f),std::cos(.3f),0};
        SceneLight t;CHECK(t.open(g.d.Get(),L"none"));
        auto flat=g.picture(wall);
        g.begin();t.upload(g.l.Get());t.take(g.l.Get(),0,flat.Get(),false,e,1000*ms);g.end();
        const auto q=read(g,t);
        CLOSE(q.mean.x,.030f,.02f);CLOSE(q.mean.z,.006f,.02f);
    }
    {   // A picture that no direction can be found in (a broken warp): the whole of it, and still numbers.
        SceneLight s;CHECK(s.open(g.d.Get(),L"none"));
        auto p=g.picture([](float,float){return Vec{.1f,.1f,.1f};});
        Eye e=eye(0);e.warp={.5f,.5f,1,0, 0,0,0,0, 0,0,0,0};
        g.begin();s.upload(g.l.Get());s.take(g.l.Get(),0,p.Get(),false,e,1000*ms);g.end();
        const auto r=read(g,s);
        CLOSE(r.mean.x,.1f,.02f);
    }
    std::cout<<"scene light ok\n";
    return 0;
}
