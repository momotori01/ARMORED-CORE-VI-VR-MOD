#pragma once
#include "coop_invite_steam.hpp"
#include "coop_control_wire.hpp"
#include <utility>

// Bind to the application's already initialized Steamworks interfaces. The
// game owns callback dispatch. This object never initializes or pumps Steam.
// Instantiate with CSteamID, LobbyEnter_t, CCallResult, ISteamMatchmaking,
// ISteamUtils. SDK callbacks and local commands are serialized by the owner.
namespace ac6 {
template<class SteamId,class Enter,template<class,class> class Result,
         class Matchmaking,class Utils>
class SteamInvitation final {
public:
    using Id=CoopInvite::Id;
    using Entry=CoopInvite::Entry;
    enum class Send { Denied, Failed, SentUnrecorded, Recorded };
    enum class Phase { Idle, Offered, Joining, Checking, Joined };
    struct Offer {
        Id serial{},room{},host{},recipient{};
        bool operator==(const Offer&) const=default;
    };

    SteamInvitation(Matchmaking& mm,Utils& utils,CoopInviteSteam& source,
                    CoopInvite& gate,Id self,const bool& enabled)
        :api(mm),app(utils),reader(source),policy(gate),user(self),allowed(enabled){}
    SteamInvitation(Matchmaking&,Utils&,CoopInviteSteam&,CoopInvite&,Id,bool&&)=delete;
    SteamInvitation(const SteamInvitation&)=delete;
    SteamInvitation& operator=(const SteamInvitation&)=delete;
    ~SteamInvitation(){resetGuest();}
    Phase phase() const {return state;}
    bool displaying(Offer offer) const {return state==Phase::Offered && offer==selected;}

    // One explicit local button edge. Never invoked from callbacks or packets.
    // Sequence belongs to the local receipt stream and survives leaving a room.
    Send invite(Entry e,Id peer,Id serial){
        if(!take(serial) || state!=Phase::Idle || e.access!=CoopInvite::Access::Invited ||
           !permitted() || !reader.isFriend(user,peer) || !policy.refresh(e)) return Send::Denied;
        auto* host=policy.host(e);
        if(!host || host->session().participant(0)!=user ||
           policy.memberCount(e)!=host->session().size()) return Send::Denied;
        // Reuse the exact seat, deployment and pending-invite rules on a copy.
        // Reserve the real seat only after SDK success and a fresh policy read.
        auto trial=*host;
        if(!trial.invited(peer,true,true) || !permitted() || !reader.isFriend(user,peer))
            return Send::Denied;
        if(!api.InviteUserToLobby(SteamId(e.room),SteamId(peer))) return Send::Failed;
        if(!permitted() || !reader.isFriend(user,peer) ||
           !policy.sent({e,serial,user,peer,true,true,true})) return Send::SentUnrecorded;
        return Send::Recorded;
    }

    // Only the trusted local LobbyInvite_t callback is an invitation. Supply
    // the original local receipt serial on repeat delivery. Never auto-join.
    template<class LobbyInvite>
    std::optional<Offer> offer(const LobbyInvite& event,Id serial){
        if(!take(serial) || state!=Phase::Idle || reader.occupied() || !permitted() ||
           event.m_ulGameID!=game || !event.m_ulSteamIDLobby ||
           !reader.isFriend(user,event.m_ulSteamIDUser)) return {};
        selected={serial,event.m_ulSteamIDLobby,event.m_ulSteamIDUser,user};
        state=Phase::Offered;
        return selected;
    }
    // GameLobbyJoinRequested_t may locate an existing invitation in the UI.
    // It is not by itself evidence of a host invitation or local consent.
    template<class GameLobbyJoinRequested>
    bool matches(const GameLobbyJoinRequested& event) const {
        return state==Phase::Offered && permitted() &&
               event.m_steamIDLobby.ConvertToUint64()==selected.room &&
               event.m_steamIDFriend.ConvertToUint64()==selected.host &&
               reader.isFriend(user,selected.host);
    }
    // Explicit local confirmation of the exact displayed offer. Entry comes
    // from the application's existing per-login entry generation allocator.
    bool accept(Offer displayed,Entry e){
        if(state!=Phase::Offered || displayed!=selected || e.room!=selected.room ||
           e.access!=CoopInvite::Access::Invited || !e.generation) return false;
        if(!permitted() || !reader.isFriend(user,selected.host)){
            resetGuest();
            return false;
        }
        if(!reader.select(e,user,selected.host)) return false;
        entry=e;
        auto call=api.JoinLobby(SteamId(e.room));
        if(!call){resetGuest();return false;}
        state=Phase::Joining;
        // The SDK filters by this specific SteamAPICall_t, even on re-entry
        // to the same lobby. Never feed a global LobbyEnter_t into onEnter.
        completion.Set(call,this,&SteamInvitation::onEnter);
        return true;
    }

    // Called from the owner loop and before consuming a verified route.
    // Authentication may complete after entry. The one-shot lock flag never
    // substitutes for the trusted current privacy check on subsequent reads.
    Phase refresh(){
        if(state==Phase::Idle) return state;
        if(!permitted() || !reader.isFriend(user,selected.host)) return fail();
        if(state==Phase::Checking){
            auto s=reader.read();
            if(!same(s)) return fail();
            bool verified=false;
            for(unsigned i=0;i<s.count;++i)
                if(s.members[i].id==selected.host) verified=s.members[i].authenticated;
            if(!verified) return state;
            if(!policy.entered({entry,selected.serial,selected.host,user,true,true,true}))
                return fail();
            state=Phase::Joined;
        }
        if(state==Phase::Joined && !policy.refresh(entry)) return fail();
        return state;
    }

    // Supply the transport's independently authenticated route. Neither the
    // invitation nor the call result assigns peer identity or connection ID.
    bool ready(control::Route route){
        if(!route.valid() || route.local!=user ||
           route.entry.access!=CoopInvite::Access::Invited) return false;
        if(state!=Phase::Idle){
            return route.entry==entry && route.peer==selected.host &&
                   refresh()==Phase::Joined && policy.guest(entry);
        }
        if(!permitted() || !policy.refresh(route.entry)) return false;
        auto* host=policy.host(route.entry);
        return host && host->session().participant(0)==user &&
               host->session().pilot(route.peer) && reader.isFriend(user,route.peer);
    }

    // Cancel on local back/timeout/logout/teardown. Old UI events cannot
    // cancel a newer offer. Never call LeaveLobby for a game-owned lobby.
    bool cancel(Offer displayed){
        if(state==Phase::Idle || displayed!=selected) return false;
        resetGuest();
        return true;
    }

private:
    static constexpr Id game=1888160;
    Matchmaking& api;
    Utils& app;
    CoopInviteSteam& reader;
    CoopInvite& policy;
    const Id user;
    const bool& allowed;
    Id lastSerial{};
    Entry entry{};
    Offer selected{};
    Phase state=Phase::Idle;
    Result<SteamInvitation,Enter> completion;

    bool permitted() const {
        return allowed && user && app.GetAppID()==game && reader.local()==user;
    }
    bool take(Id serial){
        if(serial<=lastSerial) return false;
        lastSerial=serial;
        return true;
    }
    bool same(const CoopInvite::Snapshot& s) const {
        if(!s.loggedIn || s.entry!=entry || s.local!=user || s.owner!=selected.host ||
           !s.inviteOnly || s.count<2 || s.count>s.members.size()) return false;
        for(unsigned i=0;i<s.count;++i)
            if(s.members[i].id==selected.host) return s.members[i].friendConfirmed;
        return false;
    }
    void resetGuest(){
        if(state==Phase::Joining) completion.Cancel();
        if(entry.room){
            policy.leave(entry);
            reader.clear(entry);
        }
        state=Phase::Idle;
        entry={};
        selected={};
    }
    Phase fail(){resetGuest();return state;}
    void onEnter(Enter* result,bool ioFailure){
        if(state!=Phase::Joining) return;
        state=Phase::Checking;
        if(ioFailure || !result || !permitted() || !reader.isFriend(user,selected.host) ||
           !reader.duringEnter(entry,result->m_ulSteamIDLobby,
                               result->m_EChatRoomEnterResponse,result->m_bLocked,
                               [&]{return same(reader.read());})){
            resetGuest();
            return;
        }
        refresh();
    }
};

// Optional registration on the game's existing client callback stream.
// Construct after the bridge and destroy before it and the SDK. The owner
// shares a local receipt counter with manual host commands across entries.
template<class Bridge,class Invite,class Requested,template<class,class,bool> class Callback>
class SteamInvitationEvents final {
    using Self=SteamInvitationEvents;
    using Offer=typename Bridge::Offer;
    Bridge& bridge;
    CoopInvite::Id& counter;
    std::optional<Offer> card;
    bool requested{};
    Callback<Self,Invite,false> invites;
    Callback<Self,Requested,false> requests;
    void notice(Invite* p){
        if(!p || counter==UINT64_MAX) return;
        if(auto value=bridge.offer(*p,++counter)){
            card=value;
            requested=false;
        }
    }
    void request(Requested* p){
        if(p && card && bridge.matches(*p)) requested=true;
    }
public:
    SteamInvitationEvents(Bridge& owner,CoopInvite::Id& receiptCounter)
        :bridge(owner),counter(receiptCounter),invites(this,&Self::notice),requests(this,&Self::request){}
    SteamInvitationEvents(const SteamInvitationEvents&)=delete;
    SteamInvitationEvents& operator=(const SteamInvitationEvents&)=delete;
    // Read on the same owner thread. A notification can suggest a card for
    // display but only a separate local UI command can call bridge.accept().
    std::optional<Offer> pending(){
        bridge.refresh();
        if(!card || !bridge.displaying(*card)){card.reset();requested=false;}
        return card;
    }
    bool takeRequested(){
        if(!pending()) return false;
        return std::exchange(requested,false);
    }
};
} // namespace ac6
