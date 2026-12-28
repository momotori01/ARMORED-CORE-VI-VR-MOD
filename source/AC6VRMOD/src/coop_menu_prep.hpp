#pragma once
#include "coop_invite.hpp"
#include "coop_menu.hpp"
#include "coop_mission.hpp"
#include <algorithm>
#include <string>
#include <vector>

namespace ac6 {
// Local UI thread. No Steam, save, game or transport access. Entry is a local
// callback generation. Neither Entry nor Catalog may come from a peer packet.
class CoopPrep {
public:
    using Id=CoopMenu::Id;
    using Entry=CoopInvite::Entry;
    using Action=CoopMenu::Action;
    using Page=CoopMenu::Page;
    enum class Origin { Main, Garage };
    enum class Key { Released, Up, Down, Accept, Back };
    enum class Status { Inactive, Selecting, Confirming, Membership, Mission, Equipment, Squad, Ready, Loading, Deployed, Returning };
    struct Item {
        Id id{};
        std::string label; // localized by the local game adapter
        unsigned kits{};
        bool available{};
        bool operator==(const Item&) const=default;
    };
    struct Catalog {
        Id viewer{},revision{};
        Action kind{};
        std::vector<Item> rows;
        bool operator==(const Catalog&) const=default;
    };
    struct View {
        Entry entry{};
        Id serial{}; // strictly ordered, including Ready updates on the same plan
        CoopMenu::State state{};
        unsigned kits{}; // viewer only
    };
    struct Launch {
        CoopLobby::Roster roster;
        CoopMission::Attempt attempt;
    };

    explicit CoopPrep(Id pilot):self(pilot),menu(pilot){}
    CoopPrep(const CoopPrep&)=delete;
    CoopPrep& operator=(const CoopPrep&)=delete;
    const CoopMenu& ui() const {return menu;}
    Origin origin() const {return source;}
    bool backToOrigin(){return menu.page()==Page::Entry && menu.back();}
    std::optional<Entry> leave(){
        if(!menu.leave()) return {};
        const auto former=entry;
        disconnect(former);
        return former;
    }
    bool enabled(Action a,bool verifiedInvite=false) const {
        if(!menu.enabled(a,verifiedInvite)) return false;
        if(a==Action::Garage || a==Action::Mission)
            return !pending && menu.state().complete && !menu.checked();
        return a!=Action::Ready || !pending;
    }
    bool open(Origin from,bool modEnabled){
        if(!modEnabled || !menu.open(Action::Coop)) return false;
        source=from;
        return true;
    }
    // Only after the local invitation adapter confirms entry.
    bool enter(Id host,const View& v){
        if(!v.entry.generation || v.entry.generation<=lastGeneration || !v.serial ||
           !consistent(v) || !menu.enter(host==self?Action::Create:Action::Accept,
                                          v.entry.room,host,v.state)) return false;
        entry=v.entry;
        lastGeneration=entry.generation;
        serial=v.serial;
        kits=v.kits;
        return true;
    }
    void disconnect(Entry e){
        if(entry!=e) return;
        menu.disconnect();
        entry={};
        pending.reset();
        awaitingLoad.reset();
        cancelPicker();
        serial=kits=0;
    }
    bool returning(Entry e,Id session){
        if(e!=entry || !menu.returning(session)) return false;
        pending.reset();
        awaitingLoad.reset();
        cancelPicker();
        kits=0;
        return true;
    }
    // Acknowledgement and its projected status must belong to the same ordered
    // source event. A projection on its own never acknowledges the same plan.
    bool refresh(const View& v,const CoopGuest* guest=nullptr,CoopInvite* owner=nullptr){
        if(!entry.room || v.entry!=entry || v.serial<=serial || v.state.viewer!=self ||
           v.state.room!=entry.room) return false;
        if(!v.state.count){disconnect(entry);return false;}
        if(v.state.plan<menu.state().plan) return false;
        if(!consistent(v) || v.state.seats[0].pilot!=menu.state().seats[0].pilot){
            disconnect(entry);
            return false;
        }
        const bool revised=v.state.plan!=menu.state().plan;
        if(v.state.deployed && revised) return false;
        if(!revised && (v.state.mission!=menu.state().mission ||
           v.state.loadout!=menu.state().loadout)) return false;
        // The equipment is fixed for a plan. Its remaining kits may change
        // only through the current sortie's verified simulation state.
        if(v.state.deployed){
            if(menu.host()){
                if(!menu.state().deployed || v.state.session!=menu.state().session) return false;
                if(owner){
                    const auto* room=owner->host(entry);
                    if(!room || room->session().participant(0)!=self ||
                       !verifiedKits(v,*room)) return false;
                }else if(v.kits!=kits) return false;
            }else if(!guest || !verifiedKits(v,*guest)) return false;
        }else if(!revised && v.kits!=kits) return false;
        if(!menu.update(v.state,guest)){
            if(!menu.state().room) disconnect(entry);
            return false;
        }
        if(revised || v.state.deployed || !v.state.complete) cancelPicker();
        if(revised || v.state.deployed) pending.reset();
        if(!v.state.deployed) awaitingLoad.reset();
        serial=v.serial;
        kits=v.kits;
        return true;
    }
    bool waiting() const {return pending.has_value();}
    // A same-plan View can arrive before the correlated vote decision.
    // toggleReady always requests the inverse of the last committed value.
    bool confirmedReady() const {
        return pending && pending->vote ? !pending->value : menu.checked();
    }
    Status status() const {
        const auto& s=menu.state();
        if(!entry.room) return Status::Inactive;
        if(menu.page()==Page::Returning) return Status::Returning;
        if(token) return Status::Selecting;
        if(awaitingLoad) return Status::Loading;
        if(s.deployed) return Status::Deployed;
        if(pending) return Status::Confirming;
        if(!s.complete || s.count<2) return Status::Membership;
        if(!s.mission) return Status::Mission;
        if(!s.loadout) return Status::Equipment;
        if(menu.host()?s.canLaunch:menu.checked()) return Status::Ready;
        return Status::Squad;
    }
    static std::string_view caption(Status s,bool ja){
        switch(s){
        case Status::Selecting:return ja?"決定待ち":"Awaiting confirmation";
        case Status::Loading:return ja?"ミッション読込中":"Loading mission";
        case Status::Confirming:return ja?"確認中":"Confirming";
        case Status::Membership:return ja?"参加待ち":"Waiting for pilots";
        case Status::Mission:return ja?"ミッション未選択":"No mission selected";
        case Status::Equipment:return ja?"機体未選択":"No AC selected";
        case Status::Squad:return ja?"出撃準備中":"Preparing for sortie";
        case Status::Ready:return ja?"準備完了":"Ready";
        case Status::Deployed:return ja?"出撃中":"Deployed";
        case Status::Returning:return ja?"ガレージに帰還中":"Returning to garage";
        default:return {};
        }
    }

    // Keep a copy until Back or a confirmed local selection. Native screen
    // callbacks must include the token returned by show(), even after reopening.
    Id show(const Catalog& c){
        if(!valid(c) || !enabled(c.kind) || !menu.open(c.kind)) return 0;
        catalog=c;
        token=++next;
        released=false;
        const auto selected=c.kind==Action::Garage?menu.state().loadout:menu.state().mission;
        focus=0;
        for(std::size_t i=0;i<c.rows.size();++i)
            if(c.rows[i].id==selected) focus=i;
        return token;
    }
    std::span<const Item> rows() const {return catalog.rows;}
    Id pickerToken() const {return token;}
    std::size_t cursor() const {return focus;}
    void lostFocus(){cancelPicker();}
    bool key(Id handle,Key input){
        if(!handle || handle!=token || confirm) return false;
        if(input==Key::Released){released=true;return false;}
        if(!released) return false;
        released=false;
        switch(input){
        case Key::Back:cancelPicker();break;
        case Key::Up:if(focus) --focus;break;
        case Key::Down:if(focus+1<rows().size()) ++focus;break;
        case Key::Accept:confirm=rows()[focus].available;break;
        default:break;
        }
        return confirm;
    }
    bool chooseHost(Id handle,const Catalog& current,CoopInvite& adapter){
        if(!menu.host() || !selected(handle,current)) return false;
        auto* lobby=verifiedHost(adapter);
        const auto& row=rows()[focus];
        bool ok=lobby && (catalog.kind==Action::Mission?menu.selectMission(*lobby,row.id):
                                                      menu.equipHost(*lobby,row.id,row.kits));
        if(ok && catalog.kind==Action::Garage) kits=row.kits;
        cancelPicker();
        return ok;
    }
    std::optional<CoopMenu::Equipment> chooseGuest(Id handle,const Catalog& current){
        if(menu.host() || !selected(handle,current)) return {};
        const auto& item=rows()[focus];
        auto gear=menu.equipGuest(item.id,item.kits);
        if(gear) pending=Pending{gear->request,false,false,item.id,item.kits};
        cancelPicker();
        return gear;
    }
    std::optional<CoopMenu::Vote> vote(const Catalog& own){
        // Always allow withdrawal even if the local loadout was deleted.
        if(pending || (!menu.checked() && !equipped(own))) return {};
        auto v=menu.toggleReady();
        if(v) pending=Pending{v->request,true,v->ready,0,0};
        return v;
    }
    bool reply(const CoopLobby::Request& request,bool accepted,const View& v){
        if(!pending || v.entry!=entry || v.state.deployed) return false;
        auto& p=*pending;
        if(p.request.lobby!=request.lobby || p.request.pilot!=request.pilot ||
           p.request.plan!=request.plan || p.request.sequence!=request.sequence) return false;
        if(accepted){
            if(p.vote){
                if(v.state.plan!=request.plan || !localReady(v.state,p.value)) return false;
            }else if(v.state.loadout!=p.gear || v.kits!=p.kits) return false;
        }
        if(!refresh(v)) return false;
        pending.reset();
        return true;
    }
    // Reread the host's catalog and the current membership at the button edge.
    // Never infer host authority from a received menu message.
    std::optional<Launch> sortie(CoopInvite& adapter,Id session,const Catalog& missions,const Catalog& own){
        const auto mission=menu.state().mission;
        if(!menu.host() || !menu.enabled(Action::Sortie) || !session ||
           missions.kind!=Action::Mission || !valid(missions) || !equipped(own) ||
           !std::any_of(missions.rows.begin(),missions.rows.end(),
                        [mission](const Item& m){return m.available && m.id==mission;})) return {};
        auto* lobby=verifiedHost(adapter);
        if(!lobby) return {};
        auto roster=menu.launch(*lobby,session);
        if(!roster) return {};
        awaitingLoad=Launch{*roster,{entry.room,session,roster->sortie,mission,1}};
        return awaitingLoad;
    }
    // Complete exactly one local load. Only publish the launch after success.
    bool begin(Entry e,CoopInvite& adapter,const Launch& launch,CoopMission& mission){
        if(!loading(e,launch) || !adapter.refresh(e)) return false;
        auto* lobby=adapter.host(e);
        if(!lobby || lobby->roster()!=launch.roster || !mission.begin(*lobby,launch.attempt)) return false;
        awaitingLoad.reset();
        return true;
    }
    // Host-side load failure, before mission handoff. Never auto-retry a launch.
    bool failed(Entry e,CoopInvite& adapter,const Launch& launch){
        if(!loading(e,launch) || !adapter.refresh(e)) return false;
        auto* lobby=adapter.host(e);
        if(!lobby || lobby->roster()!=launch.roster || menu.state().session!=launch.roster.sessionId ||
           !lobby->returnToGarage(launch.roster.sessionId)) return false;
        awaitingLoad.reset();
        kits=0;
        return menu.update(CoopMenu::project(*lobby,self,adapter.memberCount(e)));
    }
private:
    struct Pending {
        CoopLobby::Request request;
        bool vote,value;
        Id gear;
        unsigned kits;
    };
    Id self,lastGeneration{},serial{},token{},next{};
    CoopMenu menu;
    Origin source{};
    Entry entry{};
    unsigned kits{};
    std::optional<Pending> pending;
    std::optional<Launch> awaitingLoad;
    Catalog catalog;
    std::size_t focus{};
    bool released{},confirm{};

    bool loading(Entry e,const Launch& launch) const {
        return e==entry && menu.host() && menu.page()==Page::Deployed && awaitingLoad &&
               launch.roster==awaitingLoad->roster && launch.attempt==awaitingLoad->attempt;
    }
    template<class Endpoint>
    bool verifiedKits(const View& v,const Endpoint& endpoint) const {
        const auto roster=endpoint.roster();
        const auto status=endpoint.status();
        const auto& s=v.state;
        if(endpoint.lobbyId()!=entry.room || !roster || roster->sessionId!=s.session ||
           roster->sortie!=s.plan || roster->count!=s.count) return false;
        bool match=false;
        for(unsigned i=0;i<s.count;++i){
            if(roster->members[i]!=s.seats[i].pilot) return false;
            if(roster->members[i]==self) match=v.kits==(status?status->kits[i]:kits);
        }
        return match;
    }
    bool localReady(const CoopMenu::State& s,bool expected) const {
        for(const auto& seat:s.seats) if(seat.pilot==self) return seat.ready==expected;
        return false;
    }
    bool consistent(const View& v) const {
        const auto& s=v.state;
        if(!s.count || s.count>s.seats.size() || v.kits>65535 || (!s.loadout && v.kits)) return false;
        bool member=false;
        for(unsigned i=0;i<s.count;++i){
            auto seat=s.seats[i];
            member|=seat.pilot==self;
            if(!seat.pilot || (seat.ready && (!i || !s.mission || !seat.equipped)) ||
               (seat.pilot==self && seat.equipped!=bool(s.loadout))) return false;
            for(unsigned j=0;j<i;++j) if(s.seats[j].pilot==seat.pilot) return false;
        }
        return member;
    }
    bool valid(const Catalog& c) const {
        if(c.viewer!=self || !c.revision || c.rows.empty() ||
           (c.kind!=Action::Garage && c.kind!=Action::Mission)) return false;
        for(std::size_t i=0;i<c.rows.size();++i){
            auto& r=c.rows[i];
            if(!r.id || r.label.empty() || r.kits>65535 || (c.kind==Action::Mission && r.kits)) return false;
            for(std::size_t j=0;j<i;++j) if(c.rows[j].id==r.id) return false;
        }
        return true;
    }
    bool equipped(const Catalog& c) const {
        return c.kind==Action::Garage && valid(c) &&
            std::any_of(c.rows.begin(),c.rows.end(),[this](const Item& r){
                return r.available && r.id==menu.state().loadout && r.kits==kits;
            });
    }
    bool selected(Id handle,const Catalog& c){
        if(!handle || token!=handle || !confirm) return false;
        if(c==catalog) return true;
        cancelPicker();
        return false;
    }
    void cancelPicker(){
        if(token) menu.back();
        catalog={};
        focus=token=0;
        released=confirm=false;
    }
    CoopLobby* verifiedHost(CoopInvite& adapter) const {
        if(!adapter.refresh(entry)) return nullptr;
        auto* lobby=adapter.host(entry);
        if(!lobby || adapter.memberCount(entry)!=menu.state().count ||
           lobby->session().size()!=menu.state().count ||
           lobby->session().revision()!=menu.state().plan) return nullptr;
        return lobby;
    }
};
} // namespace ac6
