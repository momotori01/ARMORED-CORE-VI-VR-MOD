#pragma once
// Test-only producers. No actor/file reader and no game or XR submission.
namespace mock {
struct Receipt {
    MarkerStamp display;
    uint64_t core, qpc, list;
    bool operator==(const Receipt&)const=default;
};
struct Layer {
    Receipt receipt{};
    MarkerKey key{};
    MarkerAnchor anchor{};
    MarkerInk ink{};
    MarkerHud hud{};
    ID3D12Resource *atlas{},*upload{};
    unsigned first{},last{},parts{};
    bool knownOrder=true;
};
enum Fault {
    ok, reverseInput, overlap, overlapReversed, equalOrder, noOrder, interleaved,
    otherCore, otherQpc, otherList, oldTime, oldDepth, oldEye, oldEpoch, oldRevision,
    wrongActor, aliasElement, duplicate, missing, badAnchor, dimmerUnknown, noRim, noTick,
    occluded, clipped, nearZero, crossedMasks, hole, extra, notExclusive, wrongBlend,
    aliasAtlas, staleHud, reverseOverlapInput, swappedUpload, staleTogether, repeated,
    clippedOne, mismatchDepth, failLockSetup, failLabelSetup,
    failLockL, failLockR, failLabelL, failLabelR, interrupt, failLockFlat, failLabelFlat,
    recover, count
};
inline constexpr const char* names[]{
    "ok","reverse-input","overlap","overlap-reversed","equal-order","unknown-order","interleaved",
    "core","qpc","list","time","depth-time","eye-time","generation","revision",
    "actor","element","duplicate","missing","anchor","dimmer","rim","tick",
    "occluded","clipped","zero-depth","conflict","mask-hole","extra-ink","shared","blend",
    "atlas-alias","hud-time","reversed-collision-input","swapped-upload","both-old","repeat",
    "edge-one-eye","depth-mismatch","lock-setup","label-setup",
    "lock-left","lock-right","label-left","label-right","interrupt","lock-flat","label-flat",
    "recover"
};
static_assert(std::size(names)==count);
inline bool expected(Fault f){
    return f==ok || f==reverseInput || f==overlap || f==overlapReversed ||
           f==reverseOverlapInput || f==recover;
}
struct Art {
    std::vector<Pixel> texels=std::vector<Pixel>(T*T);
    std::vector<D3D12_RECT> runs;
    LONG x{},y{},w{},h{};
    UINT samples{};
    Rect tile()const{return {0,0,float(w)/T,float(h)/T};}
    void emit(std::vector<Pixel>& hud,unsigned kind){
        x=kind?230:160;y=kind?250:170;w=kind?80:60;h=kind?24:60;
        for(LONG j=0;j<h;++j)for(LONG i=0;i<w;++i){
            Pixel c=0;
            if(!kind){
                int dx=2*i-59,dy=2*j-59,r=dx*dx+dy*dy;
                if(r>=46*46 && r<50*50 && std::abs(dx)>10)c=0x00000068u; // alpha zero
                if((r>=29*29 && r<32*32) || (std::abs(dx)<3 && std::abs(dy)<9) ||
                   (std::abs(dy)<3 && std::abs(dx)<9))c=0x99000099u;
            }else{
                // Procedural mock readout with a bracket, numerals and separate darkening.
                if((i==3||i==76) && j>=2 && j<22)c=0xc09b9162u;
                if((j==2||j==21) && ((i>=3&&i<11)||(i>68&&i<=76)))c=0xc09b9162u;
                if(i>=13 && i<67 && j>=4 && j<20)c=0x55000000u;
                constexpr int digits[]={0x5b,0x3f,0x66};
                if(i>=18 && i<63 && j>=5 && j<=18){
                    int u=(i-18)%15,v=j-5;
                    int segs=(v<2?1:0)|(u>=8&&v<7?2:0)|(u>=8&&v>=7?4:0)|
                             (v>=12?8:0)|(u<2&&v>=7?16:0)|(u<2&&v<7?32:0)|
                             (v>=6&&v<=7?64:0);
                    if(u<10 && (segs&digits[(i-18)/15]))c=0xc0b8aa87u;
                }
            }
            if(!c)continue;
            ++samples;
            texels[j*T+i]=c;
            LONG a=i+x,b=j+y;
            hud[b*W+a]=c;
            if(!runs.empty() && runs.back().top==b && runs.back().right==a)++runs.back().right;
            else runs.push_back({a,b,a+1,b+1});
        }
    }
};
inline bool clash(D3D12_RECT a,D3D12_RECT b){
    return a.left<b.right && b.left<a.right && a.top<b.bottom && b.top<a.bottom;
}
inline bool equal(D3D12_RECT a,D3D12_RECT b){
    return a.left==b.left && a.top==b.top && a.right==b.right && a.bottom==b.bottom;
}
struct Group {
    MarkerPass passes[2];
    XrTime last{};
    // Simulated, independent authoring receipts for this command list.
    struct Binding {MarkerKey key;ID3D12Resource* upload;};
    enum Outcome { veto, setup, eye, plane, done };
    // Each command in 'candidate' is isolated. The caller submits the list
    // only for done. Never use a shared eye command list as scratch.
    Outcome record(ID3D12Device* device,ID3D12GraphicsCommandList* candidate,
                   const D3D12_CPU_DESCRIPTOR_HANDLE (&rtv)[3],ID3D12Resource* quad,
                   const Pair& p,const Receipt& current,const MarkerHud& original,
                   std::span<const Layer> input,const Art (&art)[2],const Binding (&bound)[2],Fault fault){
        if(p.time<=last)return veto;
        last=p.time;
        for(auto& pass:passes)pass.begin(p.time);
        if(input.size()!=2 || !p.sampledTogether(current.display.time) ||
           !current.core || !current.qpc || !current.list || !current.display.generation ||
           !current.display.update || original.time!=p.time)return veto;
        const Layer* l[2]{};
        for(auto& s:input){
            unsigned i=s.key.kind==MarkerKind::enemyLock?0:1;
            if(l[i] || s.key.kind!=(i?MarkerKind::distance:MarkerKind::enemyLock) ||
               s.receipt!=current || s.key.stamp!=current.display || s.anchor.key!=s.key ||
               !s.key.element || !s.key.target || s.hud!=original || s.anchor.visible!=3 ||
               !finite(s.anchor.point) || !s.knownOrder || !s.first || s.last<s.first ||
               s.parts!=7 || !s.atlas || !s.upload || bound[i].key!=s.key ||
               bound[i].upload!=s.upload)return veto;
            const auto& ink=s.ink;
            auto tile=art[i].tile();
            if(ink.measuredRed!=(i==0) || ink.kind!=s.key.kind || ink.id!=s.key.target ||
               !ink.exclusive || ink.depthTime!=p.time || !std::isfinite(ink.depth) ||
               ink.depth<=0 || ink.tile.left!=0 || ink.tile.top!=0 ||
               ink.tile.right!=tile.right || ink.tile.bottom!=tile.bottom)return veto;
            float measured=0;
            for(auto& e:p.eye){
                const auto& c=e.optical;
                float z=dot(minus(s.anchor.point,c.position),c.forward);
                if(!c.usable() || !(z>0) || !std::isfinite(z))return veto;
                measured+=z*.5f;
            }
            if(std::abs(ink.depth-measured)>1.e-5f)return veto;
            l[i]=&s;
        }
        if(!l[0] || !l[1] || l[0]->key.target!=l[1]->key.target ||
           l[0]->key.element==l[1]->key.element || l[0]->atlas==l[1]->atlas ||
           l[0]->upload==l[1]->upload)return veto;
        for(auto a:l[0]->ink.pixels)for(auto b:l[1]->ink.pixels)if(clash(a,b))return veto;
        // Independent producer run lists witness exact coverage, not bounds.
        for(unsigned i:{0u,1u}){
            auto spans=l[i]->ink.pixels;
            if(spans.empty() || !std::equal(spans.begin(),spans.end(),
                        art[i].runs.begin(),art[i].runs.end(),equal))return veto;
        }
        unsigned first=l[1]->first<l[0]->first;
        if(l[first]->last>=l[1-first]->first)return veto;
        for(unsigned i:{0u,1u}){
            const auto& s=*l[i];
            WorldMarker m{s.key.kind,s.key.target,s.anchor.point,{p.time,s.ink.tile,{true,true}}};
            MarkerFrame f;
            f.build(p,std::span(&m,1));
            if(!passes[i].setFromHud(device,format,f,s.atlas,s.hud,std::span(&s.ink,1),s.upload))return setup;
        }
        for(unsigned e:{0u,1u}){
            if(e && fault==interrupt)return eye;
            for(unsigned i:{first,1-first}){
                bool broken=fault==(i?(e?failLabelR:failLabelL):(e?failLockR:failLockL));
                auto dst=broken?D3D12_CPU_DESCRIPTOR_HANDLE{}:rtv[e];
                if(!passes[i].draw(device,candidate,dst,int(e),e,nullptr))return eye;
                if(!e && passes[i].suppressFlat(candidate,quad,rtv[2],original))return eye;
            }
        }
        for(unsigned i:{0u,1u}){
            MarkerHud stamp=original;
            if(fault==(i?failLabelFlat:failLockFlat))--stamp.time;
            if(!passes[i].suppressFlat(candidate,quad,rtv[2],stamp))return plane;
            if(passes[i].suppressFlat(candidate,quad,rtv[2],original))return plane;
        }
        return done;
    }
};
} // namespace mock
