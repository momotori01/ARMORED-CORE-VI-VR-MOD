// The own row of the lobby on the disk (voice_memory.hpp): what is written, when, and that no friend is in it.
#include "voice_memory.hpp"
#include <cstdio>
#include <iterator>

int main(int count, char** args) {
    using namespace ac6;
    using namespace std::chrono_literals;
    int bad = 0;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice memory line %d: %s\n",__LINE__,#x);++bad;}}while(0)
    const auto dir = std::filesystem::path(count > 1 ? args[1] : ".") / "voice-memory-test";
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const auto path = dir / "AC6VR.voice.ini";
    const auto text = [&] { std::ifstream in(path); return std::string(std::istreambuf_iterator<char>(in), {}); };
    auto now = OwnVoiceFile::Clock::now();
    {
        OwnVoiceFile f(path);
        CHECK(f.start() == OwnVoice{});                        // no file: 100 %, not muted
        LobbyVoice v;
        CHECK(!f.step(v, {}, now) && !std::filesystem::exists(path));   // no lobby, nothing to keep
        v.self = 76561190000000001ULL; v.room = 109775240000000077ULL; v.count = 1;
        v.others[0] = {76561190000000002ULL, .3f, true, LobbyVoice::Place::Garage};
        CHECK(!f.step(v, {}, now + 5s) && !f.step(v, {}, now + 9s));   // the usual: not written
        v.send = .7f;
        CHECK(!f.step(v, {}, now + 10s) && !f.step(v, {}, now + 11s));
        v.send = .8f;                                          // still turning
        CHECK(!f.step(v, {}, now + 11500ms) && !f.step(v, {}, now + 13s));
        CHECK(f.step(v, {}, now + 14s) && !f.step(v, {}, now + 15s));
        CHECK(text().find("send_percent=80") != std::string::npos && text().find("microphone=1") != std::string::npos);
        CHECK(text().find("7656119") == std::string::npos && text().find("30") == std::string::npos && text().find("109775") == std::string::npos);
        v.sendMuted = true;
        CHECK(f.step(v, {}, now + 16s, true));                     // the game ends
    }
    CHECK((OwnVoiceFile(path).start() == OwnVoice{80, true}));
    CHECK(!std::filesystem::exists(dir / "AC6VR.voice.ini.new"));
    const auto put = [&](const char* t) { std::ofstream(path) << t; return OwnVoiceFile(path).start(); };
    {   // Nobody is there: COM is moved in the cabin, and is as it was left when the game begins again. The volume stays.
        OwnVoiceFile f(path);const LobbyVoice none;            // whose own row says "not muted"
        CHECK((f.now() == OwnVoice{80, true}));
        for (int i = 0; i < 9; ++i) CHECK(!f.step(none, {}, now + i * 1s) && !f.step(none, false, now + i * 1s));  // no cabin yet, and one as it was left
        CHECK(!f.step(none, true, now + 10s) && (f.now() == OwnVoice{80, false}) && (OwnVoiceFile(path).start() == OwnVoice{80, true}));
        CHECK(f.step(none, true, now + 12s) && (OwnVoiceFile(path).start() == OwnVoice{80, false}));
        CHECK(!f.step(none, false, now + 13s) && !f.step(none, true, now + 14s) && !f.step(none, true, now + 20s));  // off and on again
        CHECK(!f.step(none, false, now + 21s) && !f.step(none, {}, now + 22s) && f.step(none, {}, now + 22s, true));   // the headset goes, the game ends
        CHECK((OwnVoiceFile(path).start() == OwnVoice{80, true}));
        LobbyVoice v;v.room = 5;v.send = .8f;v.sendMuted = true;
        CHECK(!f.step(v, true, now + 30s) && !f.step(v, true, now + 40s));   // with a lobby its row counts: it and COM are one
    }
    CHECK((put("send_percent=9999\r\nmicrophone=0\r\n") == OwnVoice{200, true}));
    CHECK((put("send_percent=-3\nmicrophone=1") == OwnVoice{0, false}));
    CHECK((put("send_percent=134") == OwnVoice{130, false}));
    CHECK((put("what\n=\nsend_percent=x\n") == OwnVoice{}));
    {
        OwnVoiceFile f(dir / "no such folder" / "x.ini");
        LobbyVoice v;
        v.room = 1; v.send = 2;
        CHECK(!f.step(v, {}, now) && !f.step(v, {}, now + 3s) && !f.step(v, {}, now + 9s));  // the disk says no: no harm, no storm
    }
    std::filesystem::remove_all(dir);
    if (bad) return 1;
    std::puts("the own row on the disk ok");
}
