// src/mission_power.hpp: the table, the player's list, the route between missions, and the reader.
#include "mission_power.hpp"
#include <cstdio>
#include <map>
#include <set>
using namespace ac6;
using namespace ac6::power;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}
static bool is(const Decision& d,Start s,Why w){return d.start==s && d.why==w;}
struct Fake final:mem::Memory{
    std::map<uintptr_t,int64_t> words;
    bool read(uintptr_t a,void* out,size_t n)const noexcept override{
        const auto it=words.find(a);if(it==words.end()||n>8)return false;
        std::memcpy(out,&it->second,n);return true;
    }
    bool write(uintptr_t,const void*,size_t)const noexcept override{++writes;return false;}
    uintptr_t base()const noexcept override{return 0x140000000ull;}
    mutable int writes{};
};
int main(){
    // The table: every number once, sorties dark, simulators running.
    std::set<int> seen;
    for(int m:sorties){check(seen.insert(m).second,"a sortie twice");check(lookup(m).start==Start::cold && lookup(m).why==Why::sortie,"sortie row");}
    for(const auto& r:exceptions) check(seen.insert(r.mission).second,"an exception twice");
    check(seen.size()==67,"66 missions with a name, and the AC TEST");
    check(lookup(2010).start==Start::cold && lookup(9200).start==Start::running && lookup(9300).start==Start::running,"exceptions");
    check(lookup(9331).why==Why::arena && lookup(9332).why==Why::unknown && lookup(9400).start==Start::cold,"the arena's range");
    check(lookup(12345).why==Why::unknown && lookup(12345).start==Start::cold,"an unknown number is dark");

    // Garage, mission, garage, mission: dark each time.
    Router r;
    r.watch(garage);check(is(r.at(2020),Start::cold,Why::sortie),"first sortie");
    r.watch(2020);r.watch({});r.watch(garage);r.watch(2030);check(is(r.at(2030),Start::cold,Why::sortie),"the next one, over the garage");
    // The map comes up again without the garage: a retry, or the next area of the same mission.
    r.watch(2030);check(is(r.at(2030),Start::running,Why::onward),"a retry");
    check(is(r.at(2030),Start::running,Why::onward),"and another");
    // The next mission without the garage.
    check(is(r.at(4021),Start::running,Why::onward),"straight on");
    // Captured in 4030, in a scrapped AC in 4200: dark, but not again on a retry.
    check(is(r.at(4200),Start::cold,Why::abandoned),"another AC");
    check(is(r.at(4200),Start::running,Why::onward),"which runs by now");
    r.watch(garage);check(is(r.at(4200),Start::cold,Why::abandoned),"replayed from the garage");
    // The number cannot be read at the moment of the sortie: dark, and the garage is not forgotten.
    r.watch(garage);check(is(r.at({}),Start::cold,Why::unknown),"no number");
    check(is(r.at(garage),Start::cold,Why::unknown),"still the garage's number");
    check(is(r.at(2050),Start::cold,Why::sortie),"then the mission's own");
    // A process that never saw the garage (the add-on came up late) follows the table.
    Router late;check(is(late.at(3030),Start::cold,Why::sortie),"nothing known before");
    late.reset();check(is(late.at(3030),Start::cold,Why::sortie),"after a reset");
    // Simulators.
    r.watch(garage);check(is(r.at(9201),Start::running,Why::lesson),"training");
    r.watch(garage);check(is(r.at(9310),Start::running,Why::arena),"arena");
    r.watch(garage);check(is(r.at(9100),Start::cold,Why::trial),"AC TEST");

    // The player's list.
    check(parse(L"").empty() && parse(L" , ;x").empty(),"no numbers");
    check(parse(L"4200, 9100;9200")==std::vector<int>({4200,9100,9200}),"numbers");
    check(parse(L"123456789012").size()==2,"a number that is too long is cut, not overflowed");
    Choice c;c.running={9100,2020};c.cold={9200,2020};
    r.watch(garage);check(is(r.at(9100,c),Start::running,Why::chosen),"chosen running");
    r.watch(garage);check(is(r.at(9200,c),Start::cold,Why::chosen),"chosen dark");
    check(is(r.at(2020,c),Start::cold,Why::chosen),"in both lists: dark, also on a retry");
    Choice dark;dark.onwardCold=true;
    check(is(r.at(2020,dark),Start::cold,Why::sortie),"retries dark by choice");

    SetEnvironmentVariableW(L"AC6VR_POWER_RUNNING",L"9100");SetEnvironmentVariableW(L"AC6VR_POWER_COLD",nullptr);
    SetEnvironmentVariableW(L"AC6VR_POWER_RETRY",L"cold");
    const auto env=chosenByPlayer();
    check(env.cold.empty() && env.running==std::vector<int>({9100}) && env.onwardCold,"the player's variables");

    // The reader.
    Fake m;const uintptr_t game=0x7ff4f0000000ull;
    check(!mission(m),"no GameMan static");
    m.words[0x144E140B0ull]=0;check(!mission(m),"no GameMan yet");
    m.words[0x144E140B0ull]=int64_t(game);check(!mission(m),"unreadable");
    // The order seen live on the way from the garage to the AC TEST: request +0x18, mission +0x1C.
    const auto at=[&](int request,int now){m.words[game+0x18]=request;m.words[game+0x1C]=now;return mission(m);};
    check(!at(-1,-1),"before the first map");
    check(at(9001,9001)==garage && at(-1,9001)==garage,"garage");
    check(at(-1,9100)==9100 && at(9100,9100)==9100,"on the way");
    Router live;live.watch(at(-1,-1));live.watch(at(-1,9001));live.watch(at(-1,9100));live.watch(at(9100,9100));live.watch(at(-1,9100));
    const auto there=live.at(at(-1,9100));
    check(is(there,Start::cold,Why::trial) && there.mission==9100,"the AC TEST, known when it begins");
    check(!at(-1,0),"zero is no mission");
    check(!at(-1,0x12345678),"nor is this");
    check(m.writes==0,"never writes");
    printf("%s\n",bad?"mission_power FAILED":"mission_power ok");
    return bad!=0;
}
