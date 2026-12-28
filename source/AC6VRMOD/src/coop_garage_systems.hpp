#pragma once
#include "coop_mission_launch.hpp"
#include "coop_signal.hpp"
#include "coop_seat_restart.hpp"

namespace ac6 {
// Local guest-side integration. No SDK objects, rendering or audio devices.
// Own the private assembly from a real garage press through a confirmed load.
// A control route is NOT a media generation. Those are supplied separately.
class GarageSystems {
    template<class> friend class SteamGarage;
    using Garage=CoopGarageInvite;
    using Id=Garage::Id;
    using Attempt=CoopMission::Attempt;
    using Load=CoopMissionLaunch::Load;
    using Key=CoopGarageRow::Key;
    using Action=CoopMenu::Action;
    using Assembly=equipment::Assembly;
    using Time=armtrace::Time;
public:
    struct Result {
        CoopGarageRow::Route route=CoopGarageRow::Route::Consumed;
        bool handled{};
        std::optional<CoopLobby::Request> sent{};
    };
    // Captured locally, after CoopMissionStage has confirmed a playable load.
    // The lease and roster are revalidated again on each status acceptance.
    struct Loaded {
        Load load;
        Assembly installed;
        actor_identity::Revision revision;
        actor_identity::Snapshot actors;
    };
private:
    std::optional<Assembly> selection;
    std::optional<equipment::Locker> locker;
    Id votedPlan{},confirmedPlan{};
    struct Binding {
        Load load;
        Assembly installed;
        Id actor{},floor{};
        Time loadedAt{},observed{};
        armtrace::Exchange& exchange;
        streams::Sortie sortie;
        CoopSeatRestart restart;
        std::optional<equipment::Station> station;
        std::optional<armtrace::Signals> signals;
        Binding(const Loaded& l,Id tick,armtrace::Exchange& x,streams::Sortie f)
            :load(l.load),installed(l.installed),actor(l.actors.local.actor),floor(tick),
             loadedAt(l.revision.ticket),exchange(x),sortie(f),restart(l.actors.local){}
    };
    std::optional<Binding> bound;
    void reset(){
        bound.reset();
        locker.reset();
        selection.reset();
        votedPlan=confirmedPlan=0;
    }
    Result input(const Garage::Display& d,Garage& ui,CoopPrep& prep,Key key,Action target,
                 const CoopPrep::Catalog& own,const std::optional<Assembly>& now){
        Result result{d.route};
        if(d.route!=CoopGarageRow::Route::CoopMenu || d.step!=Garage::Step::Lobby ||
           prep.waiting() || prep.origin()!=CoopPrep::Origin::Garage) return result;
        const auto& menu=prep.ui();
        auto token=prep.pickerToken();
        if(token && (key==Key::Neutral || target==Action::Garage)){
            using K=CoopPrep::Key;
            if(key!=Key::Accept){
                if(key==Key::Other) return result;
                prep.key(token,key==Key::Neutral?K::Released:key==Key::Up?K::Up:
                              key==Key::Down?K::Down:K::Back);
                result.handled=true;
                return result;
            }
        }
        if(key!=Key::Accept) return result;
        if(target==Action::Garage && !token && menu.page()==CoopMenu::Page::Lobby){
            result.handled=own.kind==Action::Garage && prep.show(own)!=0;
            return result;
        }
        if(!d.press || d.press->target!=target) return result;
        const auto& p=*d.press;
        const auto& state=menu.state();
        if(target==Action::Garage && token && token==p.picker){
            if(!now || !now->valid() || now->entry!=p.entry || now->pilot!=p.viewer ||
               prep.cursor()>=prep.rows().size()) return result;
            const auto& row=prep.rows()[prep.cursor()];
            if(now->revision!=row.id || now->kits!=row.kits || !row.available) return result;
            if(!locker) locker.emplace(p.entry,p.viewer);
            auto candidate=*locker;
            if(selection!=now && !candidate.select(*now)) return result;
            if(!prep.key(token,CoopPrep::Key::Accept)) return result;
            result.sent=ui.equipment(token,own,p);
            if(result.sent){
                selection=now;
                locker=candidate;
                votedPlan=confirmedPlan=0;
            }
        }else if(target==Action::Ready && !token){
            // Withdrawal must still work after removal of a local preset.
            const bool withdrawal=prep.confirmedReady();
            if(!withdrawal && (!now || !locker || !selection ||
               !locker->verify(*now,state.plan) || *now!=*selection ||
               state.loadout!=now->revision)) return result;
            result.sent=ui.ready(own,p);
            if(result.sent){
                votedPlan=withdrawal?0:result.sent->plan;
                confirmedPlan=0;
            }
        }
        result.handled=result.sent.has_value();
        return result;
    }
    void transition(control::Event event,const CoopPrep& prep,const std::optional<Attempt>& active){
        using Event=control::Event;
        if(event==Event::Garage){reset();return;}
        if(bound && active!=bound->load.attempt) bound.reset();
        if(event!=Event::View || !selection) return;
        const auto& s=prep.ui().state();
        if(s.plan!=votedPlan || s.loadout!=selection->revision){
            votedPlan=confirmedPlan=0;
        }else if(!prep.waiting()){
            confirmedPlan=prep.confirmedReady()?votedPlan:0;
            if(!confirmedPlan) votedPlan=0;
        }
    }
    bool bind(const Loaded& local,const CoopPrep& prep,const CoopGuest& member,
              actor_identity::Revision current,armtrace::Exchange& exchange){
        const auto& route=local.load.origin;
        const auto& a=local.load.attempt;
        const auto& s=prep.ui().state();
        if(bound || !selection || !locker || !confirmedPlan || !a.number ||
           a.sortie!=confirmedPlan || a.session!=s.session || a.sortie!=s.plan ||
           a.lobby!=s.room || a.mission!=s.mission || prep.status()!=CoopPrep::Status::Deployed ||
           local.revision!=current || local.installed.entry!=route.entry ||
           local.installed.pilot!=route.local || s.viewer!=route.local ||
           local.installed.revision!=s.loadout) return false;
        auto snapshot=local.actors;
        snapshot.pose=nullptr;
        auto flight=streams::Sortie::from(member,route.local);
        if(!flight || !actor_identity::resolve(current,snapshot) ||
           !locker->verify(local.installed,s.plan) || local.installed!=*selection) return false;
        auto status=member.status();
        bound.emplace(local,status?status->tick:0,exchange,*flight);
        return true;
    }
    void recovery(const CoopPrep& prep,const CoopGuest& member,Time accepted){
        if(!bound || !selection) return;
        auto& b=*bound;
        if(accepted<b.loadedAt) return;
        auto status=member.status();
        if(!status || status->tick<=b.floor || accepted<=0 ||
           (b.observed && accepted<b.observed) ||
           streams::Sortie::from(member,selection->pilot)!=b.sortie){
            bound.reset();
            return;
        }
        // A quiet interval can invalidate the previous switch sequence even when there was
        // no glove callback between expiry and this fresh status.
        if(b.observed && accepted-b.observed>=armtrace::Link::expiry) b.restart.clear();
        const auto& a=b.load.attempt;
        const auto& e=b.load.origin.entry;
        armtrace::Signals::Run run{a.mission,a.number};
        if(!b.station){
            b.station.emplace(b.sortie,prep.ui(),*selection,b.installed,b.actor);
            b.signals.emplace(b.sortie,e,b.exchange,*b.station,b.actor,run);
        }
        if(!b.signals->observe(e,member,run,accepted)){bound.reset();return;}
        b.floor=status->tick;
        b.observed=accepted;
    }
    template<class Use>
    bool visit(const Load& load,const CoopGuest& member,Time now,Use use){
        if(!bound || bound->load!=load || !bound->signals || !bound->observed ||
           now<bound->observed || now-bound->observed>=armtrace::Link::expiry) return false;
        auto state=member.status();
        if(!state || state->tick!=bound->floor ||
           streams::Sortie::from(member,load.origin.local)!=bound->sortie) return false;
        // Borrow on this owner thread only. No re-entry or saved references.
        use(bound->sortie,*bound->station,*bound->signals,member);
        return true;
    }
};
} // namespace ac6
