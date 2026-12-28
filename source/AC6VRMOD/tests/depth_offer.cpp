// Synthetic submission and subsequent conflicting events. No game or device.
#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
int main(int argc,char** argv){
    depthclock::Trace t;
    actortiming::Reads r{};
    r.b4Bind=11;r.b4Begin=12;r.b4End=14;
    t.observe(r,{18,5});
    auto raw=Camera{};
    raw.position.x=3.125f;
    t.offer.observe(t,111,42,2,raw,true);
    auto q=t.offer.ready;
    CHECK(q>18 && t.offer.world && t.offer.world->position.x==3.125f);
    raw.position.x=9;
    t.observe(r,{19,6});
    t.offer.observe(t,111,99,3,raw,false);
    CHECK(t.offer.generation==42 && t.offer.ticket==2 && t.offer.ready==q &&
          t.offer.world->position.x==3.125f && t.submit.serial==5);
    depthclock::Trace missed;
    missed.observe(r,{18,5});
    missed.offer.observe(missed,112,42,2,raw,false);
    CHECK(!missed.offer.world);
    missed.offer.observe(missed,112,42,2,raw,true);
    CHECK(!missed.offer.world);
    depthclock::Trace invalid;
    invalid.observe(r,{13,5});
    invalid.offer.observe(invalid,113,42,2,raw,true);
    CHECK(!invalid.offer.world);
    if(argc==2){
        std::filesystem::path dir(argv[1]);std::filesystem::create_directories(dir);
        depthclock::saveOffer(dir.wstring(),t);depthclock::saveOffer(dir.wstring(),missed);
        depthclock::saveOffer(dir.wstring(),depthclock::Trace{});
        std::ifstream rows(dir/"depth-offer.tsv");std::string line;
        CHECK(std::getline(rows,line) && line.starts_with("coreFrame\t"));
        CHECK(std::getline(rows,line) && line.starts_with("111\t42\t2\t11\t12\t14\t18\t5\t") &&
              line.ends_with("\t1\t3.125\t0\t0\t1\t0\t0\t0\t1\t0\t0\t0\t1"));
        CHECK(std::getline(rows,line) && line.ends_with("\t0\t\t\t\t\t\t\t\t\t\t\t\t"));
    }
    std::cout<<"First DptA snapshot checks passed\n";
}
