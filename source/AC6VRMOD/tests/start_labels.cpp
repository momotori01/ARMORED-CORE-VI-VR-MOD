// The names of the start-up switches (docs/start_labels.md): the letters in the shader spell them, and the eight stand in
// the order of Ignition. The three toggles are drawn where the finger looks for them (start_deck.hpp).
#include "ignition.hpp"
#include "start_labels.hpp"
#include "night_lamp.hpp"
#include "cabin_wreck.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"start_labels line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace {
constexpr std::string_view shader=ac6::startLabelsShader;
std::vector<int> numbers(const char* table){
    auto at=shader.find(table);
    CHECK(at!=std::string_view::npos);
    at=shader.find('{',at);
    const auto end=shader.find("};",at);
    std::vector<int> out;
    int number=-1;
    bool remark=false;
    for(;at<=end;++at){
        const char c=shader[at];
        remark=c=='\n'?false:remark || (c=='/' && shader[at+1]=='/');
        const bool digit=!remark && c>='0' && c<='9';
        if(digit && (number>=0 || !std::isalpha(static_cast<unsigned char>(shader[at-1])))) number=(number<0?0:number*10)+c-'0';
        else if(number>=0){out.push_back(number);number=-1;}
    }
    return out;
}
}
int main(){
    constexpr std::string_view alphabet="STANDBYREOLICFPGHMUWKVX";
    std::string text;
    for(int id:numbers("uint startText[")){
        CHECK(id==99 || id<int(alphabet.size()));
        text+=id==99?' ':alphabet[size_t(id)];
    }
    CHECK(text=="CORE SYS" "GEN" "ACS" "FCS" "ACT" "MON" "MAIN POWER" "BATT A" "BATT B" "MAIN BUS" "IGNITION" "ON" "OFF"
                "BOOSTER  " "RAD" "AUTO" "LEVER" "ALLY " "OK" "ARM" "SAFE" "MASTER" "VOL" "REPAIR" "KIT" "DETACH" "COCKPIT HATCH" "RELEASE" "TAG");
    // The words as the shader asks for them, beside the red lever.
    CHECK(text.substr(125,13)=="COCKPIT HATCH" && text.substr(138,7)=="RELEASE" && shader.find("low?uint2(138,7):uint2(125,13)")!=std::string_view::npos);
    CHECK(shader.find("uint startText["+std::to_string(text.size())+"]")!=std::string_view::npos);
    using I=ac6::Ignition;
    const std::pair<int,const char*> names[]={{I::TabLeft,"GEN"},{I::TabPilot,"ACS"},{I::TabRight,"FCS"},{I::Arm,"ACT"},{I::Rdy,"MON"},
        {I::BattLeft,"BATT A"},{I::BattCentre,"BATT B"},{I::BattRight,"MAIN BUS"}};
    auto places=numbers("uint2 startNames_[");
    // "uint2(8,3)": the 2 belongs to the type; numbers() leaves digits after a letter out.
    CHECK(places.size()==2*size_t(I::switches) && std::size(names)==size_t(I::switches));
    for(auto [slot,name]:names)
        CHECK(text.substr(size_t(places[size_t(2*slot)]),size_t(places[size_t(2*slot+1)]))==name);
    // StartDeck::move: the pins under the finger, a lamp ahead of each, the light where the lamp is, nothing else moved.
    using D=ac6::StartDeck;
    struct V { ac6::Vec pos; };
    constexpr float stock[][2]={{.34095f,.255781f},{.39835f,.255781f},{.456018f,.255781f},{.34095f,.255781f},{.39835f,.255781f},{.456018f,.255781f},
        {.33965f,.2915f},{.39775f,.2915f},{.45585f,.2915f}};
    std::vector<V> cabin(size_t(33000)*3,V{{1,2,3}});
    for(size_t n=0;n<std::size(D::pieces);++n) for(unsigned i=D::pieces[n].first*3;i<D::pieces[n].end*3;++i) cabin[i].pos={stock[n][0],.5f,stock[n][1]};
    CHECK(!D::move(cabin.data(),size_t(32799)*3) && !D::move<V>(nullptr,cabin.size()) && D::move(cabin.data(),cabin.size()));
    size_t moved=0;
    for(size_t n=0;n<std::size(D::pieces);++n){
        const auto& p=D::pieces[n];
        const auto at=cabin[size_t(p.first)*3].pos;
        const auto button=I::buttons[I::BattLeft+p.which];
        CHECK(p.which==int(n%3) && std::abs(at.x-button.x)<.0001f && std::abs(at.x-D::at[p.which])<.0001f);
        CHECK(std::abs(at.z-(n<6?button.z:D::lamp))<.0001f);
        moved+=size_t(p.end-p.first)*3;
    }
    CHECK(size_t(std::count_if(cabin.begin(),cabin.end(),[](const V& v){return v.pos.x!=1;}))==moved);
    const std::string_view lamp=ac6::nightlamp::shader;
    CHECK(lamp.find("float3(.3325,.5320,.3005),float3(.3650,.5320,.3005),float3(.3975,.5320,.3005)};")!=std::string_view::npos);
    CHECK(lamp.find("(g?float3(.3650,.5320,.3005):")!=std::string_view::npos);
    const std::string_view wreck=ac6::downCabinShader;
    CHECK(wreck.find("-.3555,.3325,.3650,.3975};")!=std::string_view::npos && wreck.find("k<5?.3798:.3005)")!=std::string_view::npos);
    // The lamp of the start and that of an AC that is down are one lamp: the wearer's head stands before both.
    CHECK(wreck.find("handSeen(seen)")!=std::string_view::npos);
    CHECK(wreck.find("lampSeen(pos,face)*passed;")!=std::string_view::npos && lamp.find("float headSeen(float3 pos,float3 head)")!=std::string_view::npos);
    std::puts("start_labels ok");
}
