// src/temp_aa.hpp against a made-up game: the object, and the two of its functions that matter (the table copied in, the place counted on).
#include "temp_aa.hpp"
#include <cstdio>
#include <memory>
#include <set>
using namespace ac6::taa;
static int bad;
#define CHECK(x) do{ if(!(x)){ ++bad; std::printf("line %d: %s\n",__LINE__,#x); } }while(0)
struct Game {
    std::array<unsigned char,0x1c0> o{};
    struct Table { uint32_t on=1,kind=4; float kept=.95f; uint32_t places=2; float sharpen=.2f; } table;
    Game(){ put(o.data(),kSlack,kGameSlack);o[0x21]=1;copy(); }
    void copy(){                                    // 0x1423EA670
        if(o[kIgnore]) return;
        o[kOn]=table.on!=0;
        put(o.data(),kKind,table.kind);put(o.data(),kKept,table.kept);put(o.data(),kPlaces,table.places);put(o.data(),kSharpen,table.sharpen);
    }
    uint32_t picture(){                             // the shift is made with the place that stands there, then the table, then the count
        const auto place=at<uint32_t>(o.data(),kPlace);
        copy();
        put(o.data(),kPlace,(place+1)%at<uint32_t>(o.data(),kPlaces));
        return place;
    }
};
int main(){
    CHECK((kUsual==Numbers{8,.1f,.5f,.95f}));CHECK((parse("8,0.1")==Numbers{8,.1f,.5f,.95f}));CHECK(parse("0").places==0);CHECK((parse("16,1,0")==Numbers{16,1,0,.95f}));CHECK((parse("8,0.1,0.4,0.9")==Numbers{8,.1f,.4f,.9f}));CHECK((parse("4")==Numbers{4,.1f,.5f,.95f}));
    for(auto t:{"","x","8,","8,x","-1","65","2.5","8,0.1,0.2,3","8,0.1,11","8,0.1,0.2,0.9,1","8,-1","nan","8,inf"}) CHECK(parse(t)==kUsual);
    const Numbers n{8,.1f,-1};
    using D=Holder::Did;
    {   // off: not one byte is touched
        Game g;Holder h;const auto was=g.o;
        for(uint64_t t=0;t<5000;t+=11){ CHECK(h.step(g.o.data(),t,false,n)==D::Nothing);CHECK(h.step(g.o.data(),t,true,{})==D::Nothing); }
        CHECK(g.o==was);
    }
    {   // on: all eight places come, one after the other but for the picture where the table is let in
        Game g;Holder h;std::array<int,9> seen{};int breaks=0,let=0,took=0;uint32_t last=7;
        for(uint64_t t=1000;t<31000;t+=11){
            const auto did=h.step(g.o.data(),t,true,n);
            let+=did==D::LetIn;took+=did==D::Took;
            CHECK(did!=D::Nothing && did!=D::GaveBack);
            const auto place=g.picture();
            CHECK(place<8);++seen[place];
            breaks+=place!=(last+1)%8;last=place;
            CHECK(at<float>(g.o.data(),kSlack)==.1f && at<float>(g.o.data(),kKept)==.95f && at<float>(g.o.data(),kSharpen)==.2f);
        }
        CHECK(took==1 && let>=4 && let<=5 && breaks<=let);
        for(int i=0;i<8;++i) CHECK(seen[i]>300 && seen[i]<380);
        // another place, whose table asks for something else: here within two seconds and two pictures
        g.table.kept=.8f;g.table.sharpen=.5f;
        uint64_t t=31000;
        h.scene(true,t);
        for(;t<33100;t+=11){ (void)h.step(g.o.data(),t,true,n);g.picture(); }
        CHECK(at<float>(g.o.data(),kKept)==.8f && at<float>(g.o.data(),kSharpen)==.5f && at<uint32_t>(g.o.data(),kPlaces)==8);
        // it wants none, or another kind: ours let go
        g.table.on=0;
        for(uint64_t e=t+2100;t<e;t+=11){ (void)h.step(g.o.data(),t,true,n);g.picture(); }
        CHECK(!g.o[kOn] && !g.o[kIgnore] && at<uint32_t>(g.o.data(),kPlaces)==2 && at<float>(g.o.data(),kSlack)==kGameSlack);
        g.table={};
        (void)h.step(g.o.data(),t,true,n);g.picture();
        CHECK(h.step(g.o.data(),t+=11,true,n)==D::Took);g.picture();
        // switched off: the game's own numbers with the very same picture, and nothing after it
        CHECK(h.step(g.o.data(),t+=11,false,n)==D::GaveBack);g.picture();
        CHECK(!g.o[kIgnore] && at<uint32_t>(g.o.data(),kPlaces)==2 && at<float>(g.o.data(),kSlack)==kGameSlack && at<uint32_t>(g.o.data(),kPlace)<2);
        CHECK(h.step(g.o.data(),t+=11,false,n)==D::Nothing);
    }
    {   // our own sharpening: the pictures with another one are few, and after ten calm seconds one a minute; still the table is heard
        Game g;Holder h;h.scene(true,1000);int soft=0,early=0;
        uint64_t t=1000;
        for(;t<601000;t+=11){
            (void)h.step(g.o.data(),t,true,kUsual);g.picture();
            const bool other=at<float>(g.o.data(),kSharpen)!=.5f || at<uint32_t>(g.o.data(),kPlaces)!=8;
            (t<12000?early:soft)+=other;
        }
        CHECK(early>=4 && early<=5 && soft>=9 && soft<=10);
        // the same cockpit seen on and on is no change; that it goes is one, and that it comes back
        for(const uint64_t e=t+30000;t<e;t+=11){ h.scene(true,t);(void)h.step(g.o.data(),t,true,kUsual);g.picture();soft+=at<float>(g.o.data(),kSharpen)!=.5f; }
        CHECK(soft<=11);
        for(bool there:{false,true}){
            int heard=0;h.scene(there,t);
            for(const uint64_t e=t+10000;t<e;t+=11){ h.scene(there,t);heard+=h.step(g.o.data(),t,true,kUsual)==D::LetIn;g.picture(); }
            CHECK(heard>=4 && heard<=5);
        }
        g.table.on=0;h.scene(false,t);
        for(const uint64_t e=t+2100;t<e;t+=11){ (void)h.step(g.o.data(),t,true,kUsual);g.picture(); }
        CHECK(!g.o[kOn] && !g.o[kIgnore] && at<float>(g.o.data(),kSharpen)==.2f);
    }
    {   // a sharpening of our own; two views in turns, and more views than there are places for
        auto many=std::make_unique<std::array<Game,11>>();Holder h;
        for(uint64_t t=1;t<9000;t+=11) for(auto& g:*many){ CHECK(h.step(g.o.data(),t,true,{8,1,0,.5f})!=D::Nothing);g.picture(); }
        for(auto& g:*many) CHECK(!g.o[kIgnore] || (at<uint32_t>(g.o.data(),kPlaces)==8 && at<float>(g.o.data(),kKept)==.5f && at<float>(g.o.data(),kSharpen)==0));
        for(auto& g:*many){ (void)h.step(g.o.data(),9000,false,n);g.picture();CHECK(!g.o[kIgnore] && at<uint32_t>(g.o.data(),kPlaces)==2 && at<float>(g.o.data(),kSharpen)==.2f && at<float>(g.o.data(),kKept)==.95f); }
    }
    {   // something else stands there: left alone
        Holder h;
        for(int k=0;k<6;++k){
            Game g;auto* o=g.o.data();
            if(k==0) o[kIgnore]=7;
            if(k==1) put(o,kKind,uint32_t(5));
            if(k==2) put(o,kKept,1.5f);
            if(k==3) put(o,kPlaces,uint32_t(0));
            if(k==4) put(o,kSlack,-1.f);
            if(k==5) put(o,kPlace,uint32_t(1000));
            const auto was=g.o;
            CHECK(h.step(o,uint64_t(k)*10000,true,n)==D::Nothing && g.o==was);
        }
        CHECK(h.step(nullptr,0,true,n)==D::Nothing);
    }
    struct R{ uint64_t r14; };
    auto view=std::make_unique<std::array<unsigned char,kObject+0x1c0>>();Game g;std::memcpy(view->data()+kObject,g.o.data(),g.o.size());
    R r{reinterpret_cast<uint64_t>(view->data())},none{};
    CHECK(beginning(&none,true)==D::Nothing && beginning(&r,false)==D::Nothing && beginning(&r,true)==D::Took && beginning(&r,true)==D::Kept && beginning(&r,false)==D::GaveBack);
    CHECK(taken==1 && given==1);
    std::printf(bad?"%d wrong\n":"ok\n",bad);
    return bad!=0;
}
