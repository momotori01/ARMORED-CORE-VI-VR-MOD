#pragma once
#include "coop.hpp"
#include <optional>

namespace ac6 {
// Host-thread policy only. Feed complete lobby snapshots and authenticated
// transport identities from the local adapter, never from packet fields.
class CoopLobby {
public:
    using Id=CoopSession::Id;
    struct Member {
        Id id{};
        bool authenticated{},friendConfirmed{};
    };
    struct Request {
        Id lobby{},pilot{},plan{},sequence{};
    };
    struct Roster {
        Id sessionId{},sortie{};
        std::array<Id,4> members{};
        unsigned count{};
        bool operator==(const Roster&) const=default;
    };
    struct Status {
        Id tick{};
        std::array<Id,4> shutdown{};
        std::array<unsigned,4> kits{};
        unsigned downMask{};
        bool operator==(const Status&) const=default;
        bool resupplies(const Status& before,unsigned count) const {
            if(!before.tick || tick<=before.tick || count<2 || count>4 ||
               shutdown!=before.shutdown || downMask!=before.downMask) return false;
            bool changed=false;
            for(unsigned i=0;i<4;++i){
                if(kits[i]>65535 || kits[i]<before.kits[i] || (i>=count && kits[i])) return false;
                changed|=kits[i]>before.kits[i];
            }
            return changed;
        }
    };

    CoopLobby(Id self,Id privateLobby):host(self),room(privateLobby),squad(self){}
    const CoopSession& session() const {return squad;}
    Id lobbyId() const {return room;}
    Id missionAttempt() const {return valid && squad.deployed()?checkpoint:0;}
    std::optional<Roster> roster() const {
        if(!valid || !squad.deployed()) return {};
        Roster result{deployment,squad.revision(),{},squad.size()};
        for(unsigned i=0;i<result.count;++i) result.members[i]=squad.participant(i);
        return result;
    }
    // Only the local host may record a successful, friend-only invitation.
    bool invited(Id guest,bool isFriend,bool sent){
        if(!valid || squad.deployed() || !guest || squad.pilot(guest) ||
           !isFriend || !sent) return false;
        unsigned reserved=squad.size();
        for(const auto& p:pending){
            if(p.id==guest) return false;
            if(p.id) ++reserved;
        }
        if(reserved>=4) return false;
        for(auto& p:pending) if(!p.id){p.id=guest;return true;}
        return false;
    }
    bool cancelInvite(Id guest){
        for(auto& p:pending) if(guest && p.id==guest){p={};return true;}
        return false;
    }

    // A foreign lobby callback is stale. A current snapshot with a changed
    // owner, missing host or unverifiable membership invalidates this object.
    bool sync(Id lobby,Id local,Id owner,bool inviteOnly,std::span<const Member> members){
        if(closed || lobby!=room) return false;
        if(!host || !room || local!=host || owner!=host || !inviteOnly ||
           members.empty() || members.size()>4) return invalidate();
        for(std::size_t i=0;i<members.size();++i){
            if(!members[i].id) return invalidate();
            for(std::size_t j=0;j<i;++j)
                if(members[i].id==members[j].id) return invalidate();
        }
        auto lookup=[&](Id id)->const Member*{
            for(const auto& m:members) if(m.id==id) return &m;
            return nullptr;
        };
        const auto* me=lookup(host);
        if(!me || !me->authenticated) return invalidate();
        valid=true;
        // Remove departed or revoked guests before considering new joins.
        // Reverse order accommodates CoopSession::leave swapping the last slot.
        for(unsigned i=squad.size();i>1;--i){
            Id id=squad.participant(i-1);
            const auto* m=lookup(id);
            if(m && m->authenticated && m->friendConfirmed) continue;
            if(squad.deployed()) squad.returnToGarage(host,squad.revision());
            squad.leave(id);
        }
        for(auto& p:pending){
            if(!p.id) continue;
            const auto* m=lookup(p.id);
            if(!m){if(p.seen) p={};continue;}
            if(!m->friendConfirmed){p={};continue;}
            p.seen=true;
            if(m->authenticated && squad.admit(host,m->id,true,true)) p={};
        }
        complete=members.size()==squad.size();
        return true;
    }
    void close(){invalidate();}

    // Only local host input may invoke the following four commands.
    bool selectMission(Id mission){return valid && squad.selectMission(host,mission);}
    bool equipHost(Id gear,unsigned kits){return valid && kits<=65535 && squad.equip(host,gear,kits);}
    bool launch(Id plan,Id newSessionId){
        if(!valid || !complete || newSessionId<=deployment || !squad.launch(host,plan)) return false;
        pending={};
        deployment=newSessionId;
        checkpoint=0;
        lastTick=0;
        bossPath=BossPath::Unused;
        return true;
    }
    bool returnToGarage(Id sessionId){
        return valid && deployment==sessionId && squad.returnToGarage(host,squad.revision());
    }

    bool equipGuest(Id sender,const Request& r,Id verifiedGear,unsigned verifiedKits){
        return verifiedKits<=65535 && accept(sender,r) && squad.equip(sender,verifiedGear,verifiedKits);
    }
    bool ready(Id sender,const Request& r,bool value){
        return accept(sender,r) && squad.setReady(sender,r.plan,value);
    }
    bool participant(Id sender,Id claimed,Id sessionId,Id sortie) const {
        return live(sessionId,sortie) && sender && sender!=host && sender==claimed && squad.pilot(sender);
    }

    // Local authority only. Network input may request a restart, but never
    // establish damage, boss kills, kit use or the completion of ignition.
    CoopSession::Recovery resolve(Id sessionId,Id sortie,Id tick,
                                  std::span<const CoopSession::Event> verified){
        if(checkpoint) return {}; // mission-managed sorties need an attempt
        return resolveBatch(sessionId,sortie,tick,verified,{});
    }
    // The host's own REBOOT STANDBY reached READY (coop_reboot.hpp).
    bool standby(Id sessionId,Id sortie,Id pilot,Id shutdown,Id rescuer){
        return live(sessionId,sortie) && squad.standby(sortie,pilot,shutdown,rescuer);
    }
    std::optional<Status> status() const {
        if(!valid || !squad.deployed() || !lastTick) return {};
        Status out{lastTick};
        for(unsigned i=0;i<squad.size();++i){
            const auto& p=*squad.pilot(squad.participant(i));
            out.shutdown[i]=p.shutdown;
            out.kits[i]=p.kits;
            if(p.down) out.downMask|=1u<<i;
        }
        return out;
    }
    bool beginBoss(Id sessionId,Id sortie,Id ordinal,CoopSession::Boss kind){
        if(!live(sessionId,sortie) || (kind!=CoopSession::Boss::SinglePhase &&
           kind!=CoopSession::Boss::TwoPhase && kind!=CoopSession::Boss::IceWorm)) return false;
        if(bossPath==BossPath::Mission || !squad.beginBoss(sortie,ordinal,kind)) return false;
        bossPath=BossPath::Direct;
        return true;
    }
    CoopSession::Progress defeat(Id sessionId,Id sortie,Id ordinal,unsigned stage,unsigned slot){
        if(!live(sessionId,sortie) || bossPath!=BossPath::Direct) return CoopSession::Progress::Ignored;
        return squad.defeat(sortie,ordinal,stage,slot);
    }

private:
    friend class CoopMission;
    Id checkpoint{};
    CoopSession::Recovery resolveBatch(Id sessionId,Id sortie,Id tick,
            std::span<const CoopSession::Event> verified,std::span<const CoopSession::Event> restarts){
        if(!live(sessionId,sortie)) return {};
        auto result=squad.resolveBatch(sortie,tick,verified,restarts);
        if(result.accepted) lastTick=tick;
        return result;
    }
    enum class BossPath { Unused, Direct, Mission };
    BossPath bossPath{};
    bool resupply(Id sessionId,Id sortie,const Status& before,const Status& after){
        if(!live(sessionId,sortie) || status()!=before || !after.resupplies(before,squad.size()) ||
           !squad.resupply(sortie,before.tick,after.tick,after.kits)) return false;
        lastTick=after.tick;
        return true;
    }
    struct Invite {Id id{};bool seen{};};
    std::array<Invite,3> pending{};
    std::array<Id,4> sequence{};
    Id host,room,deployment{},sequencePlan{},lastTick{};
    CoopSession squad;
    bool valid{},complete{},closed{};
    bool live(Id sessionId,Id sortie) const {
        return valid && squad.deployed() && sessionId==deployment && sortie==squad.revision();
    }
    bool invalidate(){
        closed=true;
        valid=complete=false;
        pending={};
        squad=CoopSession{0};
        return false;
    }
    bool accept(Id sender,const Request& r){
        if(!valid || squad.deployed() || !sender || sender!=r.pilot ||
           r.lobby!=room || r.plan!=squad.revision()) return false;
        if(sequencePlan!=r.plan){sequencePlan=r.plan;sequence={};}
        for(unsigned i=1;i<squad.size();++i){
            if(squad.participant(i)==sender && r.sequence>sequence[i]){
                sequence[i]=r.sequence;
                return true;
            }
        }
        return false;
    }
};

// One invited guest, bound to the original host for the lifetime of a lobby.
// The transport authenticates sender identities before delivering notices.
class CoopGuest {
public:
    using Id=CoopLobby::Id;
    using Member=CoopLobby::Member;
    using Roster=CoopLobby::Roster;
    using Status=CoopLobby::Status;

    CoopGuest(Id self,Id privateLobby,Id invitedBy)
        :localId(self),room(privateLobby),host(invitedBy){}
    Id localUser() const {return localId;}
    Id lobbyId() const {return room;}

    bool sync(Id lobby,Id local,Id owner,bool inviteOnly,std::span<const Member> members){
        if(closed || lobby!=room) return false;
        if(!room || !host || !localId || localId==host || local!=localId ||
           owner!=host || !inviteOnly || members.size()<2 || members.size()>4){
            close();
            return false;
        }
        // A guest need not be friends with the other guests. The host has
        // verified invitations; each client checks actual session membership.
        count=0;
        bool authenticated=true;
        unsigned verifiedPilots=0;
        for(const auto& member:members){
            if(!member.id || contains(member.id)){close();return false;}
            ids[count++]=member.id;
            authenticated&=member.authenticated;
            if(active && member.authenticated)
                for(unsigned i=0;i<active->count;++i)
                    if(active->members[i]==member.id) ++verifiedPilots;
        }
        if(!contains(host) || !contains(localId)){close();return false;}
        // Only the frozen launch roster may continue. New arrivals neither
        // join it nor displace a missing or unauthenticated pilot. A future
        // launch still needs the entire current lobby to be verified.
        if(active && verifiedPilots!=active->count) active.reset();
        if(!authenticated) count=0;
        return authenticated || active.has_value();
    }

    // Expected IDs come from the independently confirmed launch, not from
    // the received roster. Both generations survive a return to the garage.
    bool accept(Id sender,Id lobby,Id expectedSession,Id expectedSortie,const Roster& notice){
        if(closed || active || sender!=host || lobby!=room ||
           expectedSession<=lastSession || expectedSortie<=lastSortie ||
           notice.sessionId!=expectedSession || notice.sortie!=expectedSortie ||
           !matches(notice)) return false;
        lastSession=expectedSession;
        lastSortie=expectedSortie;
        snapshot={};
        active=notice; // preserve host slot order for the voice room
        return true;
    }
    std::optional<Roster> roster() const {return active;}
    std::optional<Status> status() const {
        if(!active || !snapshot.tick) return {};
        return snapshot;
    }
    bool apply(Id sender,Id lobby,Id session,Id sortie,const Status& next){
        if(!active || sender!=host || lobby!=room || session!=lastSession ||
           sortie!=lastSortie || next.tick<=snapshot.tick || next.downMask>>active->count) return false;
        for(unsigned i=0;i<4;++i){
            if(i>=active->count && (next.shutdown[i] || next.kits[i])) return false;
            unsigned bit=1u<<i;
            if((next.downMask&bit) && !next.shutdown[i]) return false;
            if(snapshot.tick && (next.kits[i]>snapshot.kits[i] ||
               next.shutdown[i]<snapshot.shutdown[i] ||
               (next.shutdown[i]==snapshot.shutdown[i] && (next.downMask&bit) &&
                !(snapshot.downMask&bit)))) return false;
        }
        snapshot=next;
        return true;
    }
    // Authenticated supply notice and matching recovery, never a normal apply.
    bool applyResupply(Id sender,Id lobby,Id session,Id sortie,const Status& before,const Status& after){
        if(!active || sender!=host || lobby!=room || session!=lastSession ||
           sortie!=lastSortie || snapshot!=before || !after.resupplies(before,active->count)) return false;
        snapshot=after;
        return true;
    }
    bool returnToGarage(Id sessionId){
        if(!active || active->sessionId!=sessionId) return false;
        active.reset();
        return true;
    }
    bool finish(Id sender,Id lobby,Id sessionId,Id sortie){
        return sender==host && lobby==room && sortie==lastSortie && returnToGarage(sessionId);
    }
    void close(){closed=true;count=0;active.reset();}

private:
    Id localId,room,host,lastSession{},lastSortie{};
    std::array<Id,4> ids{};
    unsigned count{};
    bool closed{};
    std::optional<Roster> active;
    Status snapshot{};
    bool contains(Id id) const {
        for(unsigned i=0;i<count;++i) if(ids[i]==id) return true;
        return false;
    }
    bool matches(const Roster& notice) const {
        if(count<2 || notice.count!=count || notice.members[0]!=host) return false;
        for(unsigned i=0;i<count;++i){
            if(!contains(notice.members[i])) return false;
            for(unsigned j=0;j<i;++j) if(notice.members[i]==notice.members[j]) return false;
        }
        for(unsigned i=count;i<notice.members.size();++i) if(notice.members[i]) return false;
        return true;
    }
};
} // namespace ac6
