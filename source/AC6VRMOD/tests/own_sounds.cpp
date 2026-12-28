// The table of sounds of our own (src/own_sounds.hpp): its bytes read field by field as the engine reads version 135, and how it is
// handed over, with a pretended engine that answers later, refuses, or forgets.
#include "own_sounds.hpp"
#include <cstring>
#include <iostream>
#include <set>
using namespace ac6;
using ownsound::Table;
#define CHECK(x) do{if(!(x)){std::cerr<<"own_sounds line "<<__LINE__<<"  " #x "\n";std::exit(1);}}while(0)
namespace {
struct Reader {
    const uint8_t* at;
    size_t left;
    template <class T> T get() { CHECK(left>=sizeof(T)); T v; std::memcpy(&v,at,sizeof v); at+=sizeof v; left-=sizeof v; return v; }
    Reader part(size_t n) { CHECK(left>=n); Reader r{at,n}; at+=n; left-=n; return r; }
    void zero(size_t n) { while(n--) CHECK(get<uint8_t>()==0); }
};
Table::Done later;
void* cookie;
int asked, answer=1;
bool awake;
int load(const void* data,unsigned long size,Table::Done d,void* c,unsigned long& bank){
    CHECK(size>100 && !std::memcmp(data,"BKHD",4));
    ++asked; later=d; cookie=c; bank=ownsound::kBank;
    return answer;
}
}
int main(){
    const auto bytes=ownsound::bank(ownsound::kTakes);
    Reader all{bytes.data(),bytes.size()};
    CHECK(all.get<uint32_t>()==0x44484B42u);                         // BKHD
    Reader head=all.part(all.get<uint32_t>());
    CHECK(head.get<uint32_t>()==135 && head.get<uint32_t>()==ownsound::kBank && head.get<uint32_t>()==0x17705D3Eu);
    CHECK(head.get<uint32_t>()==16 && head.get<uint32_t>()==0xCC7 && !head.left);
    CHECK(all.get<uint32_t>()==0x43524948u);                         // HIRC
    Reader things=all.part(all.get<uint32_t>());
    CHECK(!all.left && things.get<uint32_t>()==uint32_t(ownsound::Count)*3);
    std::set<uint32_t> ids{ownsound::kBank};
    for(int n=0;n<ownsound::Count;++n){
        const auto& t=ownsound::kTakes[size_t(n)];
        CHECK(t.recording && t.bytes && t.bus && t.ms>0 && t.decibels>=0 && t.decibels<=24);
        CHECK(things.get<uint8_t>()==2);
        Reader s=things.part(things.get<uint32_t>());
        const auto sound=s.get<uint32_t>();
        CHECK(ids.insert(sound).second && s.get<uint32_t>()==0x40001 && !s.get<uint8_t>() && s.get<uint32_t>()==t.recording && s.get<uint32_t>()==t.bytes);
        s.zero(1+3);
        CHECK(s.get<uint32_t>()==t.bus && s.get<uint32_t>()==0 && s.get<uint8_t>()==1);
        CHECK(s.get<uint8_t>()==2 && s.get<uint8_t>()==6 && s.get<uint8_t>()==7 && s.get<float>()==t.decibels && s.get<float>()==float(t.priority));
        s.zero(1);
        if(t.placed) CHECK(s.get<uint8_t>()==3 && s.get<uint8_t>()==1); else CHECK(s.get<uint8_t>()==1);
        s.zero(1+4+1);
        CHECK(s.get<uint8_t>()==1);
        s.zero(2+1+1+2+2);
        CHECK(!s.left);
        CHECK(things.get<uint8_t>()==3);
        Reader a=things.part(things.get<uint32_t>());
        const auto action=a.get<uint32_t>();
        CHECK(ids.insert(action).second && a.get<uint16_t>()==0x0403 && a.get<uint32_t>()==sound);
        a.zero(3);
        CHECK(a.get<uint8_t>()==4 && a.get<uint32_t>()==ownsound::kBank && !a.left);
        CHECK(things.get<uint8_t>()==4);
        Reader e=things.part(things.get<uint32_t>());
        CHECK(e.get<uint32_t>()==ownsound::id('e',n) && ids.insert(ownsound::id('e',n)).second && e.get<uint8_t>()==1 && e.get<uint32_t>()==action && !e.left);
    }
    CHECK(!things.left);

    // Asked once, when there is an engine; ready when it says so.
    Table t(&load,[]{return awake;});
    CHECK(!t.frame() && !asked && !t.event(0));
    awake=true;
    CHECK(!t.frame() && !t.frame() && asked==1 && !t.ready() && !t.event(0));
    later(0,nullptr,1,cookie);
    CHECK(t.frame() && !t.frame() && t.ready() && t.why()=="loaded" && t.event(ownsound::Fall)==ownsound::id('e',ownsound::Fall));
    // The game has let go of its banks: asked again. The third failure in a row, without a sound that was heard, is the last.
    t.lost();
    CHECK(!t.event(0));
    t.frame();
    CHECK(asked==2);
    later(0,nullptr,69,cookie);                                       // it is there already: as good
    CHECK(t.frame() && t.ready());
    using ownsound::id;
    t.lost();t.frame();later(0,nullptr,1,cookie);t.frame();
    CHECK(asked==3 && t.ready());
    t.ended(id('e',ownsound::Alarm),318);                             // as long as its recording: heard
    t.ended(id('e',ownsound::Spark),12);t.ended(id('e',ownsound::Fall),30);
    t.ended(1474579980u,5);                                           // one of the game's own says nothing
    CHECK(t.ready());
    t.ended(id('e',ownsound::Spark+1),2190);t.ended(id('e',ownsound::Spark),12);t.ended(id('e',ownsound::Alarm),0);
    CHECK(t.ready());
    t.ended(id('e',ownsound::Spark+2),160);                           // its picture stood for a while: still no sound
    CHECK(!t.ready() && t.frame() && !t.frame() && asked==3 && t.why().find("in a row")!=std::string::npos);
    t.lost();t.ended(id('e',ownsound::Fall),650);
    CHECK(!t.frame() && !t.ready());
    // Refused, at once or later, or no such function: the game's numbers are played.
    answer=2;
    Table no(&load,[]{return true;});
    CHECK(no.frame() && !no.ready() && no.why().ends_with("AKRESULT=2 (failed)") && !no.frame());
    answer=1;
    Table late(&load,[]{return true;});
    CHECK(!late.frame());
    later(0,nullptr,7,cookie);
    CHECK(late.frame() && !late.ready() && late.why().find("AKRESULT=7")!=std::string::npos && !late.event(0));
    Table none(nullptr,[]{return true;});
    CHECK(none.frame() && !none.ready() && none.why().find("no function")!=std::string::npos);
    std::cout<<"PASS own sounds: "<<bytes.size()<<" bytes, "<<int(ownsound::Count)<<" recordings\n";
}
