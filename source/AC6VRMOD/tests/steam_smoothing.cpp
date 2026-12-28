// src/steam_smoothing.hpp: SteamVR's settings, read. In a folder of its own, never the real ones.
#include "steam_smoothing.hpp"
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#define CHECK(x) do { if (!(x)) { std::printf("steam_smoothing line %d: %s\n", __LINE__, #x); std::exit(1); } } while (false)
using namespace ac6::smoothing;
namespace fs = std::filesystem;

static void write(const fs::path& p, std::string_view text) { std::ofstream(p, std::ios::binary) << text; }

int main() {
    // As SteamVR writes it: three spaces, and the same names for other games.
    const std::string others = "   \"steam.app.1007040\" : {\n      \"motionSmoothingOverride\" : 2\n   },\n   \"audio\" : {\n      \"motionSmoothing\" : false,\n      \"a } \\\" { b\" : \"}{\"\n   },\n";
    const auto file_ = [&](std::string_view own, std::string_view all) {
        std::string s = "{\n" + others;
        if (!own.empty()) s += "   \"steam.app.1888160\" : {\n      \"resolutionScale\" : 100,\n      \"motionSmoothingOverride\" : " + std::string(own) + "\n   },\n";
        s += "   \"steamvr\" : {\n      \"list\" : [ 1, { \"motionSmoothing\" : false } ],\n";
        if (!all.empty()) s += "      \"motionSmoothing\" : " + std::string(all) + ",\n";
        return s + "      \"installID\" : \"1\"\n   }\n}\n";
    };
    const std::string standard = "{\n    \"!!__WARNING__\": {\n        \"000\": \"DO NOT EDIT\"\n    },\n    \"steamvr\": {\n        \"mirrorView\": 0,\n        \"motionSmoothing\": true\n    }\n}\n";
    const auto is = [&](std::string_view own, std::string_view all) { return read(file_(own, all), standard).is; };
    using enum Answer::Is;
    CHECK(is("", "") == on && is("", "true") == on && is("", "false") == off);
    CHECK(is("1", "") == on && is("1", "false") == on && is("2", "") == off && is("2", "true") == off);
    CHECK(is("0", "") == on && is("0", "false") == off && read("{}", standard).is == on);
    // Not as it was when this was written, or not to be read: nothing is known, and there is a reason for each.
    CHECK(is("3", "") == unknown && is("true", "false") == unknown && is("", "2") == unknown);
    CHECK(read(file_("", ""), "").is == unknown && read("{}", "{}").is == unknown && read("", standard).is == unknown);
    CHECK(read(file_("2", ""), "").is == off && read(file_("", "false"), "").is == off);
    for (const auto& a : {read(file_("3", ""), standard), read(file_("", "2"), standard), read(file_("", ""), ""), read("{", standard)}) CHECK(a.is == unknown && *a.why);
    CHECK(whole(file_("1", "")) && !whole("") && !whole("{\n   \"steamvr\" : {\n      \"motionSmoothing\" : fal"));
    CHECK(value(file_("1", ""), "steam.app.1007040", "motionSmoothingOverride") == "2" && value(file_("", ""), "steamvr", "installID") == "1");
    CHECK(!value("{\"steamvr\":{\"motionSmoothing", "steamvr", "motionSmoothing"));

    const auto place = fs::temp_directory_path() / (L"ac6vr-smoothing-" + std::to_wstring(GetCurrentProcessId()));
    const auto config = place / L"設定 (x86)", runtime = place / "SteamVR";
    fs::create_directories(place / "openvr");
    fs::create_directories(config);
    fs::create_directories(runtime / "resources/settings");
    SetEnvironmentVariableW(L"LOCALAPPDATA", place.c_str());
    CHECK(folder("config").empty());
    {   // no SteamVR to be found: said once
        Watch none;
        const auto a = none.look(10);
        CHECK(a && a->is == unknown && *a->why && !none.look(5'000));
    }
    const auto escaped = [](const fs::path& p) {
        std::string out;
        for (const char8_t c : p.u8string()) { if (c == u8'\\') out += '\\'; out += char(c); }
        return out;
    };
    const auto preferred = [](fs::path p) { return p.make_preferred(); };
    write(place / "openvr/openvrpaths.vrpath", "{\n\t\"config\" : \n\t[\n\t\t\"" + escaped(preferred(config)) + "\"\n\t],\n\t\"external_drivers\" : [],\n\t\"log\" : [ \"C:\\\\other\" ],\n\t\"runtime\" : \n\t[\n\t\t\"" +
                                             escaped(preferred(runtime)) + "\"\n\t]\n}\n");
    write(runtime / "resources/settings/default.vrsettings", standard);
    const auto settings = config / "steamvr.vrsettings";
    CHECK(folder("config") == preferred(config).wstring() && folder("runtime") == preferred(runtime).wstring() && folder("external_drivers").empty() && folder("none").empty());
    auto stamp = [&, t = fs::file_time_type::clock::now()]() mutable { fs::last_write_time(settings, t += std::chrono::seconds(3)); };
    const auto says = [](const std::optional<Answer>& a, Answer::Is is) { return a && a->is == is; };
    {   // the player's file is not there yet: known as soon as it is
        Watch early;
        CHECK(says(early.look(10), unknown));
        write(settings, file_("", ""));
        CHECK(says(early.look(3'000), on));
    }
    write(settings, file_("2", ""));
    stamp();
    Watch watch;
    CHECK(says(watch.look(10'000), off) && !watch.look(10'013) && !watch.look(12'500));
    write(settings, file_("1", ""));                                       // the player puts it on, in the middle of a mission
    stamp();
    CHECK(!watch.look(13'000) && says(watch.look(14'500), on) && !watch.look(17'000));
    write(settings, "{\n   \"steamvr\" : {\n      \"motionSmoothing\" : false,");   // half written: what was known stays
    stamp();
    CHECK(!watch.look(20'000));
    write(settings, file_("0", "false"));
    stamp();
    CHECK(says(watch.look(23'000), off));
    write(settings, file_("7", ""));                                       // another SteamVR, with other values
    stamp();
    CHECK(says(watch.look(26'000), unknown));
    fs::remove(settings);
    CHECK(!watch.look(29'000));
    fs::remove_all(place);
    std::puts("steam_smoothing OK");
}
