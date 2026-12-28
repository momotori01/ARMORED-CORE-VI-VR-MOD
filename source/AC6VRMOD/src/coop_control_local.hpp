#pragma once
#include "coop_control.hpp"

namespace ac6::control {
// Single simulation owner, one independent duplex stream per admitted or
// joining peer. One poll consumes at most one packet, even if rejected.
// Never rebind a closed object. Reconnect with a new authenticated route.
class LocalPair final {
public:
    static constexpr unsigned capacity=8;
private:
    struct Queue final : Transport {
        struct Frame {
            std::array<std::uint8_t,128> bytes{};
            std::size_t size{};
        };
        const Route origin;
        const Route receiver;
        std::array<Frame,capacity> messages{};
        unsigned first{},count{};
        bool active=true;
        Queue(Route from,Route to):origin(from),receiver(to){}
        bool enqueue(Route from,Input data) override {
            if(!active || from!=origin || count==capacity ||
               data.empty() || data.size()>messages[0].bytes.size()) return false;
            auto& slot=messages[(first+count)%capacity];
            std::copy(data.begin(),data.end(),slot.bytes.begin());
            slot.size=data.size();
            ++count;
            return true;
        }
        template<class Deliver>
        std::optional<Event> poll(Deliver deliver){
            if(!active || !count) return {};
            auto packet=messages[first];
            auto result=deliver(receiver,Input(packet.bytes).first(packet.size));
            // Retain exactly this packet until local loading / playback
            // catches up. It has not advanced the receiving route serial.
            if(result==Event::MissionWait || result==Event::EditWait) return result;
            messages[first]={};
            first=(first+1)%capacity;
            --count;
            return result;
        }
        void close(){active=false;count=first=0;messages={};}
    };
    Queue toGuest,toHost;
public:
    Host host;
    Guest guest;
    LocalPair(Route h,CoopInvite& authority,Route g,CoopInviteSteam& source,
              CoopInvite& membership,CoopMenu& screen)
        :toGuest(h,g),toHost(g,h),host(h,toGuest,authority),
         guest(g,toHost,source,membership,screen){
        if(!h.valid() || !g.valid() || h.entry.room!=g.entry.room ||
           h.entry.access!=g.entry.access || h.local!=g.peer ||
           h.peer!=g.local || h.connection!=g.connection) close();
    }
    bool active() const {return toHost.active && toGuest.active;}
    void close(){
        toHost.close();toGuest.close();
        host.retire();guest.retire();
    }
    template<class Verify>
    std::optional<Event> pollHost(Verify verify){
        return toHost.poll([&](Route r,Input bytes){return host.receive(r,bytes,verify);});
    }
    // Present the same independently verified observation as a network
    // receiver would. Only poll this direction for an expected restart.
    std::optional<Event> pollRestart(CoopMission& mission,const CoopMission::Restart& proof){
        return toHost.poll([&](Route r,Input bytes){return host.receiveRestart(r,bytes,mission,proof);});
    }
    std::optional<Event> pollGuest(){
        return toGuest.poll([&](Route r,Input bytes){return guest.receive(r,bytes);});
    }
};
} // namespace ac6::control
