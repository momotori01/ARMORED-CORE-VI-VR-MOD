// AC TEST WARP only. Command 111 is observed. Rim has a binary mask
// witness only. The dual dimmer is a hypothesis, never removal authority.
#include "lock_transfer.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdint>
using Microsoft::WRL::ComPtr;
using namespace ac6;
namespace fs=std::filesystem;
#define CHECK(test) do { if(!(test)){std::cerr<<"reticle test line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))
using Pixel=uint32_t;
constexpr UINT W=1920,H=1080,T=128,N=W*H,B=N*4;
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
struct Entry {UINT index, rgba;};
static bool save(fs::path path,const Pixel* data){
    std::ofstream f(path,std::ios::binary);
    f<<"P6\n"<<W<<" "<<H<<"\n255\n";
    for(UINT i=0;i<N;++i)f.write(reinterpret_cast<const char*>(data+i),3);
    return bool(f);
}
int wmain(int argc,wchar_t** argv){

    CHECK(argc==4 || argc==5);
    const bool srgb=argc==5;
    if(srgb)CHECK(std::wstring_view(argv[4])==L"--srgb");
    std::ifstream input(argv[1],std::ios::binary),seatFile(argv[2]);
    fs::path out=argv[3];
    fs::create_directories(out);
    unsigned frameId{},entries{},seatId{},prior{};
    int64_t qpc{},seatQpc{},priorQpc{};
    auto raw=[&](auto& v){return bool(input.read(reinterpret_cast<char*>(&v),sizeof(v)));};
    CHECK(raw(frameId) && raw(qpc) && raw(entries) && entries>0 && entries<=80*24);
    CHECK(seatFile>>seatId>>seatQpc>>prior>>priorQpc);
    CHECK(frameId && seatId==frameId && seatQpc==qpc && prior+1==frameId && priorQpc>0 && priorQpc<qpc);
    Camera base{},reference[2]{};
    for(auto c:{&base,&reference[0],&reference[1]}){
        for(auto v:{&c->position,&c->right,&c->up,&c->forward}) CHECK(seatFile>>v->x>>v->y>>v->z);
        CHECK(c->usable());
    }
    CHECK((seatFile>>std::ws).eof());
    const auto eyeFormat=srgb?DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:format;
    auto decode=[srgb](double value){
        return !srgb?value:value<=.04045?value/12.92:std::pow((value+.055)/1.055,2.4);
    };
    auto encode=[srgb](double value){
        value=std::clamp(value,0.,1.);
        double out=!srgb?value:value<=.0031308?12.92*value:1.055*std::pow(value,1/2.4)-.055;
        return int(std::lround(out*255.));
    };
    std::vector<Pixel> flat(N),tile(T*T),white(N),changed(N);
    std::vector<D3D12_RECT> rects;
    CHECK(input.read(reinterpret_cast<char*>(flat.data()),B));
    CHECK(input.read(reinterpret_cast<char*>(white.data()),B));
    // Reconstruct a private compositing test plane. Preserve all RGB including
    // zero-alpha additive components. Original display planes remain read-only.
    for(UINT i=0;i<N;++i)
        flat[i]=(flat[i]&0xffffffu)|((255u-(white[i]>>24))<<24);
    unsigned counts[4]{},previous=0;
    LONG left=W,right=0,top=H,bottom=0;
    std::vector<Entry> payload;
    payload.reserve(entries);
    for(unsigned j=0;j<entries;++j){
        UINT i{},rgba{},observed{},kind{};
        CHECK(raw(i) && raw(rgba) && raw(observed) && raw(kind));
        CHECK(i<N && i>previous && flat[i]==rgba && white[i]==observed && kind>=1 && kind<=3);
        LONG x=i%W,y=i/W;
        CHECK(rgba>>24);
        left=std::min(left,x);right=std::max(right,x+1);
        top=std::min(top,y);bottom=std::max(bottom,y+1);
        CHECK(bool(rgba&0xffffff)==(kind!=3));
        changed[i]=kind; ++counts[kind];
        payload.push_back({i,rgba});
        if(!rects.empty() && rects.back().top==y && rects.back().right==x) ++rects.back().right;
        else rects.push_back({x,y,x+1,y+1});
        previous=i;
    }
    CHECK(counts[1] && counts[2] && counts[3] && input.peek()==EOF);
    CHECK(right-left<=80 && bottom-top<=24);
    // Only pack observed sparse pixels. Original HUD position and the
    // synthetic WARP target are independent. No flat image is sampled here.
    const LONG tileX=left-(80-(right-left))/2,tileY=top-(24-(bottom-top))/2;
    for(auto [i,rgba]:payload)tile[(LONG(i/W)-tileY)*T+LONG(i%W)-tileX]=rgba;
    std::cout<<"Source origin="<<left<<","<<top<<" glyphs="<<counts[1]
             <<" bracket="<<counts[2]<<" dimmer="<<counts[3]<<"\n";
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
    ComPtr<ID3D12Resource> hud,atlas,rt[3],up,read;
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
    copy(atlas.Get(),B,T,T,true);
    transition(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_COPY_SOURCE);
    transition(atlas.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ComPtr<ID3D12Fence> fence;
    HR(dev->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    MarkerPass pass;

    ComPtr<ID3D12GraphicsCommandList> candidate,finish;
    enum Case { black,whiteBg,mid,red,green,blue,nearView,farView,unknown,hidden,stale,partial,
                failLeft,failRight,failQuad,cancelAfterMask,recovered,count };
    for(UINT n=0;n<count;++n){
        if(n){HR(alloc->Reset());HR(cmd->Reset(alloc.Get(),nullptr));}
        Pair p{};p.time=qpc+n;
        const float depth=n==nearView?2.f:n==farView?8.f:4.f;
        const int shift=n==nearView?16:n==farView?4:8;
        const bool replay=true;
        {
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

        D3D12_VIEWPORT viewport{420,0,1080,1080,0,1};
        D3D12_RECT sc{0,0,W,H};
        Rect uv{0,0,80.f/T,24.f/T};
        Vec aim=plus(base.position,scale(base.forward,depth));
        Vec label=minus(aim,scale(base.up,.082f*depth));
        WorldMarker mark{MarkerKind::distance,1,label,{p.time,uv,{true,n!=hidden}}};
        MarkerFrame frame;
        frame.build(p,std::array{mark});
        const bool expectedMove=n<=farView || n==recovered;
        const bool accepted=n<=farView || n>=partial;
        MarkerHud src{p.time,hud.Get(),W,H,true};
        // Explicit artificial authorization for positive WARP controls only.
        MarkerInk ink{mark.kind,mark.id,uv,p.time-(n==stale),depth,n!=unknown,rects};
        pass.begin(p.time);
        CHECK(pass.setFromHud(dev.Get(),eyeFormat,frame,atlas.Get(),src,std::span(&ink,1))==accepted);
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(rt[2].Get(),hud.Get());
        transition(rt[2].Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);

        const UINT bg=n==black?0xff000000u:n==whiteBg?0xffffffffu:n==red?0xff0000ffu:
                      n==green?0xff00ff00u:n==blue?0xffff0000u:0xff937459u;
        float clear[4]{};
        for(UINT i=0;i<4;++i)clear[i]=float((bg>>(8*i))&255)/255;
        for(auto h:{handle[0],handle[1]})cmd->ClearRenderTargetView(h,clear,0,nullptr);
        HR(cmd->Close());
        // A private command list holds both eye overlays AND the matching quad
        // edit. Discard the entire list on failure, including any earlier eye.
        if(n)HR(candidate->Reset(alloc.Get(),nullptr));
        else HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&candidate)));
        candidate->RSSetViewports(1,&viewport);candidate->RSSetScissorRects(1,&sc);
        unsigned recorded=0;
        for(UINT e=0;e<2;++e){
            if(e && n==partial)break;
            const bool fail=n==(e?failRight:failLeft);
            auto dst=fail?D3D12_CPU_DESCRIPTOR_HANDLE{}:handle[e];
            if(pass.draw(dev.Get(),candidate.Get(),dst,int(e),e,nullptr))recorded|=1u<<e;
            if(!e)CHECK(!pass.suppressFlat(candidate.Get(),rt[2].Get(),handle[2],src));
        }
        const unsigned expectedEyes=!accepted?0u:n==failLeft?2u:(n==partial || n==failRight)?1u:3u;
        CHECK(recorded==expectedEyes);
        auto stamp=src;
        if(n==failQuad)--stamp.time;
        const bool masked=pass.suppressFlat(candidate.Get(),rt[2].Get(),handle[2],stamp);
        CHECK(masked==(recorded==3 && n!=failQuad));
        if(masked)CHECK(!pass.suppressFlat(candidate.Get(),rt[2].Get(),handle[2],src));
        HR(candidate->Close());
        const bool moved=recorded==3 && masked && n!=cancelAfterMask;
        CHECK(moved==expectedMove);
        if(n)HR(finish->Reset(alloc.Get(),nullptr));
        else HR(dev->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&finish)));
        cmd.Swap(finish);
        for(UINT i=0;i<3;++i){
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            copy(rt[i].Get(),B*i,W,H,false);
            transition(rt[i].Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
        }
        copy(hud.Get(),B*3,W,H,false);
        HR(cmd->Close());
        ID3D12CommandList* lists[3]={finish.Get()};
        unsigned listCount=1;
        if(moved)lists[listCount++]=candidate.Get();
        lists[listCount++]=cmd.Get();
        queue->ExecuteCommandLists(listCount,lists);
        HR(queue->Signal(fence.Get(),n+1));
        HR(fence->SetEventOnCompletion(n+1,nullptr));
        HR(dev->GetDeviceRemovedReason());
        cmd.Swap(finish);
        HR(read->Map(0,nullptr,&mem));
        auto pixels=static_cast<Pixel*>(mem);

        const auto screenBg=pixels[0];
        CHECK(pixels[N]==screenBg && (screenBg>>24)==255);
        for(int k:{0,8,16})CHECK(std::abs(int((screenBg>>k)&255)-encode(((bg>>k)&255)/255.))<=int(srgb));
        unsigned maxBlendDelta=0;
        unsigned maxDelta=0,erased=0,retained=0,otherChanges=0;
        unsigned eyeChanges[2]{};
        for(UINT i=0;i<N;++i){
            CHECK(pixels[3*N+i]==flat[i]);
            const auto quad=pixels[2*N+i];
            CHECK(quad==(moved&&changed[i]?0:flat[i]));
            erased+=quad!=flat[i];retained+=quad!=0;
            for(int e=0;e<2;++e){
                int x=int(i%W)-920+tileX+(e?shift:-shift),y=int(i/W)-610+tileY;
                UINT j=x<0||x>=int(W)||y<0||y>=int(H)?0:y*W+x;
                const bool touched=changed[j] && moved;
                Pixel c=pixels[e*N+i];
                if(!touched){otherChanges+=(c!=screenBg);continue;}
                CHECK(c>>24==255);
                eyeChanges[e]+=c!=screenBg;
                for(int k:{0,8,16}){
                    unsigned b=(flat[j]>>k)&255, w=(white[j]>>k)&255;
                    double d=decode(((screenBg>>k)&255)/255.);
                    // Independent oracle: interpolate between both measured
                    // RGB endpoints. WARP uses transmission from white.a.
                    int expected=encode((b+(int(w)-int(b))*d)/255.);
                    int transfer=encode((b+(white[j]>>24)*d)/255.);
                    int got=int((c>>k)&255);
                    int delta=std::abs(got-expected);
                    CHECK(std::abs(got-transfer)<=int(srgb));
                    CHECK(delta<=int(srgb)+1);
                    maxBlendDelta=std::max(maxBlendDelta,unsigned(std::abs(got-transfer)));
                    maxDelta=std::max(maxDelta,unsigned(delta));
                }
            }
        }
        CHECK(!otherChanges && erased==(moved?entries:0));
        CHECK((eyeChanges[0]!=0)==moved && (eyeChanges[1]!=0)==moved);
        std::cout<<(srgb?"sRGB ":"UNORM ")<<"blendError="<<maxBlendDelta<<" case="<<n<<" disparity="<<2*shift<<" maxError="<<maxDelta
                 <<" changed="<<eyeChanges[0]<<","<<eyeChanges[1]<<" erased="<<erased
                 <<" retained="<<retained<<" unrelated=0\n";
        if(!srgb && (n<=mid || n==unknown)){
            const char* names[]={"left.ppm","right.ppm","quad.ppm","source.ppm"};
            for(unsigned i=0;i<4;++i)CHECK(save(out/(std::to_string(n)+"-"+names[i]),pixels+i*N));
        }
        read->Unmap(0,nullptr);
    }
    return 0;
}
