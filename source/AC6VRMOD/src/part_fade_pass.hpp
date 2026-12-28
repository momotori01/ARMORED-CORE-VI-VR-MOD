#pragma once
// Draws what part_fade.hpp decides into the picture of one eye, before the markers, the monitor and the cabin.
//
// Kept from the last picture before the change: its colours and its depth. From the depth every pixel is a place, and a place
// on the own AC stands still against the seat while the world stands still against the world. So nothing has to be known about
// the shape of a part: what the kept picture shows and the new one shows neither at the same place of the seat nor at the same
// place of the world is what went, and the other way round what came. The weapons, the arms behind a head and the ground are
// told apart that way, in both eyes by themselves.
//   leaving  the kept part is drawn on, where the pilot now has it, until the band has passed. Behind it is the new picture.
//   coming   the kept background is drawn over the part, turned and moved as the world has, until the band has passed.
// The band is made of cells that are cut by the direction from the resting eye to the place on the part: the same cells in both
// eyes, on the surface of the part, and still while the head moves. Every cell goes once. Nothing flashes.
#include "part_fade.hpp"
#include "shader_cache.hpp"
#include "stereo.hpp"
#include "log.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstring>

namespace ac6 {
class PartFadePass {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots=3,views=5,eyes=2;
    static constexpr UINT64 rest=10000;                          // ms without use until the textures go
    struct Shot { float axis[2][4][4]{},frustum[4]{},warp[3][4]{}; };  // [0] against the seat, [1] against the world
    struct Block { Shot now,then,after; float run[4]{},span[4]{},pixel[4]{}; };
    static constexpr UINT blockBytes=(sizeof(Block)+255)&~255u;
    static_assert(sizeof(Shot)==192 && sizeof(Block)==624);
    struct Kept {
        Ptr<ID3D12Resource> colour,depth,after,first;
        Shot shot,late;
        Vec world{},lateWorld{};                                 // where the eye was
        bool held{};                                             // `after` (what comes: `first`) has the depth of a picture since the change
    } kept[eyes];
    Ptr<ID3D12RootSignature> signature;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Resource> constants;
    ID3D12Resource* current[eyes]{};                             // what the fourth view of an eye shows
    char* mapped{};
    UINT step{};
    uint64_t used{};
    bool failed{};

    static constexpr char shader[]=R"(
struct Shot { float4 axis[2][4]; float4 frustum; float4 warp[3]; };
cbuffer Fade:register(b0){ Shot now,then,after; float4 run,span,pixel; };  // run: progress, leaving, encoded, no part beyond. span: near, far, band, jitter. pixel.zw: no part here, half width and top
Texture2D<float4> thenColour:register(t0);
Texture2D<float> thenDepth:register(t1);
Texture2D<float> afterDepth:register(t2);
Texture2D<float4> nowColour:register(t3);
Texture2D<float> firstDepth:register(t4);      // while something comes: the depth of the first picture with it, seen by `after`
SamplerState smooth:register(s0);
static const float3 eyePoint=float3(0,1.05,-.28),middle=float3(0,.9,-.2);

float4 vs(uint id:SV_VertexID,out float2 uv:TEXCOORD0):SV_Position {
    uv=float2((id<<1)&2,id&2);
    return float4(uv*float2(2,-2)+float2(-1,1),0,1);
}
float3 ray(Shot e,int f,float2 uv){
    return e.axis[f][2].xyz+lerp(e.frustum.x,e.frustum.y,uv.x)*e.axis[f][0].xyz+lerp(e.frustum.z,e.frustum.w,uv.y)*e.axis[f][1].xyz;
}
float2 project(Shot e,int f,float3 p,out float z){
    float3 d=p-e.axis[f][3].xyz;
    z=dot(d,e.axis[f][2].xyz);
    float2 at=float2(dot(d,e.axis[f][0].xyz),dot(d,e.axis[f][1].xyz))/max(z,.01);
    return float2((at.x-e.frustum.x)/(e.frustum.y-e.frustum.x),(at.y-e.frustum.z)/(e.frustum.w-e.frustum.z));
}
// How far along ray() the picture is. The depth is near/distance, along the axis of the game's camera (Eye::warp).
float distant(Texture2D<float> depth,Shot e,float2 uv){
    float3 h=e.warp[0].xyz+uv.x*e.warp[1].xyz+uv.y*e.warp[2].xyz;
    uint w,t;
    depth.GetDimensions(w,t);
    float d=depth.Load(int3(clamp(int2(h.xy/h.z*float2(w,t)),0,int2(w,t)-1),0));
    return e.warp[0].w/(max(d,1e-6)*h.z);
}
bool inside(float2 uv){ return all(uv>=0) && all(uv<=1); }
bool same(float a,float b){ return abs(a-b)<.1*b+.05; }
float3 surface(Shot e,int f,float2 uv,float far){ return e.axis[f][3].xyz+ray(e,f,uv)*far; }
// The nearest of five places a pixel apart: an edge does not lie on the same pixel in two pictures.
float nearest(Texture2D<float> depth,Shot e,float2 uv){
    float m=distant(depth,e,uv);
    [unroll] for(int i=0;i<4;++i) m=min(m,distant(depth,e,saturate(uv+(i<2?float2(i*2-1,0):float2(0,i*2-5))*pixel.xy)));
    return m;
}
// Does what a picture shows there stand against the seat, a part that is in the other picture too? The ground under a climb
// is not that still.
bool still(Shot e,float2 at,float far,Texture2D<float> own,Shot o,float most){
    float z;
    float2 back=project(o,0,surface(e,0,at,far),z);
    return z>0 && inside(back) && abs(distant(own,o,back)-z)<most*z+.02;
}
// What one picture shows at `seat` (against the seat) and `world`, is it in the other one as well?
// It stands against the seat, or something is before it now; or it stands in the world. A thing there that stands against
// the seat itself, a weapon under which the arm has come to lie, is no sign of the world.
bool known(Texture2D<float> depth,Shot e,Texture2D<float> own,Shot o,float3 seat,float3 world){
    float z;
    float2 at=project(e,0,seat,z);
    if(!inside(at)) return true;
    float far=nearest(depth,e,at);
    if(far<=z*1.1+.05) return true;
    bool close=far<=z*1.6+.05;
    at=project(e,1,world,z);
    // The world has carried it out of the picture or behind something: then it is the ground below, unless there is much
    // more behind it.
    if(z<=0 || !inside(at)) return close;
    far=distant(depth,e,at);
    if(!same(far,z)) return close && far<z;
    return !still(e,at,far,own,o,.03);
}
// Where the kept picture has what this eye sees along r, standing still in frame f; off: by how much it was missed.
float3 find(int f,float3 r,float start,out float2 uv,out float far,out float off){
    float t=start,z;
    float3 p=0;
    [unroll] for(int i=0;i<4;++i){
        uv=saturate(project(then,f,now.axis[f][3].xyz+r*t,z));
        far=distant(thenDepth,then,uv);
        p=surface(then,f,uv,far);
        t=max(dot(p-now.axis[f][3].xyz,r)/dot(r,r),.05);
    }
    float3 past=p-now.axis[f][3].xyz-r*t;
    off=length(past)/t;
    return p;
}
// Is what the kept picture shows there another part of the AC? Close to the core it is; farther out, where a weapon ends, if
// it is at the same place of the seat now, or under what has come. The ground under the feet is not in reach.
bool mine(float2 uv,float far){
    float3 p=surface(then,0,uv,far);
    float reach=length(p-middle);
    if(p.y<-5.5 || reach>9.5) return false;
    if(reach<6.5) return true;
    float z;
    float2 back=project(now,0,p,z);
    return z>0 && inside(back) && distant(afterDepth,now,back)<1.1*z+.05;
}
// Not on the very edge of another part: its colour is there, but the depth of what is behind it.
float2 clear(float2 uv){
    if(!mine(uv,nearest(thenDepth,then,uv))) return uv;
    [unroll] for(int i=0;i<8;++i){
        float2 by=saturate(uv+float2(i&1?1:-1,i&2?1:-1)*(i&4?6:3)*pixel.xy);
        if(!mine(by,nearest(thenDepth,then,by))) return by;
    }
    return uv;
}
// The kept picture behind the part at `from`: another part of the AC, or else the first surface of the world that the ray
// goes into from the front.
float2 background(float2 at,float from){
    float2 uv;
    float t=from,before=from,far,off;
    float3 p=find(0,ray(now,0,at),1000,uv,far,off);
    if(off<.03 && mine(uv,far) && dot(p-now.axis[0][3].xyz,now.axis[0][2].xyz)>from*1.02) return uv;
    float3 r=ray(now,1,at);
    bool front=false;
    [loop] for(int i=0;i<28;++i){
        float z;
        uv=project(then,1,now.axis[1][3].xyz+r*t,z);
        far=distant(thenDepth,then,uv);
        bool here=z<=0 || !inside(uv) || z<far || mine(uv,far);
        if(front && !here){
            float a=before,b=t;
            [unroll] for(int k=0;k<5;++k){
                float m=.5*(a+b);
                uv=saturate(project(then,1,now.axis[1][3].xyz+r*m,z));
                far=distant(thenDepth,then,uv);
                if(z<far || mine(uv,far)) a=m; else b=m;
            }
            uv=saturate(project(then,1,now.axis[1][3].xyz+r*b,z));
            // Else it went behind something that stands before it.
            if(abs(z-distant(thenDepth,then,uv))<.12*z+.1) return clear(uv);
        }
        front=here;before=t;
        t*=1.24;
    }
    return clear(saturate(uv));
}
// Only the weapons reach this far. A wall that flies past may be as near, and the kept picture knows nothing of it: it was outside
// its edge, or behind something. Then it is no part, and shown at once: better a weapon without the band than the band on a wall.
bool passing(float3 seat,float3 world){
    float z;
    float2 at=project(then,1,world,z);
    if(z<=0 || !inside(at)) return true;
    // Has it come to this place of the seat since the change? What moves with the arm a little has not.
    at=project(after,0,seat,z);
    if(z<=0 || !inside(at)) return true;
    float m=distant(firstDepth,after,at);
    [unroll] for(int i=0;i<8;++i) m=min(m,distant(firstDepth,after,saturate(at+float2(i&1?1:-1,i&2?1:-1)*(i&4?.02:.008))));
    return m>z*1.08+.1;
}
float noise(float2 v){
    float3 p=frac(float3(v.xyx)*.1031);
    p+=dot(p,p.yzx+33.33);
    return frac((p.x+p.y)*p.z);
}
float3 plain(float3 c){ return run.z>.5?pow(max(c,0),2.2):c; }
float4 out4(float3 c){ return float4(run.z>.5?pow(max(c,0),1/2.2):c,1); }
float4 ps(float4 clip:SV_Position,float2 uv:TEXCOORD0):SV_Target {
    bool leaving=run.y>.5;
    float2 at;
    float far,z;
    float3 place;
    float2 behind=0;
    if(leaving){
        float off;
        place=find(0,ray(now,0,uv),1000,at,far,off);
        if(off>.02){
            // Past an edge of something near: from its own distance.
            float2 other;
            float far2,off2;
            float3 place2=find(0,ray(now,0,uv),2.5,other,far2,off2);
            if(off2<off){place=place2;at=other;far=far2;off=off2;}
        }
        // Lost it: a place that this eye sees and the kept picture did not.
        if(off>.03 || length(place-middle)>run.w) discard;
        if(known(afterDepth,after,thenDepth,then,place,surface(then,1,at,far))) discard;
    }else{
        far=nearest(afterDepth,now,uv);                 // with its edge
        place=surface(now,0,uv,far);
        float reach=length(place-middle);
        if(reach>run.w || (reach>4.5 && (pixel.z>0 || place.y>-2.5 || length(place.xz)>5) && passing(place,surface(now,1,uv,far)))) discard;
        if(known(thenDepth,then,afterDepth,now,place,surface(now,1,uv,far))) discard;
        behind=background(uv,far);
        at=uv;
    }
    if(abs(place.x)<pixel.z && place.y<pixel.w) discard;    // a leg that walks is no arm
    // The band: from the far end of the part to the core.
    float order=saturate((span.y-length(place-middle))/(span.y-span.x));
    float3 dir=place-eyePoint,size=abs(dir);
    // The faces of a cube about the eye: rows lie level on all but the floor.
    float3 grid=size.y>max(size.x,size.z)?float3(dir.xz/size.y,1):size.x>size.z?float3(dir.zy/size.x,dir.x<0?2:4):float3(dir.xy/size.z,3);
    float2 wide=floor(grid.xy/float2(.10,.045))+grid.z*97,fine=floor(grid.xy/float2(.034,.0095))+grid.z*131;
    float progress=leaving?run.x:1-run.x;
    float age=(progress*(1+span.z+span.w)-order-span.w*noise(wide))/span.z;
    float3 other=plain(thenColour.SampleLevel(smooth,behind,0).rgb);
    if(age<=0){ if(!leaving) discard; return out4(plain(thenColour.SampleLevel(smooth,at,0).rgb)); }
    if(age>=1 || noise(fine+3)<smoothstep(.05,1,age)){ if(leaving) discard; return out4(other); }
    float slip=(noise(float2(floor(grid.y/.019),grid.z+5))-.5)*.10*age*step(.35,noise(wide+11));
    at.x=saturate(at.x+slip/(now.frustum.y-now.frustum.x));
    float3 c=plain(leaving?thenColour.SampleLevel(smooth,at,0).rgb:nowColour.SampleLevel(smooth,at,0).rgb);
    float light=dot(c,float3(.21,.72,.07));
    c=lerp(c,light*float3(.50,.95,1.15)+float3(.003,.018,.026),.8*smoothstep(0,.2,age));
    c*=.82+.18*step(.5,frac(grid.y/.0095*.5));
    c+=float3(.010,.070,.090)*step(.62,noise(fine+17))*(1-smoothstep(.15,.6,age));
    return out4(c);
}
)";
    static void axes(float (&to)[4][4],const Camera& c,Vec at){
        for(const auto& [i,v]:{std::pair{0,c.right},{1,c.up},{2,c.forward},{3,at}}) std::memcpy(to[i],&v,12);
    }
    static Shot shot(const Eye& e,float nearest,float columns,float rows){
        Shot s;
        axes(s.axis[0],e.cabin,plus(scale(e.cabin.position,e.units),{0,1.05f,-.28f}));   // controls.hpp, eyePoint; in the metres of the depth
        axes(s.axis[1],e.optical,{});
        const float f[]{e.l,e.r,e.u,e.d};
        std::memcpy(s.frustum,f,sizeof(f));
        for(int i=0;i<3;++i){
            s.warp[i][0]=e.warp[size_t(i)*4]*columns;s.warp[i][1]=e.warp[size_t(i)*4+1]*rows;s.warp[i][2]=e.warp[size_t(i)*4+2];
        }
        s.warp[0][3]=nearest;
        return s;
    }
    static Shot from(Shot s,Vec world,Vec now){
        const auto d=minus(world,now);
        std::memcpy(s.axis[1][3],&d,12);
        return s;
    }
    static bool texture(ID3D12Device* d,D3D12_RESOURCE_DESC desc,Ptr<ID3D12Resource>& out){
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        desc.Alignment=0;desc.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;desc.Flags=D3D12_RESOURCE_FLAG_NONE;
        return SUCCEEDED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
            nullptr,IID_PPV_ARGS(&out)));
    }
    void view(ID3D12Device* d,unsigned eye,UINT which,ID3D12Resource* r,DXGI_FORMAT f){
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format=f;
        v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Texture2D.MipLevels=1;
        auto to=heap->GetCPUDescriptorHandleForHeapStart();
        to.ptr+=SIZE_T(eye*views+which)*step;
        d->CreateShaderResourceView(r,&v,to);
    }
    // Copies of whole pictures; `to` is one of ours, at rest for the pixel shader.
    static void copy(ID3D12GraphicsCommandList* l,ID3D12Resource* to,ID3D12Resource* from,D3D12_RESOURCE_STATES at){
        D3D12_RESOURCE_BARRIER b[2]{};
        b[0].Transition={to,0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
        b[1].Transition={from,0,at,D3D12_RESOURCE_STATE_COPY_SOURCE};
        l->ResourceBarrier(2,b);
        l->CopyResource(to,from);
        for(auto& x:b) std::swap(x.Transition.StateBefore,x.Transition.StateAfter);
        l->ResourceBarrier(2,b);
    }
    static bool alike(ID3D12Resource* a,ID3D12Resource* b){
        const auto x=a->GetDesc(),y=b->GetDesc();
        return x.Width==y.Width && x.Height==y.Height && x.Format==y.Format;
    }
public:
    // The eye's picture is the bound render target; the depth rests in COPY_DEST (scene_depth.hpp).
    struct Picture {
        ID3D12Resource* colour{};
        ID3D12Resource* depth{};
        float nearest{},columns{1},rows{1};
        const Eye* eye{};
        [[nodiscard]] bool usable() const { return colour && depth && nearest>0 && eye; }
    };
    bool open(ID3D12Device* d,DXGI_FORMAT format){
        if(pipeline) return true;
        if(failed) return false;
        failed=true;
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,views,0,0,0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        params[0].ShaderVisibility=params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={1,&range};
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC root{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,error,vs,ps;
        if(FAILED(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&signature)))) return false;
        if(FAILED(shadercache::compile(shader,sizeof(shader)-1,"part fade","vs","vs_5_0",0,&vs,&error)) ||
           FAILED(shadercache::compile(shader,sizeof(shader)-1,"part fade","ps","ps_5_0",0,&ps,&error))){
            LOGE("Part fade shader: %s",error?static_cast<char*>(error->GetBufferPointer()):"error");
            return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=signature.Get();
        p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.SampleMask=UINT_MAX;
        p.SampleDesc.Count=p.NumRenderTargets=1;
        p.RTVFormats[0]=format;
        D3D12_DESCRIPTOR_HEAP_DESC table{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,eyes*views,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        D3D12_HEAP_PROPERTIES up{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC b{};
        b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width=UINT64(blockBytes)*slots;b.Height=1;
        b.DepthOrArraySize=b.MipLevels=1;
        b.SampleDesc.Count=1;
        b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        D3D12_RANGE none{};
        if(FAILED(d->CreateDescriptorHeap(&table,IID_PPV_ARGS(&heap))) ||
           FAILED(d->CreateCommittedResource(&up,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&constants))) ||
           FAILED(constants->Map(0,&none,reinterpret_cast<void**>(&mapped))) ||
           FAILED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)))) return false;
        step=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        colourFormat=format;
        failed=false;
        return true;
    }
    // Once per eye that is drawn, in every picture: the textures of a change long past go.
    // The copy of the picture (`picture` of draw) is made anew: another one may lie at the same address.
    void anew(){for(auto& c:current) c=nullptr;}
    void idle(uint64_t now){
        if(!used || now-used<rest) return;
        for(auto& k:kept) k={};
        used=0;
    }
    // Keeps this eye's picture and depth. False: nothing was recorded, and the parts will change without a band.
    bool keep(ID3D12Device* d,ID3D12GraphicsCommandList* l,unsigned index,const Picture& now,uint64_t ms){
        if(!pipeline || index>=eyes || !now.usable()) return false;
        auto& k=kept[index];
        if(!k.colour || !alike(k.colour.Get(),now.colour) || !alike(k.depth.Get(),now.depth)){
            // Another size within the last seconds: a list in flight may still read the old ones.
            if(k.colour) return false;
            Kept next;
            if(!texture(d,now.colour->GetDesc(),next.colour) || !texture(d,now.depth->GetDesc(),next.depth) ||
               !texture(d,now.depth->GetDesc(),next.after) || !texture(d,now.depth->GetDesc(),next.first)) return false;
            k=std::move(next);
            view(d,index,0,k.colour.Get(),colourFormat);
            view(d,index,1,k.depth.Get(),DXGI_FORMAT_R32_FLOAT);
            view(d,index,2,k.after.Get(),DXGI_FORMAT_R32_FLOAT);
            view(d,index,3,nullptr,colourFormat);
            view(d,index,4,k.first.Get(),DXGI_FORMAT_R32_FLOAT);
            current[index]=nullptr;
        }
        used=ms;
        copy(l,k.colour.Get(),now.colour,D3D12_RESOURCE_STATE_RENDER_TARGET);
        copy(l,k.depth.Get(),now.depth,D3D12_RESOURCE_STATE_COPY_DEST);
        k.shot=shot(*now.eye,now.nearest,now.columns,now.rows);
        k.world=now.eye->optical.position;
        k.held=false;
        return true;
    }
    // `picture`: a copy of the eye's picture of now for the pixel shader; only a part that comes needs it. Leaves its own
    // pipeline and heap bound, and the target that was.
    bool draw(ID3D12Device* d,ID3D12GraphicsCommandList* l,D3D12_CPU_DESCRIPTOR_HANDLE rtv,int slot,unsigned index,
              const partfade::Fade::Step& s,const Picture& now,ID3D12Resource* picture,bool encoded,uint64_t ms){
        if(!pipeline || index>=eyes || slot<0 || slot>=int(slots) || !now.usable() || !kept[index].colour ||
           !alike(kept[index].depth.Get(),now.depth) || (!s.leaving && !picture)) return false;
        auto& k=kept[index];
        used=ms;
        // What went is told from the first pictures after the change; later the world has moved on.
        // What comes is in the picture at the latest one after the band has begun.
        if(!s.leaving) copy(l,k.after.Get(),now.depth,D3D12_RESOURCE_STATE_COPY_DEST);
        if(!k.held || s.progress<(s.leaving?.12f:.04f)){
            copy(l,s.leaving?k.after.Get():k.first.Get(),now.depth,D3D12_RESOURCE_STATE_COPY_DEST);
            k.late=shot(*now.eye,now.nearest,now.columns,now.rows);
            k.lateWorld=now.eye->optical.position;
            k.held=true;
        }
        if(picture && current[index]!=picture){
            view(d,index,3,picture,colourFormat);
            current[index]=picture;
        }
        const Vec here=now.eye->optical.position;
        Block b{shot(*now.eye,now.nearest,now.columns,now.rows),from(k.shot,k.world,here),from(k.late,k.lateWorld,here)};
        const float run[]{std::clamp(s.progress,0.f,1.f),s.leaving?1.f:0.f,encoded?1.f:0.f,0.f};
        std::memcpy(b.run,run,sizeof(run));
        // From the middle of the core, in metres: where a part begins, where most of them end, and where the longest does.
        constexpr struct { unsigned part; float nearest,farthest,limit; } spans[]={
            {partfade::Head,.5f,1.9f,3.5f},{partfade::Arms,1.f,4.2f,6.f},{partfade::Legs,.9f,6.f,10.f},{partfade::Weapons,1.2f,6.5f,12.f}};
        b.span[0]=100;
        for(const auto& p:spans) if(s.parts&p.part){
            b.span[0]=std::min(b.span[0],p.nearest);b.span[1]=std::max(b.span[1],p.farthest);b.run[3]=std::max(b.run[3],p.limit);
        }
        if(s.leaving && s.parts==partfade::Legs) b.span[1]=2.6f;          // from the seat only the thighs are seen: the band does not begin at the feet
        if(b.span[1]<=b.span[0]) return false;
        b.span[2]=.34f;b.span[3]=.16f;
        const auto size=now.colour->GetDesc();
        b.pixel[0]=1/float(size.Width);b.pixel[1]=1/float(size.Height);
        b.pixel[2]=s.parts&partfade::Legs?0.f:1.6f;b.pixel[3]=-.2f;
        std::memcpy(mapped+size_t(slot)*blockBytes,&b,sizeof(b));
        l->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
        l->SetPipelineState(pipeline.Get());
        l->SetGraphicsRootSignature(signature.Get());
        ID3D12DescriptorHeap* heaps[]={heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        l->SetGraphicsRootConstantBufferView(0,constants->GetGPUVirtualAddress()+UINT64(slot)*blockBytes);
        auto table=heap->GetGPUDescriptorHandleForHeapStart();
        table.ptr+=UINT64(index*views)*step;
        l->SetGraphicsRootDescriptorTable(1,table);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        l->DrawInstanced(3,1,0,0);
        return true;
    }
private:
    DXGI_FORMAT colourFormat{};
};
} // namespace ac6
