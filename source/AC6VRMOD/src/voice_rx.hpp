#pragma once
#include "voice_even.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>

namespace ac6 {
// Single audio thread. One 20 ms block of 48 kHz mono per remote pilot.
class VoiceRx {
    static constexpr unsigned block=960,capacity=4,fade=96;
    using Samples=std::array<float,block>;
    struct Packet {
        Samples data{};
        bool evened{};      // VoiceMark
        bool ready{};
    };
public:
    struct Count {unsigned played{},gaps{},late{};};    // VoiceNumbers::Friend
private:
    struct Peer {
        std::array<Packet,capacity> queue{};
        uint32_t next{},floor{};
        bool played{},active{},priming{},canPrepend{},continuous{};
        float tail{};
        VoiceEven even;                 // brings this voice to the loudness of the others
        VoiceGain volume;               // and then: how loud this pilot is to be here
        float loudest{};                // of the block that was played last, for a lamp
        Count count{};

        bool insert(uint32_t seq,std::span<const float> mono,bool evened){
            // Serial arithmetic including UINT32_MAX -> 0. A new connection
            // must clear the previous speaker's sequence floor.
            if(played && seq-floor>=0x80000000u) return false;
            if(!active || seq-next<0x80000000u){
                if(!active || seq-next>=capacity){
                    // A batch can arrive one packet beyond a full queue.
                    // Keep the newest contiguous suffix that still fits.
                    // Never alias an older packet across the ring wrap.
                    unsigned keep=0;
                    while(active && keep+1<capacity && seq-next-keep-1<capacity &&
                          queue[(seq-keep-1)%capacity].ready) ++keep;
                    for(unsigned i=keep;i<capacity;++i)
                        queue[(seq-i-1)%capacity].ready=false;
                    active=priming=canPrepend=true;
                    next=seq-keep;
                }
            } else {
                // The first arrival can be the second packet. Never evict
                // an already buffered packet or replay a consumed block.
                if(!canPrepend || next-seq!=1 || queue[seq%capacity].ready) return false;
                canPrepend=false;
                next=seq;
            }
            auto& packet=queue[seq%capacity];
            if(packet.ready) return false;
            for(unsigned i=0;i<block;++i)
                packet.data[i]=std::clamp(mono[i],-1.f,1.f);
            packet.evened=evened;
            packet.ready=true;
            return true;
        }
        void discard(){
            // Retire through the newest buffered sequence, including holes
            // and wrap. A duplicate must not replay when VOL rises again.
            if(active){
                for(unsigned i=0;i<capacity;++i){
                    auto& p=queue[(next+i)%capacity];
                    if(!p.ready) continue;
                    p.ready=false;
                    floor=next+i+1;
                    played=true;
                }
            }
            active=priming=canPrepend=continuous=false;
            tail=loudest=0;
        }
        void add(Samples& sum,float gain){
            loudest=0;
            // Muted: one block to fade out, then nothing is kept for later.
            if(volume.silent(gain)){discard();return;}
            if(!active) return;
            auto& packet=queue[next%capacity];
            bool wait=priming && !queue[(next+1)%capacity].ready;
            priming=false;
            if(!wait) canPrepend=false;
            if(!wait && packet.ready){
                if(packet.evened) even.hold(packet.data);
                else even.apply(packet.data);
                volume.apply(packet.data,std::min(gain,2.f));
                for(unsigned i=0;i<block;++i){
                    float value=packet.data[i];
                    loudest=std::max(loudest,std::abs(value));
                    if(i<fade && !continuous) value*=float(i+1)/fade;
                    sum[i]+=value;
                }
                tail=packet.data.back();
                packet.ready=false;
                continuous=true;
                ++count.played;
            } else {
                // Never loop a missing packet. Fade to silence in 2 ms.
                if(continuous)
                    for(unsigned i=0;i<fade;++i) sum[i]+=tail*(1-float(i+1)/fade);
                tail=0;
                continuous=false;
                if(wait) return;
                ++count.gaps;
                if(std::none_of(queue.begin(),queue.end(),[](const Packet& p){return p.ready;})){
                    active=false;
                    return;
                }
            }
            played=true;
            floor=++next;
        }
    };
    std::array<Peer,3> peers{};
    bool receiving=true;
    float previousLeft{},previousRight{};
    VoicePeak together;         // three at once, or one at 200 %: what works on them (VoiceTx) wants less than full scale
    static constexpr float kTogether=.94f;
public:
    void disconnect(unsigned slot){
        if(slot<peers.size()) peers[slot]=Peer{};
    }
    void reset(){
        for(unsigned slot=0;slot<peers.size();++slot) disconnect(slot);
        receiving=true;
        previousLeft=previousRight=0;
        together={};
    }
    bool push(unsigned slot,uint32_t seq,std::span<const float> mono,bool evened=false){
        if(!receiving || slot>=peers.size() || mono.size()!=block ||
           !std::all_of(mono.begin(),mono.end(),[](float x){return std::isfinite(x);})) return false;
        if(peers[slot].insert(seq,mono,evened)) return true;
        ++peers[slot].count.late;
        return false;
    }
    // Since the last call.
    std::array<Count,3> counted(){
        std::array<Count,3> out;
        for(unsigned i=0;i<out.size();++i) out[i]=std::exchange(peers[i].count,{});
        return out;
    }
    using Gains=std::array<float,3>;    // per slot, 0..2, 1 = as loud as a call
    // The loudest of what each pilot said in the last block, after the own gain and before the volume of all.
    Gains loudest() const {return {peers[0].loudest,peers[1].loudest,peers[2].loudest};}
    // How loud each voice comes in, and what it is multiplied by before the own gain.
    struct Evened {float level{},gain{1};};
    std::array<Evened,3> evened() const {
        std::array<Evened,3> out;
        for(unsigned i=0;i<out.size();++i) out[i]={peers[i].even.level(),peers[i].even.gain()};
        return out;
    }
    void render(std::span<float> interleavedStereo,float pan,float volume,bool enabled,const Gains& gains={1,1,1}){
        render(interleavedStereo,pan,volume,enabled,gains,[](std::span<float>){});
    }
    // `work`: on all of them together, before the volume. It is not called when nothing is played.
    template<class Work>
    void render(std::span<float> interleavedStereo,float pan,float volume,bool enabled,const Gains& gains,Work work){
        if(!enabled || interleavedStereo.size()!=2*block ||
           !std::isfinite(pan) || !std::isfinite(volume)){
            std::fill(interleavedStereo.begin(),interleavedStereo.end(),0.f);
            if(receiving) reset();
            receiving=false;
            return;
        }
        receiving=true;
        if(volume<=0){
            for(auto& peer:peers) peer.discard();
            previousLeft=previousRight=0;
            std::fill(interleavedStereo.begin(),interleavedStereo.end(),0.f);
            return;
        }
        Samples sum{};
        for(unsigned i=0;i<peers.size();++i) peers[i].add(sum,gains[i]);
        together.apply(sum,kTogether);
        work(std::span<float>(sum));
        // Limit the shared mono signal first to preserve stereo direction.
        pan=std::clamp(pan,-1.f,1.f);
        volume=std::clamp(volume,0.f,1.f);
        float left=volume*std::sqrt(.5f*(1-pan)),right=volume*std::sqrt(.5f*(1+pan));
        for(unsigned i=0;i<block;++i){
            float t=std::min(1.f,float(i+1)/240);
            float voice=sum[i];
            interleavedStereo[2*i]=voice*std::lerp(previousLeft,left,t);
            interleavedStereo[2*i+1]=voice*std::lerp(previousRight,right,t);
        }
        previousLeft=left;
        previousRight=right;
    }
};
} // namespace ac6
