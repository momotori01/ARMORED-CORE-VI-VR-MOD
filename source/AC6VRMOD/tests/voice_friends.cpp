// How loud each friend is heard stays on the disk (voice_friends.hpp): what is written, when, what comes back after a restart, and that
// no number of Steam is in it.
#include "voice_friends.hpp"
#include <iterator>

int main(int count, char** args) {
    using namespace ac6;
    using namespace std::chrono_literals;
    using lobby::Sound;
    int bad = 0;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice friends line %d: %s\n",__LINE__,#x);++bad;}}while(0)
    struct Quiet final : lobby::Link {
        bool open() override { return false; }
        bool enter(lobby::Id) override { return false; }
        void leave(lobby::Id) override {}
        lobby::Mark mark(lobby::Id) override { return lobby::Mark::Unknown; }
        lobby::Id owner(lobby::Id) override { return 0; }
        std::vector<lobby::Id> inside(lobby::Id) override { return {}; }
        bool isFriend(lobby::Id) override { return true; }
        bool linked(lobby::Id, lobby::Id) override { return false; }
        bool send(lobby::Id, lobby::Bytes) override { return false; }
        void sign(lobby::Id, unsigned, int32_t, bool) override {}
        std::vector<lobby::Offer> offers(bool) override { return {}; }
        std::vector<lobby::Friend> friends() override { return {}; }
        bool invite(lobby::Id, lobby::Id) override { return false; }
        std::wstring name(lobby::Id) override { return L"?"; }
        std::optional<lobby::Gear> gear() override { return {}; }
        bool start(int32_t) override { return false; }
        Where where() override { return {}; }
    } link;
    const auto dir = std::filesystem::path(count > 1 ? args[1] : ".") / "voice-friends-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto path = dir / "AC6VR.friends.ini";
    const auto text = [&] { std::ifstream in(path); return std::string(std::istreambuf_iterator<char>(in), {}); };
    constexpr lobby::Id me = 76561190000000001ULL, a = me + 1, b = me + 2, c = me + 3;
    const auto t = FriendVoices::Clock::now();
    const std::vector<lobby::Id> all{a, b, c}, none, two{a, b};
    {
        lobby::Room hall(me, link);
        FriendVoices f(path);
        CHECK(!f.step(hall, none, t) && !f.step(hall, all, t) && !f.step(hall, all, t + 9s) && !std::filesystem::exists(path));   // the usual: no file
        for (int i = 0; i < 6; ++i) { hall.louder(a, 1); CHECK(!f.step(hall, all, t + 10s + i * 200ms)); }                     // still turning
        CHECK(!f.step(hall, all, t + 12900ms) && f.step(hall, all, t + 13100ms) && !f.step(hall, all, t + 20s));
        hall.louder(b, -7), hall.mute(b);
        CHECK(!f.step(hall, two, t + 21s) && f.step(hall, two, t + 24s));
        hall.mute(c);
        CHECK(!f.step(hall, all, t + 25s) && f.flush() && !f.flush());          // the game ends
        const auto is = text();
        CHECK(is.find("7656119") == is.npos && is.find(" 160\n") != is.npos && is.find(" 30 muted\n") != is.npos && is.find(" 100 muted\n") != is.npos);
        for (const auto id : all) { char h[17]{}; std::snprintf(h, sizeof h, "%016llX", static_cast<unsigned long long>(id)); CHECK(is.find(h) == is.npos); }
    }
    {   // The game is started again. One comes later than the others, and the volumes are there before anybody touches the list.
        lobby::Room hall(me, link);
        FriendVoices f(path);
        CHECK(!f.step(hall, two, t) && (hall.sound(a) == Sound{16, false}) && (hall.sound(b) == Sound{3, true}) && hall.sound(c) == Sound{});
        CHECK(!f.step(hall, all, t + 60s) && (hall.sound(c) == Sound{10, true}));
        const auto before = text();
        CHECK(!f.step(hall, all, t + 90s) && text() == before);
        // He goes and comes again within the evening: as it was left, not as it is on the disk.
        hall.louder(a, 2);
        CHECK(!f.step(hall, all, t + 91s) && !f.step(hall, std::vector{b, c}, t + 92s) && f.step(hall, all, t + 94s) && (hall.sound(a) == Sound{18, false}));
        hall.sound(a, {}), hall.sound(b, {}), hall.sound(c, {});                 // all as they began: nothing is left of them
        CHECK(!f.step(hall, all, t + 95s) && f.step(hall, all, t + 98s) && text().find("friend=") == std::string::npos);
    }
    {   // Another PC's file has another word: the same friend looks different in it.
        const auto line = [&](const char* name) {
            lobby::Room hall(me, link);
            FriendVoices f(dir / name);
            (void)f.step(hall, all, t), hall.louder(a, 1), (void)f.step(hall, all, t), (void)f.flush();
            std::ifstream in(dir / name);
            for (std::string l; std::getline(in, l);) if (l.starts_with("friend=")) return l;
            return std::string();
        };
        const auto x = line("1.ini"), y = line("2.ini");
        CHECK(x.size() == 27 && y.size() == 27 && x != y);
    }
    {   // Whatever is in the file: no harm, and the volumes stay within the list's.
        std::ofstream(path) << "word=xyz\nfriend=\nfriend=0123456789ABCDEF\nfriend=0123456789ABCDEF 9999 muted\nfriend=0123456789abcdeg 50\n\n=\n";
        lobby::Room hall(me, link);
        FriendVoices f(path);
        CHECK(!f.step(hall, all, t) && hall.sound(a) == Sound{});
        FriendVoices away(dir / "no such folder" / "x.ini");
        lobby::Room other(me, link);
        (void)away.step(other, all, t), other.louder(a, 1);
        CHECK(!away.step(other, all, t + 1s) && !away.step(other, all, t + 4s) && !away.step(other, all, t + 9s));   // the disk says no: no storm
        FriendVoices off;
        CHECK(!off.step(other, all, t) && !off.flush());
    }
    {   // Many friends: the last hundred that were changed.
        std::filesystem::remove(path);
        lobby::Room hall(me, link);
        FriendVoices f(path);
        std::vector<lobby::Id> many;
        for (int i = 0; i < 150; ++i) many.push_back(me + 10 + i);
        (void)f.step(hall, many, t);
        for (const auto id : many) hall.louder(id, 1), (void)f.step(hall, many, t);
        CHECK(f.flush());
        lobby::Room next(me, link);
        FriendVoices g(path);
        (void)g.step(next, many, t);
        CHECK(next.sound(many[49]) == Sound{} && next.sound(many[50]).steps == 11 && next.sound(many[149]).steps == 11);
    }
    std::filesystem::remove_all(dir);
    if (bad) return 1;
    std::puts("voice friends: ok");
}
