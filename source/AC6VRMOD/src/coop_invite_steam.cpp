#include "coop_invite_steam.hpp"
#include <windows.h>
#include <cstring>
#include <new>

// Only the already loaded Steamworks flat API. The owner must serialize these
// calls with game shutdown and discard this adapter before SteamAPI_Shutdown.
// https://partner.steamgames.com/doc/sdk/api
namespace ac6 {
namespace {
using Id=CoopInviteSteam::Id;
static_assert(sizeof(void*)==8 && sizeof(Id)==8);

class GameSteam final : public CoopInviteSteam::Api {
    HMODULE module{};
    void* (*user)(){};
    void* (*friends)(){};
    void* (*matchmaking)(){};
    bool (*loggedOn)(void*){};
    Id (*steamId)(void*){};
    int (*getRelationship)(void*,Id){};
    Id (*getOwner)(void*,Id){};
    int (*getCount)(void*,Id){};
    Id (*getMember)(void*,Id,int){};

    template<class F>
    bool resolve(const char* name,F& fn) noexcept {
        auto proc=GetProcAddress(module,name);
        if(!proc) return false;
        static_assert(sizeof(proc)==sizeof(fn));
        std::memcpy(&fn,&proc,sizeof(fn));
        return true;
    }
    bool available() const noexcept {
        return module && module==GetModuleHandleW(L"steam_api64.dll");
    }
public:
    bool bind() noexcept {
        module=GetModuleHandleW(L"steam_api64.dll");
        return module &&
            resolve("SteamAPI_SteamUser_v021",user) &&
            resolve("SteamAPI_SteamFriends_v017",friends) &&
            resolve("SteamAPI_SteamMatchmaking_v009",matchmaking) &&
            resolve("SteamAPI_ISteamUser_BLoggedOn",loggedOn) &&
            resolve("SteamAPI_ISteamUser_GetSteamID",steamId) &&
            resolve("SteamAPI_ISteamFriends_GetFriendRelationship",getRelationship) &&
            resolve("SteamAPI_ISteamMatchmaking_GetLobbyOwner",getOwner) &&
            resolve("SteamAPI_ISteamMatchmaking_GetNumLobbyMembers",getCount) &&
            resolve("SteamAPI_ISteamMatchmaking_GetLobbyMemberByIndex",getMember) &&
            local() && friends() && matchmaking();
    }
    Id local() noexcept override {
        auto* api=available()?user():nullptr;
        return api && loggedOn(api) ? steamId(api) : 0;
    }
    int relationship(Id peer) noexcept override {
        auto* api=available()?friends():nullptr;
        return api ? getRelationship(api,peer) : -1;
    }
    Id owner(Id room) noexcept override {
        auto* api=available()?matchmaking():nullptr;
        return api ? getOwner(api,room) : 0;
    }
    int count(Id room) noexcept override {
        auto* api=available()?matchmaking():nullptr;
        return api ? getCount(api,room) : -1;
    }
    Id member(Id room,int index) noexcept override {
        auto* api=available()?matchmaking():nullptr;
        return api ? getMember(api,room,index) : 0;
    }
};
}
std::unique_ptr<CoopInviteSteam::Api> CoopInviteSteam::attach() noexcept {
    std::unique_ptr<GameSteam> api(new(std::nothrow) GameSteam);
    if(!api || !api->bind()) return {};
    return api;
}
} // namespace ac6
