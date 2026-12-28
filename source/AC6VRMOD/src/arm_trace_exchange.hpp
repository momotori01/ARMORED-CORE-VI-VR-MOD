#pragma once
#include "arm_trace_session.hpp"
#include <mutex>
#include "coop_restart_hands.hpp"

namespace ac6::armtrace {
// One simulation producer, one Present thread. Transfer only values. No locks
// across XR calls, pad publication, lobby operations or packet delivery.
class Exchange {
public:
    using Lease=CoopLobby::Id;
    struct Ticket {Lease owner{};Time when{};};
    struct Output {Time when{};Frame pose{};bool confirmed{};};
private:
    std::mutex lock;
    Lease serial{},owner{},epoch{};
    Time window{},inFlight{};
    Session pending{};
    Output latest{};
    // Skeleton bindings of the session behind `latest`, for the AC's own arms.
    std::array<std::uint64_t,2> inUse{},latestBinding{};
    friend class Signals;
    // Separate from Output, which is used for remote arm animation.
    std::optional<RestartHands> seat;
    Lease seatSerial{};
    std::optional<RestartHands> takeSeat(Lease key,Time t,Lease& serialNumber){
        std::lock_guard guard(lock);
        if(!key || key!=owner || !seat || seat->when!=t) return {};
        serialNumber=seatSerial;
        auto value=seat;
        seat.reset();
        return value;
    }
    void clear(){
        ++epoch;
        seat.reset();++seatSerial;
        window=inFlight=0;
        pending={};
        latest={};
        inUse=latestBinding={};
    }
public:
    Lease claim(){
        std::lock_guard guard(lock);
        clear();
        return owner=serial==UINT64_MAX?0:++serial;
    }
    // Solo play uses the channel only while no co-op sortie holds it, and a
    // co-op claim() takes it over at any time.
    Lease claimIdle(){
        std::lock_guard guard(lock);
        if(owner) return 0;
        clear();
        return owner=serial==UINT64_MAX?0:++serial;
    }
    void retire(Lease key){
        std::lock_guard guard(lock);
        if(key && owner==key){owner=0;clear();}
    }
    void cancel(Lease key){
        std::lock_guard guard(lock);
        if(key && owner==key) clear();
    }
    bool owns(Lease key){
        std::lock_guard guard(lock);
        return key && owner==key;
    }
    // Simulation side. Never retime a snapshot from a previous pair.
    Time requested(Lease key){
        std::lock_guard guard(lock);
        return key && key==owner?window:0;
    }
    bool stage(Lease key,Time t,const Session& session){
        std::lock_guard guard(lock);
        if(!key || key!=owner || !window || window!=t) return false;
        pending=session.current(t)?session:Session{};
        if(pending.current(t)) pending.epoch=epoch;
        else latest={}; // A withdrawn local assignment cannot keep sending the prior ON.
        return pending.current(t);
    }
    // What the controlled AC's own arms do now, in solo play and in co-op alike.
    // Unconfirmed pairs (no pad accepted, so no proof that the weapons are held
    // safe) return the arms to the game.
    struct Local {std::array<std::uint64_t,2> binding{};Frame pose{};};
    Local local(){
        std::lock_guard guard(lock);
        return owner && latest.confirmed?Local{latestBinding,latest.pose}:Local{};
    }
    Output result(Lease key){
        std::lock_guard guard(lock);
        return key && owner==key?latest:Output{};
    }

    // Present side. A missed pair closes the previous selection immediately.
    void request(Time t){
        std::lock_guard guard(lock);
        if(!owner || t<=0 || t<=latest.when){clear();return;}
        pending={};
        window=t;
        inFlight=0;
    }
    template<class Display,class Ready>
    Ticket begin(Display& display,Time t,Ready ready){
        Session input{};
        Ticket ticket{};
        {
            std::lock_guard guard(lock);
            if(owner && t>0 && t==window){
                ticket={owner,t};
                inFlight=t;
                input=pending;
            }else clear();
            window=0;
            pending={};
        }
        if(!input.current(t) || !ready()) ticket={};
        else{
            std::lock_guard guard(lock);
            if(owner!=ticket.owner || inFlight!=t) ticket={};
            else for(unsigned i=0;i<2;++i) inUse[i]=input.rigs()[i].binding;
        }
        display.updateArmTrace(ticket.owner?input:Session{});
        return ticket;
    }
    template<class Display>
    void finish(const Display& display,Ticket ticket,bool padAccepted){
        Frame pose{};
        bool confirmed=false;
        const auto selected=display.traceMask();
        if(ticket.owner && padAccepted){
            auto result=display.traceOutput(ticket.when);
            if(result && result->enabled==selected && result->enabled<=both &&
               !(result->driven&~result->enabled)){
                pose=*result;
                confirmed=true;
                // Invalid tracking loses motion, never the local noncombat flag.
                for(unsigned i=0;i<2;++i)
                    if(!detail::valid(pose.arm[i])) pose.driven&=~(1u<<i);
            }
        }
        std::optional<RestartHands> captured;
        if constexpr(requires{display.restartInput();}){
            if(!ticket.owner && !selected && !padAccepted) captured=display.restartInput();
        }
        std::lock_guard guard(lock);
        if(ticket.owner && (ticket.owner!=owner || ticket.when!=inFlight)) return;
        ++seatSerial;
        seat=owner && inFlight && captured && captured->when==inFlight ? captured : std::nullopt;
        if(!ticket.owner){
            latest={inFlight,{}};
            inFlight=0;
            return;
        }
        // A missing pad on entry is the normal one-pair boundary. A failed
        // submission while selected requires a fresh toggle on recovery.
        if(!padAccepted && selected) ++epoch;
        latest={ticket.when,pose,confirmed};
        latestBinding=inUse;
        inFlight=0;
    }
};
inline Exchange& armExchange(){static Exchange channel;return channel;}
} // namespace ac6::armtrace
