// Shot down, or the power taken off by REBOOT: the eight switches of the start stay up, their lamps go out and come back one by one,
// red and then green (ignition.hpp, cabin_emergency.hpp).
#include "cabin_emergency.hpp"
#include "ignition.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <iterator>
#include <set>
#include <vector>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"cabin_down line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
namespace {
using I=Ignition;
using E=EmergencyCamera;
using L=LampsBack;
constexpr long long second=1'000'000'000,start=500*second;
constexpr int fine=360;                              // looks a second, finer than the pictures

void stay(){
    I g;
    g.running();
    CHECK(g.ready());
    const float light=g.light,reveal=g.reveal,seconds=g.seconds;
    g.trip();                                        // shot down: nothing falls, and the machine does not start all over
    CHECK(g.ready() && g.powered && g.light==light && g.reveal==reveal && g.seconds==seconds && !g.pausePulse && !g.started);
    // The power goes off: the same switches, no light, no picture. One that was down stays down.
    g.travel[2]=0;
    g.cut();
    CHECK(!g.powered && !g.light && !g.reveal && !g.seconds && !g.ready() && !g.travel[2]);
    for(int k=0;k<I::switches;++k) CHECK(g.travel[k]==(k==2?0.f:1.f));
    g.travel[2]=1;
    // By itself it does not come on.
    const GlovePose none[2]{};
    for(int i=0;i<90*60;++i) g.update(none,1/90.f);
    CHECK(g.ready() && !g.powered && !g.reveal);
    // The start that follows is the short one, as after a rescue.
    I rescued;
    rescued.running();rescued.reboot();
    g.powered=true;
    for(int i=0;i<90*5;++i){
        g.update(none,1/90.f);rescued.update(none,1/90.f);
        CHECK(g.reveal==rescued.reveal && g.light==rescued.light && g.seconds==rescued.seconds);
        CHECK((g.reveal==1)==(i+1>=int(I::shortPicture*90)) || std::abs(i+1-int(I::shortPicture*90))<2);
    }
    CHECK(g.done() && g.ready());
}

// The lamps of one stop. Blinks: rises of the red of any lamp, COM and MUTE with them.
struct Seen { int red[8],green[8]; float at[8],done[8]; };
Seen lamps(const L& b,std::vector<float>* blinks=nullptr){
    Seen o{};
    bool was[8]{},green[8]{},low[8];
    std::fill(low,low+8,true);
    int reds=0,greens=0;
    for(int i=0;i<=11*fine;++i){
        const float t=float(i)/fine;
        for(int k=0;k<8;++k){
            const float up=b.shows(k,t,true),down=b.shows(k,t,false);
            CHECK(up>=0 && down>=0 && down<=.5f && (up==1 || up==down));
            CHECK(t>=L::first || up==0);
            CHECK(!green[k] || up==1);                              // green it is green
            if(up>0 && !was[k]){was[k]=true;o.red[reds++]=k;o.at[k]=t;}
            if(up==1 && !green[k]){green[k]=true;CHECK(was[k]);o.green[greens++]=k;o.done[k]=t;}
            if(!green[k]){
                if(up>.35f && low[k]){low[k]=false;if(blinks) blinks->push_back(t);}
                if(up<.10f) low[k]=true;
            }
        }
    }
    CHECK(reds==8 && greens==8);
    for(int k=0;k<8;++k){
        CHECK(o.done[k]-o.at[k]>L::shortest-.01f && o.done[k]-o.at[k]<L::longest+.01f);
        CHECK(b.shows(k,12,true)==1 && b.shows(k,12,false)==.5f);   // a switch that is not up: its lamp is red and holds
    }
    CHECK(o.at[o.red[0]]<3.5f && o.at[o.red[7]]<7.2f && o.done[o.green[7]]>L::last-.51f && o.done[o.green[7]]<=L::last+.01f);
    return o;
}
// How often it flashes: what comes on together, within a tenth of a second, is one flash.
void calm(std::vector<float> on){
    std::sort(on.begin(),on.end());
    std::vector<float> one;
    for(const float t:on) if(one.empty() || t-one.back()>.1f) one.push_back(t);
    for(size_t i=3;i<one.size();++i) CHECK(one[i]-one[i-3]>1.4f);   // two a second, of all the lamps there are
}
void orders(){
    std::set<std::vector<int>> reds,greens;
    int firsts[8]{},ends[8]{},same=0;
    std::vector<int> before;
    for(int n=0;n<400;++n){
        const L b(std::uint64_t(start+n*(37*second+123'456'789)));
        std::vector<float> blinks;
        const Seen s=lamps(b,&blinks);
        const std::vector<int> t(s.red,s.red+8),g(s.green,s.green+8);
        CHECK(std::equal(t.begin(),t.end(),b.turn) || std::is_permutation(t.begin(),t.end(),b.turn));   // two in one beat: either first
        CHECK(std::equal(g.begin(),g.end(),b.ends));
        reds.insert(std::vector<int>(b.turn,b.turn+8));greens.insert(g);
        ++firsts[b.turn[0]];++ends[g[7]];
        // Not a row, neither the red nor the green.
        std::vector<int> l,r;
        for(int k:b.turn) (k<5?l:r).push_back(k);
        CHECK(l.size()==5 && r.size()==3);
        for(int i=2;i<8;++i) CHECK(!((b.turn[i]<5)==(b.turn[i-1]<5) && (b.turn[i]<5)==(b.turn[i-2]<5)));
        for(int i=1;i<5;++i) CHECK(std::abs(l[i]-l[i-1])!=1);
        CHECK(!std::is_sorted(r.begin(),r.end()) && !std::is_sorted(r.rbegin(),r.rend()));
        int moved=0;
        for(int i=0;i<8;++i) moved+=g[i]!=b.turn[i];
        CHECK(moved>=5);
        for(int i=2;i<8;++i) CHECK(!(g[i]<5 && g[i-2]<5 && std::abs(g[i]-g[i-1])==1 && g[i]-g[i-1]==g[i-1]-g[i-2]));
        // Uneven: twice two together, a beat left out twice; and the green one at a time.
        int together=0,out=0;
        for(int i=1;i<8;++i){
            const float gap=b.lamp[b.turn[i]].current-b.lamp[b.turn[i-1]].current;
            together+=gap<.01f;out+=gap>.99f;
            CHECK(gap>-.001f && gap<1.01f);
            const float after=b.lamp[g[i]].done-b.lamp[g[i-1]].done;
            CHECK(after>=.12f && after<=1.6f);
        }
        CHECK(together==2 && out==2);
        calm(blinks);
        // With the lamp of the radio among them.
        float last=0;
        for(int i=0;i<=9*fine;++i){
            const float time=float(i)/fine,v=L::radio(time);
            if(time<L::radioOn && v>.2f && last<=.2f) blinks.push_back(time);
            last=v;
        }
        calm(blinks);
        // The same stop looks the same every time it is asked: the other eye.
        const L again(std::uint64_t(start+n*(37*second+123'456'789)));
        for(int k=0;k<8;++k) for(int i=0;i<1000;++i) CHECK(again.shows(k,float(i)*.01f,true)==b.shows(k,float(i)*.01f,true));
        const std::vector<int> now(b.turn,b.turn+8);
        same+=now==before;
        before=now;
    }
    CHECK(reds.size()>250 && greens.size()>250 && same<=4);
    for(int f:firsts) CHECK(f>5);
    for(int e:ends) CHECK(e>5);
    // The spare order, for the case that no draw is good (every lamp 2 s and a little), is not seen once in 20000 stops.
    for(int n=0;n<20000;++n){
        const L b(std::uint64_t(n)*7919+1);
        bool spare_=true;
        for(int i=0;i<8;++i) spare_&=std::abs(b.lamp[b.turn[i]].done-std::min(b.lamp[b.turn[i]].current+2.f+.1f*float(i),L::last))<1e-4f;
        CHECK(!spare_);
    }
    std::printf("%d orders of the red and %d of the green in 400 stops\n",int(reds.size()),int(greens.size()));
}
// The same through the phases of a shutdown.
void shutdown(){
    for(const bool alone:{false,true}){
        E e;
        e.step(start-second/90,false,alone);
        CHECK(!e.shareBackdrop(true)); // preview, low AP or ordinary flight
        for(int k=0;k<8;++k) CHECK(e.lampOf(k,start,true)==1 && e.current(k,start));
        e.step(start,true,alone);
        CHECK(e.phase==E::Phase::Blackout);
        for(int i=0;i<=1000;++i){
            const long long now=start+i*second/100;
            if(i) e.step(now,true,alone);
            CHECK(!e.shareBackdrop(false)); // no actual wreck pass
            CHECK(e.shareBackdrop(true)==(alone || now<start+E::delay));
            for(int k=0;k<8;++k){
                const float t=e.seconds(now),v=e.lampOf(k,now,true);
                if(e.phase==E::Phase::Camera){CHECK(v==1 && e.lampOf(k,now,false)==.5f && e.current(k,now));continue;}
                CHECK(alone?v==0 && !e.current(k,now):v==e.back.shows(k,t,true) && e.current(k,now)==(t>=e.back.lamp[k].current));
            }
        }
        // All green before the emergency supply, so before 100 % at the earliest: PRESS IGNITION is not kept waiting.
        CHECK(alone || e.phase==E::Phase::Camera);
        e.step(start+11*second,false,alone);
        CHECK(e.phase==E::Phase::Reboot);
        CHECK(!e.shareBackdrop(true));
        for(int k=0;k<8;++k) CHECK(e.lampOf(k,start+11*second,true)==1);
    }
    // Shot down with the power off already: nothing is left of a picture that could tear.
    E e;
    e.step(start,false);e.step(start+1,true);
    CHECK(e.pictured(start+second/2) && e.intensity(start+second/10)>.5f);
    e.unlit=true;
    for(int i=0;i<100;++i){e.step(start+2+i*second/90,true);CHECK(e.unlit && !e.pictured(start+2+i*second/90) && e.intensity(start+2+i*second/90)==0);}
    e.step(start+3*second,false);
    CHECK(!e.unlit);
}
// COM and MUTE (94): lit until the voice is cut, out, two weak blinks in the midst of the eight, and on in the picture in which the
// voice is back. The same with nobody near. A restart before that brings them back at once.
void radio(){
    using R=RadioDown;
    static_assert(R::off==4*second && R::on==E::delay-2*second && !R::cut(R::off-1) && R::cut(R::off) && R::cut(R::on-1) && !R::cut(R::on));
    for(int n=0;n<40;++n) for(const bool alone:{false,true}){
        const long long at=start+n*(37*second+123'456'789);
        E e;
        e.step(at-second/90,false,alone);
        CHECK(e.radio(at)==1);
        e.step(at,true,alone);
        std::vector<float> blink;
        float before=1,peak=0,first=0;
        bool rising=false;
        for(int i=0;i<=30*fine;++i){
            const long long now=at+i*second/fine,t=now-at;
            if(i%4==0) e.step(now,true,alone);
            const float w=e.radio(now);
            CHECK(w>=0 && w<=1 && (R::cut(t) || w==1) && (t<R::off || t>=R::on-second*5/4 || w==0));
            if(R::cut(t)){
                if(w>0 && first==0) first=float(i)/fine;
                if(w>before) rising=true;
                else if(w<before && rising){rising=false;blink.push_back(float(i)/fine);peak=std::max(peak,before);}
                before=w;
            }else before=0;
        }
        const float on=float(double(R::on)*1e-9);
        CHECK(first>on-1.25f && first<on-.65f && blink.size()==2 && peak<.8f);
        // The cabin is late (the headset was off): the lamps are where the voice is, without a blink, and the next shutdown is as ever.
        for(const long long late:{second,3*second,6*second,20*second}){
            E l;
            l.step(at,false,alone);l.step(at+1,true,alone);l.gone=late;
            for(int i=0;i<=12*90;++i){
                const long long now=at+1+i*second/90;
                l.step(now,true,alone);
                CHECK(l.radio(now)==(R::cut(now-at-1+late)?0.f:1.f));
            }
            l.step(at+13*second,false,alone);l.step(at+15*second,false,alone);l.step(at+16*second,true,alone);
            CHECK(l.phase==E::Phase::Blackout && l.gone==0 && l.radio(at+16*second)==1);
            l.gone=late;l.reset();CHECK(l.gone==0);
        }
        for(const long long early:{second,5*second,R::on-second/2}){
            E r;
            r.step(at,false,alone);r.step(at+1,true,alone);r.step(at+early,true,alone);
            CHECK(r.radio(at+early)<1 || early==second);
            r.step(at+early+1,false,alone);
            CHECK(r.phase==E::Phase::Reboot && r.radio(at+early+1)==1);
            r.step(at+early+2+E::rebootBlack,false,alone);
            CHECK(r.phase==E::Phase::Normal && r.radio(at+early+3*second)==1);
        }
    }
}
// REBOOT: the bar from 3 s on, 10 % a second, full after 13; and the button or key of a pilot without a hand.
void power(){
    for(const float rate:{30.f,72.f,90.f,144.f}){
        PowerCut c;
        CHECK(!c.on && !c.lit() && !c.ready());
        c.step(5);CHECK(c.seconds==0);
        c.begin(start);
        CHECK(c.on && !c.lit() && !c.ready() && c.progress()==0 && c.light()<1 && c.light()>.99f);
        float dark=0,lit=0,full=0,before=1,t=0;
        for(;!full;){
            c.step(1/rate);t+=1/rate;
            CHECK(c.light()<=before);before=c.light();
            if(!dark && c.light()==0) dark=t;
            if(!lit && c.lit()) lit=t;
            if(c.ready()) full=t;
            CHECK(std::abs(c.progress()-std::clamp((t-3)/10,0.f,1.f))<.002f && t<20);
        }
        CHECK(dark<.25f && std::abs(lit-3)<.05f && std::abs(full-13)<.05f && c.progress()==1);
        for(int i=0;i<int(rate)*600;++i){c.step(1/rate);CHECK(c.on && c.ready());}      // ten minutes: it waits
        // Held since before: nothing. Let go of and pressed: once.
        c.begin(start);
        while(!c.ready()){c.step(1/rate);CHECK(!c.key(true,true));}
        for(int i=0;i<100;++i) CHECK(!c.key(true,true));
        CHECK(!c.key(false,true) && c.key(true,true) && !c.key(true,true));
        // A press in a menu does not count, nor the one that has closed it.
        CHECK(!c.key(false,true) && !c.key(false,false) && !c.key(true,false) && !c.key(true,true) && !c.key(false,true) && c.key(true,true));
        c.end();CHECK(!c.on && !c.ready() && !c.key(false,true) && !c.key(true,true));
    }
    PowerCut c;
    c.begin(start);
    for(const float bad:{-1.f,0.f,std::nanf("")}){c.step(bad);CHECK(c.seconds==0);}
    c.step(100);CHECK(c.seconds==.1f);                              // a stop of the pictures is no time that has passed
}
// One controller is off or out of sight: the other one reaches all eight switches, and the starter of a cold cabin.
void oneHand(){
    for(int side=0;side<2;++side) for(const bool off:{false,true}){
        I g;
        if(off){g.running();g.cut();}                               // after REBOOT they are up, and the starter alone is left
        GlovePose open{};
        open.visible=true;
        const Vec tip=I::fingertip(open,side);
        bool started=false;
        const auto at=[&](int k,float depth){
            GlovePose hands[2]{};
            hands[side]=open;
            hands[side].basis.position=minus(plus(I::buttons[k],scale(I::push[k],depth)),tip);
            g.update(hands,1/90.f);
            started|=g.started;
        };
        for(int k=off?int(I::Starter):0;k<I::Count;++k){
            for(int f=0;f<20;++f) at(k,-.10f);
            for(int f=0;f<30;++f) at(k,-.06f+f*.0035f);
            for(int f=0;f<30;++f) at(k,.045f-f*.0050f);
            if(k<I::switches) CHECK(g.travel[k]==1);
        }
        CHECK(g.ready() && started);
    }
}
}
int main(){
    oneHand();
    stay();
    orders();
    shutdown();
    radio();
    power();
    std::puts("PASS no power: the switches stay up, their lamps come back red and then green");
}
