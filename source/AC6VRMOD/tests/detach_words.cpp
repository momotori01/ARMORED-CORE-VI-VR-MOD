// What the centre display says about LEVER DETACH, and for how long (src/detach_words.hpp).
#include "detach_words.hpp"
#include <cstdio>
#include <cstdlib>
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#expr);std::exit(1);}}while(0)
using namespace ac6;
using S=LeverDetach::Say;
int main(){
    for(bool ja:{false,true}) for(int hz:{60,72,75,90,120}){
        detachwords::Teller t;
        XrTime now=1'000'000'000;
        const XrTime frame=1'000'000'000/hz;
        // How often something else stands there. `away`: both sticks are on the gloves.
        const auto run=[&](S say,unsigned missing,bool away,double seconds){
            int lines=0;
            for(int n=0;n<int(seconds*hz+.5);++n){lines+=t.step(say,missing,away,now,ja);now+=frame;}
            return lines;
        };
        const auto hands=[&]{return t.now.what[1]==(ja?L"クイックブーストは右操縦桿へ":L"QUICK BOOST / RIGHT") &&
                                    t.now.what[2]==(ja?L"肩装備をグリップ操作に移行":L"SHOULDER WEAPON / GRIP");};
        CHECK(run(S::None,0,false,2)==0 && t.now.code.empty());
        // Three lines at once, and they stand for as long as nobody has taken a stick.
        CHECK(run(S::Take,0,false,90)==1 && hands());
        CHECK(t.now.what[0]==(ja?L"操縦桿を取り外してください":L"GRIP LEVERS TO DETACH"));
        // One of them is off: the other hand is asked for by name, and the lines about the hands stay.
        for(unsigned missing:{1u,2u}){CHECK(run(S::Take,missing,false,20)==1 && hands());CHECK(t.now==detachwords::line(S::Take,missing,ja));}
        // Off after a long time: three seconds more, as LeverDetach has it.
        CHECK(run(S::Taken,0,true,3)==1 && hands() && run(S::None,0,true,5)==1 && t.now.code.empty());
        // Back again: one line.
        CHECK(run(S::Return,0,true,60)==1 && t.now.what[1].empty() && t.now.what[2].empty());
        const auto back=t.now;
        CHECK(run(S::Return,1,false,1)==1 && t.now!=back && run(S::Return,2,false,1)==1 && t.now!=back);
        CHECK(run(S::Locked,0,false,3)==1 && run(S::None,0,false,1)==1);
        // Off within two seconds, as in the session of 42s: the lines about the hands stand for eight from the key, with no gap.
        CHECK(run(S::Take,0,false,1)==1 && run(S::Take,2,false,1)==1 && run(S::Taken,0,true,3)==1);
        CHECK(run(S::None,0,true,2.9)==0 && hands());
        CHECK(run(S::None,0,true,.3)==1 && t.now.code.empty() && run(S::None,0,true,60)==0);
        // The key again before they have gone, or a stick that is no longer on its glove: they are gone at once.
        CHECK(run(S::Take,0,false,1)==1 && run(S::Taken,0,true,3)==1 && run(S::None,0,true,1)==0);
        CHECK(run(S::Return,0,true,.1)==1 && t.now.what[1].empty() && run(S::Locked,0,false,3)==1 && run(S::None,0,false,1)==1);
        CHECK(run(S::Take,0,false,1)==1 && run(S::Taken,0,true,3)==1 && run(S::None,0,false,.1)==1 && t.now.code.empty());
        // On again while both are still off: eight seconds from there.
        CHECK(run(S::Return,0,true,1)==1 && run(S::Taken,0,true,3)==1 && run(S::None,0,true,4.8)==0 && run(S::None,0,true,.4)==1);
        // Off before a stick was taken: said as any other setting, so nothing here.
        CHECK(run(S::Take,0,false,1)==1 && run(S::Off,0,false,1)==1 && t.now.code.empty() && t.said==S::Off);
    }
    // None of the lines is empty where one is meant. That they fit the display: tests/option_pad.cpp.
    for(bool ja:{false,true}) for(S say:{S::Take,S::Taken,S::Return,S::Locked}) for(unsigned missing:{0u,1u,2u}){
        const auto l=detachwords::line(say,missing,ja);
        CHECK(!l.code.empty() && l.code.size()<=18);
        for(int k=0;k<3;++k) CHECK(l.what[size_t(k)].empty()==(k>0 && say!=S::Take && say!=S::Taken) && l.what[size_t(k)].size()<=(ja?15u:24u));
    }
    std::puts("detach_words OK");
}
