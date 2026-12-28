// CPU-only tests. All expressions are synthetic.
#include "core_b5_domain.hpp"
#include <iostream>
#include <string>
#include <stdexcept>
using namespace ac6::corevs;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(0)
int main()try{
    using namespace ac6::corevs::b5;
    for(unsigned mode=0;mode<9;++mode){
        Builder b;
        auto c=[&](unsigned x){return b.add(Math::constant,0,0,x);};
        auto word=b.add(Math::word,c(0));
        auto n=word;
        if(mode==1)n=b.add(Math::bits,word,c(1));
        if(mode==2)n=b.add(Math::right,word,c(31));
        if(mode==3)n=b.add(Math::bits,b.add(Math::right,word,c(15)),c(1));
        if(mode==4)n=b.add(Math::bits,word,c(0));
        if(mode==5)n=b.add(Math::either,b.add(Math::bits,word,c(0)),c(1));
        if(mode==6)n=b.add(Math::bits,word,c(3));
        if(mode==7)n=b.add(Math::bits,word,c(1));
        if(mode==8)n=b.add(Math::bits,b.add(Math::plus,word,c(1)),c(1));
        auto row=b.add(Math::plus,b.add(Math::times,n,c(13)),c(4));
        auto base=b.add(Math::base,row,0,0);
        if(mode==7)base=b.add(Math::plus,word,base);
        auto lane=b.add(Math::input,0,0,0);
        b.record(b.add(Math::plus,base,lane));
        auto a=b.finish(1);CHECK(a);
        auto d=diagnosis::domain(*a,0);
        std::cout<<mode<<" "<<d.state<<" complete="<<d.complete<<" mask="<<d.allowed
                 <<" bits="<<d.bits<<" tested="<<d.tested<<"\n";
        if(!mode || mode==6 || mode==7)CHECK(!d.complete);
        else if(mode==4)CHECK(d.complete && d.allowed==1);
        else if(mode==5)CHECK(d.complete && d.allowed==2);
        else CHECK(d.complete && d.allowed==3 && d.tested==2);
        CHECK(!d.proves(2,true));
        CHECK(d.proves(0,false)==(mode==4));
        CHECK(d.proves(1,false)==(mode==5));
        CHECK(d.proves(0,true)==(d.complete && mode!=5));
    }
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
