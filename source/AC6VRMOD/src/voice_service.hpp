#pragma once
#include "voice_radio.hpp"
#include "coop_voice_feed.hpp"
#include "voice_loop.hpp"
#include <chrono>
#include <condition_variable>
#include <thread>
#include <mutex>
#include <utility>

extern "C" {
__declspec(dllimport) void* __stdcall GetCurrentThread();
__declspec(dllimport) int __stdcall SetThreadPriority(void*,int);
}
namespace ac6 {
// How long the worker goes on when the presentation stands still.
struct VoiceHold {
    std::chrono::milliseconds all{250};
    bool lobby{};   // no consent of a mission behind it: voice_lobby.hpp decides, and a microphone may be missing
};
// What is true now, for the lamps.
struct VoiceNow {
    bool running{},open{},missing{};
    float own{};                          // how loud the own voice goes out
    VoiceRoom room{};
    std::array<float,3> others{};         // by the slots of `room`
    VoiceFall fall{};                     // what a shutdown is doing to the voices
};
// The presentation thread owns the cockpit. One audio worker opens a fresh
// backend pair for each manual activation of an authenticated sortie.
template<class Device,class Transport>
class VoiceWorker {
    using Clock=std::chrono::steady_clock;
    static constexpr std::chrono::milliseconds period{20};
public:
    // What may wait from before the switch: the others stop sending within a second (VoiceExchange::mute).
    static constexpr unsigned drainMost=1024;
private:
    std::mutex guard;
    std::condition_variable changed;
    VoiceStatus latest{};
    Clock::time_point stamp{};
    std::optional<VoiceRoom> members;
    std::uint64_t generation{};
    std::thread worker;
    bool done{},waitingForOff=true,active{},failed{};
    // Latch this transition until consumed in the same activation.
    bool pendingMute{};
    VoiceExchange& exchange;
    const VoiceHold hold;
    const std::chrono::milliseconds& timeout=hold.all;
    VoiceNow shown{};

    // The transport can still have messages from before manual reactivation.
    // Remember sequence numbers only. Keep out-of-order delivery within the
    // current activation for VoiceRx to sort.
    using Numbers=std::array<std::optional<uint32_t>,3>;
    VoiceRoom previous{};
    Numbers newest{};
    template<class Valid> struct Channel {
        Transport transport;
        const VoiceRoom& room;
        Numbers& seen;
        Numbers floor;
        bool sent{};
        Valid valid;
        VoiceExchange& exchange;
        Channel(const VoiceRoom& room,Numbers& seen,Valid valid,VoiceExchange& exchange):
            room(room),seen(seen),floor(seen),valid(valid),exchange(exchange){}
        static bool after(uint32_t seq,std::optional<uint32_t> last){
            return !last || (seq!=*last && seq-*last<0x80000000u);
        }
        bool accept(uint64_t peer,std::span<const uint8_t> bytes){
            auto slot=room.slot(peer);
            auto seq=VoiceLink::packetNumber(room,bytes);
            if(slot && !seq) voiceTally().friendly(peer,[](VoiceNumbers::Friend& f){++f.other;});
            if(!slot || !seq || !after(*seq,floor[*slot])) return false;
            if(after(*seq,seen[*slot])) seen[*slot]=seq;
            return true;
        }
        bool open(uint64_t self,std::span<const uint64_t> peers){
            if(!transport.open(self,peers)) return false;
            if(drain()) return true;
            transport.close();
            return false;
        }
        bool drain(){
            VoiceLink::Packet packet{};
            // A poll that skipped only invalid messages returns SIZE_MAX.
            // It uses one retry, never indicating a clean queue.
            for(unsigned i=0;i<drainMost && valid();++i){
                uint64_t peer{};
                size_t n=transport.receive(peer,packet);
                if(!n){floor=seen;return true;}
                if(n==packet.size()) accept(peer,packet);
            }
            // A continuously full queue cannot prove that startup is clean.
            if(valid()) voiceTally().trouble(VoiceTally::Trouble::Backlog);
            return false;
        }
        void close(){transport.close();}
        bool connected() const {return transport.connected();}
        bool send(uint64_t peer,std::span<const uint8_t> bytes){
            // A radio that is off gets nothing. That is no fault of the line.
            if(!exchange.listens(peer)){
                voiceTally().friendly(peer,[](VoiceNumbers::Friend& f){++f.off;});
                return sent=true;
            }
            bool ok=transport.send(peer,bytes);
            voiceTally().friendly(peer,[ok](VoiceNumbers::Friend& f){++(ok?f.sent:f.refused);});
            sent|=ok;
            return ok;
        }
        size_t receive(uint64_t& peer,std::span<uint8_t> bytes){
            size_t n=transport.receive(peer,bytes);
            // Invalid length counts against the radio's per-tick work budget.
            if(n==bytes.size() && !accept(peer,bytes)) return 1;
            if(n && n<bytes.size()) voiceTally().friendly(peer,[](VoiceNumbers::Friend& f){++f.other;});
            return n;
        }
    };

    // Only the worker touches nextSequence. A rapid OFF -> ON or a slow
    // callback followed by a catch-up tick must not reuse a packet number.
    std::uint64_t nextSequence{};
    void session(std::uint64_t observed,VoiceRoom room,VoiceStatus initial){
        auto valid=[&]{
            std::lock_guard lock(guard);
            return generation==observed && Clock::now()-stamp<timeout &&
                   (!room.voiceLease || exchange.valid(room.voiceLease));
        };
        if(!valid()) return;
        // Whatever ends this session, the lamps go out: after the microphone is closed.
        struct Lamps {
            VoiceWorker& of;
            ~Lamps(){std::lock_guard lock(of.guard);of.shown={};}
        } lamps{*this};
        Device device;
        Numbers kept{};
        if(room.lobby==previous.lobby && room.session==previous.session &&
           room.sortie==previous.sortie && room.self==previous.self){
            for(unsigned i=0;i<room.count && i<kept.size();++i)
                if(auto old=previous.slot(room.peers[i])) kept[i]=newest[*old];
        }
        newest=kept;
        previous=room;
        Channel transport(room,newest,valid,exchange);
        auto now=std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch());
        nextSequence=(std::max)(nextSequence,std::uint64_t(now/period));
        VoiceRadio radio(room,std::uint32_t(nextSequence),device,transport);
        // Device negotiation may have blocked since the first drain. Do
        // not expose pre-ready audio or its duplicates to the new listener.
        if(!radio.start(initial,valid) || !transport.drain() || !transport.connected()) return;
        auto refresh=[&](VoiceStatus& state,VoiceStage stage){
            std::lock_guard lock(guard);
            if(generation!=observed || !latest.enabled || Clock::now()-stamp>=timeout) return false;
            if(stage==VoiceStage::Capture){
                state=latest;
            }else{
                state.place=latest.place;
                state.mute=latest.mute;
                state.volume=std::exchange(pendingMute,false)?0.f:latest.volume;
                state.chime=latest.chime;
                state.chimeKind=latest.chimeKind;
            }
            if(hold.lobby) state.listen=latest.listen;
            const auto loud=exchange.levels();
            state.own=loud.own;
            state.gains=loud.slots(room);
            return true;
        };
        auto next=Clock::now()+period;
        unsigned missed=0;
        for(;;){
            VoiceStatus state;
            {
                std::unique_lock lock(guard);
                changed.wait_until(lock,(std::min)(next,stamp+timeout),[&]{return generation!=observed;});
                if(generation!=observed || Clock::now()-stamp>=timeout) return;
                if(Clock::now()<next) continue;
                state=latest;
                shown={true,radio.open(),radio.missing(),radio.ownLevel(),room,radio.levels(),radio.fall()};
            }
            ++nextSequence;
            const float behind=std::chrono::duration<float,std::milli>(Clock::now()-next).count();
            voiceTally().note([&](VoiceNumbers& n){n.slow+=behind>20;n.longest=(std::max)(n.longest,behind);});
            transport.sent=false;
            if(!radio.tick(state,valid,refresh)) return;
            if(transport.sent || (state.lobby && !radio.open()) || radio.cut()) missed=0;
            else if(++missed>=25){voiceTally().trouble(VoiceTally::Trouble::Unsent,voiceTally().refused());return;}
            next+=period;
            if(Clock::now()>=next) next=Clock::now()+period;
        }
    }
    void run(){
        // A block every 20 ms, also while a load of the game keeps every processor busy (2: THREAD_PRIORITY_HIGHEST).
        SetThreadPriority(GetCurrentThread(),2);
        std::uint64_t observed=0;
        std::unique_lock lock(guard);
        for(;;){
            changed.wait(lock,[&]{return done || observed!=generation;});
            if(done) return;
            observed=generation;
            if(!members || !latest.enabled) continue;
            auto room=*members;
            auto initial=latest;
            lock.unlock();
            // Never let a backend exception leave a joinable but dead worker.
            // Session-local RAII closes the endpoints before accepting a retry.
            try{session(observed,room,initial);}
            catch(...){}
            lock.lock();
            if(generation==observed) failed=true;
        }
    }
    void cancel(){
        latest.enabled=false;
        pendingMute=false;
        failed=false;
        if(active){active=false;++generation;changed.notify_one();}
    }
public:
    VoiceWorker():exchange(voiceExchange()){}
    explicit VoiceWorker(VoiceExchange& feed,VoiceHold patience={}):exchange(feed),hold(patience){}
    VoiceWorker(const VoiceWorker&)=delete;
    VoiceWorker& operator=(const VoiceWorker&)=delete;
    VoiceNow now(){std::lock_guard lock(guard);return shown;}
    ~VoiceWorker(){
        if(worker.joinable()){
            {std::lock_guard lock(guard);done=true;++generation;changed.notify_one();}
            worker.join();
        }
    }
    void update(std::optional<VoiceRoom> room,VoiceStatus state,VoicePanel& panel){
        std::lock_guard lock(guard);
        // Solo and fitting users can operate the hardware and lamp locally.
        // Both entering and leaving a real room still require disarming.
        if(!members && !room) return;
        const auto now=Clock::now();
        // The presentation stood still, a load or a hitch: the worker has closed the microphone after `timeout`. The
        // switch is still on, so the channel opens again now, with nothing of the time in between.
        const bool usable=room && room==members && state.enabled && panel.enabled &&
                          (!room->voiceLease || exchange.valid(room->voiceLease));
        if(active && now-stamp>=timeout && usable && (room->voiceLease || hold.lobby)) cancel();
        // Somebody came or went on the same sortie: a new channel for the new members, the switch stays.
        if(active && !failed && room && members && room!=members && (room->voiceLease || hold.lobby) && room->continues(*members) &&
           state.enabled && panel.enabled && now-stamp<timeout){
            members=room;
            ++generation;
            changed.notify_one();
        }
        // Reject a stale publication even if the worker was inside a read
        // when the render thread paused and has not yet observed the timeout.
        if(room!=members || !room || failed || (room->voiceLease && !exchange.valid(room->voiceLease)) ||
           (active && now-stamp>=timeout) ||
           !state.enabled || !panel.enabled){
            cancel();
            members=room;
            waitingForOff=panel.enabled;
            panel.set(false);
            return;
        }
        if(waitingForOff){panel.set(false);return;}
        pendingMute=!(state.volume>0) || (active && pendingMute);
        latest=state;
        stamp=now;
        if(!active){
            if(!worker.joinable()){
                try{worker=std::thread([this]{run();});}
                catch(...){cancel();panel.set(false);waitingForOff=true;return;}
            }
            active=true;
            ++generation;
            changed.notify_one();
        }
    }
};
using VoiceService=VoiceWorker<VoiceMouth,VoiceLine>;
} // namespace ac6
