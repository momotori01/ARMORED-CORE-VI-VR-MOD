#pragma once
// Lobbies without Steam: rooms, invitations and packets of several PCs in one process. The tests run two to four whole
// lobbies on it, and AC6VR_COOP_MOCK=1 shows the garage's lobby in the running game with friends who are made up here.
// Everybody runs the real lobby (coop_lobby_room.hpp). Nothing is ever sent.
#include "coop_lobby_screen.hpp"
#include <deque>
#include <memory>

namespace ac6::lobby {
class Net {
public:
    struct Chamber {                                           // a room as Steam has it
        Id owner{};
        std::vector<Id> members;
        unsigned pilots{1};
        int32_t mission{};
        bool out{};
        int version{};
        bool operator==(const Chamber&) const = default;
    };
    class Port final : public Link {                           // one PC
    public:
        Port(Net& n, Id id, std::wstring called_) : net(n), me(id), title(std::move(called_)) { ac.print = id; ac.ids.fill(1); }
        Net& net;
        const Id me;
        std::wstring title;
        Room* lobby{};
        Gear ac;
        int version{3};
        std::vector<Id> strangers;                             // who is not a friend of this one
        bool steam{true}, answers{true}, starts{true}, on{true};     // on: Steam has a line
        Stand stand_{Stand::Next};                             // of every mission in this pilot's save
        Where at{Where::Garage}, from{Where::Garage};
        uint64_t startMs{300}, asked{};
        std::vector<int32_t> went;                             // the missions its game was sent to
        std::vector<std::pair<Id, Id>> calls;                  // invitations: room, from whom
        std::optional<Id> clicked;
        std::function<bool(int32_t)> depart;                   // the running game instead of the stand-in
        std::function<Where()> whereabouts;
        std::function<std::optional<Gear>()> own;

        bool open() override {
            if (!steam) return false;
            if (answers) net.later(150, [this] { const Id id = ++net.last; net.rooms[id] = {me, {me}, 1, 0, false, version}; if (lobby) lobby->opened(id); });
            return true;
        }
        bool enter(Id room) override {
            if (!steam) return false;
            if (answers) net.later(150, [this, room] {
                const auto it = net.rooms.find(room);
                auto result = Enter::In;
                if (it == net.rooms.end() || it->second.out) result = Enter::Gone;
                else if (it->second.members.size() >= net.places) result = Enter::Full;
                else it->second.members.push_back(me);
                if (lobby) lobby->entered(room, result);
            });
            return true;
        }
        void leave(Id room) override { net.part(room, me); }
        Mark mark(Id room) override { const auto it = net.rooms.find(room); return it == net.rooms.end() ? Mark::Unknown : it->second.version == version ? Mark::Ours : Mark::Other; }
        Id owner(Id room) override { const auto it = net.rooms.find(room); return it == net.rooms.end() ? 0 : it->second.owner; }
        std::vector<Id> inside(Id room) override { const auto it = net.rooms.find(room); return it == net.rooms.end() ? std::vector<Id>{} : it->second.members; }
        bool online() override { return on; }
        bool isFriend(Id p) override { return p != me && std::find(strangers.begin(), strangers.end(), p) == strangers.end(); }
        bool linked(Id, Id peer) override { const auto* p = net.port(peer); return p && p->version == version && !net.isCut(me, peer); }
        bool foreign(Id peer) override { const auto* p = net.port(peer); return p && p->version != version; }
        bool send(Id peer, Bytes b) override { net.carry(me, peer, b); return true; }
        void sign(Id room, unsigned pilots, int32_t mission, bool out) override {
            if (const auto it = net.rooms.find(room); it != net.rooms.end()) { it->second.pilots = pilots; it->second.mission = mission; it->second.out = out; }
        }
        std::vector<Offer> offers(bool every) override {
            std::vector<Offer> all;
            for (const bool wanted : {true, false})
                for (const auto& [id, r] : net.rooms) {
                    const bool invited = std::any_of(calls.begin(), calls.end(), [&](const auto& c) { return c.first == id; });
                    if (invited == wanted && (every || invited) && r.owner != me && isFriend(r.owner)) all.push_back({id, r.owner, r.pilots, r.mission, r.out, invited, r.version == version ? Mark::Ours : Mark::Other});
                }
            return all;
        }
        std::optional<Id> called() override { return std::exchange(clicked, std::nullopt); }
        std::vector<Friend> friends() override {
            std::vector<Friend> all;
            for (const auto* p : net.ports) if (isFriend(p->me)) all.push_back({p->me, p->title});
            return all;
        }
        bool invite(Id room, Id pilot) override { auto* p = net.port(pilot); if (p) p->calls.push_back({room, me}); return p != nullptr; }
        std::wstring name(Id pilot) override { const auto* p = net.port(pilot); return p ? p->title : L"?"; }
        std::optional<Gear> gear() override { return own ? own() : std::optional(ac); }
        bool start(int32_t mission) override {
            if (depart) return depart(mission);
            if (!starts || (at != Where::Garage && at != Where::Own)) return false;
            from = at;
            at = Where::Asked;
            asked = net.ms;
            went.push_back(mission);
            return true;
        }
        Where where() override {
            if (whereabouts) return whereabouts();
            if (at == Where::Asked && net.ms - asked >= startMs) at = !starts ? from : from == Where::Own ? Where::Busy : Where::Away;
            return at;
        }
        Stand stand(int32_t) override { return stand_; }
    };

    uint64_t ms{1000};
    unsigned delay{40}, lost{};                                // of every hundred packets
    size_t places{8};                                          // of a room in Steam
    std::map<Id, Chamber> rooms;
    std::vector<Port*> ports;
    Id last{100};
    unsigned packets{};

    [[nodiscard]] Port* port(Id id) const { for (auto* p : ports) if (p->me == id) return p; return nullptr; }
    // The first seconds of a broken line: everything on it gets lost, and nobody has been told so yet (linked() is true).
    void fade(Id a, Id b, bool on = true) { std::erase(faded, std::pair(std::min(a, b), std::max(a, b))); if (on) faded.push_back({std::min(a, b), std::max(a, b)}); }
    [[nodiscard]] bool isFaded(Id a, Id b) const { return std::find(faded.begin(), faded.end(), std::pair(std::min(a, b), std::max(a, b))) != faded.end(); }
    void cut(Id a, Id b, bool on = true) { std::erase(cuts, std::pair(std::min(a, b), std::max(a, b))); if (on) cuts.push_back({std::min(a, b), std::max(a, b)}); }
    [[nodiscard]] bool isCut(Id a, Id b) const { return std::find(cuts.begin(), cuts.end(), std::pair(std::min(a, b), std::max(a, b))) != cuts.end(); }
    void part(Id room, Id pilot) {                             // Steam gives the room of a host who left to the next one
        const auto it = rooms.find(room);
        if (it == rooms.end()) return;
        std::erase(it->second.members, pilot);
        if (it->second.members.empty()) rooms.erase(it);
        else if (it->second.owner == pilot) it->second.owner = it->second.members[0];
    }
    void later(uint64_t in, std::function<void()> f) { tasks.push_back({ms + in, std::move(f)}); }
    void tick(uint64_t now) {
        ms = now;
        for (size_t i = 0; i < tasks.size();) {
            if (tasks[i].first > ms) { ++i; continue; }
            const auto f = std::move(tasks[i].second);
            tasks.erase(tasks.begin() + ptrdiff_t(i));
            f();
        }
        while (!way.empty() && way.front().due <= ms) {
            const auto p = std::move(way.front());
            way.pop_front();
            if (auto* to = port(p.to); to && to->lobby && !isCut(p.from, p.to) && !isFaded(p.from, p.to) && together(p.from, p.to)) to->lobby->hear(p.from, p.bytes);
        }
    }
private:
    struct Packet { uint64_t due; Id from, to; std::vector<uint8_t> bytes; };
    std::vector<std::pair<uint64_t, std::function<void()>>> tasks;
    std::deque<Packet> way;
    std::vector<std::pair<Id, Id>> cuts, faded;
    unsigned dice{7};
    [[nodiscard]] bool together(Id a, Id b) const {
        for (const auto& [id, r] : rooms)
            if (std::find(r.members.begin(), r.members.end(), a) != r.members.end() && std::find(r.members.begin(), r.members.end(), b) != r.members.end()) return true;
        return false;
    }
    void carry(Id from, Id to, Bytes b) {
        ++packets;
        dice = dice * 1103515245u + 12345u;
        if ((dice >> 16) % 100 < lost) return;
        way.push_back({ms + delay, from, to, {b.begin(), b.end()}});
    }
};
}  // namespace ac6::lobby

namespace ac6::coopnative {
// The own pilot on a Net with friends who come, press READY and go out by themselves.
class MockLobby final : public LobbySource {
public:
    using Port = lobby::Net::Port;
    MockLobby(Desk::MissionName names, std::function<std::optional<lobby::Gear>()> gear, std::function<bool(int32_t)> start, std::function<lobby::Link::Where()> where)
        : own(add(kSelf, L"")), desk_(*own.room, *own.port, std::move(names)) {
        own.port->own = std::move(gear);
        own.port->depart = std::move(start);
        own.port->whereabouts = std::move(where);
        add(kFirst, L"TEST PILOT A");
        add(kFirst + 1, L"テストパイロットB");
        add(kFirst + 2, L"Test_Pilot-C");
        add(kHost, L"テストホストD");
        add(kHost + 1, L"TEST PILOT E");
        add(kElse, L"TEST PILOT F").port->version = 2;
    }
    [[nodiscard]] Desk& desk() override { return desk_; }
    void tick(uint64_t ms, bool menu, bool list = false) override {
        const bool first = !begun;
        if (first) begun = net.ms = ms;
        net.tick(ms);
        play(ms);
        for (auto& p : all) p->room->tick(ms, p.get() == &own ? menu : p->port->at == lobby::Link::Where::Garage, p.get() == &own && list);
        // After their first tick: a room counts from there how long it waits for Steam, and the game's clock begins anywhere.
        if (first) for (const Id id : {kHost, kElse}) (void)of(id).room->open();
        (void)desk_.tick();
    }
    static constexpr int32_t kOtherMission = 7920;
private:
    using Id = lobby::Id;
    static constexpr Id kSelf = 1, kFirst = 2, kHost = 8, kElse = 12;
    struct Pilot { std::unique_ptr<Port> port; std::unique_ptr<lobby::Room> room; uint64_t since{}, home{}; uint32_t plan{}; };
    lobby::Net net;
    std::vector<std::unique_ptr<Pilot>> all;
    uint64_t begun{}, hosting{};
    Pilot& own;
    Desk desk_;

    Pilot& add(Id id, std::wstring name) {
        auto p = std::make_unique<Pilot>();
        p->port = std::make_unique<Port>(net, id, std::move(name));
        p->room = std::make_unique<lobby::Room>(id, *p->port);
        p->port->lobby = p->room.get();
        net.ports.push_back(p->port.get());
        all.push_back(std::move(p));
        return *all.back();
    }
    Pilot& of(Id id) { for (auto& p : all) if (p->port->me == id) return *p; return *all[0]; }
    void join(Id id, Id room) { (void)of(id).room->join({room, kSelf, 1, 0, false, true, lobby::Mark::Ours}); }
    void play(uint64_t ms) {
        auto& host = *of(kHost).room;
        if (host.is() == lobby::Role::Host) {
            if (!host.table_().mission && ms - begun > 1000) (void)host.mission(kOtherMission);
            if (of(kHost + 1).room->is() == lobby::Role::None && ms - begun > 1500) join(kHost + 1, host.roomId());
        }
        const bool leads = own.room->is() == lobby::Role::Host;
        if (!leads) hosting = 0;
        else if (!hosting) hosting = ms;
        for (const Id id : {kFirst, kFirst + 1, kFirst + 2}) {
            auto& p = of(id);
            if (p.room->is() != lobby::Role::None) continue;
            const bool invited = !p.port->calls.empty() && p.port->calls.back().first == own.room->roomId();
            if (leads && (invited || (id != kFirst + 2 && ms - hosting > 2000 + 3000 * (id - kFirst)))) { p.port->calls.clear(); join(id, own.room->roomId()); }
        }
        for (auto& p : all) {
            if (p.get() == &own) continue;
            auto& r = *p->room;
            // Out as long as the own game is.
            if (p->port->at != lobby::Link::Where::Away || own.port->where() != lobby::Link::Where::Garage) p->home = ms;
            else if (ms - p->home > 4000) p->port->at = lobby::Link::Where::Garage;
            const bool waits = r.canReady() && !r.isReady() && (r.is() != lobby::Role::Host || r.table_().seats.size() > 2);
            if (!waits || p->plan != r.table_().plan) { p->since = ms; p->plan = r.table_().plan; }
            else if (ms - p->since > 1200 + 700 * (p->port->me % 4)) (void)r.ready();
        }
    }
};
}  // namespace ac6::coopnative
