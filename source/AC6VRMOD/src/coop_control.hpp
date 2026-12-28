#pragma once
#include "coop_control_wire.hpp"
#include "coop_invite_steam.hpp"
#include "coop_mission_progress.hpp"
#include "coop_mission_restart.hpp"
#include <utility>

namespace ac6 { class CoopMissionLaunch; }

namespace ac6::control {
// One host-side endpoint per authenticated guest. All endpoints for a host
// borrow the same gate on the simulation thread. No remote menu actions.
class Host final : public detail::Pipe {
    CoopInvite& gate;
    bool approved{};
    Id answered{};
    // A confirmed garage edit and its exact projected result are one operation.
    // On a full reply queue retain the request, without applying it twice.
    template<class Verify>
    Event edit(CoopLobby& h,Input body,Verify& verify){
        using detail::get;
        if(body.size()!=32) return Event::Rejected;
        auto plan=get(body,0),seq=get(body,8),gear=get(body,16),value=get(body,24);
        if(!plan || plan>h.session().revision() || seq<=answered ||
           value>(gear?65535u:1u)) return Event::Rejected;
        CoopLobby::Request r{route.entry.room,route.peer,plan,seq};
        auto trial=h;
        bool accepted=plan==h.session().revision() &&
            (gear ? (verify(r,gear,unsigned(value)) && trial.equipGuest(route.peer,r,gear,unsigned(value)))
                  : trial.ready(route.peer,r,value!=0));
        const auto state=CoopMenu::project(accepted?trial:h,route.peer,gate.memberCount(route.entry));
        auto view=detail::view(state);
        std::array<std::uint8_t,80> answer{};
        std::copy(view.begin(),view.end(),answer.begin());
        // A garage view has no active session. Use that space for the old
        // plan so an equipment change can acknowledge the preceding plan.
        detail::put(answer,24,plan);
        detail::put(answer,68,seq);
        answer[76]=std::uint8_t(!gear);
        answer[77]=std::uint8_t(accepted);
        if(!send(Type::Decision,answer)) return Event::EditWait;
        answered=seq;
        if(!accepted) return Event::Declined;
        h=trial;
        return gear?Event::Equipment:Event::Ready;
    }
    CoopLobby* lobby(){
        if(!open() || !gate.refresh(route.entry)) return nullptr;
        auto h=gate.host(route.entry);
        return h && h->session().participant(0)==route.local?h:nullptr;
    }
    bool admitted(const CoopLobby& h) const {
        return (approved || route.entry.access==CoopInvite::Access::Invited) &&
               h.session().pilot(route.peer);
    }
public:
    Host(Route r,Transport& t,CoopInvite& membership):Pipe(r,t),gate(membership){}

    // A publication helper must not validate one admission and send
    // the current menu of another (even when both use the same room ID).
    bool boundTo(const CoopInvite& owner,CoopInvite::Entry admission,Id pilot) const {
        return open() && &gate==&owner && route.entry==admission && route.local==pilot;
    }

    std::optional<Route> missionRoute(CoopInvite& owner,CoopInvite::Entry admission) const {
        auto* room=owner.host(admission);
        if(!room || !boundTo(owner,admission,room->session().participant(0)) || !admitted(*room))
            return {};
        return route;
    }

    // The proof is the local simulation owner's independent observation.
    // No packet may establish an ignition, tick, donor or kit balance.
    Event receiveRestart(Route observed,Input bytes,CoopMission& mission,
                         const CoopMission::Restart& proof){
        return read(observed,bytes,[&](Type kind,Input body){
            if(kind!=Type::MissionRestart) return Event::Rejected;
            auto* h=lobby();
            if(!h || !admitted(*h) ||
               !coopwire::receiveMissionRestart(*h,mission,route.peer,proof,body))
                return Event::Rejected;
            return Event::RestartQueued;
        });
    }

    // The host verifies the exact (peer, plan, sequence, gear, kits) against
    // independent inventory information. Never turn this into a default allow.
    // Validator must not re-enter the gate or mutate its borrowed objects.
    template<class Verify>
    Event receive(Route observed,Input bytes,Verify verify){
        return read(observed,bytes,[&](Type kind,Input body){
            auto* h=lobby();
            if(!h || h->session().deployed()) return Event::Rejected;
            if(kind==Type::Join){
                if(approved || route.entry.access!=CoopInvite::Access::Friends) return Event::Rejected;
                approved=coopjoin::approve(gate,route.entry,route.peer,route.connection,body,
                    [&](Id target,const auto& grant){
                        return target==route.peer && send(Type::Grant,grant);
                    });
                return approved?Event::Admission:Event::Rejected;
            }
            if(!admitted(*h)) return Event::Rejected;
            if(kind==Type::Edit) return edit(*h,body,verify);
            if(kind==Type::Ready)
                return coopwire::receiveReady(*h,route.peer,body)?Event::Ready:Event::Rejected;
            if(kind!=Type::Equipment || body.size()!=32) return Event::Rejected;
            using detail::get;
            auto plan=get(body,0),serial=get(body,8),gear=get(body,16),kits=get(body,24);
            if(!gear || kits>65535 || !serial || plan!=h->session().revision()) return Event::Rejected;
            CoopLobby::Request req{route.entry.room,route.peer,plan,serial};
            return verify(req,gear,unsigned(kits)) && h->equipGuest(route.peer,req,gear,unsigned(kits))
                ?Event::Equipment:Event::Rejected;
        });
    }

    // Fan out once for every admitted peer after each edit/Ready/sync. During
    // launch the view and launch notice are separate ordered messages. On
    // partial enqueue failure retry publish() on that peer only.
    bool publish(){
        auto* h=lobby();
        if(!h || !admitted(*h)) return false;
        auto state=CoopMenu::project(*h,route.peer,gate.memberCount(route.entry));
        if(!send(Type::View,detail::view(state))) return false;
        if(!state.deployed) return true;
        auto notice=coopwire::launch(*h);
        return notice && send(Type::Launch,*notice);
    }
    // Advance each peer's cursor only on success. A full route must never
    // cause the host to re-run the mission event or skip it on that peer.
    bool progress(const CoopMission& mission,const CoopMission::ProgressBatch& batch,std::size_t index){
        auto* h=lobby();
        if(!h || !admitted(*h)) return false;
        auto packet=coopwire::missionProgress(*h,mission,batch,index);
        return packet && send(Type::MissionProgress,*packet);
    }
    bool recovery(){
        auto* h=lobby();
        if(!h || !admitted(*h)) return false;
        auto packet=coopwire::recovery(*h);
        return packet && send(Type::Recovery,*packet);
    }
    // Enqueue for all peers before the local host clears the roster.
    bool garage(){
        auto* h=lobby();
        if(!h || !admitted(*h)) return false;
        auto packet=coopwire::garage(*h);
        return packet && send(Type::Garage,*packet);
    }
};

// Own no authority over the host. Only a validated projection can update the
// local menu. Launch additionally requires the separately staged confirmation,
// a current Steam roster and the normal CoopGuest checks.
class Guest final : public detail::Pipe {
    CoopInviteSteam& source;
    CoopInvite& gate;
    CoopMenu& menu;
    std::optional<CoopInvite::PendingJoin> pending;
    std::optional<CoopMenu::State> staged;
    struct Edit { CoopLobby::Request request; Id gear,value; };
    std::optional<Edit> awaiting;
    std::optional<Receipt> receipt;
    bool granted{};
    CoopMission::GuestProgress progress;
    friend class ac6::CoopMissionLaunch;
    CoopMission::Attempt pressedIn{};
    Id pressedShutdown{},pressNumber{},pressTick{};
    bool pressQueued{};
    Id previousPress(const CoopMission::Attempt& a,Id shutdown) const {
        // Checkpoint changes preserve the shutdown and its press counter.
        auto prior=pressedIn;
        prior.number=a.number;
        return prior==a && pressedShutdown==shutdown ? pressNumber : 0;
    }
    // Share the same outgoing Pipe as equipment and Ready. A separate
    // mission pipe would restart the admission's sequence at one.
    bool sendRestart(Route observed,const CoopMission::Attempt& a,Id shutdown,Id press){
        const Id prior=previousPress(a,shutdown);
        if(observed!=route || !shutdown || !press || !a.number || press<prior ||
           (press==prior && (pressQueued || pressedIn!=a))) return false;
        auto* g=member();
        const auto& s=menu.state();
        if(!g || !s.deployed || s.viewer!=route.local || s.seats[0].pilot!=route.peer ||
           s.room!=a.lobby || s.session!=a.session || s.plan!=a.sortie || s.mission!=a.mission)
            return false;
        auto roster=g->roster();
        auto status=g->status();
        if(!roster || !status || roster->sessionId!=a.session || roster->sortie!=a.sortie ||
           roster->members[0]!=route.peer || roster->count!=s.count) return false;
        unsigned i=1;
        while(i<roster->count && roster->members[i]!=route.local) ++i;
        if(i==roster->count || !(status->downMask&(1u<<i)) || status->shutdown[i]!=shutdown ||
           (press==prior && pressTick!=status->tick)) return false;
        // A completed stroke owns its number even under backpressure.
        // Retry exactly that stroke only against the same opening state.
        pressedIn=a;
        pressedShutdown=shutdown;
        pressNumber=press;
        pressTick=status->tick;
        pressQueued=send(Type::MissionRestart,coopwire::missionRestart(a,route.local,shutdown,press));
        return pressQueued;
    }
    CoopGuest* member(){
        if(!open() || (!granted && route.entry.access!=CoopInvite::Access::Invited) ||
           !gate.refresh(route.entry)) return nullptr;
        auto g=gate.guest(route.entry);
        return g && g->localUser()==route.local?g:nullptr;
    }
    bool local(const CoopLobby::Request& r){
        auto* g=member();
        return g && !g->roster() && !staged && menu.page()==CoopMenu::Page::Lobby &&
               menu.state().viewer==route.local && menu.state().room==route.entry.room &&
               menu.state().seats[0].pilot==route.peer && r.lobby==route.entry.room &&
               r.pilot==route.local && r.plan==menu.state().plan && r.sequence;
    }
    bool submit(Edit e){
        if(awaiting || !local(e.request) || !e.request.sequence) return false;
        std::array<std::uint8_t,32> b{};
        detail::put(b,0,e.request.plan);detail::put(b,8,e.request.sequence);
        detail::put(b,16,e.gear);detail::put(b,24,e.value);
        if(!send(Type::Edit,b)) return false;
        awaiting=e;
        return true;
    }
    Event decision(CoopGuest& g,Input b){
        if(!awaiting || staged || g.roster() || b.size()!=80 || b[78] || b[79] ||
           b[76]!=std::uint8_t(!awaiting->gear) || b[77]>1 ||
           detail::get(b,24)!=awaiting->request.plan ||
           detail::get(b,68)!=awaiting->request.sequence) return Event::Rejected;
        const auto e=*awaiting;
        detail::View v{};
        std::copy_n(b.begin(),v.size(),v.begin());
        detail::put(v,24,0);
        if(b[77]){
            if(e.gear){
                if(detail::get(v,16)!=e.gear) return Event::Rejected;
            }else{
                if(detail::get(v,0)!=e.request.plan) return Event::Rejected;
                for(unsigned i=0;i<4;++i)
                    if(detail::get(v,32+8*i)==route.local && ((v[66]>>i)&1u)!=e.value)
                        return Event::Rejected;
            }
        }
        if(view(g,v)!=Event::View) return Event::Rejected;
        receipt=Receipt{e.request,b[77]!=0};
        awaiting.reset();
        return Event::View;
    }
    Event view(CoopGuest& g,Input body){
        auto next=detail::decode(body,route,source.read());
        if(!next) return Event::Rejected;
        const auto& prior=menu.state();
        if(next->deployed){
            if(awaiting || g.roster() || menu.page()!=CoopMenu::Page::Lobby ||
               prior.room!=next->room || prior.viewer!=next->viewer || prior.plan!=next->plan ||
               prior.mission!=next->mission || prior.loadout!=next->loadout ||
               prior.count!=next->count || !prior.complete || !menu.checked()) return Event::Rejected;
            for(unsigned i=0;i<prior.count;++i)
                if(prior.seats[i].pilot!=next->seats[i].pilot) return Event::Rejected;
            staged=*next;
            return Event::Staged;
        }
        if(g.roster() || (staged && next->plan<=staged->plan)) return Event::Rejected;
        bool accepted=menu.page()==CoopMenu::Page::Entry
            ?menu.enter(CoopMenu::Action::Accept,route.entry.room,route.peer,*next)
            :menu.update(*next);
        if(!accepted) return Event::Rejected;
        if(awaiting && next->plan!=awaiting->request.plan) awaiting.reset();
        staged.reset();
        return Event::View;
    }
    Event launch(CoopGuest& g,Input body){
        if(!staged || menu.page()!=CoopMenu::Page::Lobby || !menu.checked() ||
           menu.state().plan!=staged->plan || g.roster()) return Event::Rejected;
        // No partial commit if the proposed order differs from either the
        // projected seats or the independently synced member set.
        auto candidate=g;
        auto screen=menu;
        if(!coopwire::receiveLaunch(candidate,route.peer,staged->session,staged->plan,body) ||
           !screen.update(*staged,&candidate)) return Event::Rejected;
        g=candidate;
        menu=screen;
        staged.reset();
        return Event::Launch;
    }
public:
    Guest(Route r,Transport& t,CoopInviteSteam& steam,CoopInvite& membership,CoopMenu& screen)
        :Pipe(r,t),source(steam),gate(membership),menu(screen),progress(membership,r.entry){}
    void retire(){
        progress.abort(progress.attempt());
        detail::Pipe::retire();
    }
    // Local loading confirmation only. A remote event cannot start an attempt.
    bool beginMission(const CoopMission::Attempt& a){
        const auto& s=menu.state();
        return open() && s.deployed && s.viewer==route.local && s.seats[0].pilot==route.peer &&
               s.room==a.lobby && s.session==a.session && s.plan==a.sortie && s.mission==a.mission &&
               progress.begin(a);
    }
    // Direct-join endpoint. Invited garage clients use the launch owner's
    // loaded attempt and this same endpoint's private outgoing pipe.
    bool requestRestart(const CoopMission::Attempt& a,Id shutdown,Id press){
        return progress.status()==CoopMission::State::Active && progress.attempt()==a &&
               sendRestart(route,a,shutdown,press);
    }
    bool abortMission(const CoopMission::Attempt& a){return progress.abort(a);}
    std::optional<CoopMission::Command> stepMission(const CoopMission::Attempt& a,Id tick,
                                                     CoopMission::View view){
        if(!open()){progress.abort(progress.attempt());return {};}
        return progress.step(a,tick,view);
    }
    Id nextMissionSequence() const {return progress.nextSequence();}
    // Local explicit Join action after successful Steam entry. The existing
    // invitation path instead calls gate.entered(receipt) and skips request().
    bool request(){
        if(!open() || granted || menu.page()!=CoopMenu::Page::Entry) return false;
        auto p=source.request(route.entry,route.connection);
        if(!p || (pending && p->request!=pending->request) ||
           p->request.host!=route.peer || p->request.guest!=route.local ||
           !send(Type::Join,coopjoin::request(*p))) return false;
        pending=*p;
        return true;
    }
    bool equipment(const CoopMenu::Equipment& edit){
        if(!local(edit.request) || !edit.loadout || edit.kits>65535) return false;
        std::array<std::uint8_t,32> b{};
        detail::put(b,0,edit.request.plan);detail::put(b,8,edit.request.sequence);
        detail::put(b,16,edit.loadout);detail::put(b,24,edit.kits);
        return send(Type::Equipment,b);
    }
    // Opt-in request/reply path. Legacy messages and View remain unchanged.
    bool confirm(const CoopMenu::Equipment& edit){
        return edit.loadout && edit.kits<=65535 && submit({edit.request,edit.loadout,edit.kits});
    }
    bool confirm(const CoopMenu::Vote& vote){
        return menu.enabled(CoopMenu::Action::Ready) && submit({vote.request,0,Id(vote.ready)});
    }
    std::optional<Receipt> takeReceipt(){return std::exchange(receipt,{});}
    bool vote(const CoopMenu::Vote& choice){
        return local(choice.request) && menu.enabled(CoopMenu::Action::Ready) &&
               send(Type::Ready,coopwire::ready(choice.request,choice.ready));
    }
    Event receive(Route observed,Input bytes){
        receipt.reset();
        return read<true>(observed,bytes,[&](Type kind,Input body){
            if(kind==Type::Grant){
                if(!pending || menu.page()!=CoopMenu::Page::Entry ||
                   !coopjoin::joined(gate,route.entry,route.peer,*pending,body))
                    return Event::Rejected;
                pending.reset();
                granted=true;
                return Event::Admission;
            }
            auto* g=member();
            if(!g){progress.abort(progress.attempt());return Event::Rejected;}
            switch(kind){
            case Type::Decision: return decision(*g,body);
            case Type::View: return view(*g,body);
            case Type::Launch: return launch(*g,body);
            case Type::MissionProgress:{
                const auto& s=menu.state();
                const auto a=progress.attempt();
                const auto roster=g->roster();
                if(!s.deployed || !roster || route.peer!=roster->members[0] ||
                   !CoopMission::GuestProgress::validPacket(body) ||
                   body[5]!=roster->count || detail::get(body,8)!=s.room ||
                   detail::get(body,16)!=s.session || detail::get(body,24)!=s.plan ||
                   detail::get(body,40)!=s.mission) return Event::Rejected;
                // A genuine next-attempt event can precede local load
                // confirmation. Block delivery, never start from the payload.
                if(s.session>a.session || (s.session==a.session &&
                   progress.status()!=CoopMission::State::Complete && detail::get(body,48)>a.number))
                    return Event::MissionWait;
                if(progress.supersededFact(body)){
                    discardProgress(detail::get(bytes,40));
                    return Event::Rejected;
                }
                auto result=progress.receive(route.entry,route.peer,a,body);
                if(result==CoopMission::Delivery::Full) return Event::MissionWait;
                return result==CoopMission::Delivery::Queued?Event::MissionProgress:Event::Rejected;
            }
            case Type::Recovery:
                return coopwire::receiveRecovery(*g,route.peer,body)?Event::Recovery:Event::Rejected;
            case Type::Garage:{
                // Stage both objects so a mismatched return cannot partially
                // clear the authenticated roster or expose the old HUD.
                auto candidate=*g;
                auto screen=menu;
                const auto session=menu.state().session;
                const auto roster=candidate.roster();
                if(!roster || roster->sessionId!=session || roster->sortie!=menu.state().plan ||
                   !coopwire::receiveGarage(candidate,route.peer,body) ||
                   !screen.returning(session)) return Event::Rejected;
                if(progress.pendingClear() || (progress.status()==CoopMission::State::Active &&
                   gapBefore(detail::get(bytes,40)))) return Event::MissionWait;
                *g=candidate;
                menu=screen;
                progress.abort(progress.attempt());
                staged.reset();
                return Event::Garage;
            }
            default: return Event::Rejected;
            }
        });
    }
};
} // namespace ac6::control
