#pragma once
// The Steam side of the lobby (coop_lobby_room.hpp) on the Steam library that the game has already started: a lobby
// for friends, the lobbies of friends, invitations, and packets between its members. Steam is never initialized, pumped
// or shut down here, and no lobby of the game itself is touched or entered.
//
//   Flat       the functions of steam_api64.dll. A test fills the same table with stand-ins.
//   Mail       an object of the layout that the library calls for a notification. It only copies the
//              notification into a queue: the library runs it on the thread of the game's window, the lobby
//              lives on another one.
//   SteamSide  lobby::Link.
//   SteamSquad all of it together: one LobbySource for the rows, and what the pilots' ACs, the mission and the voice need.
//
// The results of creating and entering a lobby are asked for (GetAPICallResult), the way the game does it
// itself (0x142EEA080 and 0x142EEA8F0: numbers 513 and 504, 16 and 24 bytes), so nothing is registered for them.
//
// What stands in the room for those outside: whose it is, how many, which mission, whether it is out. Only a room that
// names a friend as its host is shown, and after entering its owner has to be that friend.
#include "coop_control_wire.hpp"
#include "coop_invite_steam.hpp"
#include "coop_lobby_screen.hpp"
#include "coop_partner_stream.hpp"
#include "coop_record.hpp"
#include "report_names.hpp"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <random>
#include <set>
#include <string>

namespace ac6::steamsquad {
using Id = lobby::Id;
inline constexpr Id kGame = 1888160;
inline constexpr int kChannel = 0x4164;                       // the voice has 0x4163
// The room's mark, also the number of what the PCs send each other: one more whenever any packet changes. PCs of
// different numbers do not come together, and both sides read why. 1: up to 41w. 2: 41x. 3: the lobby. 4: hits on friends. 5: the difficulty. 6: the story.
// 7: the strain of the enemies. 8: the walk and the reboot standby of a friend. 9: every part is on from the start.
// 10: the harm done by one who has left is told again, and the AP for three and four is added to each enemy at once.
// 11: all begin a mission at the same moment, and the squad counts together how often it has begun again.
// 12: the lobby at the title and in the first mission of a new save.
inline constexpr uint8_t kVersion = 12;
inline constexpr char kKey[] = "ac6vr_room", kPrivate[] = "private-12";
inline constexpr char kHost[] = "ac6vr_host", kPilots[] = "ac6vr_pilots", kMission[] = "ac6vr_mission", kOut[] = "ac6vr_out";
static_assert([] {                                            // the mark ends with that number, in as many digits as it has
    unsigned v = 0;
    for (const char* c = kPrivate + 8; *c; ++c) {
        if (*c < '0' || *c > '9') return false;
        v = v * 10 + unsigned(*c - '0');
    }
    return kPrivate[8] != '0' && v == kVersion;
}());

// ------------------------------------------------------------------ what Steam hands over
struct SteamId {
    Id value{};
    explicit SteamId(Id v) : value(v) {}
    [[nodiscard]] Id ConvertToUint64() const noexcept { return value; }
};
struct LobbyInvite { static constexpr int number = 503; Id m_ulSteamIDUser{}, m_ulSteamIDLobby{}, m_ulGameID{}; };
struct JoinRequested { static constexpr int number = 333; SteamId m_steamIDLobby{0}, m_steamIDFriend{0}; };
struct LobbyEnter {
    static constexpr int number = 504;
    Id m_ulSteamIDLobby{};
    uint32_t m_rgfChatPermissions{};
    bool m_bLocked{};
    uint32_t m_EChatRoomEnterResponse{};
};
struct LobbyCreated { static constexpr int number = 513; int32_t m_eResult{}; Id m_ulSteamIDLobby{}; };
struct GameInfo { Id game{}; uint32_t ip{}; uint16_t port{}, query{}; Id lobby{}; };
struct alignas(8) Identity { std::array<uint8_t, 136> storage{}; };
struct Message { void* payload{}; int32_t length{}; uint32_t connection{}; Identity peer; };  // the public start of it
static_assert(sizeof(LobbyInvite) == 24 && sizeof(JoinRequested) == 16 && sizeof(LobbyEnter) == 24 && sizeof(LobbyCreated) == 16);
static_assert(offsetof(LobbyEnter, m_bLocked) == 12 && offsetof(LobbyEnter, m_EChatRoomEnterResponse) == 16 && offsetof(LobbyCreated, m_ulSteamIDLobby) == 8);
static_assert(sizeof(GameInfo) == 24 && sizeof(Identity) == 136 && offsetof(Message, peer) == 16);

struct Flat {
    void *friends{}, *rooms{}, *messages{}, *utils{};
    uint32_t (*appId)(void*){};
    bool (*completed)(void*, Id call, bool* failed){};
    bool (*result)(void*, Id call, void* out, int size, int number, bool* failed){};
    int (*friendCount)(void*, int flags){};
    Id (*friendAt)(void*, int index, int flags){};
    bool (*playing)(void*, Id, GameInfo*){};
    const char* (*persona)(void*, Id){};
    Id (*createLobby)(void*, int type, int members){};
    Id (*joinLobby)(void*, Id){};
    void (*leaveLobby)(void*, Id){};
    bool (*inviteUser)(void*, Id room, Id guest){};
    bool (*setData)(void*, Id room, const char* key, const char* value){};
    const char* (*getData)(void*, Id room, const char* key){};
    bool (*askData)(void*, Id room){};                        // of a room this PC is not in; it is there a moment later
    bool (*setJoinable)(void*, Id room, bool open){};
    void (*setId)(Identity*, Id){};
    Id (*getId)(const Identity*){};
    int (*post)(void*, const Identity*, const void*, uint32_t size, int flags, int channel){};
    int (*poll)(void*, int channel, void** out, int most){};
    void (*release)(void*){};
    bool (*closeChannel)(void*, const Identity*, int channel){};
    int (*linkState)(void*, const Identity*, void* info, void* quick){};   // the last two may be null
    void* net{};                                              // with relayState: may be missing, for the log only
    int (*relayState)(void*, void* details){};                // ESteamNetworkingAvailability
    void (*listen)(void* slot, int number){};                 // on the thread of the game's window only

    // The library of the running game. Nothing is loaded.
    [[nodiscard]] static std::optional<Flat> game() noexcept {
        const auto dll = GetModuleHandleW(L"steam_api64.dll");
        if (!dll) return {};
        Flat f;
        const auto get = [dll](const char* name, auto& to) {
            const auto p = GetProcAddress(dll, name);
            static_assert(sizeof(p) == sizeof(to));
            if (p) std::memcpy(&to, &p, sizeof(to));
            return p != nullptr;
        };
        void* (*friends)(){}, *(*rooms)(){}, *(*messages)(){}, *(*utils)(){};
        if (!get("SteamAPI_SteamFriends_v017", friends) || !get("SteamAPI_SteamMatchmaking_v009", rooms) ||
            !get("SteamAPI_SteamNetworkingMessages_SteamAPI_v002", messages) || !get("SteamAPI_SteamUtils_v010", utils) ||
            !get("SteamAPI_ISteamUtils_GetAppID", f.appId) || !get("SteamAPI_ISteamUtils_IsAPICallCompleted", f.completed) ||
            !get("SteamAPI_ISteamUtils_GetAPICallResult", f.result) || !get("SteamAPI_ISteamFriends_GetFriendCount", f.friendCount) ||
            !get("SteamAPI_ISteamFriends_GetFriendByIndex", f.friendAt) || !get("SteamAPI_ISteamFriends_GetFriendGamePlayed", f.playing) ||
            !get("SteamAPI_ISteamFriends_GetFriendPersonaName", f.persona) || !get("SteamAPI_ISteamMatchmaking_CreateLobby", f.createLobby) ||
            !get("SteamAPI_ISteamMatchmaking_JoinLobby", f.joinLobby) || !get("SteamAPI_ISteamMatchmaking_LeaveLobby", f.leaveLobby) ||
            !get("SteamAPI_ISteamMatchmaking_InviteUserToLobby", f.inviteUser) || !get("SteamAPI_ISteamMatchmaking_SetLobbyData", f.setData) ||
            !get("SteamAPI_ISteamMatchmaking_GetLobbyData", f.getData) || !get("SteamAPI_ISteamMatchmaking_RequestLobbyData", f.askData) ||
            !get("SteamAPI_ISteamMatchmaking_SetLobbyJoinable", f.setJoinable) || !get("SteamAPI_SteamNetworkingIdentity_SetSteamID64", f.setId) ||
            !get("SteamAPI_SteamNetworkingIdentity_GetSteamID64", f.getId) || !get("SteamAPI_ISteamNetworkingMessages_SendMessageToUser", f.post) ||
            !get("SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel", f.poll) || !get("SteamAPI_SteamNetworkingMessage_t_Release", f.release) ||
            !get("SteamAPI_ISteamNetworkingMessages_CloseChannelWithUser", f.closeChannel) ||
            !get("SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo", f.linkState) || !get("SteamAPI_RegisterCallback", f.listen)) return {};
        f.friends = friends(); f.rooms = rooms(); f.messages = messages(); f.utils = utils();
        // Steam looks for its relays only when asked, and the first way to a friend would wait for that. The game uses
        // the old networking and never asks. Without these two names the lobby works as before.
        void* (*net)(){};
        void (*relays)(void*){};
        if (get("SteamAPI_SteamNetworkingUtils_SteamAPI_v004", net) && get("SteamAPI_ISteamNetworkingUtils_InitRelayNetworkAccess", relays))
            if (void* const n = net()) {
                relays(n);
                if (get("SteamAPI_ISteamNetworkingUtils_GetRelayNetworkStatus", f.relayState)) f.net = n;
            }
        return f.friends && f.rooms && f.messages && f.utils && f.appId(f.utils) == kGame ? std::optional(f) : std::nullopt;
    }
};

// ------------------------------------------------------------------ notifications
// The layout was read from the game's own steam_api64.dll: table at +0, flags +8 (set by the library), number
// +12 (likewise); the table is result with three arguments, notification with one, size.
class Slot {
public:
    virtual void onResult(void* event, bool failed, Id) noexcept { if (!failed) onEvent(event); }
    virtual void onEvent(void* event) noexcept = 0;
    virtual int size() noexcept = 0;
protected:
    Slot() = default;
    ~Slot() = default;
    uint8_t flags{};
    int32_t number{};
};
template<class E> class Mail final : public Slot {
public:
    void onEvent(void* event) noexcept override {
        const std::scoped_lock hold(lock);
        if (!event || count == all.size()) return;              // a flood of invitations: the newest are not taken
        std::memcpy(static_cast<void*>(&all[(first + count++) % all.size()]), event, sizeof(E));
    }
    int size() noexcept override { return int(sizeof(E)); }
    [[nodiscard]] std::optional<E> take() noexcept {
        const std::scoped_lock hold(lock);
        if (!count) return {};
        const auto e = all[first];
        first = (first + 1) % all.size();
        --count;
        return e;
    }
private:
    std::mutex lock;
    std::array<E, 32> all{};
    size_t first{}, count{};
};
// Never destroyed while the library may still call it: post() lives as long as the pinned add-on.
struct Post { Mail<LobbyInvite> invites; Mail<JoinRequested> requests; };
inline Post& post() { static Post mail; return mail; }

// The library keeps its list of listeners without a lock and walks it in SteamAPI_RunCallbacks. The game
// calls that in the loop and the procedure of its window (0x14176D610), so a listener is added there.
class WindowThread {
public:
    // True once `task` has run. Call again every frame until then, always with the same task.
    static bool run(HWND window, void (*task)()) noexcept {
        auto& s = shared();
        if (s.done.load(std::memory_order_acquire)) {
            if (s.hook) { UnhookWindowsHookEx(s.hook); s.hook = nullptr; }
            return true;
        }
        DWORD pid{};
        const DWORD thread = window ? GetWindowThreadProcessId(window, &pid) : 0;
        if (!thread || pid != GetCurrentProcessId()) return false;
        if (!s.hook) {
            s.task.store(task, std::memory_order_release);
            s.hook = SetWindowsHookExW(WH_GETMESSAGE, &onMessage, nullptr, thread);
        }
        if (s.hook) PostThreadMessageW(thread, WM_NULL, 0, 0);
        return false;
    }
private:
    struct State { std::atomic<void (*)()> task{}; std::atomic<bool> done{}; HHOOK hook{}; };
    static State& shared() noexcept { static State s; return s; }
    static LRESULT CALLBACK onMessage(int code, WPARAM w, LPARAM l) {
        auto& s = shared();
        if (code >= 0) if (const auto task = s.task.exchange(nullptr, std::memory_order_acq_rel)) {
            task();
            s.done.store(true, std::memory_order_release);
        }
        return CallNextHookEx(nullptr, code, w, l);
    }
};

// ------------------------------------------------------------------ lobby::Link
class SteamSide final : public lobby::Link {
public:
    using Wear = std::function<std::optional<lobby::Gear>()>;
    static constexpr int kPlaces = 8;                          // of the room. The seats are four; who has none cannot keep a friend out
    lobby::Room* target{};
    // What Steam answered, in numbers only: one line of the log whenever one of them changes. -1: not yet.
    struct Trace {
        int made{-1}, entered{-1}, hello{-1}, refused{-1}, state{-1};  // EResult, EChatRoomEnterResponse, EResult, EResult, session
        unsigned invites{}, joins{}, playing{}, rooms{}, shown{};
        unsigned other{}, unread{};                            // of `rooms`: of another version, and nothing of this mod read in it
        unsigned opens{}, enters{};                            // how often Steam was asked for a lobby, and to be let into one
        int marked{-1};                                        // whether our mark could be written into the own one
        unsigned friends{}, unasked{}, version{};              // friends of any kind; rooms Steam did not want to ask about; the other version
        bool operator==(const Trace&) const = default;
    } trace;
    // Which changes are worth a line. While a friend cannot be reached `hello` and `state` are written anew twice a second: those
    // two alone 20 times, then once in 10 seconds. What they are in the end is always told.
    class Told {
        Trace last;
        uint64_t at{};
        unsigned quick{20};
    public:
        [[nodiscard]] bool step(const Trace& t, uint64_t ms) noexcept {
            if (t == last) return false;
            auto rest = t;
            rest.hello = last.hello;
            rest.state = last.state;
            if (rest == last) {
                if (!quick && ms - at < 10000) return false;
                if (quick) --quick;
            }
            last = t;
            at = ms;
            return true;
        }
    };
    SteamSide(const Flat& functions, CoopInviteSteam::Api& reader, Post& box, Wear wear)
        : f(functions), api(reader), mail(box), worn(std::move(wear)), me(reader.local()) {}
    ~SteamSide() override { while (!links.empty()) drop(links.begin()->first); }
    SteamSide(const SteamSide&) = delete;
    SteamSide& operator=(const SteamSide&) = delete;
    [[nodiscard]] Id pilot() const noexcept { return me; }

    // Once per frame, before the lobby's own tick.
    void tick(uint64_t ms) {
        now = ms;
        while (const auto e = mail.invites.take())
            if (++trace.invites; (e->m_ulGameID & 0xFFFFFFFF) == kGame && e->m_ulSteamIDLobby && isFriend(e->m_ulSteamIDUser)) {
                std::erase_if(calls, [&](const auto& c) { return c.first == e->m_ulSteamIDLobby; });
                if (calls.size() == 8) calls.erase(calls.begin());
                calls.push_back({e->m_ulSteamIDLobby, now + 300000});
            }
        while (const auto e = mail.requests.take()) if (const Id room = (++trace.joins, e->m_steamIDLobby.ConvertToUint64()); room && room != current) clicked = {room, now + 60000};  // time to get back to the menu
        std::erase_if(calls, [&](const auto& c) { return now > c.second; });
        if (making) if (const auto r = answer<LobbyCreated>(making)) {
            making = 0;
            trace.made = r->ok ? r->event.m_eResult : 0;
            Id room = r->ok && r->event.m_eResult == 1 ? r->event.m_ulSteamIDLobby : 0;
            if (room) {
                current = room;
                trace.marked = write(kKey, kPrivate) && write(kHost, std::to_string(me).c_str());
                if (!trace.marked) { leave(room); room = 0; }
            }
            if (target) target->opened(room);
        }
        if (joining.first) if (const auto r = answer<LobbyEnter>(joining.first)) {
            const Id room = joining.second;
            const auto said = r->ok ? r->event.m_EChatRoomEnterResponse : 0;
            joining = {};
            trace.entered = int(said);
            if (said == 1) current = room;
            else std::erase_if(calls, [&](const auto& c) { return c.first == room && said != 4; });
            if (target) target->entered(room, said == 1 ? lobby::Enter::In : said == 4 ? lobby::Enter::Full : said == 2 ? lobby::Enter::Gone : lobby::Enter::Failed);
        }
        // Given up before: Steam may let us in after all.
        std::erase_if(given, [&](Id call) {
            const auto r = answer<LobbyEnter>(call);
            if (r && r->ok && r->event.m_EChatRoomEnterResponse == 1 && r->event.m_ulSteamIDLobby != current && r->event.m_ulSteamIDLobby != joining.second)
                f.leaveLobby(f.rooms, r->event.m_ulSteamIDLobby);
            return r.has_value();
        });
        std::erase_if(late, [&](Id call) {
            const auto r = answer<LobbyCreated>(call);
            if (r && r->ok && r->event.m_ulSteamIDLobby) f.leaveLobby(f.rooms, r->event.m_ulSteamIDLobby);
            return r.has_value();
        });
        fetch();
        keep();
    }

    bool open() override {
        if (current || api.local() != me) return false;
        if (making) late.push_back(std::exchange(making, 0));
        making = f.createLobby(f.rooms, 1 /* friends only */, kPlaces);
        ++trace.opens;
        return making != 0;
    }
    bool enter(Id room) override {
        if (current || api.local() != me || !room) return false;
        if (joining.first) given.push_back(joining.first);
        joining = {f.joinLobby(f.rooms, room), room};
        ++trace.enters;
        return joining.first != 0;
    }
    void leave(Id room) override {
        while (!links.empty()) drop(links.begin()->first);
        foreigners.clear();
        if (!room) return;
        if (joining.second == room) { given.push_back(joining.first); joining = {}; }
        std::erase_if(calls, [&](const auto& c) { return c.first == room; });
        f.leaveLobby(f.rooms, room);
        if (current == room) current = 0;
    }
    lobby::Mark mark(Id room) override {
        const auto said = read(room, kKey);
        return said == kPrivate ? lobby::Mark::Ours : said.starts_with("private-") ? lobby::Mark::Other : lobby::Mark::Unknown;
    }
    Id owner(Id room) override { return api.owner(room); }
    std::vector<Id> inside(Id room) override {
        std::vector<Id> all;
        const int n = room ? api.count(room) : 0;
        for (int i = 0; i < n && i < kPlaces; ++i) if (const Id id = api.member(room, i)) all.push_back(id);
        return all;
    }
    bool isFriend(Id p) override { return p && p != me && api.relationship(p) == 3; }
    bool linked(Id room, Id peer) override { return connection(room, peer).has_value(); }
    bool foreign(Id peer) override { return foreigners.contains(peer); }
    bool online() override { return api.local() != 0; }   // zero when Steam is not logged on
    bool send(Id peer, lobby::Bytes bytes) override { return connection(current, peer) && toss(peer, bytes); }
    void sign(Id room, unsigned pilots, int32_t mission, bool out) override {
        if (room != current) return;
        (void)write(kPilots, std::to_string(pilots).c_str());
        (void)write(kMission, std::to_string(mission).c_str());
        (void)write(kOut, out ? "1" : "0");
        (void)f.setJoinable(f.rooms, room, !out);
    }
    // Steam tells in which room a friend is; what stands in that room has to be asked for and comes a moment later.
    // A room without our mark is one of the game itself, or its answer is not there yet: not shown.
    std::vector<lobby::Offer> offers(bool all) override {
        if (all && now >= nextLook) {
            nextLook = now + 1000;
            around.clear();
            const auto here = players();
            for (const Id id : here) if (GameInfo at; f.playing(f.friends, id, &at) && at.lobby && at.lobby != current) around.try_emplace(at.lobby, id);
            trace.friends = unsigned(std::max(0, f.friendCount(f.friends, 4)));
            trace.playing = unsigned(here.size());
            trace.rooms = unsigned(around.size());
        }
        std::vector<lobby::Offer> found;
        for (const auto& [room, until] : calls) show(found, room, 0, true);
        if (all) for (const auto& [room, who] : around) if (std::none_of(calls.begin(), calls.end(), [&](const auto& c) { return c.first == room; })) show(found, room, who, false);
        if (all) {
            trace.shown = unsigned(found.size());
            trace.other = trace.unread = 0;
            for (const auto& [room, who] : around) { const auto is = mark(room); trace.other += is == lobby::Mark::Other; trace.unread += is == lobby::Mark::Unknown;
                if (is == lobby::Mark::Other) trace.version = unsigned(std::min<Id>(digits(read(room, kKey).substr(8)), 999)); }   // "private-8"
        }
        return found;
    }
    // The room whose "join" was pressed in Steam, once it is known to be one of a friend and of this mod.
    std::optional<Id> called() override {
        if (!clicked.first || now > clicked.second) return {};
        std::vector<lobby::Offer> found;
        show(found, clicked.first, 0, true);
        return found.empty() ? std::nullopt : std::optional(std::exchange(clicked, {}).first);
    }
    bool invite(Id room, Id guest) override { return room && room == current && f.inviteUser(f.rooms, room, guest); }
    std::vector<lobby::Friend> friends() override {
        std::vector<lobby::Friend> all;
        for (const Id id : players()) all.push_back({id, name(id)});
        trace.friends = unsigned(std::max(0, f.friendCount(f.friends, 4)));
        trace.playing = unsigned(all.size());
        std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.name != b.name ? a.name < b.name : a.id < b.id; });
        return all;
    }
    std::wstring name(Id pilot) override {
        auto& n = names[pilot];
        if (n.second.empty() || now >= n.first) {
            n = {now + 5000, wide(f.persona(f.friends, pilot))};
            report::players().add(n.second);  // so that a bug report can leave it out
        }
        return n.second;
    }
    std::optional<Id> connection(Id room, Id peer) {
        if (!room || !peer || peer == me || !member(room, me) || !member(room, peer) || !isFriendly(room, peer)) { drop(peer); return {}; }
        auto it = links.find(peer);
        if (it != links.end() && it->second.room != room) { drop(peer); it = links.end(); }
        if (it == links.end()) {
            it = links.try_emplace(peer).first;
            it->second.room = room;
            it->second.mine = number();
            const Id host = api.owner(room);
            it->second.follow = host == me || (host != peer && me < peer);
            f.setId(&it->second.to, peer);
            hello(it->second);
        }
        return it->second.ready() ? std::optional(it->second.connection()) : std::nullopt;
    }
    [[nodiscard]] bool connected(Id peer) const { const auto it = links.find(peer); return it != links.end() && it->second.ready(); }
    // For the log (coop_record.hpp): how the line to everybody in the room is. Of what Steam tells of a line, only numbers are
    // taken: there are addresses in it. The layouts are the public ones (SteamNetConnectionInfo_t, SteamNetConnectionRealTimeStatus_t),
    // believed only where the state and the pilot stand in them as Steam answers them: else -1.
    struct Wire {
        Id peer{};
        // friendly: may be talked to. theirs, seen: the two halves of the greeting. state: 1 connecting, 2 finding a way,
        // 3 there, 4 closed by the other side, 5 a problem here. end: the reason for 4 and 5 (ESteamNetConnectionEnd).
        struct Is { int state{}, end{}; bool host{}, friendly{}, linked{}, theirs{}, seen{}, foreign{}; bool operator==(const Is&) const = default; } is;
        int ping{-1};                                          // ms
        float near_{-1}, far_{-1};                             // what arrives, 0 to 1: here, and there
        unsigned greeted{}, sent{}, refused{}, heard{};         // of this line; `refused`: Steam did not take it
    };
    [[nodiscard]] std::vector<Wire> wires() {
        std::vector<Wire> all;
        for (const Id id : inside(current)) {
            if (id == me) continue;
            Wire w{id};
            w.is.host = api.owner(current) == id;
            w.is.friendly = isFriendly(current, id);
            w.is.foreign = foreigners.contains(id);
            if (const auto it = links.find(id); it != links.end()) {
                const auto& l = it->second;
                alignas(8) std::array<uint8_t, 4096> info{};
                alignas(8) std::array<uint8_t, 1024> quick{};
                const auto number = [](const uint8_t* p) { int32_t v; std::memcpy(&v, p, 4); return v; };
                const auto share = [](const uint8_t* p) { float v; std::memcpy(&v, p, 4); return v >= 0 && v <= 1 ? v : -1.f; };
                w.is.linked = true;
                w.is.theirs = l.theirs != 0;
                w.is.seen = l.seen;
                w.is.state = f.linkState(f.messages, &l.to, info.data(), quick.data());
                Id who;
                std::memcpy(&who, info.data() + 8, 8);
                w.is.end = who == id && number(info.data() + 176) == w.is.state ? number(info.data() + 180) : w.is.state ? -1 : 0;
                if (w.is.state && number(quick.data()) == w.is.state) { w.ping = number(quick.data() + 4); w.near_ = share(quick.data() + 8); w.far_ = share(quick.data() + 12); }
                w.greeted = l.greeted; w.sent = l.sent; w.refused = l.refused; w.heard = l.heard;
            }
            all.push_back(w);
        }
        return all;
    }
    // Steam's way through its relays: 100 there, 1 to 3 on the way, below 0 a problem (ESteamNetworkingAvailability). 0: not told.
    [[nodiscard]] int relay() const {
        alignas(8) std::array<uint8_t, 1024> details{};
        return f.net && f.relayState ? f.relayState(f.net, details.data()) : 0;
    }
    std::optional<lobby::Gear> gear() override { return worn ? worn() : std::nullopt; }
    std::function<bool(int32_t)> depart;                       // the running game
    std::function<Where()> whereabouts;
    bool start(int32_t mission) override { return depart && depart(mission); }
    Where where() override { return whereabouts ? whereabouts() : Where::Garage; }
    std::function<lobby::Stand(int32_t)> save;
    lobby::Stand stand(int32_t mission) override { return save ? save(mission) : lobby::Stand::Unknown; }

    // Everything the PCs tell each other: may get lost, is never kept for a connection that is not there. `heard` runs
    // inside tick(), with the sender that Steam names.
    std::function<void(Id peer, control::Input)> heard;
    bool toss(Id peer, control::Input bytes) {
        const auto it = links.find(peer);
        if (it == links.end() || !it->second.ready() || bytes.empty() || bytes.size() > kMotion) return false;
        std::array<uint8_t, kHead + kMotion> p{kMark[0], kMark[1], kMark[2], Motion};
        control::detail::put(p, 4, it->second.connection());
        std::copy(bytes.begin(), bytes.end(), p.begin() + kHead);
        const int said = f.post(f.messages, &it->second.to, p.data(), uint32_t(kHead + bytes.size()), kLossy, kChannel);
        ++(said == kTaken ? it->second.sent : it->second.refused);
        if (said != kTaken) trace.refused = said;
        return said == kTaken;
    }

private:
    // Two PCs have a connection when both know the number the other one drew for it. The name of the connection
    // is made of both, so a PC that was away for a moment comes back as another connection, and nothing of the old one
    // is taken for the new one.
    struct Link {
        Id room{}, mine{}, theirs{};
        bool follow{};                                         // the other PC is the guest: its number leads
        bool seen{};                                           // the other one knows `mine`
        bool owed{};                                           // a greeting that Steam did not take yet
        unsigned greeted{}, sent{}, refused{}, heard{};         // for the log
        uint64_t next{};
        Identity to;
        [[nodiscard]] bool ready() const noexcept { return theirs && seen; }
        [[nodiscard]] Id connection() const noexcept {
            const Id lead = follow ? theirs : mine, other = follow ? mine : theirs;
            Id h = (room ^ lead) + 0x9E3779B97F4A7C15ULL * other;
            h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
            h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
            return (lead & ~kLow) | ((h ^ (h >> 31)) & kLow);
        }
    };
    enum Kind : uint8_t { Hello = 1, Motion = 3 };             // 2 was the ordered channel up to 41x
    static constexpr std::array<uint8_t, 3> kMark{'A', '6', kVersion};
    static constexpr size_t kHead = 12, kHello = 28, kMotion = 1100;
    static constexpr int kReliable = 8 | 1, kRestart = 32, kLossy = 4 | 1, kTaken = 1;
    static constexpr Id kLow = 0xFFFFF;
    const Flat f;
    CoopInviteSteam::Api& api;
    Post& mail;
    const Wear worn;
    const Id me;
    uint64_t now{}, nextLook{};
    Id current{}, making{};                                    // the room this PC is in; the call that makes one
    std::pair<Id, Id> joining{};                               // the call, the room
    std::vector<Id> late, given;
    std::vector<std::pair<Id, uint64_t>> calls;                // rooms this pilot was invited to, until when it counts
    std::pair<Id, uint64_t> clicked{};
    std::map<Id, Id> around;                                   // rooms of friends, and who is in it
    std::map<Id, uint64_t> asked;
    std::set<Id> foreigners;
    std::map<Id, Link> links;
    std::map<Id, std::pair<uint64_t, std::wstring>> names;
    std::random_device random;
    Id drawn{};

    template<class E> struct Answer { E event{}; bool ok{}; };
    template<class E> std::optional<Answer<E>> answer(Id call) {
        bool failed{};
        if (!f.completed(f.utils, call, &failed)) return {};
        Answer<E> a;
        a.ok = f.result(f.utils, call, &a.event, int(sizeof(E)), E::number, &failed) && !failed;
        return a;
    }
    bool write(const char* key, const char* value) { return f.setData(f.rooms, current, key, value); }
    std::string read(Id room, const char* key) const { const char* s = room ? f.getData(f.rooms, room, key) : nullptr; return s ? std::string(s).substr(0, 32) : std::string{}; }
    [[nodiscard]] static Id digits(const std::string& s) {
        Id v{};
        if (s.empty() || s.size() > 20) return 0;
        for (const char c : s) { if (c < '0' || c > '9') return 0; v = v * 10 + Id(c - '0'); }
        return v;
    }
    void show(std::vector<lobby::Offer>& to, Id room, Id who, bool invited) {
        auto& last = asked[room];
        if (!last || now >= last + 3000) { last = now; if (!f.askData(f.rooms, room)) ++trace.unasked; }
        if (asked.size() > 200) std::erase_if(asked, [&](const auto& a) { return now > a.second + 10000; });
        lobby::Offer o{room, digits(read(room, kHost))};
        o.mark = mark(room);
        if (o.mark == lobby::Mark::Other && !o.host) o.host = who;       // before the lobby no room said whose it is
        if (o.mark == lobby::Mark::Unknown || !isFriend(o.host)) return;
        o.pilots = unsigned(std::min<Id>(digits(read(room, kPilots)), lobby::kMost));
        o.mission = int32_t(std::min<Id>(digits(read(room, kMission)), 0x7FFFFFFF));
        o.out = read(room, kOut) == "1";
        o.invited = invited;
        to.push_back(o);
    }
    [[nodiscard]] std::vector<Id> players() const {
        constexpr int regular = 4;
        std::vector<Id> all;
        const int n = f.friendCount(f.friends, regular);
        for (int i = 0; i < n && i < 5000; ++i) {
            const Id id = f.friendAt(f.friends, i, regular);
            GameInfo at;
            // The lower 24 bits of a game's number are the application, the next 8 its kind (0 = Steam).
            if (id && id != me && f.playing(f.friends, id, &at) && (at.game & 0xFFFFFFFF) == kGame) all.push_back(id);
        }
        return all;
    }
    // A host only talks to friends. A guest talks to whom the host has let in, which are not always friends of its own.
    [[nodiscard]] bool isFriendly(Id room, Id peer) { return api.owner(room) != me || isFriend(peer); }
    [[nodiscard]] bool member(Id room, Id pilot) const {
        const int n = api.count(room);
        for (int i = 0; i < n && i < kPlaces; ++i) if (api.member(room, i) == pilot) return true;
        return false;
    }
    // Milliseconds since 1970 and 20 random bits; always higher than the one before.
    [[nodiscard]] Id number() {
        const auto t = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        drawn = std::max(drawn + 1, Id(std::max<long long>(t, 1)));
        return drawn << 20 | (random() & kLow);
    }
    static std::wstring wide(const char* s) {
        std::wstring w;
        if (const int n = s ? MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0) : 0; n > 1) {
            w.resize(size_t(n));
            MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
            w.resize(size_t(n) - 1);
        }
        return w.empty() ? L"?" : w;
    }
    void hello(Link& l) {
        std::array<uint8_t, kHello> p{kMark[0], kMark[1], kMark[2], Hello};
        control::detail::put(p, 4, l.room);
        control::detail::put(p, 12, l.mine);
        control::detail::put(p, 20, l.theirs);
        trace.hello = f.post(f.messages, &l.to, p.data(), uint32_t(p.size()), kReliable | kRestart, kChannel);
        ++l.greeted;
        l.owed = trace.hello != kTaken;
        l.next = now + 500;
    }
    // The old connection is over. The next greeting starts another one.
    void again(Link& l) {
        l.mine = number();
        l.theirs = 0;
        l.seen = false;
        l.next = 0;
    }
    void drop(Id peer) {
        const auto it = links.find(peer);
        if (it == links.end()) return;
        f.closeChannel(f.messages, &it->second.to, kChannel);
        links.erase(it);
    }
    void fetch() {
        for (int n = 0; n < 128; ++n) {
            void* raw{};
            if (f.poll(f.messages, kChannel, &raw, 1) < 1 || !raw) return;
            const std::unique_ptr<void, void (*)(void*)> hold(raw, f.release);
            Message m;
            std::memcpy(static_cast<void*>(&m), raw, sizeof(m));
            const auto it = links.find(f.getId(&m.peer));
            if (it == links.end() || !m.payload || m.length <= int(kHead) || size_t(m.length) > kHead + kMotion) continue;
            take(it->first, it->second, {static_cast<const uint8_t*>(m.payload), size_t(m.length)});
        }
    }
    void take(Id peer, Link& l, control::Input p) {
        using control::detail::get;
        if (p[0] != kMark[0] || p[1] != kMark[1]) return;
        if (p[2] != kVersion) { foreigners.insert(peer); trace.version = p[2]; return; }
        foreigners.erase(peer);
        if (p[3] == Motion) {
            if (heard && l.ready() && get(p, 4) == l.connection()) { ++l.heard; heard(peer, p.subspan(kHead)); }
            return;
        }
        if (p[3] != Hello || p.size() != kHello || get(p, 4) != l.room) return;
        const Id theirs = get(p, 12), echo = get(p, 20);
        if (!theirs) return;
        const bool other = theirs != l.theirs;
        if (other && l.ready()) again(l);                      // the other PC started anew: so do we
        l.theirs = theirs;
        l.seen = l.seen || echo == l.mine;
        if (other) hello(l);
    }
    void keep() {
        std::erase_if(foreigners, [&](Id id) { return !current || !member(current, id); });
        for (auto it = links.begin(); it != links.end();) {
            auto& [peer, l] = *it++;
            if (!member(l.room, me) || !member(l.room, peer)) { drop(peer); continue; }
            const int state = f.linkState(f.messages, &l.to, nullptr, nullptr);
            if (!l.ready()) trace.state = state;
            if ((state == 4 || state == 5) && l.ready()) again(l);
            if (l.owed || (!l.ready() && now >= l.next)) hello(l);
        }
    }
};

// ------------------------------------------------------------------ all of it
// `ids`: the twelve part numbers of the own AC, weapons first (cooppartner::Parts).
[[nodiscard]] inline lobby::Gear gearOf(std::span<const int32_t> ids) {
    lobby::Gear g{14695981039346656037ULL, {}};
    std::copy_n(ids.begin(), std::min(ids.size(), g.ids.size()), g.ids.begin());
    for (const int32_t id : ids) for (int k = 0; k < 4; ++k) g.print = (g.print ^ uint8_t(uint32_t(id) >> (8 * k))) * 1099511628211ULL;
    return g;
}
class SteamSquad final : public coopnative::LobbySource {
public:
    using MissionName = coopnative::Desk::MissionName;
    SteamSquad(const Flat& f, std::unique_ptr<CoopInviteSteam::Api> reader, Post& mail, SteamSide::Wear wear, MissionName names)
        : api(std::move(reader)), side(f, *api, mail, std::move(wear)), hall(side.pilot(), side), table(hall, side, std::move(names)) {
        side.target = &hall;
        side.heard = [this](Id peer, control::Input b) { hear(peer, b); };
    }
    ~SteamSquad() override { side.target = nullptr; side.heard = nullptr; }
    [[nodiscard]] coopnative::Desk& desk() override { return table; }
    // The game closes: out of the lobby, and no message session stays open. Steam is asked nothing any more after that, by whatever still
    // runs. The friends see it at once and do not wait for the time after which a pilot counts as gone.
    void close() {
        if (std::exchange(over, true)) return;
        (void)hall.leave();
        (void)table.tick();                                    // whoever still looks at the list sees it, too
    }
    void tick(uint64_t ms, bool menu, bool list = false) override {
        if (over) return;
        side.tick(ms);
        hall.tick(ms, menu, list);
        (void)table.tick();
        meet(ms);
    }
    // How many of the others this PC has a connection with, for the log.
    [[nodiscard]] unsigned reached() const {
        unsigned n = 0;
        for (const Id id : hall.members()) n += side.connected(id);
        return n;
    }
    // The way of the running game out of the garage (coopsortie::Trip).
    void travels(std::function<bool(int32_t)> start, std::function<coopsortie::Where()> where,
                 std::function<lobby::Stand(int32_t)> save = {}) {
        side.save = std::move(save);
        side.depart = std::move(start);
        side.whereabouts = std::move(where);
    }
    // The own colours, asked for whenever they are sent.
    void paints(std::function<std::optional<cooppartner::Paint>()> f) { colours = std::move(f); }
    // The movement of the ACs (coop_partner_stream.hpp) to and from the other pilots.
    bool toss(Id peer, control::Input bytes) { return !over && side.toss(peer, bytes); }
    std::function<void(Id, control::Input)> moved;
    // Everything whose first byte is kShared or more: what the PCs tell each other about the mission and its enemies.
    static constexpr uint8_t kShared = 0x50;
    std::vector<std::function<void(Id, control::Input)>> shared;  // all of them get it; each knows its own first bytes
    [[nodiscard]] Id self() const { return side.pilot(); }
    [[nodiscard]] const SteamSide::Trace& trace() const noexcept { return side.trace; }
    [[nodiscard]] std::vector<SteamSide::Wire> wires() { return side.wires(); }
    [[nodiscard]] int relay() const { return side.relay(); }
    [[nodiscard]] std::wstring name(Id pilot) { return side.name(pilot); }      // as Steam shows it, may be empty for a moment
    [[nodiscard]] Id room() const { return hall.in() ? hall.roomId() : 0; }
    // The host: whose PC says where the enemies are.
    [[nodiscard]] Id leader() const { return hall.in() ? hall.table_().seats.front().id : 0; }
    // A guest who hears the host. The host hears itself.
    // For a guest (coop_home.hpp): how long the host has said nothing, and whether Steam still has its PC on the line.
    [[nodiscard]] uint64_t hostQuiet() const noexcept { return hall.hostQuiet(); }
    [[nodiscard]] bool hostOut() const noexcept { return hall.hostOut(); }
    [[nodiscard]] bool reaches(Id peer) const { return side.connected(peer); }
    void part() { hall.part(); }
    [[nodiscard]] bool homeless() const noexcept { return hall.homeless(); }
    [[nodiscard]] bool cut() const noexcept { return hall.cut(); }
    [[nodiscard]] bool elsewhere() const noexcept { return hall.elsewhere(); }
    [[nodiscard]] bool led() const { return hall.in() && !hall.hostSilent(); }
    // Everybody else in the lobby, wherever they are.
    [[nodiscard]] std::vector<Id> members() const { return hall.members(); }
    // The others on the same sortie. Nobody in the garage, and nobody in an AC TEST of one's own.
    [[nodiscard]] std::vector<Id> others() const { return hall.flight(); }
    [[nodiscard]] unsigned crew() const noexcept { return hall.crew(); }
    [[nodiscard]] unsigned order() const noexcept { return hall.order(); }          // of the crew: the host is 0
    // For how many pilots the enemies are made (coop_foes_trial.hpp): the crew, or 1 when the host has switched that off.
    [[nodiscard]] unsigned difficulty() const noexcept { return hall.difficulty(); }
    // And then: stronger ones only, as many as alone.
    [[nodiscard]] bool onlyStronger() const noexcept { return hall.onlyStronger(); }
    // Whether the voices of the others are heard here, and in which mission this PC is. They only send to one that listens.
    void radio(bool on, int32_t mission) {
        if (on == com.on && mission == com.mission) return;
        com = {on, mission};
        nextOutfit = 0;
    }
    // Those of the own sortie in the same mission, by what their PCs say, also while one of them loads or watches a film.
    [[nodiscard]] std::vector<Id> nearby(int32_t mission) const {
        std::vector<Id> all;
        for (const Id id : others())
            if (const auto it = radios.find(id); it != radios.end() && it->second.mission == mission) all.push_back(id);
        return all;
    }
    // Everybody in the lobby who hears nobody now, wherever they are.
    [[nodiscard]] std::vector<Id> deaf() const {
        std::vector<Id> all;
        for (const Id id : members()) if (const auto it = radios.find(id); it == radios.end() || !it->second.on) all.push_back(id);
        return all;
    }
    // The AC that each of them has told us about.
    [[nodiscard]] std::optional<cooppartner::Parts> parts(Id peer) const {
        const auto it = outfits.find(peer);
        return it == outfits.end() ? std::nullopt : std::optional(it->second.second);
    }
    [[nodiscard]] std::optional<cooppartner::Paint> paint(Id peer) const {
        const auto it = coats.find(peer);
        return it == coats.end() ? std::nullopt : std::optional(it->second);
    }
private:
    bool over{};
    std::unique_ptr<CoopInviteSteam::Api> api;
    SteamSide side;
    // An outfit: kind, the number of the change, the twelve part numbers, the radio, and in every fourth one the
    // colours. Sent again and again, so none has to arrive.
    static constexpr uint8_t kOutfit = 0x10;
    static_assert(kOutfit != cooppartner::motion::kVersion && kOutfit != lobby::kTable && kOutfit != lobby::kWord &&
                  lobby::kTable != cooppartner::motion::kVersion && lobby::kWord != cooppartner::motion::kVersion &&
                  lobby::kTable < kShared && lobby::kWord < kShared);  // a packet of movement starts with its version
    static constexpr size_t kOutfitSize = 1 + 8 + 48 + 4 + 1;
    struct Radio { bool on{}; int32_t mission{}; } com;
    std::map<Id, std::pair<Id, cooppartner::Parts>> outfits;
    std::map<Id, Radio> radios;
    std::map<Id, cooppartner::Paint> coats;
    std::function<std::optional<cooppartner::Paint>()> colours;
    unsigned told{};
    uint64_t nextOutfit{};
    lobby::Room hall;
    coopnative::Desk table;

    void meet(uint64_t ms) {
        const auto all = hall.members();
        const auto left = [&](const auto& o) { return std::find(all.begin(), all.end(), o.first) == all.end(); };
        std::erase_if(outfits, left);
        std::erase_if(radios, left);
        std::erase_if(coats, left);
        if (all.empty() || ms < nextOutfit) return;
        nextOutfit = ms + 500;
        std::array<uint8_t, kOutfitSize + cooppartner::Paint::kSize> p{kOutfit};
        control::detail::put(p, 1, hall.fitting());
        // At the title there is no AC yet. The radio goes out all the same: who is not known to listen is not spoken to.
        if (hall.wearing()) std::memcpy(p.data() + 9, hall.wearing()->ids.data(), 48);
        std::memcpy(p.data() + 57, &com.mission, 4);
        p[61] = com.on ? 1 : 0;
        const auto coat = colours && told++ % 4 == 0 ? colours() : std::nullopt;
        if (coat) std::copy(coat->raw.begin(), coat->raw.end(), p.begin() + kOutfitSize);
        for (const Id id : all) (void)side.toss(id, std::span(p).first(coat ? p.size() : kOutfitSize));
    }
    void hear(Id peer, control::Input b) {
        if (b[0] == lobby::kTable || b[0] == lobby::kWord) { hall.hear(peer, b); return; }
        const auto all = hall.members();
        if (std::find(all.begin(), all.end(), peer) == all.end()) return;
        if (b[0] >= kShared) { for (const auto& f : shared) f(peer, b); return; }
        if (b[0] != kOutfit) { if (moved) moved(peer, b); return; }
        cooppartner::Parts p;
        if (b.size() != kOutfitSize && b.size() != kOutfitSize + cooppartner::Paint::kSize) return;
        if (b.size() > kOutfitSize) std::copy(b.begin() + kOutfitSize, b.end(), coats[peer].raw.begin());
        const Id change = control::detail::get(b, 1);
        Radio r{b[61] == 1};
        std::memcpy(&r.mission, b.data() + 57, 4);
        radios[peer] = r;
        std::memcpy(p.id.data(), b.data() + 9, 48);
        auto& known = outfits[peer];
        if (p.valid() && change >= known.first) known = {change, p};
        else if (!known.first) outfits.erase(peer);
    }
};

// The room of an invitation that was accepted while the game was not running: Steam starts it with "+connect_lobby <room>".
[[nodiscard]] inline Id startedFor(std::wstring_view line) noexcept {
    constexpr std::wstring_view key = L"+connect_lobby";
    const auto apart = [](wchar_t c) { return c == L' ' || c == L'\t' || c == L'"'; };
    for (auto at = line.find(key); at != line.npos; at = line.find(key, at + 1)) {
        auto rest = line.substr(at + key.size());
        if ((at && !apart(line[at - 1])) || rest.empty() || !apart(rest[0])) continue;
        while (!rest.empty() && apart(rest[0])) rest.remove_prefix(1);
        Id room{};
        size_t n{};
        for (; n < rest.size() && rest[n] >= L'0' && rest[n] <= L'9'; ++n) if (n < 19) room = room * 10 + Id(rest[n] - L'0');
        return n < 20 && (n == rest.size() || apart(rest[n])) ? room : 0;
    }
    return 0;
}

// For the log alone: what attach() below still waits for. Asks nothing of Steam that it does not ask as well.
[[nodiscard]] inline std::string lacking() {
    static constexpr const char* names[]{
        "SteamAPI_SteamFriends_v017",
        "SteamAPI_SteamMatchmaking_v009",
        "SteamAPI_SteamNetworkingMessages_SteamAPI_v002",
        "SteamAPI_SteamUtils_v010",
        "SteamAPI_ISteamUtils_GetAppID",
        "SteamAPI_ISteamUtils_IsAPICallCompleted",
        "SteamAPI_ISteamUtils_GetAPICallResult",
        "SteamAPI_ISteamFriends_GetFriendCount",
        "SteamAPI_ISteamFriends_GetFriendByIndex",
        "SteamAPI_ISteamFriends_GetFriendGamePlayed",
        "SteamAPI_ISteamFriends_GetFriendPersonaName",
        "SteamAPI_ISteamMatchmaking_CreateLobby",
        "SteamAPI_ISteamMatchmaking_JoinLobby",
        "SteamAPI_ISteamMatchmaking_LeaveLobby",
        "SteamAPI_ISteamMatchmaking_InviteUserToLobby",
        "SteamAPI_ISteamMatchmaking_SetLobbyData",
        "SteamAPI_ISteamMatchmaking_GetLobbyData",
        "SteamAPI_ISteamMatchmaking_RequestLobbyData",
        "SteamAPI_ISteamMatchmaking_SetLobbyJoinable",
        "SteamAPI_SteamNetworkingIdentity_SetSteamID64",
        "SteamAPI_SteamNetworkingIdentity_GetSteamID64",
        "SteamAPI_ISteamNetworkingMessages_SendMessageToUser",
        "SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel",
        "SteamAPI_SteamNetworkingMessage_t_Release",
        "SteamAPI_ISteamNetworkingMessages_CloseChannelWithUser",
        "SteamAPI_ISteamNetworkingMessages_GetSessionConnectionInfo",
        "SteamAPI_RegisterCallback",
        "SteamAPI_SteamUser_v021",
        "SteamAPI_ISteamUser_BLoggedOn",
        "SteamAPI_ISteamUser_GetSteamID",
        "SteamAPI_ISteamFriends_GetFriendRelationship",
        "SteamAPI_ISteamMatchmaking_GetLobbyOwner",
        "SteamAPI_ISteamMatchmaking_GetNumLobbyMembers",
        "SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex",
        "SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser",
    };
    const auto dll = GetModuleHandleW(L"steam_api64.dll");
    if (!dll) return "steam_api64.dll is not loaded";
    for (const char* n : names) if (!GetProcAddress(dll, n)) return std::string("the game's steam_api64.dll has no ") + n;
    const auto get = [dll](const char* n, auto& to) {
        const auto p = GetProcAddress(dll, n);
        static_assert(sizeof(p) == sizeof(to));
        std::memcpy(&to, &p, sizeof(to));
    };
    void* (*user)(){}, *(*utils)(){};
    bool (*on)(void*){};
    Id (*who)(void*){};
    uint32_t (*app)(void*){};
    get("SteamAPI_SteamUser_v021", user);
    get("SteamAPI_SteamUtils_v010", utils);
    get("SteamAPI_ISteamUser_BLoggedOn", on);
    get("SteamAPI_ISteamUser_GetSteamID", who);
    get("SteamAPI_ISteamUtils_GetAppID", app);
    void* const u = user();
    if (!u) return "the game has not started Steam's library";
    if (!on(u)) return "Steam is not logged in, or offline";
    if (!who(u)) return "Steam names no pilot";
    void* const t = utils();
    if (const uint32_t is = t ? app(t) : 0; is != kGame) return "Steam takes the game for number " + std::to_string(is);
    return "all of it is there, only the game's window has not answered";
}

// The lobby of the running game, or nothing if Steam is not there. `window`: the game's. Call it every frame until it gives one.
// Has the game not said good-bye to Steam yet? What Flat holds is good only until then.
[[nodiscard]] inline bool runs() noexcept {
    const auto dll = GetModuleHandleW(L"steam_api64.dll");
    const auto pipe = dll ? GetProcAddress(dll, "SteamAPI_GetHSteamPipe") : nullptr;
    return pipe && reinterpret_cast<int32_t (*)()>(pipe)() != 0;
}
[[nodiscard]] inline std::unique_ptr<SteamSquad> attach(HWND window, SteamSide::Wear wear, SteamSquad::MissionName names) {
    static std::optional<Flat> flat;
    if (!flat && !(flat = Flat::game())) return {};
    if (!WindowThread::run(window, [] {
            flat->listen(&post().invites, LobbyInvite::number);
            flat->listen(&post().requests, JoinRequested::number);
        })) return {};
    auto reader = CoopInviteSteam::attach();
    if (!reader || !reader->local()) return {};
    // As if it had been pressed now: only a friend's room of this mod is entered.
    if (const Id room = startedFor(GetCommandLineW())) { JoinRequested e{SteamId(room), SteamId(0)}; post().requests.onEvent(&e); }
    return std::make_unique<SteamSquad>(*flat, std::move(reader), post(), std::move(wear), std::move(names));
}
}  // namespace ac6::steamsquad
