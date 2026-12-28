#pragma once
// The alert of those whose protection is gone (BACKLOG 55): a plate on the front monitor, above the sight, 24 x 7 degrees,
// 12 degrees up. Five seconds: lit three quarters of each, the words out for the last quarter, and lit to the end in the fifth.
// The name of the pilot who has switched the lock on needs a font: a picture of 1024 x 104, one channel, made with GDI and only
// when the name changes. Without it there is no alert; nothing else needs it.
#include "log.h"
#include "startup_panel.hpp"
#include "purge_label.hpp"
#include "ally_panel.hpp"
#include "monitor_seams.hpp"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <future>
#include <string>
#include <string_view>
#include <vector>

namespace ac6 {
struct AllyWords {
    static constexpr int w=1024,h=104;
    // Coverage, 0..255. Empty when there is no such font at all.
    static std::vector<unsigned char> draw(std::wstring_view pilot,float& width){
        std::vector<unsigned char> out;
        width=0;
        const HDC dc=CreateCompatibleDC(nullptr);
        if(!dc) return out;
        BITMAPINFO info{};
        info.bmiHeader={sizeof(BITMAPINFOHEADER),w,-h,1,32,BI_RGB};
        void* bits=nullptr;
        const HBITMAP bmp=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        const HGDIOBJ old=bmp?SelectObject(dc,bmp):nullptr;
        bool ok=old && bits && PatBlt(dc,0,0,w,h,BLACKNESS);
        SetTextColor(dc,RGB(255,255,255));
        SetBkMode(dc,TRANSPARENT);
        // As large as the box allows: measured once, then made to fit.
        const auto font=[](int size){
            return CreateFontW(-size,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,
                               ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Yu Gothic UI");
        };
        const auto put=[&](std::wstring_view text,int top,int height,int most){
            int size=int(float(height)*1.12f);
            SIZE dim{};
            for(int turn=0;ok && turn<2;++turn){
                const HFONT f=font(size);
                const HGDIOBJ prior=f?SelectObject(dc,f):nullptr;
                ok=prior && GetTextExtentPoint32W(dc,text.data(),int(text.size()),&dim);
                const bool fits=dim.cx<=most;
                if(ok && (fits || turn)) ok=TextOutW(dc,0,top+(height-dim.cy)/2,text.data(),int(text.size()));
                if(prior) SelectObject(dc,prior);
                if(f) DeleteObject(f);
                if(fits) break;
                size=std::max(12,int(float(size)*float(most)/float(dim.cx))-1);
            }
            return float(dim.cx);
        };
        const std::wstring_view who=pilot.empty()?std::wstring_view(L"ALLIED AC"):pilot;
        width=std::min(float(w),put(who,4,h-8,w-8));
        ok=ok && GdiFlush();
        if(ok){
            out.resize(size_t(w)*h);
            const auto* from=static_cast<const unsigned char*>(bits);
            for(size_t i=0;i<out.size();++i) out[i]=from[4*i+1];
        }
        if(old) SelectObject(dc,old);
        if(bmp) DeleteObject(bmp);
        DeleteDC(dc);
        return out;
    }
};

// After startupPanelShader, purgeLabelShader and allyPanelShader.
inline constexpr char allyAlertShader[]=R"hlsl(
Texture2D<float> notice:register(t15);      // the name of the pilot
cbuffer Alert:register(b0){
    float4 rightAxis,upAxis,forwardAxis,origin,frustum;
    float4 alert;          // seconds since it came, seconds left, width of the name in the picture (0..1), -
    float4 place;          // metres from the seat's eye to the display of the core, along the middle of the plate; 0: the old .79
};
SamplerState smooth:register(s0);
struct Varying { float4 clip:SV_Position; float2 mm:TEXCOORD; };
static const float2 plate=float2(280,76);     // half, in units of 1/1300 of the way to it
Varying alertVs(uint id:SV_VertexID){
    Varying v;
    float2 at=float2(id&1,id>>1)*2-1;
    // Square to the eyes of a pilot who sits upright: 12 degrees over straight ahead.
    const float3 eye=float3(0,1.05,-.28),out_=float3(0,.2079,.9781),up=float3(0,.9781,-.2079);
    v.mm=at*(plate+4);
    const float way=place.x>0?place.x:.79;       // where the display of this core is there (WordPlate::onDisplay)
    float3 delta=eye+(out_+(float3(1,0,0)*v.mm.x+up*v.mm.y)/1300)*way-origin.xyz;
    float z=dot(delta,forwardAxis.xyz),x=dot(delta,rightAxis.xyz),y=dot(delta,upAxis.xyz);
    v.clip=float4((2*x-(frustum.y+frustum.x)*z)/(frustum.y-frustum.x),
                  (2*y-(frustum.z+frustum.w)*z)/(frustum.z-frustum.w),
                  (z-.025)*1.00250627,z);
    return v;
}
static const uint alertText[43]={
    19,2,7,3,11,3,15,                                                      // 0 WARNING
    13,7,11,8,3,4,10,6,99,14,7,9,1,8,12,1,11,9,3,99,10,9,0,1,             // 7 FRIENDLY PROTECTION LOST
    11,13,13,99,9,21,8,7,7,11,4,8                                         // 31 IFF OVERRIDE
};
float advance(uint id){return id==11u?58:id==99u?74:132;}
// q: from the left end of the line's middle (centred: from its middle), millimetres, y up. The letters keep their widths.
float alertLine(float2 q,uint first,uint count,float height,float weight,bool centred,float aa){
    float scale=100/height,whole=-20;
    [loop] for(uint k=0;k<count;++k) whole+=advance(alertText[first+k]);
    float2 p=float2(q.x*scale+(centred?.5*whole:0),50-q.y*scale);
    if(p.y<-16 || p.y>116 || p.x<-16 || p.x>whole+16) return 0;
    float dist=200;
    [loop] for(uint i=0;i<count;++i){
        uint id=alertText[first+i];
        if(p.x>-16 && p.x<128 && id!=99u) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=advance(id);
    }
    return saturate(.5+(weight-dist)/max(aa*scale,1));
}
float4 alertPs(Varying v):SV_Target {
    float age=alert.x,left=alert.y;
    float open_=min(smoothstep(0,.14,age),smoothstep(0,.16,left));
    // The words: lit .75 s, out .25 s; the fifth time they stay to the end.
    float beat=frac(age),shown=left<1?1:1-smoothstep(.72,.75,beat)*(1-smoothstep(.97,1,beat));
    float write=min(smoothstep(.10,.22,age),smoothstep(.10,.20,left))*shown;
    float2 p=v.mm;
    float aa=max(.2,max(fwidth(p.x),fwidth(p.y)));
    float2 half_=float2(plate.x,plate.y*open_);
    float2 d=half_-abs(p);
    float inside=saturate(.5+min(d.x,d.y)/aa)*saturate(.5+(d.x+d.y-9)/aa*.7);      // cut corners
    if(inside<=0 || alert.y<=0) discard;
    // Frame: a line above and below, slanted bars at both ends.
    float lines=saturate(.5+(2.2-d.y)/aa)*step(d.x,1e4);
    float bars=step(d.x,34)*step(9,d.x)*step(8,d.y)*saturate(.5+(abs(frac((p.x*sign(p.x)-p.y)/17.)-.5)*17-4.4)/aa);
    float big=alertLine(p-float2(0,32),0,7,35,11.5,true,aa);
    float mid_=alertLine(p-float2(0,-12),7,24,15,8.8,true,aa);
    // The last line: what has happened and by whom, together in the middle.
    float nameHigh=19,nameWide=nameHigh*alert.z*1024./104.,label=11*(9*132+2*58+74-20)/100.,gap=12;
    nameWide=min(nameWide,236);
    float at=-.5*(label+gap+nameWide);
    float small=alertLine(p-float2(at,-46),31,12,11,8.6,false,aa);
    float2 n=float2((p.x-at-label-gap)/max(nameWide,1),(-46+.5*nameHigh-p.y)/nameHigh);
    float who=all(n>0) && all(n<1)?notice.Sample(smooth,float2(n.x*alert.z,n.y)):0;
    const float3 red=float3(1,.105,.035),pale=float3(.95,.60,.46);
    float3 c=red*(lines*.85+bars*.42)*(.30+.70*shown)+write*(red*big*1.05+pale*(mid_*.92+small*.62+who*.92));
    c+=red*.020;
    float cover=inside*max(.62,saturate(lines+write*max(big,max(mid_,max(small,who)))));
    // Straight into the picture of the game: linear when the target is, as the other passes.
    if(origin.w<.5) c=pow(saturate(c),1/2.2);
    return float4(c*inside,cover);
}
)hlsl";

// A plate with words from a font: their picture has one channel and is made beside the drawing, only when they change. The
// shader has the 20 camera constants of the cabin and four more: age, seconds left, and two numbers that `ink` gives.
struct WordKind {
    int w,h;
    std::vector<unsigned char> (*ink)(std::wstring_view,float (&)[2]);      // w x h, empty when it cannot be made
    std::string (*shader)();
    const char *vs,*ps;
};
class WordPlate {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    WordKind kind;
    static constexpr UINT slots=3;
    Ptr<ID3D12Resource> texture,upload;
    Ptr<ID3D12RootSignature> signature;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12DescriptorHeap> heap;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT part{};
    UINT64 each{};
    char* mapped{};
    struct Made { std::vector<unsigned char> ink; float say[2]{}; std::wstring words; };
    std::future<Made> work;
    Made ready;
    std::wstring name,shown;
    bool asked{},readable{},fresh{};
    float say[2]{};

    static bool room(ID3D12Device* d,D3D12_HEAP_TYPE type,const D3D12_RESOURCE_DESC& desc,D3D12_RESOURCE_STATES state,ID3D12Resource** out){
        const D3D12_HEAP_PROPERTIES props{type};
        return SUCCEEDED(d->CreateCommittedResource(&props,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(out)));
    }
    bool pass(ID3D12Device* d,DXGI_FORMAT format){
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,15,0,0};
        D3D12_ROOT_PARAMETER params[2]{};
        params[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        params[0].Constants={0,0,28};
        params[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        params[1].DescriptorTable={1,&range};
        params[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.MaxLOD=D3D12_FLOAT32_MAX;
        sampler.AddressU=sampler.AddressV=sampler.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.ComparisonFunc=D3D12_COMPARISON_FUNC_ALWAYS;
        sampler.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC root{2,params,1,&sampler,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,error,vs,ps;
        if(FAILED(D3D12SerializeRootSignature(&root,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&signature)))) return false;
        const std::string text=kind.shader();
        if(FAILED(D3DCompile(text.data(),text.size(),"alert",nullptr,nullptr,kind.vs,"vs_5_0",0,0,&vs,&error)) ||
           FAILED(D3DCompile(text.data(),text.size(),"alert",nullptr,nullptr,kind.ps,"ps_5_0",0,0,&ps,&error))){
            LOGE("Alert shader %s: %s",kind.ps,error?static_cast<char*>(error->GetBufferPointer()):"error");
            return false;
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature=signature.Get();
        p.VS={vs->GetBufferPointer(),vs->GetBufferSize()};
        p.PS={ps->GetBufferPointer(),ps->GetBufferSize()};
        p.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable=TRUE;
        auto& mix=p.BlendState.RenderTarget[0];
        mix.BlendEnable=TRUE;
        mix.SrcBlend=D3D12_BLEND_ONE;mix.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
        mix.SrcBlendAlpha=D3D12_BLEND_ZERO;mix.DestBlendAlpha=D3D12_BLEND_ONE;
        mix.BlendOp=mix.BlendOpAlpha=D3D12_BLEND_OP_ADD;
        mix.RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        // Hands and sticks are in front of it.
        p.DepthStencilState.DepthEnable=TRUE;
        p.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        p.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS;
        p.DSVFormat=DXGI_FORMAT_D32_FLOAT;
        p.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.SampleMask=UINT_MAX;
        p.SampleDesc.Count=p.NumRenderTargets=1;
        p.RTVFormats[0]=format;
        return SUCCEEDED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)));
    }
public:
    explicit WordPlate(const WordKind& k):kind(k) {}
    // Metres from the seat's eye to the display of a core along the middle of the plate, 12 degrees up: there it stands. The
    // display of 2010, 8031, 8020, 8070 and 7010 is nearer than that of the others.
    static float onDisplay(const MonitorSeams::Row& r){
        const auto p=MonitorSeams::on(r,MonitorSeams::toward(0,12));
        return std::hypot(p.x,p.y-MonitorSeams::eyeY,p.z-MonitorSeams::eyeZ);
    }
    float way{};           // from onDisplay; 0: as far as the display of most cores
    // Everything or nothing. Never fails the cockpit.
    bool open(ID3D12Device* d,DXGI_FORMAT format){
        if(pipeline) return true;
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=UINT64(kind.w);desc.Height=UINT(kind.h);
        desc.DepthOrArraySize=desc.MipLevels=1;
        desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_R8_UNORM;
        d->GetCopyableFootprints(&desc,0,1,0,&part,nullptr,nullptr,&each);
        each=(each+511)&~UINT64(511);
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width=each*slots;buffer.Height=1;
        buffer.DepthOrArraySize=buffer.MipLevels=1;
        buffer.SampleDesc.Count=1;
        buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        const D3D12_DESCRIPTOR_HEAP_DESC table{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,1,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        const D3D12_RANGE none{};
        if(!room(d,D3D12_HEAP_TYPE_DEFAULT,desc,D3D12_RESOURCE_STATE_COPY_DEST,&texture) ||
           !room(d,D3D12_HEAP_TYPE_UPLOAD,buffer,D3D12_RESOURCE_STATE_GENERIC_READ,&upload) ||
           FAILED(upload->Map(0,&none,reinterpret_cast<void**>(&mapped))) ||
           FAILED(d->CreateDescriptorHeap(&table,IID_PPV_ARGS(&heap))) || !pass(d,format)){
            texture.Reset();upload.Reset();pipeline.Reset();mapped=nullptr;
            return false;
        }
        d->CreateShaderResourceView(texture.Get(),nullptr,heap->GetCPUDescriptorHandleForHeapStart());
        return true;
    }
    bool ok() const {return bool(pipeline);}
    // Every pair of eyes. Other words: the picture is made again, beside the drawing.
    void want(const std::wstring& words){
        if(!pipeline) return;
        if(work.valid()){
            if(work.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            ready=work.get();
            fresh=!ready.ink.empty();
        }
        if(asked && words==name) return;
        asked=true;name=words;
        work=std::async(std::launch::async,[words,ink=kind.ink]{Made m;m.ink=ink(words,m.say);m.words=words;return m;});
    }
    // Before the cabin. The blitter has already waited for this slot.
    void copy(ID3D12GraphicsCommandList* l,int slot){
        if(!pipeline || !fresh || slot<0 || slot>=int(slots)) return;
        fresh=false;
        char* to=mapped+each*UINT64(slot);
        for(size_t y=0,w=size_t(kind.w);y<size_t(kind.h);++y) std::memcpy(to+y*part.Footprint.RowPitch,ready.ink.data()+y*w,w);
        const auto turn=[&](D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b){
            D3D12_RESOURCE_BARRIER r{};
            r.Transition={texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};
            l->ResourceBarrier(1,&r);
        };
        if(readable) turn(D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST);
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=part;
        src.PlacedFootprint.Offset=each*UINT64(slot);
        dst.pResource=texture.Get();dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        turn(D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        readable=true;
        say[0]=ready.say[0];say[1]=ready.say[1];
        shown=ready.words;
    }
    // These words are in the picture.
    bool shows(const std::wstring& words) const {return readable && shown==words;}
    // After the cabin and the hands, with their target and depth still bound. `view` starts with the 20 camera constants of
    // the cabin. Leaves its own pipeline and heap bound.
    void draw(ID3D12GraphicsCommandList* l,const float* view_,float age,float left,bool words=true){
        if(!pipeline || !readable || !(left>0)) return;
        l->SetPipelineState(pipeline.Get());
        l->SetGraphicsRootSignature(signature.Get());
        ID3D12DescriptorHeap* heaps[]={heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        const float more[8]={age,left,words?say[0]:0.f,say[1],way,0,0,0};
        l->SetGraphicsRoot32BitConstants(0,20,view_,0);
        l->SetGraphicsRoot32BitConstants(0,8,more,20);
        l->SetGraphicsRootDescriptorTable(1,heap->GetGPUDescriptorHandleForHeapStart());
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
        l->DrawInstanced(4,1,0,0);
    }
};

// How long the plate has been open. A warning that comes while one still stands only makes it stand longer: the plate does not
// close and open again, so that a squad that pushes its buttons over and over cannot make it flash.
struct AllyStand {
    float age{};
    bool open{};
    // seen: it stands, and nothing else has its place.
    void step(float dt,bool seen){
        age=open && seen?age+(dt>0?dt:0):0;
        open=seen;
    }
};
struct AllyNotice : WordPlate {
    static std::string source(){
        return std::string(startupPanelShader)+purgeLabelShader+allyPanelShader+allyAlertShader;
    }
    static std::vector<unsigned char> ink(std::wstring_view pilot,float (&say)[2]){
        auto out=AllyWords::draw(pilot,say[0]);
        say[0]/=float(AllyWords::w);
        return out;
    }
    AllyNotice():WordPlate(WordKind{AllyWords::w,AllyWords::h,&AllyNotice::ink,&AllyNotice::source,"alertVs","alertPs"}) {}
};
}  // namespace ac6
