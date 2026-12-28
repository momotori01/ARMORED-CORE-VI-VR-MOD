#pragma once
#include "coop_lobby.hpp"

namespace ac6 {
// One local, serialized Steam event stream. Never deserialize these inputs
// from COOP packets. Only Join and Grant are transport payloads. The source
// cannot create, publish, invite or join.
class CoopInvite {
public:
    using Id=CoopLobby::Id;
    enum class Access { Invited, Friends };
    struct Entry {
        Id room{},generation{}; // new local generation on every create/enter
        Access access{Access::Invited}; // local choice, fixed for this entry
        bool operator==(const Entry&) const=default;
    };
    struct Join {
        Id room{},host{},guest{},attempt{};
        bool operator==(const Join&) const=default;
    };
    struct PendingJoin {Entry entry;Join request;}; // retained locally, never on wire
    struct Grant {Join request;};
    struct Invitation {
        Entry entry{};
        Id serial{},from{},to{}; // monotonically numbered local receipts
        bool manual{},confirmed{},friendConfirmed{};
    };
    struct Snapshot {
        Entry entry{};
        Id local{},owner{};
        bool loggedIn{},inviteOnly{};
        std::array<CoopLobby::Member,4> members{};
        unsigned count{}; // actual count; never truncate an oversized room
    };
    struct Source {
        virtual ~Source()=default;
        // Complete local verification, including friendship relative to local.
        // Return {} if the room or login can no longer be read.
        virtual Snapshot read() noexcept=0;
    };

    explicit CoopInvite(Source& adapter):source(adapter){}
    CoopInvite(const CoopInvite&)=delete;
    CoopInvite& operator=(const CoopInvite&)=delete;

    // Only a successful local creation may establish the host role. Becoming
    // owner of an existing room is never a creation event.
    bool created(Entry e,Id creator){
        if(!begin(e)) return false;
        local=owner=creator;
        lobby.emplace(local,e.room);
        return refresh(e);
    }
    // Successful entry correlated with the original, manually accepted invite.
    bool entered(const Invitation& accepted){
        if(accepted.entry.access!=Access::Invited || !begin(accepted.entry)) return false;
        if(!consume(accepted)) return close();
        local=accepted.to;
        owner=accepted.from;
        client.emplace(local,current.room,owner);
        return refresh(current);
    }
    // Local send result only. A user already in the room cannot turn an
    // unsolicited entry into an invitation retroactively.
    bool sent(const Invitation& receipt){
        if(!lobby || current.access!=Access::Invited || receipt.entry!=current) return false;
        auto s=source.read();
        if(!sync(s,0) || !consume(receipt) || receipt.from!=local) return false;
        for(unsigned i=0;i<s.count;++i) if(s.members[i].id==receipt.to) return false;
        return lobby->invited(receipt.to,receipt.friendConfirmed,receipt.confirmed);
    }
    // Selected Steam lobby -> host-approved MOD squad. Only call for a live
    // authenticated request on the current connection. The reply is a grant
    // for that request, not a Steam invitation. Send must not re-enter us.
    template<class Send>
    bool approve(Entry e,Id sender,Id currentAttempt,const Join& request,Send send){
        if(!lobby || !active(e) || e.access!=Access::Friends || !sender || sender==local ||
           !currentAttempt || request!=Join{e.room,local,sender,currentAttempt}) return false;
        const auto s=source.read();
        if(!sync(s,0) || lobby->session().deployed() || lobby->session().pilot(sender)) return false;
        for(unsigned i=0;i<s.count;++i){
            const auto& m=s.members[i];
            if(m.id!=sender) continue;
            if(!m.authenticated || !m.friendConfirmed) return false;
            // CoopLobby reserves a seat only after the host actually sent
            // permission. The Steam membership itself never grants that seat.
            bool granted=send(sender,Grant{request});
            if(!granted || !active(e) || !lobby ||
               !lobby->invited(sender,m.friendConfirmed,granted)) return false;
            if(!refresh(e)) return false;
            if(lobby->session().pilot(sender)) return true;
            lobby->cancelInvite(sender);
            return false;
        }
        return false;
    }
    // Compare against the locally initiated request, not fields from the reply.
    bool joined(Entry e,Id sender,const PendingJoin& pending,const Grant& grant){
        const auto& requested=pending.request;
        if(e.access!=Access::Friends || pending.entry!=e || requested.room!=e.room || !requested.attempt ||
           !sender || sender!=requested.host || !requested.guest || sender==requested.guest ||
           grant.request!=requested || current.room || e.generation<=lastGeneration) return false;
        const auto s=source.read();
        if(s.entry!=e || s.local!=requested.guest || s.owner!=sender || !begin(e)) return false;
        owner=sender;
        local=requested.guest;
        client.emplace(local,e.room,owner);
        return sync(s,0);
    }
    bool cancel(Entry e,Id peer){
        return lobby && e==current && lobby->cancelInvite(peer);
    }
    // Re-read on member entry, authentication, ownership and privacy updates,
    // and before using the policy objects in each simulation batch.
    bool refresh(Entry e){
        if(!active(e)) return false;
        return sync(source.read(),0);
    }
    bool left(Entry e,Id peer){
        if(!active(e)) return false;
        if(!peer || peer==local || peer==owner) return close();
        if(lobby) lobby->cancelInvite(peer);
        return sync(source.read(),peer);
    }
    void leave(Entry e){
        if(active(e)) close();
    }
    // Borrow only until the next event. Pass the original entry associated
    // with the work item, including for late callbacks to the same room.
    CoopLobby* host(Entry e){return active(e) && lobby ? &*lobby : nullptr;}
    CoopGuest* guest(Entry e){
        return active(e) && client && (!waiting || client->roster()) ? &*client : nullptr;
    }
    // Full count for CoopMenu::project, including unadmitted members.
    unsigned memberCount(Entry e) const {return active(e) ? membersSeen : 0;}

private:
    Source& source;
    Entry current{};
    Id local{},owner{},lastGeneration{},lastReceipt{};
    std::optional<CoopLobby> lobby;
    std::optional<CoopGuest> client;
    unsigned membersSeen{};
    bool waiting{};

    bool active(Entry e) const {return current.room && e==current;}
    bool begin(Entry e){
        if(current.room || !e.room || e.generation<=lastGeneration ||
           (e.access!=Access::Invited && e.access!=Access::Friends)) return false;
        lastGeneration=e.generation;
        current=e;
        return true;
    }
    bool consume(const Invitation& receipt){
        if(receipt.serial<=lastReceipt) return false;
        lastReceipt=receipt.serial;
        return receipt.manual && receipt.confirmed && receipt.friendConfirmed &&
               receipt.from && receipt.to && receipt.from!=receipt.to;
    }
    bool close(){
        if(lobby) lobby->close();
        if(client) client->close();
        lobby.reset();
        client.reset();
        current={};
        local=owner=0;
        membersSeen=0;
        waiting=false;
        return false;
    }
    // Wait for all peers before launch. During a sortie, CoopGuest::sync
    // independently verifies every deployed pilot. A missing/unverified
    // self or host, however, ends this entry altogether.
    bool guestMembers(std::span<const CoopLobby::Member> all){
        bool me=false,hostVerified=false;
        waiting=false;
        for(std::size_t i=0;i<all.size();++i){
            const auto& m=all[i];
            if(!m.id) return false;
            for(std::size_t j=0;j<i;++j) if(m.id==all[j].id) return false;
            if(m.id==owner) hostVerified=m.authenticated && m.friendConfirmed;
            else if(m.id==local) me=m.authenticated;
            else if(!m.authenticated) waiting=true;
        }
        return me && hostVerified;
    }
    bool sync(const Snapshot& s,Id departed){
        // In Friends mode the MOD roster remains grant-only even when Steam
        // does not expose the room's visibility. Preserve the raw Steam flag.
        const bool restricted=s.inviteOnly || current.access==Access::Friends;
        if(s.entry!=current || !local || !owner || !s.loggedIn || !restricted ||
           s.local!=local || s.owner!=owner || s.count>s.members.size()) return close();
        std::span<const CoopLobby::Member> all{s.members.data(),s.count};
        if(client && !guestMembers(all)) return close();
        auto apply=[&](std::span<const CoopLobby::Member> members){
            if(lobby) return lobby->sync(current.room,local,owner,restricted,members);
            return client->sync(current.room,local,owner,restricted,members) || waiting;
        };
        // A late read may already include the same ID again. First expire the
        // old pilot, Ready state and sortie, even when the ID set is unchanged.
        if(departed){
            std::array<CoopLobby::Member,4> remaining{};
            unsigned count=0;
            for(const auto& m:all) if(m.id!=departed) remaining[count++]=m;
            if(count<s.count && !apply({remaining.data(),count})) return close();
        }
        if(!apply(all)) return close();
        membersSeen=s.count;
        return true;
    }
};
} // namespace ac6
