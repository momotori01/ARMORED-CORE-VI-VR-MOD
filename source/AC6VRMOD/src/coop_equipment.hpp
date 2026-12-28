#pragma once
#include "coop_streams.hpp"
#include "coop_menu_prep.hpp"
#include "aux_switches.hpp"

namespace ac6::equipment {
using Id=CoopLobby::Id;
using Entry=CoopInvite::Entry;
using Slot=AuxSwitches::Slot;
using Parts=std::array<Id,4>; // private installed instances, zero = confirmed empty
using Layout=std::array<std::uint8_t,4>; // public origin slots only, zero = empty
static_assert(Slot::LeftArm==1 && Slot::RightArm==2 &&
              Slot::LeftShoulder==3 && Slot::RightShoulder==4);
inline bool mount(Slot slot){return slot>=Slot::LeftArm && slot<=Slot::RightShoulder;}

// A new opaque owner-local revision is required even when editing a preset
// in place. Equal model IDs are fine; occupied instance IDs must be unique.
struct Assembly {
    Entry entry;
    Id pilot{},revision{};
    unsigned kits{},known{};
    Parts parts{};
    bool operator==(const Assembly&) const=default;
    bool valid() const {
        if(!entry.room || !entry.generation || !pilot || !revision || kits>65535 || known!=15) return false;
        for(unsigned i=0;i<4;++i) for(unsigned j=0;j<i;++j)
            if(parts[i] && parts[i]==parts[j]) return false;
        return true;
    }
};

// Only these existing control values may cross the garage boundary. Obtain
// a current proof independently from the authenticated owner on every check.
struct Proof {Id room,pilot,plan,revision;unsigned kits;};
class Locker {
    Entry entry;
    Id self,high{};
    std::optional<Assembly> selected;
public:
    Locker(Entry e,Id pilot):entry(e),self(pilot){}
    bool select(const Assembly& fresh){
        if(fresh.entry!=entry || fresh.pilot!=self || fresh.revision<=high || !fresh.valid()) return false;
        selected=fresh;high=fresh.revision;
        return true;
    }
    std::optional<Proof> verify(const Assembly& now,Id plan){
        if(!selected || !plan || now.pilot!=self || now.entry!=entry) return {};
        // An authoritative mismatch retires the prior revision even if the
        // old preset is subsequently replayed. Never silently update a slot.
        if(now!=*selected){selected.reset();return {};}
        return Proof{entry.room,self,plan,high,now.kits};
    }
};

// Use just before host reservation and again before committing a local load.
// The reader must not re-enter the lobby. Do not use incoming menu packets
// or cached Ready votes as evidence of the current assembly.
template<class Read>
bool confirmed(const CoopLobby& lobby,Read read){
    const auto& s=lobby.session();
    if(s.size()<2 || (!s.deployed() && !s.canLaunch()) ||
       (s.deployed() && !lobby.roster())) return false;
    for(unsigned i=0;i<s.size();++i){
        const Id who=s.participant(i);
        const auto* p=s.pilot(who);
        auto proof=read(who);
        if(!p || !proof || proof->room!=lobby.lobbyId() || proof->pilot!=who ||
           proof->plan!=s.revision() || proof->revision!=p->loadout ||
           proof->kits!=p->kits) return false;
    }
    return true;
}

template<class Read>
std::optional<CoopLobby::Roster> launch(CoopMenu& menu,CoopLobby& lobby,Id session,Read read){
    if(!confirmed(lobby,read)) return {};
    return menu.launch(lobby,session);
}

// For the two-stage preparation path the host must obtain a fresh proof
// after loading, before publishing anything to guests. On a failed load the
// owner can roll back only its exact reservation via CoopPrep::failed.
template<class Read>
std::optional<CoopPrep::Launch> reserve(CoopPrep& menu,CoopInvite& gate,Entry entry,Id session,
        const CoopPrep::Catalog& missions,const CoopPrep::Catalog& own,Read read){
    auto* lobby=gate.refresh(entry)?gate.host(entry):nullptr;
    if(!lobby || gate.memberCount(entry)!=lobby->session().size() || !confirmed(*lobby,read))
        return {};
    return menu.sortie(gate,session,missions,own);
}
template<class Read>
bool begin(CoopPrep& menu,CoopInvite& gate,Entry entry,const CoopPrep::Launch& reservation,
           CoopMission& mission,Read read){
    auto* lobby=gate.refresh(entry)?gate.host(entry):nullptr;
    return lobby && gate.memberCount(entry)==lobby->session().size() &&
           lobby->roster()==reservation.roster && confirmed(*lobby,read) &&
           menu.begin(entry,gate,reservation,mission);
}

enum class Action { Swap, Purge };
// Never a packet. The local adapter verifies who owns the machine, active
// sortie, input exclusivity and safety interlocks before submitting a change.
struct Observation {
    Entry entry;
    Id pilot,actor,session,plan,revision,tick,serial;
    unsigned known;
    Parts installed;
};
struct Intent {
    Entry entry;
    Id pilot,actor,session,plan,tick,serial,instance;
    Slot slot;
    Action action;
    bool operator==(const Intent&) const=default;
};

class Station {
    using Routes=streams::detail::Routes<streams::Kind::Equipment,37>;
    const streams::Sortie flight;
    Routes routes;
    const Assembly garage;
    const Id actor;
    Id tick{},last{},sequence{};
    unsigned stopped{};
    bool live{},shown{};
    Layout slots{},expected{};
    std::optional<Intent> pending;
    struct Peer {
        Id tick{},seq{};
        Layout slots{};
        unsigned remaining=15;
        bool visible{};
    };
    std::array<Peer,3> peers{};
    Id self() const {return flight.voice().self;}
    bool down(Id pilot) const {
        auto& r=flight.roster();
        for(unsigned i=0;i<r.count;++i) if(r.members[i]==pilot) return (stopped&(1u<<i))!=0;
        return true;
    }
    Parts instances(Layout map) const {
        Parts parts{};
        for(unsigned i=0;i<4;++i) if(map[i]) parts[i]=garage.parts[map[i]-1];
        return parts;
    }
    bool scope(const Observation& s) const {
        return live && tick && s.tick==tick && s.entry==garage.entry && s.pilot==self() &&
               s.session==flight.roster().sessionId && s.plan==flight.roster().sortie;
    }
    void advance(){
        if(sequence==UINT64_MAX) live=false;
        else ++sequence;
    }
public:
    using Packet=Routes::Packet;
    struct Stamp {
        Id tick{},sequence{};
        bool operator==(const Stamp&) const=default;
    };
    // Use only with an independently authenticated local station. No actor
    // or inventory identifiers are ever sent as part of this stamp.
    std::optional<Stamp> stamp(const streams::Sortie& deployment,Entry entry,Id machine,Id who) const {
        if(flight!=deployment || garage.entry!=entry || actor!=machine || !sample(who)) return {};
        if(who==self()) return Stamp{tick,sequence};
        return Stamp{tick,peers[*flight.voice().slot(who)].seq};
    }
    Station(streams::Sortie f,const CoopMenu& menu,const Assembly& selected,
            const Assembly& loaded,Id localActor)
        :flight(f),routes(f),garage(selected),actor(localActor){
        const auto& s=menu.state();
        live=actor && selected.valid() && selected==loaded && selected.pilot==self() &&
            selected.entry.room==f.lobby() && menu.page()==CoopMenu::Page::Deployed &&
            s.deployed && s.viewer==self() && s.room==f.lobby() &&
            s.session==f.roster().sessionId && s.plan==f.roster().sortie && s.loadout==selected.revision;
        for(unsigned i=0;i<4;++i) if(selected.parts[i]) slots[i]=std::uint8_t(i+1);
    }
    // The owner supplies its current admission and authenticated member on
    // every update. Missing membership permanently retires this station.
    template<class Member>
    bool refresh(Entry current,const Member& member){
        if(!live || current!=garage.entry || !routes.refresh(streams::Sortie::from(member,self())))
            return live=false;
        auto state=member.status();
        if(!state || !state->tick){
            if(tick) live=false;
            return false;
        }
        if(state->tick<tick) return live=false;
        if(state->tick!=tick){
            tick=state->tick;
            stopped=state->downMask;
            shown=false;
            advance();
        }
        return live;
    }
    bool change(const streams::Connection& c,bool up){
        if(!live || !routes.change(c,up)) return false;
        auto& peer=peers[*flight.voice().slot(c.remote)];
        peer.visible=false;
        return true;
    }
    // Compare every slot with the expected installed instances. Never
    // treat a button press, a delayed sample or a partial read as success.
    bool observe(const Observation& s){
        if(!scope(s) || s.serial<=last || down(self())) return false;
        last=s.serial;
        advance();
        const auto next=pending?expected:slots;
        shown=live && s.actor==actor && s.revision==garage.revision &&
              s.known==15 && s.installed==instances(next);
        if(shown){slots=next;pending.reset();}
        return shown;
    }
    std::optional<Intent> intent(Slot slot,Action action) const {
        if(!live || !shown || !mount(slot) || pending || down(self())) return {};
        unsigned i=unsigned(slot)-1;
        if((action==Action::Purge && !slots[i]) ||
           (action==Action::Swap && (i<2 || !slots[i])) ||
           (action!=Action::Swap && action!=Action::Purge)) return {};
        return Intent{garage.entry,self(),actor,flight.roster().sessionId,flight.roster().sortie,
                      tick,last,instances(slots)[i],slot,action};
    }
    // Only after the game has accepted the operation. Until confirmation
    // both local commands and the remote projection are unavailable.
    bool started(const Intent& command){
        if(intent(command.slot,command.action)!=command) return false;
        expected=slots;
        const unsigned i=unsigned(command.slot)-1;
        if(command.action==Action::Purge) expected[i]=0;
        else std::swap(expected[i],expected[i-2]);
        pending=command;shown=false;advance();
        return live;
    }
    std::optional<Layout> sample(Id who) const {
        if(!live || !tick || down(who)) return {};
        if(who==self()) return shown?std::optional{slots}:std::nullopt;
        auto index=flight.voice().slot(who);
        if(!index || !routes.active(who)) return {};
        auto& p=peers[*index];
        if(p.tick!=tick || !p.visible) return {};
        return p.slots;
    }
    template<class Send>
    bool publish(Id peer,Send send) const {
        if(!live || !tick || !sequence) return false;
        std::array<std::uint8_t,37> body{};
        unsigned offset=0;
        for(Id v:{flight.roster().sessionId,flight.roster().sortie,tick,sequence})
            for(unsigned i=0;i<8;++i) body[offset++]=std::uint8_t(v>>(8*i));
        if(auto state=sample(self())){
            body[32]=1;
            std::copy(state->begin(),state->end(),body.begin()+33);
        }
        return routes.send(peer,body,send);
    }
    bool receive(Id from,streams::Input bytes){
        auto body=routes.unwrap(from,bytes);
        if(!live || !tick || body.empty() || body[32]>1) return false;
        auto get=[&](unsigned start){
            Id v=0;
            for(unsigned i=0;i<8;++i) v|=Id(body[start+i])<<(8*i);
            return v;
        };
        auto& p=peers[*flight.voice().slot(from)];
        if(get(0)!=flight.roster().sessionId || get(8)!=flight.roster().sortie ||
           get(16)!=tick || get(24)<=p.seq || (body[32] && down(from))) return false;
        Layout next{};
        unsigned mask=0;
        for(unsigned i=0;i<4;++i){
            unsigned origin=body[33+i];
            if(!origin) continue;
            if(!body[32] || origin>4 || (origin-1)%2!=i%2) return false;
            const unsigned bit=1u<<(origin-1);
            if((mask&bit) || !(p.remaining&bit)) return false;
            mask|=bit;
            next[i]=std::uint8_t(origin);
        }
        if(body[32]) p.remaining=mask;
        p.slots=next;p.visible=body[32]!=0;p.tick=tick;p.seq=get(24);
        return true;
    }
};
} // namespace ac6::equipment
