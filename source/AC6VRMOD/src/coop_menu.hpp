#pragma once
#include "coop_lobby.hpp"
#include <string_view>

namespace ac6 {
// Local menu only. The adapter supplies ordered, verified lobby updates and
// dispatches local button edges. Never dispatch packets as menu actions.
class CoopMenu {
public:
    using Id=CoopLobby::Id;
    enum class Page { Main, Entry, Lobby, Missions, Garage, Deployed, Returning };
    enum class Action { Coop, Create, Accept, Invite, Mission, Garage, Ready, Sortie, Leave };
    struct Seat {
        Id pilot{};
        bool equipped{},ready{};
    };
    // Per-viewer projection. No references to anyone else's garage or save.
    struct State {
        Id room{},viewer{},plan{},mission{},loadout{};
        std::array<Seat,4> seats{};
        unsigned count{};
        bool complete{},canLaunch{},deployed{};
        Id session{};
    };
    struct Equipment {
        CoopLobby::Request request;
        Id loadout;
        unsigned kits;
    };
    struct Vote {
        CoopLobby::Request request;
        bool ready;
    };

    // Call after a successful sync, with the full member count from that sync.
    static State project(const CoopLobby& room,Id viewer,unsigned members){
        const auto& s=room.session();
        State out{room.lobbyId(),viewer,s.revision(),s.mission()};
        const auto* me=s.pilot(viewer);
        if(!me) return out;
        out.loadout=me->loadout;
        out.count=s.size();
        out.complete=members==s.size();
        out.canLaunch=out.complete && s.canLaunch();
        out.deployed=s.deployed();
        if(auto roster=room.roster()) out.session=roster->sessionId;
        for(unsigned i=0;i<s.size();++i){
            const auto& p=*s.pilot(s.participant(i));
            out.seats[i]={p.id,p.loadout!=0,p.ready};
        }
        return out;
    }

    explicit CoopMenu(Id local):self(local){}
    Page page() const {return screen;}
    const State& state() const {return current;}
    bool host() const {return self && current.seats[0].pilot==self;}
    bool checked() const {
        for(const auto& seat:current.seats) if(seat.pilot==self) return seat.ready;
        return false;
    }
    // Native mission/garage screens and the live sortie have no extra rows.
    std::span<const Action> rows() const {
        using A=Action;
        static constexpr A main[]{A::Coop},entry[]{A::Create,A::Accept};
        static constexpr A leader[]{A::Mission,A::Invite,A::Garage,A::Sortie,A::Leave};
        static constexpr A guest[]{A::Garage,A::Ready,A::Leave};
        if(screen==Page::Main) return main;
        if(screen==Page::Entry) return entry;
        if(screen==Page::Lobby){
            if(host()) return leader;
            return guest;
        }
        return {};
    }
    // Create and Accept only request the corresponding local adapter operation.
    bool enabled(Action a,bool verifiedInvite=false) const {
        if(!self) return false;
        if(screen==Page::Main) return a==Action::Coop;
        if(screen==Page::Entry) return a==Action::Create || (a==Action::Accept && verifiedInvite);
        if(screen!=Page::Lobby) return false;
        switch(a){
        case Action::Invite: return host() && current.complete && current.count<4;
        case Action::Mission: return host();
        case Action::Garage: case Action::Leave: return true;
        case Action::Ready: return !host() && current.complete && current.mission && current.loadout;
        case Action::Sortie: return host() && current.canLaunch;
        default: return false;
        }
    }
    bool open(Action a){
        if(!enabled(a)) return false;
        switch(a){
        case Action::Coop: screen=Page::Entry;break;
        case Action::Mission: screen=Page::Missions;break;
        case Action::Garage: screen=Page::Garage;break;
        default: return false;
        }
        return true;
    }
    bool back(){
        if(screen==Page::Entry) screen=Page::Main;
        else if(screen==Page::Missions || screen==Page::Garage) screen=Page::Lobby;
        else return false;
        return true;
    }

    // Only after confirmed creation or acceptance. Identity and owner come
    // from the local invitation adapter, not the displayed seat labels.
    bool enter(Action how,Id room,Id owner,const State& initial){
        if(screen!=Page::Entry || !self || !room || !owner || initial.deployed ||
           how!=(self==owner?Action::Create:Action::Accept) ||
           initial.room!=room || initial.seats[0].pilot!=owner || !containsSelf(initial)) return false;
        current=initial;
        screen=Page::Lobby;
        return true;
    }
    // Called after the authenticated Garage notice has retired the roster.
    // Preserve only the identity and revision floor needed for the next View.
    bool returning(Id session){
        if(!session || screen!=Page::Deployed || !current.deployed || host() ||
           session!=current.session) return false;
        const auto owner=current.seats[0].pilot;
        current=State{current.room,self,current.plan};
        current.seats[0].pilot=owner;
        screen=Page::Returning;
        return true;
    }
    // A guest cannot enter the sortie from a menu snapshot. Borrow the
    // confirmed guest for this local entry only, after receiveLaunch.
    bool update(const State& next,const CoopGuest* guest=nullptr){
        if(!current.room || next.room!=current.room || next.viewer!=self) return false;
        if(screen==Page::Returning && (next.plan<=current.plan || next.deployed ||
           next.session || next.loadout)) return false;
        if(next.count && next.plan<current.plan) return false;
        if(!containsSelf(next) || next.seats[0].pilot!=current.seats[0].pilot){
            disconnect();
            return false;
        }
        if(current.deployed && !next.deployed && next.plan==current.plan) return false;
        if(next.deployed){
            if(!host()){
                if(!guest || guest->lobbyId()!=next.room || guest->localUser()!=self) return false;
                auto roster=guest->roster();
                if(!roster || roster->sessionId!=next.session || roster->sortie!=next.plan ||
                   roster->count!=next.count) return false;
                for(unsigned i=0;i<next.count;++i)
                    if(roster->members[i]!=next.seats[i].pilot) return false;
            }
            screen=Page::Deployed;
        }
        else if(next.plan!=current.plan) screen=Page::Lobby;
        current=next;
        return true;
    }
    // Exit request for the adapter. Loss of membership also calls disconnect.
    Id leave(){
        if(!enabled(Action::Leave)) return 0;
        Id room=current.room;
        disconnect();
        return room;
    }
    void disconnect(){
        screen=Page::Main;
        current={};
        sequence=0;
    }

    // Host inputs have no guest message equivalent. Re-read the plan on
    // confirmation, including after a native picker has been open for a while.
    bool selectMission(CoopLobby& lobby,Id mission){
        if(!owns(lobby,Page::Missions) || !lobby.selectMission(mission)) return false;
        return finishEdit(lobby);
    }
    bool equipHost(CoopLobby& lobby,Id loadout,unsigned kits){
        if(!owns(lobby,Page::Garage) || !lobby.equipHost(loadout,kits)) return false;
        return finishEdit(lobby);
    }
    std::optional<CoopLobby::Roster> launch(CoopLobby& lobby,Id session){
        if(!owns(lobby,Page::Lobby) || !enabled(Action::Sortie) ||
           !lobby.launch(current.plan,session)) return {};
        update(project(lobby,self,lobby.session().size()));
        return lobby.roster();
    }

    // No optimistic Ready or gear change. Only update() confirms the result.
    std::optional<Equipment> equipGuest(Id loadout,unsigned kits){
        if(host() || screen!=Page::Garage || !loadout || kits>65535) return {};
        screen=Page::Lobby;
        return Equipment{request(),loadout,kits};
    }
    std::optional<Vote> toggleReady(){
        if(!enabled(Action::Ready)) return {};
        return Vote{request(),!checked()};
    }

private:
    Id self,sequence{};
    Page screen{Page::Main};
    State current{};
    bool containsSelf(const State& s) const {
        if(s.viewer!=self || !s.plan || !s.count || s.count>s.seats.size()) return false;
        for(unsigned i=0;i<s.count;++i) if(s.seats[i].pilot==self) return true;
        return false;
    }
    bool owns(const CoopLobby& lobby,Page expected) const {
        return host() && screen==expected && lobby.lobbyId()==current.room &&
               lobby.session().participant(0)==self && lobby.session().revision()==current.plan;
    }
    bool finishEdit(const CoopLobby& lobby){
        screen=Page::Lobby;
        return update(project(lobby,self,current.complete?current.count:0));
    }
    CoopLobby::Request request(){return {current.room,self,current.plan,++sequence};}
};

inline std::string_view coopMenuLabel(CoopMenu::Action action,bool japanese){
    using A=CoopMenu::Action;
    switch(action){
    case A::Coop: return japanese?"協力プレイ":"CO-OP";
    case A::Create: return japanese?"部隊を作成":"Create squad";
    case A::Accept: return japanese?"招待に応じる":"Accept invitation";
    case A::Invite: return japanese?"フレンドを招待":"Invite friend";
    case A::Mission: return japanese?"ミッション選択":"Select mission";
    case A::Garage: return japanese?"ガレージ":"Garage";
    case A::Ready: return "Ready";
    case A::Sortie: return japanese?"出撃":"Sortie";
    case A::Leave: return japanese?"退室":"Leave";
    }
    return {};
}
} // namespace ac6
