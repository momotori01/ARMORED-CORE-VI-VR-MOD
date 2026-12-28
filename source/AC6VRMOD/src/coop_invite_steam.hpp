#pragma once
#include "coop_invite.hpp"
#include <memory>
#include <utility>

namespace ac6 {
// One local simulation thread. Select the entry from the local create/join
// operation, never from a packet. No callback dispatch or Steam mutations.
class CoopInviteSteam final : public CoopInvite::Source {
public:
    using Id=CoopInvite::Id;
    using Entry=CoopInvite::Entry;
    using Access=CoopInvite::Access;
    using Snapshot=CoopInvite::Snapshot;
    struct Api {
        virtual ~Api()=default;
        virtual Id local() noexcept=0; // zero when not logged on
        virtual int relationship(Id peer) noexcept=0;
        virtual Id owner(Id room) noexcept=0;
        virtual int count(Id room) noexcept=0;
        virtual Id member(Id room,int index) noexcept=0;
    };
    // The public getters do not attest either fact. A trusted local verifier
    // can supply current independent evidence; absence always denies it.
    struct Checks {
        virtual ~Checks()=default;
        virtual bool inviteOnlyNow(Entry,Id /*local*/,Id /*owner*/) noexcept {return false;}
        virtual bool authenticated(Entry,Id /*local*/,Id /*peer*/) noexcept {return false;}
    };
    static std::unique_ptr<Api> attach() noexcept; // initialized Windows x64 game only
    explicit CoopInviteSteam(Api& steam,Checks* checks=nullptr):api(steam),proof(checks){}
    CoopInviteSteam(const CoopInviteSteam&)=delete;
    CoopInviteSteam& operator=(const CoopInviteSteam&)=delete;

    Id local() const noexcept {return api.local();}
    bool occupied() const noexcept {return selected.room!=0;}
    bool isFriend(Id self,Id peer) const noexcept {
        return self && peer && self!=peer && local()==self &&
               api.relationship(peer)==friendRelationship && local()==self;
    }
    bool select(Entry e,Id self,Id host) noexcept {
        if(!e.room || e.generation<=lastGeneration || !self || !host || selected.room ||
           (e.access!=Access::Invited && e.access!=Access::Friends)) return false;
        selected=e;
        lastGeneration=e.generation;
        expectedLocal=self;
        expectedHost=host;
        return true;
    }
    void clear(Entry e) noexcept {
        if(e==selected){selected={};expectedLocal=expectedHost=0;lockedEnter=false;}
    }

    // Only for synchronous delivery of a correlated Steam LobbyEnter_t.
    // m_bLocked describes entry time, not subsequent changes via SetLobbyType.
    // Consume it at most once and never let it escape the callback.
    template<class Deliver>
    bool duringEnter(Entry e,Id resultRoom,unsigned response,bool locked,Deliver deliver){
        if(!selected.room || e!=selected || e.generation==lastEnter) return false;
        lastEnter=e.generation;
        if(resultRoom!=e.room || response!=1 || (!locked && e.access==Access::Invited)){
            clear(e);
            return false;
        }
        lockedEnter=locked;
        struct Reset {bool& flag;~Reset(){flag=false;}} reset{lockedEnter};
        return deliver();
    }

    // Local Join action after entering a friend's Steam room. The connection
    // supplies a fresh attempt ID. No Steam message is sent by this reader.
    std::optional<CoopInvite::PendingJoin> request(Entry e,Id attempt) noexcept {
        if(e!=selected || e.access!=Access::Friends || !attempt ||
           expectedLocal==expectedHost) return {};
        auto s=read();
        for(unsigned i=0;i<s.count;++i){
            const auto& m=s.members[i];
            if(m.id==s.owner && m.friendConfirmed && m.authenticated)
                return CoopInvite::PendingJoin{e,{e.room,s.owner,s.local,attempt}};
        }
        return {};
    }

    Snapshot read() noexcept override {
        const bool atEntry=std::exchange(lockedEnter,false);
        if(!selected.room || local()!=expectedLocal) return {};
        Snapshot s{};
        s.entry=selected;
        s.local=expectedLocal;
        s.owner=api.owner(selected.room);
        if(s.owner!=expectedHost) return {};
        int n=api.count(selected.room);
        if(n<1 || n>static_cast<int>(s.members.size())) return {};
        s.count=static_cast<unsigned>(n);
        bool selfSeen=false,hostSeen=false;
        for(int i=0;i<n;++i){
            Id id=api.member(selected.room,i);
            if(!id) return {};
            for(int j=0;j<i;++j) if(s.members[j].id==id) return {};
            selfSeen|=id==s.local;
            hostSeen|=id==s.owner;
            s.members[i].id=id;
        }
        if(!selfSeen || !hostSeen) return {};
        s.inviteOnly=atEntry || (selected.access==Access::Invited && proof &&
                                 proof->inviteOnlyNow(selected,s.local,s.owner));
        if(!s.inviteOnly && selected.access!=Access::Friends) return {};
        for(int i=0;i<n;++i){
            auto& m=s.members[i];
            if(m.id==s.local){m.authenticated=true;continue;}
            m.friendConfirmed=api.relationship(m.id)==friendRelationship;
            m.authenticated=proof && proof->authenticated(selected,s.local,m.id);
        }
        // Detect mid-read replacement even when the member count is unchanged.
        if(api.count(selected.room)!=n) return {};
        for(int i=0;i<n;++i){
            const auto& m=s.members[i];
            if(api.member(selected.room,i)!=m.id) return {};
            if(m.friendConfirmed && api.relationship(m.id)!=friendRelationship) return {};
        }
        if(api.owner(selected.room)!=s.owner || local()!=s.local) return {};
        s.loggedIn=true;
        return s;
    }
private:
    static constexpr int friendRelationship=3; // k_EFriendRelationshipFriend
    Api& api;
    Checks* proof;
    Entry selected{};
    Id expectedLocal{},expectedHost{},lastGeneration{},lastEnter{};
    bool lockedEnter{};
};
} // namespace ac6
