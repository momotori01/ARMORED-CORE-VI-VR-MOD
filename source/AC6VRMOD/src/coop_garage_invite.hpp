#pragma once
#include "coop_garage_row.hpp"
#include "coop_control.hpp"

namespace ac6 {
// Local, serialized simulation only. For the manually invited path.
// The input adapter must revoke ownership BEFORE pumping async completions.
// Selection is a local intent only. This object cannot invoke a Steam operation.
class CoopGarageInvite {
public:
    using Id=CoopInvite::Id;
    using Entry=CoopInvite::Entry;
    using Row=CoopGarageRow;
    using Event=control::Event;
    using Page=CoopMenu::Page;
    using Action=CoopMenu::Action;
    // LocalCallbacks is for fixtures driving CoopPrep directly without a pad.
    enum class InputMode { Exclusive, LocalCallbacks };
    // Local only. Never serialize this, or infer a target from a network View.
    struct Press {
        Entry entry;
        Id viewer,connection,view,inputSession,frame;
        Action target;
        Id picker;
        bool operator==(const Press&) const=default;
    };
    struct Offer {
        Entry entry{};
        Id receipt{},host{},viewer{};
        bool operator==(const Offer&) const=default;
    };
    enum class Step { Browse, Accept, Entering, WaitingView, Lobby, Deployed, Returning };
    // A local presentation token only. A renderer must compare it again
    // before displaying a delayed combat layer, including on the same route.
    struct HudKey {
        Entry entry;
        Id viewer,connection,session,plan,inputSession,frame,qpc;
        bool operator==(const HudKey&) const=default;
    };
    // Independent local observation after the game confirms the load. None
    // of these fields may be populated from the incoming Launch packet.
    struct Combat { Id session{},plan{},inputSession{},frame{},qpc{}; };
    struct Display {
        Row::Route route;
        Row::Paint paint;
        Step step;
        bool canAccept;
        std::optional<Press> press{};
    };
    // Legacy fixtures can inject a local receipt. Steam-backed sessions
    // consume only the authenticated Decision supplied by control::Guest.
    using Receipt=control::Receipt;
    CoopGarageInvite(Id viewer,CoopPrep& ui,CoopInviteSteam& reader,CoopInvite& membership,
                     InputMode mode=InputMode::Exclusive)
        :self(viewer),inputMode(mode),prep(ui),row(ui),source(reader),gate(membership),projection(viewer){}
    CoopGarageInvite(const CoopGarageInvite&)=delete;
    CoopGarageInvite& operator=(const CoopGarageInvite&)=delete;
    Step step() const {return phase;}
    // Read again after local callbacks on the owner thread. No cached checkbox
    // and no action inferred from the currently visible pixels.
    struct Ink {
        bool selected{},guest{},enabled{},checked{},pending{};
    };
    std::optional<Ink> garageInk(const Row::Sample& now,std::int64_t displayTime,
                                 bool nativeHighlightSuppressed,bool panelClear) const {
        if(displayTime<=0 || now.xrTime!=displayTime || !(now==paintSample) ||
           !permit || swallow || staged || !now.garageTarget() ||
           now.session!=inputSession || now.frame!=inputFrame)
            return {};
        const auto& ui=prep.ui();
        if(!nativeHighlightSuppressed && phase==Step::Browse &&
           ui.page()==Page::Main && paint==Row::Paint::Idle)
            return Ink{};
        if(!nativeHighlightSuppressed) return {};
        if(phase==Step::Browse && ui.page()==Page::Main && paint==Row::Paint::Selected)
            return Ink{true};
        if(phase!=Step::Lobby || !panelClear || prep.origin()!=CoopPrep::Origin::Garage ||
           ui.page()!=Page::Lobby || ui.host() || !peer || !current.entry.room ||
           ui.state().room!=current.entry.room || ui.state().viewer!=self ||
           !gate.guest(current.entry) || ui.state().deployed) return {};
        return Ink{true,true,prep.enabled(CoopMenu::Action::Ready),prep.confirmedReady(),prep.waiting()};
    }
    std::optional<HudKey> hudKey(const Combat& local) const {
        const auto& s=prep.ui().state();
        if(phase!=Step::Deployed || !permit || swallow || !s.deployed || !outsideGarage ||
           !local.qpc || local.session!=s.session || local.plan!=s.plan ||
           local.frame!=inputFrame || local.inputSession!=inputSession ||
           s.viewer!=self || s.room!=current.entry.room || !s.session) return {};
        const auto* guest=gate.guest(current.entry);
        const auto roster=guest?guest->roster():std::nullopt;
        if(!roster || roster->sessionId!=s.session || roster->sortie!=s.plan) return {};
        return HudKey{current.entry,self,lastConnection,s.session,s.plan,inputSession,inputFrame,local.qpc};
    }
    // Local verified invitation notification, never a packet.
    bool offer(Offer value) {
        if(phase!=Step::Browse || current.entry.room || !here() ||
           !permit || swallow || paint!=Row::Paint::Entry ||
           value.entry.access!=CoopInvite::Access::Invited || !value.entry.room ||
           value.entry.generation<=generation || value.receipt<=receipt ||
           value.viewer!=self || !source.isFriend(self,value.host)) return false;
        current=value;
        generation=value.entry.generation;
        receipt=value.receipt;
        return true;
    }
    std::optional<Offer> intent() const {
        return phase==Step::Entering ? std::optional<Offer>{current} : std::nullopt;
    }
    Display input(const Row::Sample& s,Row::Key key,std::optional<Action> target={}) {
        using K=Row::Key;
        using R=Row::Route;
        using P=Row::Paint;
        issued.reset();
        const bool edge=key!=K::Neutral && !held;
        held=key!=K::Neutral;
        // A cancelled card cannot redirect the next press to Create, the
        // stock menu or a replacement card before an owned release.
        auto result=row.update(s,swallow ? K::Neutral : key);
        const bool moved=paintSample.row!=s.row;
        paintSample=s;
        paint=result.paint;
        const bool fresh=s.session && s.frame &&
             (s.session>inputSession || (s.session==inputSession && s.frame>inputFrame));
        const bool changed=inputSession && inputSession!=s.session;
        if(fresh) {inputSession=s.session;inputFrame=s.frame;}
        permit=fresh && s.foreground && s.exclusive && s.modEnabled &&
               (phase==Step::Deployed || s.garageTarget());
        outsideGarage=!s.verifiedRootPair && s.row==Row::Native::Unknown;
        const bool active=phase==Step::Lobby || phase==Step::Deployed || phase==Step::Returning;
        // Once the garage has closed, an observed foreground release hands
        // subsequent keys back to stock even on a different menu.
        if(!held && (permit || (!active && !here() && fresh && s.foreground))) swallow=false;
        if(active) {
            // Never turn an in-squad input into an underlying stock command.
            // Picker controls belong to CoopPrep, not the invitation list.
            if(!permit || phase==Step::Returning || staged ||
               (held && (changed || (phase==Step::Lobby && moved)))) {
                prep.lostFocus();
                swallow=true;
                return {R::Consumed,P::Hidden,phase,false};
            }
            if(phase==Step::Lobby && (changed || moved)) prep.lostFocus();
            if(swallow || (phase==Step::Lobby && held && !edge))
                return {R::Consumed,P::Hidden,phase,false};
            // Only the local pre-dispatch owner can identify the actual
            // button. A held key cannot migrate across a picker or decision.
            if(phase==Step::Lobby && key==K::Accept && inputMode==InputMode::Exclusive){
                if(!target) return {R::Consumed,P::Hidden,phase,false};
                const Id picker=prep.pickerToken();
                if((*target==Action::Ready && prep.enabled(Action::Ready)) ||
                   (*target==Action::Garage && prep.ui().page()==Page::Garage && picker))
                    issued=Press{current.entry,self,lastConnection,serial,inputSession,inputFrame,*target,picker};
                else if(!prep.enabled(*target)) return {R::Consumed,P::Hidden,phase,false};
            }
            return {R::CoopMenu,P::Hidden,phase,false,issued};
        }
        if(result.paint!=P::Entry || !here()) {
            if(current.entry.room) cancel(result.paint==P::Selected && key==K::Back && edge);
            return {swallow ? R::Consumed : result.route,result.paint,phase,false};
        }
        if(current.entry.room && !source.isFriend(self,current.host)) cancel();
        if(edge && result.route==R::CoopMenu && !swallow) {
            if(key==K::Down && phase==Step::Browse && current.entry.room)
                phase=Step::Accept;
            else if(key==K::Up && phase==Step::Accept) phase=Step::Browse;
            else if(key==K::Accept && phase==Step::Accept) {
                if(steam || source.select(current.entry,self,current.host)) phase=Step::Entering;
                else cancel();
            } else if(phase==Step::Browse && key==K::Accept)
                return {R::CoopMenu,P::Entry,phase,bool(current.entry.room)}; // local Create
        }
        return {R::Consumed,P::Entry,phase,phase<=Step::Accept && bool(current.entry.room)};
    }
    // Correlated completion of the local acceptance. A callback cannot select
    // the UI. The route and its connection generation come from the owner.
    bool entered(CoopInvite::Invitation r,Id resultRoom,unsigned response,bool locked,
                 control::Route route,control::Transport& wire) {
        if(steam || phase!=Step::Entering || !here() || r.entry!=current.entry ||
           r.serial!=current.receipt) return false;
        if(r.from!=current.host || r.to!=self || route.entry!=current.entry ||
           route.peer!=current.host || route.local!=self || !route.valid() ||
           route.connection<=lastConnection || !source.isFriend(self,current.host) ||
           !source.duringEnter(r.entry,resultRoom,response,locked,[&]{return gate.entered(r);}) ||
           !projection.open(CoopMenu::Action::Coop)) {
            cancel();
            return false;
        }
        lastConnection=route.connection;
        peer.emplace(route,wire,source,gate,projection);
        phase=Step::WaitingView;
        return true;
    }
    // The controller consumes the bytes first. Never cast away const from the
    // visible Prep menu. A validated View starts the UI, not the invite event.
    // Lookup returns the locally verified kit count for THIS viewer's loadout.
    template<class Lookup>
    Event receive(control::Route observed,control::Input packet,Lookup lookup,
                  std::optional<Receipt> reply={}) {
        if((steam && reply) || !peer || observed.entry!=current.entry || observed.local!=self ||
           observed.peer!=current.host || observed.connection!=lastConnection) return Event::Rejected;
        if((phase==Step::WaitingView && !here()) || !gate.refresh(current.entry)) {
            cancel();return Event::Rejected;
        }
        const Event event=peer->receive(observed,packet);
        if(event==Event::Rejected) {
            if(!gate.refresh(current.entry)) cancel();
            return event;
        }
        if(event==Event::Garage || event==Event::Staged || event==Event::Launch ||
           event==Event::View) issued.reset();
        if(event==Event::Garage){
            if(phase!=Step::Deployed || projection.page()!=Page::Returning ||
               projection.state().plan!=prep.ui().state().plan ||
               !prep.returning(current.entry,prep.ui().state().session)){
                cancel();return Event::Rejected;
            }
            phase=Step::Returning;
            permit=staged=false;
            swallow=true;
            return event;
        }
        if(event==Event::Staged) staged=true;
        if(event!=Event::View && event!=Event::Launch) return event;
        if(steam) reply=peer->takeReceipt();
        if((reply && (event!=Event::View || !prep.waiting())) ||
           (event==Event::Launch && prep.waiting())) {cancel();return Event::Rejected;}
        auto state=projection.state();
        auto kits=state.loadout ? lookup(self,state.loadout) : std::optional<unsigned>{0};
        if(!kits || *kits>65535 || !gate.refresh(current.entry)) {
            cancel();return Event::Rejected;
        }
        CoopPrep::View v{current.entry,++serial,state,*kits};
        bool ok=false;
        if(phase==Step::WaitingView) ok=event==Event::View && prep.enter(current.host,v);
        else if(reply) ok=prep.reply(reply->request,reply->accepted,v);
        else ok=prep.refresh(v,gate.guest(current.entry));
        if(!ok) {cancel();return Event::Rejected;}
        if(phase==Step::Returning || (phase==Step::WaitingView && held) ||
           (staged && held)) swallow=true;
        if(event==Event::Launch) permit=false; // await the first local frame of this sortie
        staged=false;
        phase=event==Event::Launch ? Step::Deployed : Step::Lobby;
        return event;
    }
    std::optional<CoopLobby::Request> equipment(Id token,const CoopPrep::Catalog& own,
                                               std::optional<Press> press={}) {
        if(!claim(press,Action::Garage,token) || !online()) return {};
        auto edit=prep.chooseGuest(token,own);
        if(!edit) return {};
        if(!(steam?peer->confirm(*edit):peer->equipment(*edit))) {cancel();return {};}
        return edit->request;
    }
    std::optional<CoopLobby::Request> ready(const CoopPrep::Catalog& own,
                                           std::optional<Press> press={}) {
        if(!claim(press,Action::Ready,0) || !online()) return {};
        auto vote=prep.vote(own);
        if(!vote) return {};
        if(!(steam?peer->confirm(*vote):peer->vote(*vote))) {cancel();return {};}
        return vote->request;
    }
    bool expire(Entry e) {
        if(!e.room || e!=current.entry) return false;
        cancel();
        return true;
    }
private:
    template<class Bridge> friend class SteamGarage;
    friend class CoopMissionLaunch;
    bool steam{};
    bool attach(control::Route route,control::Transport& wire){
        if(!steam || phase!=Step::Entering || !here() || !permit ||
           route.entry!=current.entry || route.peer!=current.host || route.local!=self ||
           !route.valid() || route.connection<=lastConnection || !gate.guest(current.entry) ||
           !projection.open(CoopMenu::Action::Coop)) return false;
        lastConnection=route.connection;
        peer.emplace(route,wire,source,gate,projection);
        phase=Step::WaitingView;
        return true;
    }
    const Id self;
    const InputMode inputMode;
    std::optional<Press> issued;
    bool claim(const std::optional<Press>& press,Action target,Id picker){
        if(!press) return inputMode==InputMode::LocalCallbacks && !held;
        if(press!=issued || press->target!=target || press->picker!=picker) return false;
        issued.reset(); // one attempt even if local catalog validation fails
        return true;
    }
    CoopPrep& prep;
    Row row;
    CoopInviteSteam& source;
    CoopInvite& gate;
    CoopMenu projection;
    std::optional<control::Guest> peer;
    Offer current;
    Step phase{};
    Id generation{},receipt{},lastConnection{},serial{};
    bool held{},swallow{},permit{},staged{},outsideGarage{};
    Id inputSession{},inputFrame{};
    Row::Sample paintSample{};
    Row::Paint paint=Row::Paint::Hidden;
    bool online() {
        if(!peer || phase!=Step::Lobby || !permit || swallow || staged) return false;
        if(gate.refresh(current.entry)) return true;
        cancel();
        return false;
    }
    bool here() const {
        return prep.origin()==CoopPrep::Origin::Garage && prep.ui().page()==Page::Entry;
    }
    void cancel(bool backToRow=false) {
        issued.reset();
        // Back already consumed this edge and selected the garage row.
        // Preserve its exact frame only for this synchronous transition.
        if(!backToRow){
            paintSample={};
            paint=Row::Paint::Hidden;
        }
        swallow=!backToRow && (held || here() || phase==Step::Lobby);
        if(peer) peer->retire();
        peer.reset();
        if(current.entry.room) {
            prep.disconnect(current.entry);
            gate.leave(current.entry);
            source.clear(current.entry);
        }
        projection.disconnect();
        current={};
        steam=false;
        staged=false;
        phase=Step::Browse;
    }
};
} // namespace ac6
