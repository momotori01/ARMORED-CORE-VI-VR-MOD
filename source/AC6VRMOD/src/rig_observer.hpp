#pragma once
#include "rig_anchor.hpp"
#include "bone_weights.hpp"
#include "core_rig_links.hpp"
#include <memory>
#include "log.h"
#include <windows.h>
#include <MinHook.h>
#include <mutex>
#include <cstdio>
#include <string>
#include <atomic>
#include <emmintrin.h>

// Offline garage diagnostics. Observe complete, already loaded BD models
// after the normal asset decoder returns. Never modify loader arguments,
// decoded geometry or status. Keep derived joint positions and diagnostic
// layout / bind metadata only. No vertex stream or source pointer survives.
namespace ac6::rig {
using Decode=int64_t (__cdecl*)(const void*,int64_t,void*,int64_t,int,int,int,
                                void*,int64_t,void*,void*,void*,int64_t,int);
inline Decode original{};
struct Entry {
    unsigned id;Joints joints; bool saved;Palette mapping;
    std::shared_ptr<const weights::Model> skin{};
    bool sampled{};
    std::optional<uint64_t> positive{};
    unsigned checking{};
    std::shared_ptr<const links::Tree> ancestry{};
};
inline std::array<Entry,32> seen{};
inline unsigned used{};
inline std::mutex guard;
// Fixed-size counters distinguish an absent plain header from a rejected
// one. They carry no file paths, model contents or pointers. Unknown assets
// are counted collectively, never attributed to the last on-screen model.
struct Activity {
    std::atomic<unsigned> blocks{},binders{},headers{},partial{},unmatched{},accepted{};
};
inline Activity activity;
inline std::atomic<bool> inspectStreams{};
inline void reportActivity(){
    static unsigned records{};
    static ULONGLONG next{};
    auto now=GetTickCount64();
    if(records>=1200 || now<next) return;
    next=now+250;
    auto blocks=activity.blocks.exchange(0);
    auto binders=activity.binders.exchange(0);
    auto headers=activity.headers.exchange(0);
    auto partial=activity.partial.exchange(0);
    auto unmatched=activity.unmatched.exchange(0);
    auto accepted=activity.accepted.exchange(0);
    if(!(blocks || binders || headers || partial || unmatched || accepted)) return;
    ++records;
    LOGI("BD activity blocks=%u binders=%u headers=%u partial=%u unmatched=%u accepted=%u",
         blocks,binders,headers,partial,unmatched,accepted);
}
inline Palette palette(unsigned model){
    std::lock_guard lock(guard);
    const Palette* unique=nullptr;
    for(unsigned i=0;i<used;++i) if(seen[i].id==model){
        if(unique) return {};
        unique=&seen[i].mapping;
    }
    return unique?*unique:Palette{};
}
// Diagnostic only: first-mesh positive vertex indices, never a mapping to
// shader registers. The caller must independently match the draw's upload.
inline uint64_t positiveWeightMask(unsigned model,unsigned vb,unsigned stride) noexcept {
    try{
        std::lock_guard lock(guard);
        const Entry* entry=nullptr;
        for(unsigned i=0;i<used;++i) if(seen[i].id==model){
            if(entry) return 0;
            entry=&seen[i];
        }
        if(!entry || !entry->skin || !entry->sampled || entry->checking ||
           entry->skin->meshes.empty()) return 0;
        const auto& m=entry->skin->meshes.front();
        return m.offset==vb && m.stride==stride?entry->positive.value_or(0):0;
    }catch(...){return 0;}
}
inline std::optional<CoreFit> fitted(unsigned model){
    std::lock_guard lock(guard);
    const Joints* unique=nullptr;
    for(unsigned i=0;i<used;++i) if(seen[i].id==model){
        if(unique) return {};
        unique=&seen[i].joints;
    }
    return unique?place(model,*unique):std::nullopt;
}
// Called before Unmap on an already matched, complete stock model transfer.
// This diagnostic does not feed palette(), fitted(), the camera or shaders.
inline void observeWeights(unsigned model,detail::Bytes upload) noexcept {
    try{
        std::shared_ptr<const weights::Model> skin;
        std::shared_ptr<const links::Tree> tree;
        Entry* entry=nullptr; // fixed array, never erased; only access under guard
        bool repeat=false;
        {
            std::lock_guard lock(guard);
            for(unsigned i=0;i<used;++i) if(seen[i].id==model){
                if(entry) return;
                entry=&seen[i];
            }
            if(!entry || !entry->skin || entry->skin->meshes.empty()) return;
            repeat=entry->sampled;
            skin=entry->skin;
            tree=entry->ancestry;
            auto data=weights::payload(*skin,upload);
            if(data.empty()){
                if(repeat) entry->positive=0;
                LOGI("BD weights model=%u issue=size expected=%u actual=%zu",model,skin->bytes,upload.size());
                return;
            }
            if(!repeat && data.size()!=upload.size())
                LOGI("BD weights model=%u bytes=%zu alignmentTail=%zu",model,data.size(),upload.size()-data.size());
            upload=data;
            ++entry->checking;
            entry->sampled=true;
        }
        for(unsigned i=0;i<skin->meshes.size();++i){
            auto& m=skin->meshes[i];
            std::optional<weights::Summary> s;
            try{s=weights::measure(*skin,i,upload,repeat);}
            catch(...){
                if(!i){
                    std::lock_guard lock(guard);
                    --entry->checking;
                    entry->positive=0;
                }
                return;
            }
            if(!i){
                std::lock_guard lock(guard);
                --entry->checking;
                if(entry->skin!=skin) return;
                auto mask=s?s->positiveMask(m):0;
                if(!entry->positive) entry->positive=mask;
                else if(*entry->positive && *entry->positive!=mask){
                    entry->positive=0;
                    LOGI("BD weights model=%u issue=conflicting-indices",model);
                }
                if(repeat) return;
            }
            if(!s){
                LOGI("BD weights model=%u part=%u issue=%s",model,i,m.issue?m.issue:"invalid-position");
                continue;
            }
            unsigned agreed=0,verified=0;
            for(unsigned k=0;k<s->bins.size();++k){
                auto id=weights::identify(*skin,m,*s,k);
                agreed+=id.agreed>=0;
                verified+=id.verified>=0;
            }
            LOGI("BD weights model=%u part=%u distinct=%u max=%u zero=%u bad=%u possible=%x exact=%x modelPossible=%x modelExact=%x order=%s agreed=%u verified=%u",
                 model,i,s->distinct,s->highest,s->zero,s->bad,s->possible,s->exact,
                 s->modelPossible,s->modelExact,weights::label(s->order),agreed,verified);
            if(i) continue;
            if(model==8070 && tree && tree->size()==skin->nodes.size()){
                for(unsigned n=0;n<tree->size();++n){
                    unsigned joint=skin->nodes[n].joint;
                    if(!joint || joint>=std::size(weights::jointNames))continue;
                    auto edge=(*tree)[n];
                    auto a=links::nearest(*tree,*skin,*s,int(n),&links::Edge::ext);
                    auto b=links::nearest(*tree,*skin,*s,int(n),&links::Edge::bind);
                    auto c=links::nearest(*tree,*skin,*s,int(n),&links::Edge::base);
                    LOGI("BD links model=%u part=0 joint=%s node=%u flags=%x direct=%d ext=%d base=%d bind=%d extHit=%d/%d/%d/%s bindHit=%d/%d/%d/%s baseHit=%d/%d/%d/%s",
                         model,weights::jointNames[joint],n,skin->nodes[n].flags,
                         edge.direct,edge.ext,edge.base,edge.bind,a.node,a.slot,a.hops,a.status,
                         b.node,b.slot,b.hops,b.status,c.node,c.slot,c.hops,c.status);
                    if(joint!=5 && joint!=6)continue;
                    // Test both mesh references on both sides. Do not
                    // infer handedness or read any additional b5 slots.
                    for(unsigned k:{11u,13u}){
                        auto id=weights::identify(*skin,m,*s,k);
                        if(id.verified<0 || size_t(id.verified)>=tree->size()){
                            LOGI("BD branch model=%u joint=%s slot=%u issue=unverified",model,weights::jointNames[joint],k);
                            continue;
                        }
                        const auto& e=(*tree)[id.verified];
                        auto x=links::common(*tree,int(n),id.verified,&links::Edge::ext);
                        auto y=links::common(*tree,int(n),id.verified,&links::Edge::bind);
                        LOGI("BD branch model=%u joint=%s socket=%u effective=%d slot=%u node=%d direct=%d ext=%d base=%d bind=%d extCommon=%d/%d/%d bindCommon=%d/%d/%d",
                             model,weights::jointNames[joint],n,edge.bind,k,id.verified,e.direct,e.ext,e.base,e.bind,
                             x.node,x.socket,x.weighted,y.node,y.socket,y.weighted);
                    }
                }
            }
            LOGI("BD weights model=%u part=0 lt64=%s ids0to63=%016llx nodes=%zu base=%zu bones=%zu",
                 model,s->below64(),static_cast<unsigned long long>(s->ids0to63),
                 skin->nodes.size(),skin->base.size(),skin->bones.size());
            unsigned lines=0;
            for(unsigned k=0;k<s->bins.size();++k){
                auto& b=s->bins[k];
                if(!b.count) continue;
                auto id=weights::identify(*skin,m,*s,k);
                int n=id.verified;
                // Keep the first eight examples and any resolved tracked joints.
                if(++lines>8 && (n<0 || !skin->nodes[n].joint)) continue;
                auto low=b.positions.lo,high=b.positions.hi;
                auto hint=[&](int index){
                    return index<0?"-":weights::jointNames[skin->nodes[index].joint];
                };
                int base=weights::node(*skin,m,weights::Order::Base,k);
                int bone=weights::node(*skin,m,weights::Order::Bone,k);
                LOGI("BD bone model=%u part=%u index=%u uses=%u sum=%.4f lo=%.5f,%.5f,%.5f hi=%.5f,%.5f,%.5f base=%d raw=%u bone=%d hints=%s/%s/%s fits=%x agreed=%d node=%d joint=%s",
                     model,i,k,b.count,b.mass,low.x,low.y,low.z,high.x,high.y,high.z,
                     base,k,bone,hint(base),hint(int(k)),hint(bone),b.exactOrders,id.agreed,n,
                     n<0?"unresolved":weights::jointNames[skin->nodes[n].joint]);
            }
        }
    }catch(...){ /* Optional diagnostics must not interrupt the upload. */ }
}
inline void inspectModel(detail::Bytes f,unsigned named,Issue binder={"stream"},unsigned prefix=0) noexcept {
    const bool header=f.size()>=128 && !std::memcmp(f.data(),"FLVER",5);
    if(header) ++activity.headers;
    else if(!stock(named)) return;
    Issue layout;
    const unsigned shape=geometryNumber(f,&layout);
    if(header && detail::load<uint32_t>(f,12)>f.size()) ++activity.partial;
    const unsigned id=named?named:shape;
    auto report=[&](Issue outcome,bool jointsOnly=false) {
        // A partial hint must never be passed through to the live rig cache.
        if(!stock(named) && !stock(shape) && !layout.detail) return;
        static std::atomic<unsigned> records{};
        if(records.fetch_add(1)>=256) return;
        LOGI("BD diagnosis named=%u binder=%s shape=%u hint=%u layout=%s reason=%s detail=%u jointsOnly=%u available=%zu required=%u prefix=%u",
             stock(named)?named:0,binder.reason,shape,layout.detail,layout.reason,
             outcome.reason,outcome.detail,unsigned(jointsOnly),f.size(),header?detail::load<uint32_t>(f,12):0,prefix);
    };
    if(!header){report({"no-header"});return;}
    if(named && shape && named!=shape){report({"identity-conflict"});return;}
    if(!stock(id)){++activity.unmatched;report({"no-identity"});return;}
    Palette mapping;
    Issue bind;
    auto j=read(f,true,&mapping,&bind);
    if(!j){
        // A rejected palette is not a reason to trust an alternate bind.
        // Report the difference only; keep the original acceptance rules.
        bool paletteOnly=std::string_view(bind.reason).starts_with("palette-") &&
                         read(f,true).has_value();
        report(bind,paletteOnly);
        return;
    }
    if(!mapping.size){
        auto word=[&](size_t n)->size_t{return detail::load<uint32_t>(f,n);};
        auto base=128+word(20)*64+word(24)*32+word(28)*128;
        auto sk=base+80*word(32)+32*word(80)+16*word(84)+32*word(88);
        LOGI("BD first mesh model=%u weighted=%u count=%u vbCount=%u base=%u nodes=%u",id,
             unsigned(f[base]),unsigned(word(base+20)),unsigned(word(base+40)),
             unsigned(detail::load<uint16_t>(f,sk)),unsigned(word(28)));
    }
    std::shared_ptr<const weights::Model> skin;
    std::shared_ptr<const links::Tree> tree;
    if(shape==id){
        try{
            if(auto m=weights::describe(f)) skin=std::make_shared<weights::Model>(std::move(*m));
        }catch(...){}
        if(!skin) LOGI("BD weights model=%u issue=metadata",id);
        if(id==8070 && skin)try{
            auto t=links::parse(f,*skin);
            if(!t.empty())tree=std::make_shared<const links::Tree>(std::move(t));
        }catch(...){}
    }
    std::lock_guard lock(guard);
    bool conflict=false;
    for(unsigned i=0;i<used;++i) if(seen[i].id==id){
        if(!std::memcmp(&*j,&seen[i].joints,sizeof(*j)) && mapping==seen[i].mapping){
            if(seen[i].ancestry && (!tree || *tree!=*seen[i].ancestry)){
                seen[i].ancestry.reset();
                LOGI("BD links model=%u issue=conflict",id);
            }
            if(seen[i].skin && (!skin || *skin!=*seen[i].skin)){
                seen[i].skin.reset();
                LOGI("BD weights model=%u issue=metadata-conflict",id);
            }
            return;
        }
        conflict=true;
    }
    if(used>=seen.size()){report({"cache-full"});return;}
    if(skin) for(unsigned i=0;i<skin->meshes.size();++i){
        const auto& m=skin->meshes[i];
        LOGI("BD weights model=%u part=%u weighted=%u table=%zu vb=%u stride=%u vertices=%u layout=%u W=%u@%u I=%u@%u N=%u@%u bytes=%u issue=%s",
             id,i,unsigned(m.weighted),m.local.size(),m.offset,m.stride,m.count,m.layout,
             m.weight.type,m.weight.offset,m.index.type,m.index.offset,m.normal.type,m.normal.offset,
             skin->bytes,m.issue?m.issue:"ok");
    }
    seen[used++]={id,*j,false,mapping,std::move(skin)};
    if(id==8070){
        if(!tree)LOGI("BD links model=%u issue=no-tree",id);
        else seen[used-1].ancestry=std::move(tree);
    }
    ++activity.accepted;
    report({conflict?"duplicate-rig":place(id,*j)?"ok":"placement-rejected"});
}
inline void observe(detail::Bytes data) noexcept {
    using detail::load;
    if(data.size()<100 || load<uint64_t>(data,32)!=36) return;
    const auto n=load<uint32_t>(data,12);
    if(!n || n>512 || 64+36*n>data.size()) return;
    Issue binder;
    const auto named=modelNumber(data,&binder);
    for(unsigned i=0;i<n;++i){
        const size_t at=72+36*i;
        const auto size=load<uint64_t>(data,at);
        const auto pos=load<uint32_t>(data,at+16),kind=load<uint32_t>(data,at+20);
        if(size<128 || pos<64+36*n || pos>data.size() || size>(128ull<<20)){
            if(kind==200 && stock(named)) inspectModel({},named,binder);
            continue;
        }
        if(size>data.size()-pos){
            if(kind==200) inspectModel(data.subspan(pos),named,binder);
            continue;
        }
        inspectModel(data.subspan(pos,size),kind==200?named:0,kind==200?binder:Issue{"secondary"});
    }
}
// The only source is this single, already completed plain output. Do not
// follow block pointers, join incomplete blocks or dereference variant data.
// Limit work to the first 256 KiB and eight matching headers. On a malformed
// block with more headers, discard it without partly updating the rig cache.
inline void observeStream(detail::Bytes data) noexcept {
    constexpr size_t header=128,limit=256u<<10;
    if(data.size()<header) return;
    if(!inspectStreams.load(std::memory_order_relaxed)){
        // Retain the existing probe for manual and title-only records.
        for(size_t off=0;off+header<=data.size() && off<65536;off+=16){
            if(data[off]!='F' || std::memcmp(data.data()+off,"FLVER\0L\0\x1b\0\x02\0",12)) continue;
            inspectModel(data.subspan(off),0,{"stream"},unsigned(off));
            return;
        }
        return;
    }
    data=data.first((std::min)(data.size(),limit));
    const size_t stops=data.size()-header+1;
    std::array<unsigned,8> offsets{};
    unsigned count=0;
    // SSE2 is baseline on this x64 target. Filter sixteen byte positions
    // together. Every candidate still has at least 128 bytes left in data.
    for(size_t pos=0;pos<stops;pos+=16){
        auto at=data.data()+pos;
        auto a=_mm_loadu_si128(reinterpret_cast<const __m128i*>(at));
        auto b=_mm_loadu_si128(reinterpret_cast<const __m128i*>(at+8));
        auto pair=_mm_and_si128(_mm_cmpeq_epi8(a,_mm_set1_epi8('F')),
                                _mm_cmpeq_epi8(b,_mm_set1_epi8(0x1b)));
        auto mask=unsigned(_mm_movemask_epi8(pair));
        while(mask){
            auto offset=pos+std::countr_zero(mask);
            mask&=mask-1;
            if(offset>=stops || std::memcmp(data.data()+offset,"FLVER\0L\0\x1b\0\x02\0",12)) continue;
            if(count==offsets.size()) return;
            offsets[count++]=unsigned(offset);
        }
    }
    for(unsigned i=0;i<count;++i){
        const size_t end=i+1<count?offsets[i+1]:data.size();
        inspectModel(data.subspan(offsets[i],end-offsets[i]),0,{"stream"},offsets[i]);
    }
}
inline int64_t __cdecl completed(const void* src,int64_t n,void* dst,int64_t capacity,
                                  int safe,int crc,int verbosity,void* base,int64_t bytes,
                                  void* callback,void* ctx,void* scratch,int64_t work,int phase){
    auto result=original(src,n,dst,capacity,safe,crc,verbosity,base,bytes,callback,ctx,scratch,work,phase);
    if(dst && result==capacity && result>=4096 && result<=128ll*1024*1024){
        if(phase==3){
            ++activity.blocks;
            if(!std::memcmp(dst,"BND4",4)){
                ++activity.binders;
                DWORD saved=GetLastError();
                observe({static_cast<const unsigned char*>(dst),size_t(result)});
                SetLastError(saved);
            }else{
                DWORD saved=GetLastError();
                observeStream({static_cast<const unsigned char*>(dst),size_t(result)});
                SetLastError(saved);
            }
        }
    }
    return result;
}
inline bool startObservation(){
    auto lib=GetModuleHandleW(L"oo2core_8_win64.dll");
    if(!lib) return false;
    auto fn=reinterpret_cast<void*>(GetProcAddress(lib,"OodleLZ_Decompress"));
    if(!fn) return false;
    auto status=MH_Initialize();
    if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED) return false;
    wchar_t flag[4]{};
    inspectStreams=GetEnvironmentVariableW(L"AC6VR_CORE_GARAGE",flag,4)==1 && flag[0]=='1' &&
                   GetEnvironmentVariableW(L"AC6VR_CORE_INSPECT",flag,4)==1 && flag[0]=='1';
    if(MH_CreateHook(fn,reinterpret_cast<void*>(completed),reinterpret_cast<void**>(&original))!=MH_OK)
        return false;
    return MH_EnableHook(fn)==MH_OK;
}
inline void frame(const std::wstring& folder){
    static unsigned tries{};
    static bool ready=false;
    if(!ready && tries<120 && (++tries==1 || tries%30==0)){
        ready=startObservation();
        if(ready || tries==120) LOGI("Offline BD joint observation enabled=%d extended=%d",
                                     int(ready),int(inspectStreams.load()));
    }
    if(!ready) return;
    reportActivity();
    std::lock_guard lock(guard);
    for(unsigned i=0;i<used;++i){
        auto& e=seen[i];
        if(e.saved) continue;
        auto f=_wfopen((folder+L"core-joints.txt").c_str(),L"ab");
        if(!f) return;
        auto& j=e.joints;
        std::fprintf(f,"%u",e.id);
        for(Vec p:{j.root,j.spine,j.neck,j.head,j.left,j.right})
            std::fprintf(f," %.9g %.9g %.9g",p.x,p.y,p.z);
        std::fprintf(f,"\n");
        e.saved=std::fclose(f)==0;
        LOGI("BD model joints candidate=%u usable=%d",e.id,int(place(e.id,j).has_value()));
        const auto& m=e.mapping;
        LOGI("BD slot source=%s",m.fromBase?"base":m.size?"mesh":"none");
        LOGI("BD palette model=%u entries=%u slots=%d,%d,%d,%d,%d,%d hops=%u,%u,%u,%u,%u,%u",
             e.id,m.size,m.slot[0],m.slot[1],m.slot[2],m.slot[3],m.slot[4],m.slot[5],
             m.depth[0],m.depth[1],m.depth[2],m.depth[3],m.depth[4],m.depth[5]);
    }
}
} // namespace ac6::rig
