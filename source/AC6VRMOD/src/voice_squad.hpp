#pragma once
#include "voice_link.hpp"
#include "voice_damage.hpp"

namespace ac6 {
// Publish one immutable-by-convention value from the lobby owner thread.
// statusNs is when this exact Status::tick was accepted in the XR time
// domain. Never refresh it on a render or on a duplicate network message.
struct VoiceSquad {
    using Id=CoopLobby::Id;
    using Time=std::int64_t;
    using Sample=VoiceDamage::Sample;
    static constexpr Time expiryNs=250'000'000;

    VoiceRoom room;
    bool down;
    std::optional<Sample> health;
    Time frameNs;
    Id localActor{}; // Never derive the local instance from a roster id.
    Id localShutdown{}; // Confirmed count, scoped to this pilot and sortie.

    static std::optional<VoiceSquad> from(const CoopLobby& host,Id me,Time frameNs,Time statusNs,
                                          Id localActor=0,std::optional<Sample> health={}){
        if(!me || host.session().participant(0)!=me) return {};
        return checked(host.lobbyId(),host.roster(),host.status(),me,frameNs,statusNs,localActor,health);
    }
    static std::optional<VoiceSquad> from(const CoopGuest& guest,Id me,Time frameNs,Time statusNs,
                                          Id localActor=0,std::optional<Sample> health={}){
        if(!me || guest.localUser()!=me) return {};
        return checked(guest.lobbyId(),guest.roster(),guest.status(),me,frameNs,statusNs,localActor,health);
    }
    // Without a launch notice: the pilots who are in the same mission now (coop_squadron.hpp). `down` and its number
    // are the own simulation's, never a packet's.
    static std::optional<VoiceSquad> air(const VoiceRoom& members,Time now,bool down,Id shutdown,
                                         Id actor=0,std::optional<Sample> sample={}){
        if(!(members.sound() || (down && members.alone())) || now<=0 || (down && !shutdown)) return {};
        keepUsable(sample,down,actor,now);
        VoiceSquad out{members,down,sample,now,actor};
        out.localShutdown=shutdown;
        return out;
    }
private:
    // Only the own, fresh reading of a running AC may put noise on the voice.
    static void keepUsable(std::optional<Sample>& sample,bool down,Id actor,Time now){
        if(sample && (down || !actor || actor!=sample->actorId || sample->timeNs<=0 ||
           sample->timeNs>now || now-sample->timeNs>=VoiceDamage::Config{}.freshnessNs ||
           sample->ap<=0 || sample->ap>sample->maxAp)) sample.reset();
    }
    VoiceSquad(VoiceRoom members,bool stopped,std::optional<Sample> sample,Time time,Id actor)
        :room(members),down(stopped),health(sample),frameNs(time),localActor(actor){}

    static std::optional<VoiceSquad> checked(Id lobby,const std::optional<CoopLobby::Roster>& list,
                                             const std::optional<CoopLobby::Status>& state,
                                             Id me,Time now,Time observed,Id actor,
                                             std::optional<Sample> sample){
        if(!list || !state || !state->tick || observed<=0 || now<observed ||
           now-observed>=expiryNs) return {};
        auto room=VoiceRoom::from(list,me,lobby);
        if(!room || state->downMask>>list->count) return {};
        bool down=false;
        Id shutdown=0;
        for(unsigned i=0;i<list->members.size();++i){
            if(i>=list->count && (list->members[i] || state->kits[i] || state->shutdown[i])) return {};
            bool stopped=(state->downMask&(1u<<i))!=0;
            if((stopped && !state->shutdown[i]) || state->kits[i]>65535) return {};
            if(list->members[i]==me){down=stopped;shutdown=state->shutdown[i];}
        }
        // Only the verified slot may initiate the shutdown timer. An invalid
        // or absent local AP/ACS reading simply disables the damage effect.
        keepUsable(sample,down,actor,now);
        VoiceSquad out{*room,down,sample,now,actor};
        out.localShutdown=shutdown;
        return out;
    }
};
} // namespace ac6
