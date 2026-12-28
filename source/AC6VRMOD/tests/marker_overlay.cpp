#include "marker_proxy_device.hpp"
#include "marker_native.hpp"
#include "marker_overlay.hpp"
#include <dxgi1_4.h>
#include <iostream>
#include <filesystem>
#include <fstream>
#include <limits>
#include <vector>
#include "marker_frame_cases.hpp"
#include "marker_sources_cases.hpp"

using Microsoft::WRL::ComPtr;
using namespace ac6;
#define CHECK(test) do { if(!(test)){std::cerr<<"Marker overlay line "<<__LINE__<<": "<<#test<<"\n";return 1;} } while(false)
#define HR(call) CHECK(SUCCEEDED(call))

namespace {
constexpr UINT side=512,tile=61,pitch=64;
constexpr const char* cases[]{"marker","empty","late","overlap","reverse","edges",
                              "occluded","swap","vanished","return","asymmetric","same-ray",
                              "new-atlas","cancelled"};
constexpr UINT pairs=UINT(std::size(cases));
constexpr DXGI_FORMAT format=DXGI_FORMAT_R8G8B8A8_UNORM;
struct Pixel {
    uint8_t r,g,b,a;
    bool operator==(const Pixel&) const=default;
};
constexpr Pixel background{16,32,120,211};
constexpr UINT bytes=side*side*sizeof(Pixel);
static_assert(sizeof(Pixel)==4 && pitch*sizeof(Pixel)==D3D12_TEXTURE_DATA_PITCH_ALIGNMENT);
constexpr Rect crop(int l,int t,int r,int b){
    return {float(l)/tile,float(t)/tile,float(r)/tile,float(b)/tile};
}
constexpr Pixel red{128,0,0,128}, green{0,255,0,255}, white{255,255,255,255},
                cyan{0,255,255,255},yellow{255,220,0,255};

// Independent pixel oracle. Use unclipped rays in double precision, explicit
// tangent spans and premultiplied source-over, never the emitted draw list.
struct Oracle {
    std::vector<Pixel> data=std::vector<Pixel>(side*side,background);
    void paint(const Eye& e,Vec p,Pixel ink,double w,double h,bool hp){
        double cx=side*((p.x-e.optical.position.x)/double(p.z)-e.l)/(e.r-e.l);
        double cy=side*(e.u-p.y/double(p.z))/(e.u-e.d);
        w*=side/(e.r-e.l);
        h*=side/(e.u-e.d);
        auto edge=[](double v){return std::clamp(int(std::ceil(v-.5)),0,int(side));};
        double y0=cy-(hp?h:h*.5);
        for(int y=edge(y0);y<edge(y0+h);++y) for(int x=edge(cx-w*.5);x<edge(cx+w*.5);++x){
            auto& out=data[y*side+x];
            auto mix=[&](int a,int b){return uint8_t(std::min(255,a+(b*(255-ink.a)+127)/255));};
            out={mix(ink.r,out.r),mix(ink.g,out.g),mix(ink.b,out.b),background.a};
        }
    }
    bool matches(const Pixel* pixels,unsigned n,unsigned eye) const {
        for(unsigned i=0;i<data.size();++i){
            Pixel p=pixels[i],q=data[i];
            if((q==background || p==background)?p!=q:
               (std::abs(p.r-q.r)>1 || std::abs(p.g-q.g)>1 || std::abs(p.b-q.b)>1 || p.a!=q.a)){
                std::cerr<<cases[n]<<" eye "<<eye<<" at "<<i%side<<","<<i/side
                         <<" got "<<+p.r<<","<<+p.g<<","<<+p.b<<" expected "
                         <<+q.r<<","<<+q.g<<","<<+q.b<<"\n";
                return false;
            }
        }
        return true;
    }
};

void scenario(unsigned n,Pair pair,MarkerFrame& frame,Oracle* expected){
    pair.time=42+n;
    if(n==10){
        pair.eye[0].l=-1.1f;pair.eye[0].r=.9f;pair.eye[0].u=.8f;pair.eye[0].d=-1.2f;
        pair.eye[1].l=-.8f;pair.eye[1].r=1.2f;pair.eye[1].u=1.1f;pair.eye[1].d=-.9f;
    }
    std::vector<WorldMarker> targets;
    std::optional<VehicleSight> aim;
    using enum MarkerKind;
    auto add=[&](MarkerKind kind,uint64_t id,Vec p,unsigned eyes=3,Rect source=Rect{},Pixel ink=white){
        double w=.036,h=.036;
        if(kind==health){w=.12;h=.012;source=crop(0,8,16,56);ink=red;}
        if(kind==distance){w=.080;h=.024;source=crop(32,0,48,8);ink=yellow;}
        if(kind==sight){w=h=.055;source=crop(48,8,61,56);ink=cyan;}
        if(source.right==0) source=crop(24,8,48,56);
        MarkerImage img{pair.time,source,{bool(eyes&1),bool(eyes&2)}};
        if(kind==sight) aim=VehicleSight{Camera{},p.z,{p.x/p.z,p.y/p.z},img};
        else targets.push_back({kind,id,p,img});
        for(unsigned i=0;i<2;++i) if(img.visible[i])
            expected[i].paint(pair.eye[i],p,ink,w,h,kind==health);
    };
    if(n==3 || n==4 || n==10){
        // Intentional overlap, the same entity has HP and distance. Reversed
        // submission and a repeated half-alpha observation must be identical.
        add(goal,8,{0,0,4});
        add(distance,7,{0,0,3});
        add(health,7,{0,0,2});
        targets.push_back(targets.back());
        auto alias=targets.back();
        alias.id=77; // Two observations share the same isolated image and placement.
        targets.push_back(alias);
        if(n==4) std::reverse(targets.begin(),targets.end());
        add(sight,0,{0,0,1});
    }else if(n==5){
        uint64_t id=1;
        for(float x:{-.977f,0.f,.977f}) for(float y:{-1.009f,0.f,1.009f}){
            if(!x && !y) continue;
            // The top edge retains the last (white) row, the bottom the
            // first (green) row. Magenta lies directly above the tile.
            add(goal,id++,{x,y,1},3,y?crop(16,8,18,10):crop(16,10,18,14),y>0?white:green);
        }
    }else if(n==6 || n==7){
        unsigned mask=n==6?1u:2u;
        add(health,7,{-.15f,.11f,1},mask);
        auto duplicate=targets.back();
        duplicate.image.visible={true,true};
        targets.insert(targets.begin(),duplicate);
        add(distance,7,{-.15f,.04f,1},mask);
        add(goal,8,{.16f,-.08f,1},3-mask);
        add(sight,0,{0,0,1},3-mask);
    }else if(n==8 || n==9){
        // The marker disappears, then returns with the same ID elsewhere.
        targets.push_back({health,7,{-.15f,.11f,1},{49,crop(0,8,16,56),{true,true}}});
        aim=VehicleSight{Camera{},1,{}, {49,crop(48,8,61,56),{true,true}}};
        if(n==9) add(health,7,{.36f,-.21f,2});
    }else if(n==11){
        // Two world points fall on the same left-eye ray. Both are real;
        // the right eye separates them. Do not deduplicate by screen rect.
        add(health,1,{-.032f,0,2});
        add(health,2,{-.032f,0,1});
        // Disjoint eye masks for two aliases must leave both eyes visible.
        add(health,3,{.25f,-.2f,1},1);
        add(health,4,{.25f,-.2f,1},2);
    }
    frame.build(pair,targets,aim);
}

bool inspect(const Pixel* data,const MarkerFrame& frame,unsigned eye){
    auto at=[&](int x,int y){return data[y*side+x];};
    int shift=eye?-8:8;
    auto hp=at(256+shift,190);
    // Premultiplied half-red over blue, alpha of the eye remains unchanged.
    if(std::abs(int(hp.r)-136)>1 || std::abs(int(hp.g)-16)>1 ||
       std::abs(int(hp.b)-60)>1 || hp.a!=background.a) return false;
    if(at(256+shift,192)!=background || at(256-shift,256)!=background ||
       at(256+shift,256)!=Pixel{0,255,255,211}) return false;
    // Left sees the first quarter of the icon. Right sees the entire crop.
    if(!eye && (at(511,256)!=Pixel{0,255,0,211} || at(509,256)!=background)) return false;
    // Only half of a source texel remains. Bilinear sampling must not bleed
    // the red tile immediately to its left into this green sliver.
    if(!eye && at(511,320)!=Pixel{0,255,0,211}) return false;
    if(eye && (at(494,256)!=Pixel{0,255,0,211} || at(498,256)!=Pixel{255,255,255,211})) return false;
    if(at(141+shift,320)!=(eye?background:Pixel{255,255,255,211})) return false;
    // Compare every rasterized pixel against its eye-specific destination.
    for(UINT y=0;y<side;++y) for(UINT x=0;x<side;++x){
        Pixel p=at(x,y);
        float u=(x+.5f)/side,v=(y+.5f)/side;
        bool covered=false;
        for(const auto& draw:frame.draws(42,eye)){
            Rect dst=draw.quad.destinationUV;
            covered|=u>=dst.left && u<dst.right && v>=dst.top && v<dst.bottom;
        }
        if(p.a!=background.a || (p==background)==covered) return false;
        if(covered && p.b>125 && p.g<250) return false; // magenta atlas bleed
    }
    return true;
}

bool save(const std::filesystem::path& name,const Pixel* data){
    std::ofstream file(name,std::ios::binary);
    file<<"P6\n"<<side<<" "<<side<<"\n255\n";
    for(unsigned i=0;i<side*side;++i) file.write(reinterpret_cast<const char*>(data+i),3);
    file.close();
    return bool(file);
}

bool lockRejections(ID3D12Resource* atlas){
    MarkerSources src;
    for(unsigned i=0;i<9;++i){
        const XrTime stamp=100+i;
        src.open(stamp);
        marker_test::Packet input(atlas,stamp);
        auto& lock=input.layers[1];
        lock.key.kind=MarkerKind::enemyLock;
        lock.key.target=51; // Same actor as HP and distance.
        if(i==0) lock.key.target=0;
        if(i==1) lock.key.kind=MarkerKind::sight;
        if(i==2) lock.proof&=~MarkerLayer::removedFromHud;
        if(i==3) lock.texels=input.layers[0].texels;
        if(i==4) input.layers[0].key.kind=input.points[2].key.kind=MarkerKind::enemyLock;
        input.points[0].key=lock.key;
        if(i==5) input.points[0].key.stamp.time=0;
        if(i==6) input.points[0].key.target=89;
        if(i==7) input.points[0].visible=4;
        if(i==8) input.batch.stamp.time=0;
        if(src.submit(input.batch)) return false;
    }
    return true;
}
}

int wmain(int argc,wchar_t** argv){
    const bool preview=argc==3 && std::wstring_view(argv[1])==L"--preview";
    CHECK(argc==1 || preview);
    CHECK(markerFrameCases());
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    MarkerOverlay overlay;
    CHECK(overlay.init(device.Get(),format));
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmd;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&alloc)));
    HR(device->CreateCommandList(0,q.Type,alloc.Get(),nullptr,IID_PPV_ARGS(&cmd)));

    ComPtr<ID3D12Resource> hud,eye,upload,readback;
    auto create=[&](ID3D12Resource** out,D3D12_HEAP_TYPE heap,UINT size,
                    D3D12_RESOURCE_STATES state,D3D12_RESOURCE_FLAGS flags=D3D12_RESOURCE_FLAG_NONE){
        bool tex=heap==D3D12_HEAP_TYPE_DEFAULT;
        D3D12_HEAP_PROPERTIES props{};
        props.Type=heap;
        D3D12_RESOURCE_DESC d{};
        d.Dimension=tex?D3D12_RESOURCE_DIMENSION_TEXTURE2D:D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=size;
        d.Height=tex?size:1;
        d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;
        d.Layout=tex?D3D12_TEXTURE_LAYOUT_UNKNOWN:D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        d.Format=tex?format:DXGI_FORMAT_UNKNOWN;
        d.Flags=flags;
        return device->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(out));
    };
    HR(create(&hud,D3D12_HEAP_TYPE_DEFAULT,tile,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(create(&eye,D3D12_HEAP_TYPE_DEFAULT,side,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
    HR(create(&upload,D3D12_HEAP_TYPE_UPLOAD,pitch*tile*4,D3D12_RESOURCE_STATE_GENERIC_READ));
    HR(create(&readback,D3D12_HEAP_TYPE_READBACK,2*pairs*bytes,D3D12_RESOURCE_STATE_COPY_DEST));
    void* memory=nullptr;
    D3D12_RANGE empty{};
    HR(upload->Map(0,&empty,&memory));
    for(UINT y=0;y<tile;++y) for(UINT x=0;x<tile;++x){
        auto pixel=x<16?red:x<24?green:x<48?white:cyan;
        if(y<8 || y>=56) pixel=Pixel{255,0,255,255};
        if(y<8 && x>=32 && x<48) pixel=yellow;
        if(y==9 && x>=16 && x<18) pixel=white;
        static_cast<Pixel*>(memory)[y*pitch+x]=pixel;
    }
    upload->Unmap(0,nullptr);
    D3D12_TEXTURE_COPY_LOCATION texture{},buffer{};
    texture.pResource=hud.Get();
    buffer.pResource=upload.Get();
    buffer.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    buffer.PlacedFootprint.Footprint={format,tile,tile,1,pitch*4};
    cmd->CopyTextureRegion(&texture,0,0,0,&buffer,nullptr);
    auto barrier=[&](ID3D12Resource* res,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={res,0,before,after};
        cmd->ResourceBarrier(1,&b);
    };
    barrier(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    ComPtr<ID3D12DescriptorHeap> srvHeap,rtvHeap;
    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,2};
    HR(device->CreateDescriptorHeap(&srvDesc,IID_PPV_ARGS(&srvHeap)));
    HR(device->CreateDescriptorHeap(&rtvDesc,IID_PPV_ARGS(&rtvHeap)));
    auto rtv=rtvHeap->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(eye.Get(),nullptr,rtv);
    device->CreateShaderResourceView(hud.Get(),nullptr,srvHeap->GetCPUDescriptorHandleForHeapStart());
    MarkerOverlay::Atlas atlas{42,srvHeap.Get(),srvHeap->GetGPUDescriptorHandleForHeapStart()};

    Pair pair{42};
    for(unsigned i=0;i<2;++i){
        auto& e=pair.eye[i];
        e.optical.position.x=i?.032f:-.032f;
        e.l=e.d=-1; e.r=e.u=1;
    }
    WorldMarker targets[]{
        {MarkerKind::health,1,{0,.25f,1},{42,crop(0,8,16,56),{true,true}}},
        {MarkerKind::goal,2,{.977f,0,1},{42,crop(16,8,48,56),{true,true}}},
        {MarkerKind::goal,3,{-.45f,-.25f,1},{42,crop(16,8,48,56),{true,false}}},
        {MarkerKind::goal,4,{.977f,-.25f,1},{42,crop(16,8,18,56),{true,true}}}
    };
    MarkerFrame frame;
    frame.build(pair,targets,VehicleSight{Camera{},1,{}, {42,crop(48,8,61,56),{true,true}}});
    texture.pResource=eye.Get();
    buffer.pResource=readback.Get();
    buffer.PlacedFootprint.Footprint={format,side,side,1,side*4};
    float color[]={16/255.f,32/255.f,120/255.f,211/255.f};
    auto capture=[&](unsigned image){
        barrier(eye.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        buffer.PlacedFootprint.Offset=image*bytes;
        cmd->CopyTextureRegion(&buffer,0,0,0,&texture,nullptr);
        barrier(eye.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
    };
    {   // the add-on's own marker, from the source to the eye pass, the way the game sees the texture
        ComPtr<ID3D12CommandQueue> direct;
        D3D12_COMMAND_QUEUE_DESC wanted{};
        HR(device->CreateCommandQueue(&wanted,IID_PPV_ARGS(&direct)));
        markertest::ProxyDevice proxy(device.Get());
        struct Eyes {
            ID3D12Device* device;
            DXGI_FORMAT format;
            markertest::ProxyDevice& proxy;
            MarkerFrame marks;
            MarkerPass pass;
            bool set{};
            bool prepareMarkers(const Pair& p,ID3D12Resource* atlas,std::span<const WorldMarker> targets){
                marks.build(p,targets);
                pass.begin(p.time);
                markertest::ProxiedResource as(atlas,proxy);
                set=pass.set(device,format,p.time,marks,atlas);
                return true;
            }
        } eyes{device.Get(),format,proxy};
        auto source=std::make_unique<nativemarker::Source>();
        source->logTo(nullptr);
        source->showTestMarker(30);
        Pair straight{77};
        for(unsigned i=0;i<2;++i){
            auto& e=straight.eye[i];
            e.optical.position.x=i?.032f:-.032f;
            e.l=e.d=-1;e.r=e.u=1;e.sampledAt=77;
        }
        CHECK(source->prepare(eyes,straight,device.Get(),direct.Get()) && eyes.set && !markerTally.refused);
        ComPtr<ID3D12Fence> idle;
        HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&idle)));
        HR(direct->Signal(idle.Get(),1));
        while(idle->GetCompletedValue()<1) Sleep(1);
        source->reset();
    }
    MarkerPass pass;
    pass.begin(42);
    CHECK(!pass.set(device.Get(),format,42,MarkerFrame{},hud.Get()));
    CHECK(!pass.set(device.Get(),format,41,frame,hud.Get()));
    CHECK(!pass.set(device.Get(),format,42,frame,upload.Get()));
    {   // In the game the texture names ReShade's device object, not ours. It is the same device all the same.
        markertest::ProxyDevice proxy(device.Get()),other(device.Get(),true);
        {
            markertest::ProxiedResource as(hud.Get(),other); // a device that does not share our private data: refused
            CHECK(!pass.set(device.Get(),format,42,frame,hud.Get()));
        }
        markertest::ProxiedResource as(hud.Get(),proxy);
        CHECK(pass.set(device.Get(),format,42,frame,hud.Get()));
        CHECK(!proxy.held() && !other.held());
    }
    CHECK(!pass.set(device.Get(),format,42,frame,hud.Get()));
    D3D12_VIEWPORT viewport{0,0,float(side),float(side),0,1};
    D3D12_RECT rect{0,0,side,side};
    cmd->RSSetViewports(1,&viewport);
    cmd->RSSetScissorRects(1,&rect);
    for(unsigned i=0;i<2;++i){
        cmd->ClearRenderTargetView(rtv,color,0,nullptr);
        CHECK(!overlay.record(cmd.Get(),rtv,side,side,atlas,frame,41,i));
        auto bad=atlas;
        bad.srv.ptr+=device->GetDescriptorHandleIncrementSize(srvDesc.Type);
        CHECK(!overlay.record(cmd.Get(),rtv,side,side,bad,frame,42,i));
        // Ring slots differ from eye indices, including a wrap.
        int slot=i?0:2;
        CHECK(!pass.draw(device.Get(),cmd.Get(),rtv,slot,i,hud.Get()));
        CHECK(pass.draw(device.Get(),cmd.Get(),rtv,slot,i,nullptr));
        CHECK(!pass.draw(device.Get(),cmd.Get(),rtv,slot,i,nullptr));
        capture(i);
    }
    pass.begin(42);
    CHECK(!pass.set(device.Get(),format,42,frame,hud.Get()));
    // Frame 43 has no marker data. Frame 44 receives a delayed frame 42.
    // Both must leave the fresh underlying scene intact for each eye.
    for(unsigned next=1;next<=2;++next){
        pass.begin(42+next);
        if(next==2) CHECK(!pass.set(device.Get(),format,44,frame,hud.Get()));
        for(unsigned i=0;i<2;++i){
            cmd->ClearRenderTargetView(rtv,color,0,nullptr);
            CHECK(!pass.draw(device.Get(),cmd.Get(),rtv,1,i,nullptr));
            capture(2*next+i);
        }
    }
    pass.begin(42);
    CHECK(!pass.set(device.Get(),format,42,frame,hud.Get()));
    MarkerFrame next;
    std::vector<Oracle> expected(2*(pairs-3));
    constexpr UINT refresh=pairs-2;
    for(unsigned n=3;n<refresh;++n){
        scenario(n,pair,next,expected.data()+2*(n-3));
        atlas.time=42+n;
        if(n==3){
            pass.begin(atlas.time);
            CHECK(!pass.draw(device.Get(),cmd.Get(),rtv,1,0,nullptr));
            CHECK(!pass.set(device.Get(),format,atlas.time,next,hud.Get()));
        }
        for(unsigned i=0;i<2;++i){
            unsigned e=i^(n&1); // also exercise right-eye-first submission
            cmd->ClearRenderTargetView(rtv,color,0,nullptr);
            CHECK(!overlay.record(cmd.Get(),rtv,side,side,atlas,frame,atlas.time,e));
            CHECK(overlay.record(cmd.Get(),rtv,side,side,atlas,next,atlas.time,e));
            capture(2*n+e);
        }
    }
    hud.Reset(); // GPU ownership is retained by the pass until slot reuse.
    HR(cmd->Close());
    ComPtr<ID3D12Fence> fence;
    HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    ID3D12CommandList* lists[]{cmd.Get()};
    queue->ExecuteCommandLists(1,lists);
    HR(queue->Signal(fence.Get(),1));
    HR(fence->SetEventOnCompletion(1,nullptr));
    HR(device->GetDeviceRemovedReason());

    // Reuse the *same* fenced SRV slots with a different atlas. At the
    // original HP coordinates any retained red indicates a stale binding.
    HR(alloc->Reset());
    HR(cmd->Reset(alloc.Get(),nullptr));
    HR(create(&hud,D3D12_HEAP_TYPE_DEFAULT,tile,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(upload->Map(0,&empty,&memory));
    std::fill_n(static_cast<Pixel*>(memory),pitch*tile,yellow);
    upload->Unmap(0,nullptr);
    D3D12_TEXTURE_COPY_LOCATION fresh{},source{};
    fresh.pResource=hud.Get();
    source.pResource=upload.Get();
    source.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    source.PlacedFootprint.Footprint={format,tile,tile,1,pitch*4};
    cmd->CopyTextureRegion(&fresh,0,0,0,&source,nullptr);
    barrier(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    cmd->RSSetViewports(1,&viewport);
    cmd->RSSetScissorRects(1,&rect);
    pair.time=42+refresh;
    targets[0].image.time=pair.time;
    next.build(pair,targets); // IDs 2-4 still have the first frame's stamp
    pass.begin(pair.time);
    CHECK(pass.set(device.Get(),format,pair.time,next,hud.Get()));
    for(unsigned i=0;i<2;++i){
        expected[2*(refresh-3)+i].paint(pair.eye[i],targets[0].point,yellow,.12,.012,true);
        cmd->ClearRenderTargetView(rtv,color,0,nullptr);
        CHECK(pass.draw(device.Get(),cmd.Get(),rtv,i?0:2,i,nullptr));
        capture(2*refresh+i);
    }
    pass.begin(0);
    pass.begin(pair.time);
    CHECK(!pass.set(device.Get(),format,pair.time,next,hud.Get()));
    for(unsigned i=0;i<2;++i){
        cmd->ClearRenderTargetView(rtv,color,0,nullptr);
        CHECK(!pass.draw(device.Get(),cmd.Get(),rtv,1,i,nullptr));
        capture(2*(refresh+1)+i);
    }
    hud.Reset();
    HR(cmd->Close());
    queue->ExecuteCommandLists(1,lists);
    HR(queue->Signal(fence.Get(),2));
    HR(fence->SetEventOnCompletion(2,nullptr));
    HR(device->GetDeviceRemovedReason());
    HR(readback->Map(0,nullptr,&memory));
    auto data=static_cast<const Pixel*>(memory);
    bool left=inspect(data,frame,0),right=inspect(data+side*side,frame,1);
    bool clean=std::all_of(data+2*side*side,data+6*side*side,[](Pixel p){return p==background;});
    for(unsigned i=0;i<expected.size();++i)
        clean=expected[i].matches(data+(i+6)*side*side,i/2+3,i%2) && clean;
    clean=clean && std::equal(data+6*side*side,data+8*side*side,data+8*side*side);
    bool saved=!preview;
    if(preview && left && right && clean){
        std::filesystem::path dir(argv[2]);
        std::filesystem::create_directories(dir);
        saved=true;
        for(unsigned n=0;n<pairs;++n) for(unsigned i=0;i<2;++i){
            auto name=std::string(cases[n])+(i?"-R.ppm":"-L.ppm");
            saved=save(dir/name,data+(2*n+i)*side*side) && saved;
        }
    }
    readback->Unmap(0,&empty);
    CHECK(left && right && clean && saved);

    // A fresh copy of a shared HUD is made after recording the two eyes.
    // The yellow icon surrounds cyan text; the other yellow icon is unknown.
    // Neither the text nor the adjacent icon may be erased, even for one frame.
    ComPtr<ID3D12Resource> original;
    HR(create(&original,D3D12_HEAP_TYPE_DEFAULT,side,D3D12_RESOURCE_STATE_RENDER_TARGET,
              D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET));
    auto srcRtv=rtv;
    srcRtv.ptr+=device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    device->CreateRenderTargetView(original.Get(),nullptr,srcRtv);
    constexpr D3D12_RECT strokes[]={{180,228,216,235},{180,253,216,260},
                                    {180,235,187,253},{209,235,216,253}};
    constexpr D3D12_RECT text{187,235,209,253},unknown{218,228,235,260};
    constexpr float clear[4]{},gold[4]{1,220/255.f,0,1},aqua[4]{0,1,1,1};
    enum class FlatCase { unknownIcon,stereo,expired,hidden,clipped,behind,ambiguous,invalid,
                          menu,interrupted,restored,conflict,fractional,badMask,wrongTile,nonfinite };
    constexpr const char* transfer[]{"unidentified","stereo","depth-lost","one-eye",
        "clipped","behind","ambiguous","invalid","menu","interrupted","restored",
        "conflict","fractional","out-of-range","wrong-tile","nonfinite"};
    static_assert(std::size(transfer)==unsigned(FlatCase::nonfinite)+1);
    // A new atlas, not the flat layer, contains the separated marker pixels.
    HR(create(&hud,D3D12_HEAP_TYPE_DEFAULT,tile,D3D12_RESOURCE_STATE_COPY_DEST));
    HR(upload->Map(0,&empty,&memory));
    std::fill_n(static_cast<Pixel*>(memory),pitch*tile,Pixel{});
    for(auto r:strokes) for(int y=r.top;y<r.bottom;++y) for(int x=r.left;x<r.right;++x)
        static_cast<Pixel*>(memory)[(y-228+8)*pitch+(x-180+12)]=yellow;
    upload->Unmap(0,nullptr);
    for(unsigned n=0;n<std::size(transfer);++n){
        using enum FlatCase;
        const auto test=FlatCase(n);
        HR(alloc->Reset());
        HR(cmd->Reset(alloc.Get(),nullptr));
        if(!n){
            fresh.pResource=hud.Get();
            cmd->CopyTextureRegion(&fresh,0,0,0,&source,nullptr);
            barrier(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            cmd->ClearRenderTargetView(srcRtv,clear,0,nullptr);
            cmd->ClearRenderTargetView(srcRtv,gold,UINT(std::size(strokes)),strokes);
            cmd->ClearRenderTargetView(srcRtv,gold,1,&unknown);
            cmd->ClearRenderTargetView(srcRtv,aqua,1,&text);
            barrier(original.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
        }
        cmd->RSSetViewports(1,&viewport);
        cmd->RSSetScissorRects(1,&rect);
        pair.time=100+n;
        MarkerHud flat{pair.time,original.Get(),side,side,test!=menu};
        Rect tileUV=crop(12,8,48,40);
        if(test==fractional) tileUV.left+=.2f/tile;
        WorldMarker known{MarkerKind::goal,10,{.2f,.05f,1},{pair.time,tileUV,{true,test!=hidden}}};
        WorldMarker other{MarkerKind::goal,11,{-.3f,0,1},{pair.time,tileUV,{true,true}}};
        if(test==clipped) known.point.x=.977f;
        if(test==behind) known.point.z=-1;
        next.build(pair,std::array{known,other});
        MarkerInk proof{known.kind,known.id,tileUV,pair.time-(test==expired),
                        test==invalid?0.f:1.f,test!=unknownIcon,strokes};
        constexpr D3D12_RECT invalidRects[]{strokes[0],{1,1,513,4}};
        if(test==badMask) proof.pixels=invalidRects;
        if(test==wrongTile) proof.tile=crop(16,8,48,40);
        if(test==nonfinite) proof.depth=std::numeric_limits<float>::quiet_NaN();
        std::array proofs{proof,proof};
        if(test==conflict){
            proofs[1].id=other.id;
            proofs[1].exclusive=false;
            proofs[1].pixels=std::span(strokes).last(1);
        }
        const bool accepted=test==stereo || test==interrupted || test==restored;
        const bool moved=accepted && test!=interrupted;
        pass.begin(pair.time);
        CHECK(pass.setFromHud(device.Get(),format,next,hud.Get(),flat,
                              std::span(proofs).first(test==ambiguous || test==conflict?2:1))==accepted);
        for(unsigned e=0;e<2;++e){
            cmd->ClearRenderTargetView(rtv,color,0,nullptr);
            if(!e || test!=interrupted)
                CHECK(pass.draw(device.Get(),cmd.Get(),rtv,int(e),e,nullptr)==accepted);
            if(!e) CHECK(!pass.suppressFlat(cmd.Get(),eye.Get(),rtv,flat));
            capture(e);
        }
        barrier(eye.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_DEST);
        cmd->CopyResource(eye.Get(),original.Get());
        barrier(eye.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET);
        auto stale=flat;
        --stale.time;
        CHECK(!pass.suppressFlat(cmd.Get(),eye.Get(),rtv,stale));
        CHECK(!pass.suppressFlat(cmd.Get(),original.Get(),srcRtv,flat));
        CHECK(pass.suppressFlat(cmd.Get(),eye.Get(),rtv,flat)==moved);
        CHECK(!pass.suppressFlat(cmd.Get(),eye.Get(),rtv,flat));
        capture(2);
        auto untouched=texture;
        untouched.pResource=original.Get();
        buffer.PlacedFootprint.Offset=3*bytes;
        cmd->CopyTextureRegion(&buffer,0,0,0,&untouched,nullptr);
        HR(cmd->Close());
        queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),3+n));
        HR(fence->SetEventOnCompletion(3+n,nullptr));
        HR(device->GetDeviceRemovedReason());
        HR(readback->Map(0,nullptr,&memory));
        data=static_cast<const Pixel*>(memory);
        for(unsigned e=0;e<2;++e){
            // Independently integrate the 36 x 32 ring's bilinear coverage.
            // The cyan interior on the plane must never enter the atlas.
            double cx=256*(1.2+(e?-.032:.032)),cy=256*.95,span=256*.036;
            auto ramp=[](double v){return std::clamp(v,0.,1.);};
            for(unsigned y=0;y<side;++y) for(unsigned x=0;x<side;++x){
                double u=.5+(x+.5-cx)/span,v=.5+(y+.5-cy)/span;
                Pixel got=data[e*side*side+y*side+x];
                if(!accepted || (e && test==interrupted) || u<0 || u>=1 || v<0 || v>=1){
                    CHECK(got==background);
                    continue;
                }
                // The drawn pixel is the mean of four bilinear reads a quarter of its size (in texels) from its centre.
                const double du=9/span,dv=8/span;
                double hole=0;
                for(double su:{-du,du}) for(double sv:{-dv,dv}){
                    const double tx=std::clamp(36*u+su,.5,35.5),ty=std::clamp(32*v+sv,.5,31.5);
                    hole+=.25*ramp(tx-6.5)*ramp(29.5-tx)*ramp(ty-6.5)*ramp(25.5-ty);
                }
                CHECK(std::abs(got.r-std::lerp(255.,16.,hole))<2 &&
                      std::abs(got.g-std::lerp(220.,32.,hole))<2 &&
                      std::abs(got.b-120*hole)<2 && got.a==background.a);
            }
        }
        for(int y=0;y<int(side);++y) for(int x=0;x<int(side);++x){
            auto inside=[&](D3D12_RECT r){return r.left<=x && x<r.right && r.top<=y && y<r.bottom;};
            bool icon=std::any_of(std::begin(strokes),std::end(strokes),inside);
            Pixel pixel=inside(text)?cyan:inside(unknown)||icon?yellow:Pixel{};
            CHECK(data[3*side*side+y*side+x]==pixel);
            if(moved && icon) pixel={};
            CHECK(data[2*side*side+y*side+x]==pixel);
        }
        if(preview && (n<=3 || test==restored || test==conflict)){
            for(unsigned j=0;j<3;++j){
                auto name=std::string("flat-")+transfer[n]+(j==0?"-L.ppm":j==1?"-R.ppm":"-hud.ppm");
                CHECK(save(std::filesystem::path(argv[2])/name,data+j*side*side));
            }
        }
        readback->Unmap(0,&empty);
    }
    // Dedicated widget source. No HUD pixels, flat masks or inferred anchors.
    CHECK(marker_test::rejectCases(device.Get(),hud.Get(),eye.Get()));
    CHECK(lockRejections(hud.Get()));
    marker_test::Display sourceDisplay{device.Get()};
    constexpr const char* streams[]{"active","one-eye","edge","wrong-target","stale","flat","resume",
                                    "enemy-lock","lock-left","lock-hidden","lock-additive"};
    constexpr D3D12_RECT lockTile{40,30,60,50};
    // Draw 94 exhibited a colour contribution without an alpha change.
    // ONE / INV_SRC_ALPHA must retain this light, including UNORM saturation.
    constexpr D3D12_RECT additiveTile{40,5,60,25};
    constexpr Pixel additive{64,96,224,0};
    constexpr Vec lockPoint{-.15f,-.045f,1};
    for(unsigned n=0;n<std::size(streams);++n){
        HR(alloc->Reset());
        HR(cmd->Reset(alloc.Get(),nullptr));
        if(!n){
            HR(upload->Map(0,&empty,&memory));
            auto dst=static_cast<Pixel*>(memory);
            std::fill_n(dst,pitch*tile,Pixel{255,0,255,255});
            marker_test::Packet sample(hud.Get(),500);
            Pixel colours[]={red,green,yellow};
            for(int i=0;i<3;++i){
                auto area=sample.layers[i].texels;
                for(int y=area.top;y<area.bottom;++y) for(int x=area.left;x<area.right;++x)
                    dst[y*pitch+x]=colours[i];
            }
            for(int y=lockTile.top;y<lockTile.bottom;++y) for(int x=lockTile.left;x<lockTile.right;++x)
                dst[y*pitch+x]=cyan;
            for(int y=additiveTile.top;y<additiveTile.bottom;++y) for(int x=additiveTile.left;x<additiveTile.right;++x)
                dst[y*pitch+x]=additive;
            upload->Unmap(0,nullptr);
            barrier(hud.Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyTextureRegion(&fresh,0,0,0,&source,nullptr);
            barrier(hud.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
        cmd->RSSetViewports(1,&viewport);
        cmd->RSSetScissorRects(1,&rect);
        pair.time=500+n;
        markerSources.open(pair.time);
        CHECK(AC6VRWorldMarkerTicketV1()==pair.time && !AC6VRSubmitWorldMarkersV1(nullptr));
        marker_test::Packet input(hud.Get(),pair.time-(n==4));
        if(n==1){input.points[2].visible=input.points[1].visible=1;input.points[0].visible=2;}
        if(n==2) input.points[0].point={.977f,.05f,1};
        if(n==3) input.points[0].key.target=51;
        if(n==5) input.layers[1].proof&=~MarkerLayer::removedFromHud;
        // The lock is a fourth widget with its own exact tile and instance key.
        // Occluding it in one or both eyes must not hide HP, distance or goal.
        std::array<MarkerLayer,4> layers{};
        std::array<MarkerAnchor,4> anchors{};
        if(n>=7){
            std::copy_n(input.layers,3,layers.begin());
            std::copy_n(input.points,3,anchors.begin());
            layers[3]={{input.batch.stamp,10,51,MarkerKind::enemyLock},n==10?additiveTile:lockTile,MarkerLayer::isolated};
            anchors[3]={layers[3].key,lockPoint,n==9?0u:n==8?1u:3u};
            std::swap(anchors[3],anchors[0]);
            input.batch.count=4;input.batch.layers=layers.data();input.batch.anchors=anchors.data();
        }
        const bool ok=n<3 || n>=6;
        CHECK(bool(AC6VRSubmitWorldMarkersV1(&input.batch))==ok);
        CHECK(!AC6VRSubmitWorldMarkersV1(&input.batch));
        input.points[0].point.z=-1; // The submission must own a copy.
        CHECK(markerSources.prepare(sourceDisplay,pair,device.Get(),eye.Get(),original.Get(),nullptr)==ok);
        CHECK(!AC6VRWorldMarkerTicketV1());
        CHECK(!markerSources.prepare(sourceDisplay,pair,device.Get(),eye.Get(),original.Get(),nullptr));
        Oracle verify[2];
        for(unsigned e=0;e<2;++e){
            if(ok && (n!=1 || e==0)){
                verify[e].paint(pair.eye[e],{-.15f,.09f,1},red,.12,.012,true);
                verify[e].paint(pair.eye[e],{-.15f,.03f,1},yellow,.080,.024,false);
            }
            if(ok && (n!=1 || e==1))
                verify[e].paint(pair.eye[e],n==2?Vec{.977f,.05f,1}:Vec{.25f,.05f,2},green,.036,.036,false);
            if(n==7 || (n==8 && !e))
                verify[e].paint(pair.eye[e],lockPoint,cyan,.060,.060,false);
            if(n==10) verify[e].paint(pair.eye[e],lockPoint,additive,.060,.060,false);
            cmd->ClearRenderTargetView(rtv,color,0,nullptr);
            if(!ok && !e) sourceDisplay.pass.begin(pair.time);
            CHECK(sourceDisplay.pass.draw(device.Get(),cmd.Get(),rtv,int(e),e,nullptr)==ok);
            CHECK(!sourceDisplay.pass.draw(device.Get(),cmd.Get(),rtv,int(e),e,nullptr));
            capture(e);
        }
        HR(cmd->Close());
        queue->ExecuteCommandLists(1,lists);
        HR(queue->Signal(fence.Get(),100+n));
        HR(fence->SetEventOnCompletion(100+n,nullptr));
        HR(device->GetDeviceRemovedReason());
        HR(readback->Map(0,nullptr,&memory));
        for(unsigned e=0;e<2;++e){
            data=static_cast<const Pixel*>(memory)+e*side*side;
            CHECK(verify[e].matches(data,n,e));
            if(preview){
                auto name=std::string("source-")+streams[n]+(e?"-R.ppm":"-L.ppm");
                CHECK(save(std::filesystem::path(argv[2])/name,data));
            }
        }
        readback->Unmap(0,&empty);
    }
    std::cout<<"Dedicated AC6VRSubmitWorldMarkersV1: 11 WARP stereo pairs and rejection cases OK\n";
    std::cout<<std::size(transfer)<<" shared HUD cases: paired transfer, recovery and source preservation OK\n";
    std::cout<<"WARP marker overlay: "<<pairs<<" stereo pairs, depth order, all edges, "
                "occlusion swaps, stale input, disappearance and asymmetric FOV OK\n";
}
