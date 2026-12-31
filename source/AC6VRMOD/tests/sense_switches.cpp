// The levers SENS before the control sticks (BACKLOG 246, sense_switches.hpp): what brings one up and what does not, and the copy of the mesh in which all of them lie.
// sense_switches_test <cockpit.ac6mesh>. CPU only.
#include "sense_switches.hpp"
#include "lever_feel.hpp"
#include "view_choice.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <tuple>
#include <vector>
namespace {
using namespace ac6;
using S=SenseSwitches;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"sense_switches:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float rates[]={45,72,90,120,144};
struct Hand {
    S s;
    GlovePose g[2]{};
    float hz;
    int hand;
    bool thumb;
    Vec at{};
    int count=0,last=-1,side=-1;
    Hand(float rate,int h,bool t):hz(rate),hand(h),thumb(t){
        s.follow(0,3);s.follow(1,2);
        g[h].visible=true;g[h].index=t?.9f:.15f;g[h].grip=.7f;
    }
    Vec tip() const {return thumb?AuxSwitches::thumbtip(g[hand],hand):Ignition::fingertip(g[hand],hand);}
    void step(bool live=true){
        g[hand].basis.position=plus(g[hand].basis.position,minus(at,tip()));
        frame(live);
    }
    void frame(bool live=true){
        s.update(g,1/hz,live);
        if(s.by>=0 && s.by!=hand) count=99;
        for(int k=0;k<2;++k) if(const int to=s.take(k);to>=0){++count;last=to;side=k;set[k]=to;}
        // The add-on has written it, and the next picture has it from there.
        for(int k=0;k<2;++k) s.follow(k,set[k]);
        s.swing(1/hz);
    }
    int set[2]{3,2};
    void go(Vec to,float seconds){
        const Vec from=at;const int n=std::max(1,int(std::lround(seconds*hz)));
        for(int k=1;k<=n;++k){at=plus(from,scale(minus(to,from),float(k)/n));step();}
    }
    void put(Vec to){at=to;s.release();step();}
    // Down to the end of a lever, a moment there, and up.
    void lift(int to,int k,Vec off,float up=.022f,float seconds=.2f){
        const Vec end=plus(S::end(to,k,0),off);
        put(plus(end,{0,.08f,-.08f}));go(end,.4f);go(end,.06f);go(plus(end,{0,up,.004f}),seconds);go(plus(end,{0,.10f,-.06f}),.3f);
    }
};
template<class What> bool each(What&& what){
    for(float hz:rates) for(int hand:{0,1}) for(bool thumb:{false,true}) for(int side:{0,1}) for(int k=0;k<S::Count;++k) if(!what(hz,hand,thumb,side,k)) return false;
    return true;
}
// The numbers rise from the left to the right on both sides, and one of the four always stands.
bool order(){
    for(int side:{0,1}){
        for(int k=0;k<S::Count;++k){
            REQUIRE(k==0 || std::abs(S::hinge(side,k).x-S::hinge(side,k-1).x-S::pitch)<1e-5f);
            REQUIRE((S::hinge(side,k).x>0)==(side==1));
            REQUIRE(S::end(side,k,1).y-S::end(side,k,0).y>.011f && S::end(side,k,0).z<S::axisZ-.012f);
            // The middles between the levers are where the shader takes the next one (senseUp).
            REQUIRE(int(std::floor((std::abs(S::hinge(side,k).x)-.338575f)/.018f))==(side?k:3-k));
        }
        for(int k=0;k<S::Count;++k){
            S s;s.follow(side,k);
            int up=0;for(int j=0;j<S::Count;++j) up+=s.shown[side][j]==1;
            REQUIRE(up==1 && s.shown[side][k]==1 && s.take(side)<0);
            REQUIRE(unsigned(s.packed(side,true))==63u<<(6*k) && s.packed(side,false)==-1-s.packed(side,true));
        }
    }
    REQUIRE(leverfeel::first(0)==viewchoice::stageOf(viewchoice::kAll[viewchoice::SenseLeft].first) && leverfeel::first(1)==viewchoice::stageOf(viewchoice::kAll[viewchoice::SenseRight].first));
    return true;
}
// Either finger of either hand brings up every lever that lies, once, and the one that stood falls. The one that stands stays.
bool lifts(){
    return each([](float hz,int hand,bool thumb,int side,int k){
        for(Vec off:{Vec{0,.002f,-.004f},Vec{.005f,0,-.006f},Vec{-.005f,-.002f,-.003f},Vec{0,.004f,.003f}}) for(float seconds:{.08f,.2f,.5f}){
            Hand h(hz,hand,thumb);
            const int stood=h.set[side];
            h.lift(side,k,off,.022f,seconds);
            if(k==stood){REQUIRE(h.count==0);continue;}
            REQUIRE(h.count==1 && h.last==k && h.side==side && h.set[side]==k && h.set[1-side]==(side?3:2));
            h.go(plus(h.at,{0,.1f,0}),.2f);
            for(int j=0;j<S::Count;++j) REQUIRE(h.s.shown[side][j]==(j==k?1.f:0.f));
            // And back again with the same finger.
            h.lift(side,stood,off,.022f,seconds);
            REQUIRE(h.count==2 && h.last==stood);
        }
        return true;
    });
}
// The one that stands, pushed down: it gives way a little and comes back.
bool stands(){
    return each([](float hz,int hand,bool thumb,int side,int k){
        Hand h(hz,hand,thumb);
        h.set[side]=k;h.s.follow(side,k);
        for(int n=0;n<20;++n) h.s.swing(1/hz);
        const Vec top=plus(S::end(side,k,1),{0,.004f,-.003f});
        h.put(plus(top,{0,.05f,-.03f}));h.go(top,.35f);h.go(top,.05f);
        float least=1;
        const int n=int(.3f*hz);
        for(int j=1;j<=n;++j){h.at=plus(top,{0,-.016f*j/n,-.004f*j/n});h.step();least=std::min(least,h.s.shown[side][k]);}
        REQUIRE(h.count==0 && least<.9f && least>=1-.301f);
        h.go(plus(top,{0,.03f,-.12f}),.3f);h.go(h.at,.2f);
        REQUIRE(h.count==0 && h.set[side]==k && h.s.shown[side][k]==1);
        return true;
    });
}
// What a hand on its way does: across the levers, along them, down past them and up again without a stop.
bool passes(){
    return each([](float hz,int hand,bool thumb,int side,int k){
        const Vec end=S::end(side,k,0);
        for(Vec way:{Vec{1,0,0},Vec{-1,0,0},Vec{0,1,0},Vec{0,0,1},Vec{0,.7f,.7f},Vec{.5f,.6f,.6f},Vec{-.5f,.7f,-.5f},Vec{0,.7f,-.7f}}) for(float speed:{.3f,.6f,1.5f}) for(float over:{-.006f,0.f,.004f,.010f}){
            Hand h(hz,hand,thumb);
            const Vec mid=plus(end,{0,over,-.004f});
            h.put(plus(mid,scale(way,-.12f)));
            h.go(plus(mid,scale(way,.12f)),.24f/speed);
            REQUIRE(h.count==0);
            // Down to it and straight up again: a hand that bumps.
            h.put(plus(mid,{0,.12f,-.02f}));h.go(mid,.12f/speed);h.go(plus(mid,{0,.12f,-.02f}),.12f/speed);
            REQUIRE(h.count==0);
        }
        return true;
    });
}
// A hand that lies there, trembles, closes and opens, slides along; one that comes in the dark, or that nobody sees for a moment.
bool rests(){
    return each([](float hz,int hand,bool thumb,int side,int k){
        const Vec end=plus(S::end(side,k,0),{0,.003f,-.005f});
        Hand h(hz,hand,thumb);
        h.put(plus(end,{0,.05f,-.05f}));h.go(end,.4f);
        for(int n=0;n<int(4*hz);++n){const float t=n/hz;h.at=plus(end,{.003f*std::sin(9*t),.0022f*std::sin(50*t),.002f*std::sin(37*t)});h.step();}
        REQUIRE(h.count==0);
        // Its shape changes, the hand itself stays: the tip goes up by more than a lever needs.
        for(int n=0;n<int(2*hz);++n){const float t=n/hz;(thumb?h.g[hand].grip:h.g[hand].index)=thumb?.7f+.3f*std::sin(5*t):.15f+.15f*(1-std::cos(5*t));h.frame();}
        REQUIRE(h.count==0);
        Hand along(hz,hand,thumb);
        along.put(plus(end,{-.03f,.0f,0}));along.go(plus(end,{.03f,.004f,0}),1.2f);
        REQUIRE(along.count==0);
        // Too little of a way up.
        Hand less(hz,hand,thumb);
        less.put(plus(end,{0,.05f,-.05f}));less.go(end,.4f);less.go(plus(end,{0,.0050f,0}),.2f);less.go(end,.2f);less.go(plus(end,{0,.0050f,-.06f}),.3f);
        REQUIRE(less.count==0);
        // From above alone it is no lever that is lifted.
        Hand high(hz,hand,thumb);
        const Vec over=plus(S::end(side,k,0),{0,.0095f,-.004f});
        high.put(plus(over,{0,.05f,-.03f}));high.go(over,.4f);high.go(over,.2f);high.go(plus(over,{0,.03f,0}),.3f);
        REQUIRE(high.count==0);
        // Not live, or a hand that has something else or has only just let go of it.
        Hand dark(hz,hand,thumb);
        dark.put(plus(end,{0,.05f,-.05f}));dark.go(end,.4f);
        for(int n=0;n<int(.3f*hz);++n){dark.at=plus(end,{0,.03f*n/(.3f*hz),0});dark.step(false);}
        REQUIRE(dark.count==0);
        Hand has(hz,hand,thumb);
        has.s.rests[hand]=true;has.lift(side,k,{0,.002f,-.004f});
        REQUIRE(has.count==0);
        // It jumps.
        Hand jump(hz,hand,thumb);
        jump.put(plus(end,{0,.05f,-.05f}));jump.go(end,.4f);jump.at=plus(end,{0,.12f,0});jump.step();jump.step();
        REQUIRE(jump.count==0);
        return true;
    });
}
// The finger and the thumb of one hand at two levers: the nearer one means it.
bool two(){
    int cases=0;
    for(int hand:{0,1}) for(int side:{0,1}) for(int k=0;k<S::Count;++k) for(bool thumb:{false,true}) for(float roll=-1.2f;roll<=1.2f;roll+=.1f) for(float yaw=-1.2f;yaw<=1.2f;yaw+=.2f){
        Hand h(90,hand,thumb);
        h.g[hand].index=GlovePose::resting;
        if(k==h.set[side]) continue;
        auto& b=h.g[hand].basis;
        const auto turn=[&](Vec v){
            const Vec a{v.x*std::cos(roll)-v.y*std::sin(roll),v.x*std::sin(roll)+v.y*std::cos(roll),v.z};
            return Vec{a.x*std::cos(yaw)+a.z*std::sin(yaw),a.y,a.z*std::cos(yaw)-a.x*std::sin(yaw)};
        };
        b.right=turn({1,0,0});b.up=turn({0,1,0});b.forward=turn({0,0,1});
        // Where the other one is then.
        const Vec there=plus(S::end(side,k,0),{0,.001f,-.002f});
        h.at=there;h.g[hand].basis.position=plus(b.position,minus(there,h.tip()));
        const Vec other=thumb?Ignition::fingertip(h.g[hand],hand):AuxSwitches::thumbtip(h.g[hand],hand);
        bool near_=false;
        float away=1;           // from the nearest of the levers, along which a finger may be anywhere up to the middle
        for(int j=0;j<S::Count;++j) for(float part=0;part<=.61f;part+=.05f){
            const Vec d=minus(other,plus(S::end(side,j,0),scale(minus(S::hinge(side,j),S::end(side,j,0)),part)));
            away=std::min(away,std::sqrt(dot(d,d)));
        }
        near_=away>.006f && away<.012f;
        if(!near_) continue;
        ++cases;
        h.lift(side,k,{0,.001f,-.002f});
        if(h.count!=1 || h.last!=k){std::fprintf(stderr,"hand %d side %d lever %d thumb %d roll %.1f yaw %.1f, the other %.1f mm away: %d changes, the last to %d\n",hand,side,k,thumb,roll,yaw,1000*away,h.count,h.last);return false;}
    }
    std::printf("  %d hands with both of them at a lever\n",cases);
    REQUIRE(cases>10);
    return true;
}
bool mesh(const char* path){
    using V=PurgeMount::Vertex;
    static_assert(sizeof(V)==36);
    std::ifstream in(path,std::ios::binary);
    char magic[8];unsigned count=0;
    in.read(magic,8);in.read(reinterpret_cast<char*>(&count),4);
    REQUIRE(in && !std::memcmp(magic,"AC6CAB03",8) && count==PurgeMount::stockVertices);
    std::vector<V> stock(count);
    in.read(reinterpret_cast<char*>(stock.data()),std::streamsize(count*sizeof(V)));
    REQUIRE(in);
    auto m=stock;
    REQUIRE(S::map(m));
    int made=0,moved=0;float least[2][S::Count],most[2][S::Count];
    for(auto& a:least) for(float& v:a) v=9;
    for(auto& a:most) for(float& v:a) v=-9;
    for(size_t i=0;i<m.size();++i){
        if(int(m[i].part)!=S::part){REQUIRE(!std::memcmp(&m[i],&stock[i],sizeof(V)));continue;}
        ++made;moved+=std::memcmp(&m[i].pos,&stock[i].pos,sizeof(Vec))!=0;
        const int side=m[i].pos.x>0;int k=0;
        for(int j=1;j<S::Count;++j) if(std::abs(m[i].pos.x-S::hinge(side,j).x)<std::abs(m[i].pos.x-S::hinge(side,k).x)) k=j;
        REQUIRE(std::abs(m[i].pos.x-S::hinge(side,k).x)<.0061f);
        const float n=std::sqrt(dot(m[i].normal,m[i].normal));REQUIRE(std::abs(n-1)<.02f);
        // The highest and the nearest to the pilot of each.
        least[side][k]=std::min(least[side][k],m[i].pos.z);most[side][k]=std::max(most[side][k],m[i].pos.y);
    }
    REQUIRE(made==3000 && moved>1400 && moved<=1512);
    for(int side:{0,1}) for(int k=0;k<S::Count;++k){
        REQUIRE(std::abs(least[side][k]-(S::axisZ-.0125f))<.0008f);              // all lie alike, also those that stand in the bought cabin
        REQUIRE(std::abs(most[side][k]-most[0][0])<.0008f);
    }
    // Another cabin, or this one shifted: left as it is.
    for(int how=0;how<3;++how){
        auto bad=stock;
        if(how==0) bad[26421*3].pos.x+=.02f;
        if(how==1) bad.resize(bad.size()/2);
        if(how==2) bad[27300*3].part=24;
        const auto was=bad;
        REQUIRE(!S::map(bad) && !std::memcmp(bad.data(),was.data(),was.size()*sizeof(V)));
    }
    return true;
}
}
int main(int argc,char** argv){
    bool ok=argc==2;
    const auto run=[&](const char* name,auto test){const bool good=test();std::printf("%-8s %s\n",name,good?"ok":"FAILED");ok=ok && good;};
    run("order",order);run("lifts",lifts);run("stands",stands);run("passes",passes);run("rests",rests);run("two",two);run("mesh",[&]{return argc==2 && mesh(argv[1]);});
    std::printf(ok?"sense switches OK\n":"sense switches FAILED\n");
    return ok?0:1;
}
