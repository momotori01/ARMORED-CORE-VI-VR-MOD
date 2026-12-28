#pragma once
#include "near_field.hpp"
#include <cstdio>
#include <d3d12.h>
#include <wrl/client.h>

// The shade of the cabin for its pixel shader. Three functions, all 1 without the file or with another cabin:
//   float outsideShare(float3 pos,float3 n)  how much of the monitor a surface at pos facing n sees, weighted by the
//                                            cosine: the pedals, the back of the panel, the wells beside the seat
//   float nearShade(float3 pos,float3 n)     what the coarse picture behind outsideShare misses close to an edge. To be
//                                            multiplied with it: the two together follow the traced value
//   float lampShade(float3 pos,float3 dir)   the soft shadow of a broad light in the direction dir (unit length)
// Call nearPart(part, seat shift, stick slopes) first. pos is v.pos, n faces the eye. Registers t6, t7, s1.
// Order: open() after the parts are numbered and before the covers of the core, shader(), views(), copy() each frame,
// resend() when the list was not submitted.
namespace ac6 {
class CockpitNear {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    struct Picture {Ptr<ID3D12Resource> texture,upload; D3D12_PLACED_SUBRESOURCE_FOOTPRINT foot{}; DXGI_FORMAT format{};} pictures[2];
    NearField::Header head{};
    uint32_t across[2]{},depth{};
    bool made{},sent{},settled{};
    Vec barLow=NearField::stickLow,barHigh=NearField::stickHigh;
    float barRadius=NearField::stickRadius;
    static std::string number(float v){char s[32];std::snprintf(s,sizeof(s),"%.6g",double(v));std::string r=s;return r.find_first_of(".e")==std::string::npos?r+".":r;}
    static std::string three(float x,float y,float z){return "float3("+number(x)+","+number(y)+","+number(z)+")";}
    bool picture(ID3D12Device* d,Picture& p,DXGI_FORMAT format,UINT pixel,UINT w,UINT h,UINT z,const unsigned char* from){
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE3D;
        desc.Width=w;desc.Height=h;desc.DepthOrArraySize=UINT16(z);
        desc.MipLevels=1;desc.SampleDesc.Count=1;desc.Format=p.format=format;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&p.texture)))) return false;
        UINT rows{};UINT64 row{},total{};
        d->GetCopyableFootprints(&desc,0,1,0,&p.foot,&rows,&row,&total);
        D3D12_RESOURCE_DESC line{};
        line.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;line.Width=total;line.Height=1;
        line.DepthOrArraySize=line.MipLevels=1;line.SampleDesc.Count=1;line.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        heap.Type=D3D12_HEAP_TYPE_UPLOAD;
        unsigned char* to{};D3D12_RANGE none{};
        if(rows!=h || FAILED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&line,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&p.upload))) ||
           FAILED(p.upload->Map(0,&none,reinterpret_cast<void**>(&to)))) return false;
        for(UINT k=0;k<z;++k) for(UINT j=0;j<h;++j)
            std::memcpy(to+p.foot.Offset+(size_t(k)*h+j)*p.foot.Footprint.RowPitch,from+(size_t(k)*h+j)*w*pixel,size_t(w)*pixel);
        p.upload->Unmap(0,nullptr);
        return true;
    }
public:
    bool ready() const {return made;}
    // `mesh` as it goes to the graphics card, without the covers of the core.
    template<class V> bool open(ID3D12Device* d,std::istream& in,const V* mesh,size_t count){
        made=false;
        NearField f;
        if(!f.read(in) || f.head.shape!=NearField::shapeOf(mesh,count)) return false;
        head=f.head;across[0]=f.across(0);across[1]=f.across(1);depth=f.depth();
        const auto* s=head.share.size;
        return made=picture(d,pictures[0],DXGI_FORMAT_R8_UNORM,1,across[0],across[1],depth,f.distance.data()) &&
                    picture(d,pictures[1],DXGI_FORMAT_R8G8B8A8_UNORM,4,s[0],s[1],2*s[2],f.share.data());
    }
    // Two descriptors (t6, t7) at `at`. Null views without the file.
    void views(ID3D12Device* d,D3D12_CPU_DESCRIPTOR_HANDLE at,UINT increment) const {
        for(int i=0;i<2;++i,at.ptr+=increment){
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Format=i?DXGI_FORMAT_R8G8B8A8_UNORM:DXGI_FORMAT_R8_UNORM;
            v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE3D;
            v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Texture3D.MipLevels=1;
            d->CreateShaderResourceView(made?pictures[i].texture.Get():nullptr,&v,at);
        }
    }
    // Every frame, before the cabin is drawn: the pictures go up with the first command list.
    void copy(ID3D12GraphicsCommandList* l){
        if(!made) return;
        if(sent){settled=true;return;} // the list of the call before was submitted, or resend() would have come
        sent=true;
        for(auto& p:pictures){
            D3D12_TEXTURE_COPY_LOCATION from{},to{};
            from.pResource=p.upload.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;from.PlacedFootprint=p.foot;
            to.pResource=p.texture.Get();
            l->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={p.texture.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            l->ResourceBarrier(1,&b);
        }
    }
    // The list with the last copy() was not submitted. Later the pictures are up, in their shader state.
    void resend(){if(!settled) sent=false;}
    static D3D12_STATIC_SAMPLER_DESC sampler(){ // s1
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_LINEAR_MIP_POINT;
        s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        s.MaxLOD=D3D12_FLOAT32_MAX;
        s.ShaderRegister=1;s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        return s;
    }
    // What stands for the stick, when it is not the one of the cabin. Before shader().
    void stick(Vec low,Vec high,float radius){barLow=low;barHigh=high;barRadius=radius;}
    // Before the shader of the cabin in the text that is compiled. After open().
    std::string shader() const {
        if(!made) return "void nearPart(uint part,float2 seat,float4 slopes){}\nvoid nearSticks(float2 away){}\nfloat outsideShare(float3 pos,float3 n){return 1;}\n"
                         "float nearShade(float3 pos,float3 n){return 1;}\nfloat lampShade(float3 pos,float3 dir){return 1;}\n";
        const auto grid=[](const char* name,const NearField::Grid& g){
            return std::string("static const float3 ")+name+"From="+three(g.origin[0],g.origin[1],g.origin[2])+","+name+"Last="+
                   three(float(g.size[0]-1),float(g.size[1]-1),float(g.size[2]-1))+";\n";
        };
        const Vec low=minus(barLow,NearField::stickPivot),bar=minus(barHigh,barLow);
        const auto& p=NearField::stickPivot;
        return "Texture3D<float> nearMap:register(t6);\nTexture3D shareMap:register(t7);\nSamplerState nearClamp:register(s1);\n"+
            grid("nearCabin",head.cabin)+grid("nearSeat",head.seat)+grid("nearOut",head.share)+
            "static const float3 nearTexel=1/"+three(float(across[0]),float(across[1]),float(depth))+",shareTexel=1/"+
            three(float(head.share.size[0]),float(head.share.size[1]),float(2*head.share.size[2]))+";\n"+
            "static const float lampSoft="+number(NearField::lampSoft)+",nearCells="+number(1/head.cabin.step)+",shareCells="+number(1/head.share.step)+",nearRange="+number(head.range)+
            ",shareLift="+number(head.lift*head.share.step)+",nearSeatSlice="+number(float(head.cabin.size[2]))+",shareHalf="+number(float(head.share.size[2]))+";\n"+
            "static const float4 nearTaps=float4("+number(NearField::taps[0])+","+number(NearField::taps[1])+","+number(NearField::taps[2])+","+number(NearField::taps[3])+
            "),nearWeights=float4("+number(head.weight[0])+","+number(head.weight[1])+","+number(head.weight[2])+","+number(head.weight[3])+");\n"+
            "static const float3 stickPivot="+three(p.x,p.y,p.z)+",stickLow="+three(low.x,low.y,low.z)+",stickBar="+three(bar.x,bar.y,bar.z)+";\n"+
            "static const float stickRadius="+number(barRadius)+",stickLength2="+number(dot(bar,bar))+";\n"+body;
    }
    static constexpr char body[]=R"NEAR(
static float3 nearShift=0;    // of the seat, from its stock place
static bool nearOnSeat=false; // the pixel belongs to the seat
static float4 nearSlopes=0;   // of the two sticks: right and forward per up
static float2 nearAway=0;     // and whether they are there at all: 1 with a hand that has taken it along (BACKLOG 160)
void nearSticks(float2 away){nearAway=away;}
void nearPart(uint part,float2 seat,float4 slopes){
    nearShift=float3(0,seat);
    nearOnSeat=part==2u || part==20u;
    nearSlopes=slopes;
}
// Metres to the nearest surface, up to nearRange. Inside a thin plate 0, on either side of it positive.
float nearDistance(float3 p){
    float3 c=clamp((p-nearCabinFrom)*nearCells,0,nearCabinLast);
    float d=nearMap.SampleLevel(nearClamp,(c+.5)*nearTexel,0)*nearRange;
    float3 s=(p-nearShift-nearSeatFrom)*nearCells;
    [branch] if(all(s>0) && all(s<nearSeatLast))
        d=min(d,nearMap.SampleLevel(nearClamp,(s+float3(.5,.5,.5+nearSeatSlice))*nearTexel,0)*nearRange);
    // The stick on this side, leaning as it is drawn.
    float side=p.x<0?-1:1;
    float2 slope=p.x<0?nearSlopes.xy:nearSlopes.zw;
    float3 up=normalize(float3(slope.x,1,slope.y));
    float3 right=normalize(cross(up,float3(0,0,1)));
    float3 q=mul(float3x3(right,up,cross(right,up)),p-stickPivot*float3(side,1,1));
    q=float3(q.x*side,q.yz)-stickLow;
    float3 off=q-stickBar*saturate(dot(q,stickBar)/stickLength2);
    return min(d,max(0,length(off)-stickRadius+(p.x<0?nearAway.x:nearAway.y)));
}
float outsideShare(float3 pos,float3 n){
    // Far enough off the surface that none of the eight cells lies behind it.
    float3 p=pos-(nearOnSeat?nearShift:0)+n*(shareLift*(abs(n.x)+abs(n.y)+abs(n.z)));
    float3 c=clamp((p-nearOutFrom)*shareCells,0,nearOutLast)+.5;
    float4 a=shareMap.SampleLevel(nearClamp,c*shareTexel,0);
    float2 b=shareMap.SampleLevel(nearClamp,float3(c.xy,c.z+shareHalf)*shareTexel,0).xy;
    float3 w=n*n;
    return w.x*(n.x>0?a.x:a.y)+w.y*(n.y>0?a.z:a.w)+w.z*(n.z>0?b.x:b.y);
}
float nearShade(float3 pos,float3 n){
    float4 d;
    d.x=nearDistance(pos+n*nearTaps.x);d.y=nearDistance(pos+n*nearTaps.y);
    d.z=nearDistance(pos+n*nearTaps.z);d.w=nearDistance(pos+n*nearTaps.w);
    return saturate(1-dot(saturate(1-d/nearTaps),nearWeights));
}
float lampShade(float3 pos,float3 dir){
    float t=.018,open=1;
    [loop] for(int i=0;i<8;++i){
        float d=nearDistance(pos+dir*t);
        open=min(open,lampSoft*d/t);
        t+=max(d,.012);
        if(t>1.6) break;
    }
    open=saturate(open);
    return open*open*(3-2*open);
}
)NEAR";
};
} // namespace ac6
