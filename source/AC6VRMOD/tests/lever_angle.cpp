// A stick goes by how far the hand has turned since it took hold, and by nothing else (BACKLOG 221).
#include "controls.hpp"
#include <cstdio>
#include <initializer_list>
#include <vector>
using namespace ac6;
namespace {
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"lever_angle:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;
Rot about(Vec axis,float degrees){const float s=std::sin(degrees*degree/2);return {axis.x*s,axis.y*s,axis.z*s,std::cos(degrees*degree/2)};}
struct Hand {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    int i;
    Vec by{};               // how far the whole hand has gone, metres to the right, up and ahead
    Rot turn{0,0,0,1};      // and how it has turned, in the axes of the seat
    Rot first{0,0,0,1};     // as it was when it took hold
    explicit Hand(int side,bool twist=false,Rot held={0,0,0,1}):i(side),first(held){
        // The room lies any way round.
        pair.panel.orientation=about({0,1,0},37);
        if(twist) levers.select(false,true);
        for(auto& h:raw){h.tracked=h.oriented=h.force=true;}
        step();step();
        for(auto& h:raw) h.pressure=1;
        step();
    }
    XrVector2f step(float dt=1/90.f){
        const auto anchor=pair.anchor();
        for(int k=0;k<2;++k){
            const Vec at=plus(grips[k],k==i?by:Vec{}),seen=minus(at,eyePoint);
            raw[k].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
            raw[k].rotation=Handle::times(anchor.orientation,k==i?Handle::times(turn,first):first);
        }
        levers.update(raw,pair);
        levers.early(false);
        levers.ease(dt);
        return levers.side[i].axis;
    }
    // Leant so many degrees to the right and ahead, turned so many to the right.
    XrVector2f lean(float right,float ahead,float round=0){
        const float angle=std::hypot(right,ahead);
        const Rot over=angle>0?about({-ahead/angle,0,-right/angle},angle):Rot{0,0,0,1};
        turn=Handle::times(over,about({0,1,0},-round));
        return step();
    }
};
// However the hand slides: nothing, from either stick, at once or after a while, with the wrist as it was.
bool slides(){
    for(int side=0;side<2;++side) for(bool twist:{false,true}) for(bool toggle:{false,true}) for(float far:{.05f,.10f,.14f}) for(int way=0;way<8;++way){
        Hand h(side,twist && side,about({.6f,.64f,.48f},70));
        h.levers.toggle=toggle;
        const float a=way*.7853982f;
        for(int k=1;k<=180;++k){
            const float part=std::min(1.f,k/20.f)*far;
            h.by={part*std::cos(a),part*.3f,part*std::sin(a)};
            const auto axis=h.step();
            const auto says=h.levers.says(side);
            REQUIRE(h.levers.side[side].latched);
            REQUIRE(std::abs(axis.x)<1e-3f && std::abs(axis.y)<1e-3f && !says.x && !says.y);
        }
        // And it leans from there as from anywhere.
        const auto axis=h.lean(0,Handle::aheadFull/degree+1);
        REQUIRE(axis.y>.99f && std::abs(axis.x)<.02f);
    }
    return true;
}
// Each way has its own end, the way itself is kept, and more is never less.
bool ends(){
    const float ahead=Handle::aheadFull/degree,back=Handle::backFull/degree,to=Handle::sideFull/degree;
    for(int side=0;side<2;++side){
        const auto at=[&](float right,float forward){Hand h(side);return h.lean(right,forward);};
        REQUIRE(at(0,ahead+.1f).y>.999f && at(0,-back-.1f).y<-.999f && at(to+.1f,0).x>.999f && at(-to-.1f,0).x<-.999f);
        REQUIRE(at(0,ahead*.9f).y<.95f && at(0,-back*.9f).y>-.95f && at(to*.9f,0).x<.95f);
        REQUIRE(at(0,-back*.5f).y<-.4f && at(0,ahead*.5f).y>.4f);
        for(int k=0;k<16;++k){
            const float a=k*.3926991f;
            float was=0;
            for(float deg=.25f;deg<32;deg+=.25f){
                const auto v=at(deg*std::cos(a),deg*std::sin(a));
                const float n=std::hypot(v.x,v.y);
                REQUIRE(n>=was-1e-4f && n<=1.0001f && n-was<.12f);
                REQUIRE(std::isfinite(n) && (deg>.9f || n==0));
                if(n>.05f){
                    const float full=a>3.1415f && a<6.2831f?back:ahead;
                    const auto due=Handle::straight({std::cos(a)/to,std::sin(a)/full});
                    REQUIRE(std::abs(v.x*due.y-v.y*due.x)<2e-3f*n*std::hypot(due.x,due.y));
                }
                was=n;
            }
            REQUIRE(was>.999f);
        }
    }
    return true;
}
// A lean to one side that strays a little ahead or back is one to that side; one between two sides is between them.
bool strays(){
    for(int side=0;side<2;++side) for(float part:{.5f,1.f}) for(float way:{-1.f,1.f}) for(float off:{-.2f,-.1f,.1f,.2f}){
        const auto at=[&](XrVector2f to){Hand h(side);const auto v=h.lean(to.x*Handle::sideFull/degree,to.y*(to.y<0?Handle::backFull:Handle::aheadFull)/degree);return v;};
        const auto a=at({way*part,way*part*off}),b=at({way*part*off,way*part});
        REQUIRE(!a.y && !b.x && std::abs(a.x)>part*.85f && std::abs(b.y)>part*.85f);
        const auto c=at({way*part*.7f,-way*part*.7f});
        REQUIRE(std::abs(c.x+c.y)<1e-3f && std::abs(c.x)>.3f*part);
    }
    return true;
}
// A made-up hand gets out of a stick what it asks for.
bool made(){
    for(bool twist:{false,true}) for(int x=-10;x<=10;++x) for(int y=-10;y<=10;++y){
        XrVector2f to{x*.1f,y*.1f};
        if(!twist && std::hypot(to.x,to.y)>1) continue;
        Hand h(1,twist,about({0,1,0},20));
        h.turn=Handle::turnFor(to,twist);
        const auto got=h.step();
        if(std::abs(got.x-to.x)>.012f || std::abs(got.y-to.y)>.012f){std::printf("asked %.2f %.2f, got %.3f %.3f, twisted %d\n",to.x,to.y,got.x,got.y,twist);return false;}
    }
    return true;
}
// An angle that is kept is kept for good; a hand that has come back almost to the middle is there soon.
bool keeps(){
    for(int side=0;side<2;++side) for(bool twist:{false,true}) for(auto [right,ahead]:{XrVector2f{0,9},{0,-8},{10,0},{-9,7},{0,20},{0,-7.5f}}){
        if(twist && (!side || right)) continue;
        Hand h(side,twist);
        for(int k=0;k<40;++k) h.step();
        for(int k=1;k<=20;++k) h.lean(right*k/20,ahead*k/20);
        const auto first=h.levers.says(side);
        const float size=std::hypot(first.x,first.y);
        if(!(size>.02f)){std::printf("side %d %.0f %.0f says %.3f\n",side,right,ahead,size);return false;}
        for(int k=0;k<30*90;++k){
            // The body slides about meanwhile.
            h.by={.05f*std::sin(k*.01f),.02f*std::sin(k*.013f),.05f*std::sin(k*.007f)};
            h.step();
        }
        const auto then=h.levers.says(side);
        if(std::hypot(then.x-first.x,then.y-first.y)>.02f){std::printf("side %d %.0f %.0f: %.3f %.3f became %.3f %.3f\n",side,right,ahead,first.x,first.y,then.x,then.y);return false;}
    }
    return true;
}
// The twisted stick: its turn and its lean do not get into each other, and neither jumps.
bool turns(){
    for(int way:{-1,1}){
        Hand h(1,true);
        XrVector2f was{};
        for(int k=0;k<=250;++k){            // to the end of the turn, with the little nod that comes with it
            const auto v=h.lean(0,-way*k*.02f,way*k*.1f);
            REQUIRE(!v.y && std::abs(v.x-was.x)<.03f);
            was=v;
        }
        REQUIRE(was.x*way>.99f);
        for(int k=0;k<=400;++k){            // then leant ahead and back
            const auto v=h.lean(0,-way*5.f+22*std::sin(k*.0157f),way*25.f);
            REQUIRE(std::abs(v.x-was.x)<.06f && std::abs(v.y-was.y)<.06f && v.x*way>.98f);
            was=v;
        }
        Hand only(1,true);
        float most=0;
        for(int k=0;k<=205;++k){const auto v=only.lean(way*3.f,k*.1f);REQUIRE(!v.x);most=v.y;}
        REQUIRE(most>.99f);
    }
    return true;
}
// The pilot's choice of four (BACKLOG 234, 246). The right stick begins to answer at the same angle of the hand in the first three, and the fourth is the third as it is, two
// degrees nearer to the middle; the left one begins a degree or so later from each to the next lower. All of them end at an angle that the hand has, a higher one is
// never slower than a lower one, and the last of the left and the third of the right are what those were before.
bool choice(){
    using leverfeel::stage;
    for(int side:{0,1}){                // as it always was, also for a number that there is not
        const auto& s=stage(side,leverfeel::first(side));
        REQUIRE(s.reach==1 && s.round==1 && s.edge==.13f && !s.rises && &stage(side,-1)==&s && &stage(side,4)==&s);
        for(int c:{0,1,2}) REQUIRE(stage(side,c).reach>(side && c==2?1.08f:1.15f)*stage(side,c+1).reach && stage(side,c).round>=stage(side,c+1).round &&
                                   !stage(side,c).sooner && (stage(side,c+1).sooner>0)==(side && c==2));
        REQUIRE(stage(side,0).reach*24<38 && stage(side,0).reach*20<34 && stage(side,0).reach*17<28 && stage(side,0).round*25<32);      // the least that the pilot's hands do
    }
    constexpr float step=.1f;                                                                                   // degrees
    // way 0 to 7: right, right ahead and so on; 8 and 9: a twist to the right and to the left.
    for(int side:{0,1}) for(bool twist:{false,true}) for(int way=0;way<10;++way){
        if(twist && !side || way>7 && !twist || way<8 && twist && way%4!=2) continue;      // the left stick has no twist; a twisted one leans ahead and back
        const float a=way*.7853982f,x=way>7?0:std::cos(a),y=way>7?0:std::sin(a),round=way==8?1.f:way==9?-1.f:0.f;
        float begins[4]{},stops[4]{},ends[4]{};
        std::vector<float> value[4];
        for(int c=0;c<4;++c){
            Hand h(side,twist);
            const auto& s=h.levers.side[side].stage=stage(side,c);
            const auto at=[&](float angle){
                h.lean(x*angle,y*angle,round*angle);
                const auto v=h.levers.says(side);
                REQUIRE((v.x*(x+round)>-.02f || std::abs(x)<.1f) && (v.y*y>-.02f || std::abs(y)<.1f));
                value[c].push_back(std::hypot(v.x,v.y));
                return true;
            };
            for(int k=0;k<=450;++k){
                REQUIRE(at(k*step));
                const float now=value[c].back();
                REQUIRE(k==0 || now>value[c][size_t(k-1)]-1e-4f);
                if(now>0 && !begins[c]) begins[c]=k*step;
                if(now>.9995f && !ends[c]) ends[c]=k*step;
            }
            for(int k=450;k>=0;--k){
                REQUIRE(at(k*step));
                if(value[c].back()>0) stops[c]=k*step;
            }
            const float full=way>7?25.f:way==2?20.f:way==6?17.f:24.f;
            if(way>7 || way%2==0){
                if(std::abs(ends[c]-full*(way>7?s.round:s.reach))>.25f){std::printf("side %d way %d stage %d: all of it at %.1f\n",side,way,c+1,ends[c]);return false;}
                // The left one: from the edge of its rest, and .3 seconds of this hand, 2.7 degrees, further in it stops. Forward has the least room: there it is over the middle.
                if(!side && (std::abs(begins[c]-(1+s.edge*(full-1)))>.12f || std::abs(stops[c]-std::max(0.f,begins[c]-2.7f))>.12f)){
                    std::printf("way %d stage %d: begins %.1f, stops %.1f\n",way,c+1,begins[c],stops[c]);return false;}
            }
            REQUIRE(side==0 || !value[c].back());
        }
        const float full=way>7?25.f:way==2?20.f:way==6?17.f:24.f,sooner=2*(way>7?1:full/24);
        if(side && (way>7 || way%2==0)) for(int k=0;(k*step+sooner)<=45;++k){
            const float at=(k*step+sooner)/step,part=at-std::floor(at),third=value[2][size_t(at)]*(1-part)+(part>0?value[2][size_t(at)+1]*part:0);
            if(std::abs(value[3][size_t(k)]-third)>.004f){std::printf("side %d twist %d way %d: %.1f degrees say %.3f with 4, and %.3f with 3 %.2f further\n",side,twist,way,k*step,value[3][size_t(k)],third,sooner);return false;}
        }
        for(int c=0;c<3;++c){
            const bool later=begins[c]-begins[c+1]>.6f && begins[c]-begins[c+1]<1.4f,last=side && c==2;
            const float less=last?(way%2 && way<8?1.8f:sooner):0.f,much=last?way%2?.3f:.16f:.11f;
            if((side?std::abs(begins[c]-begins[c+1]-less)>much || std::abs(stops[c]-stops[c+1]-less)>much:!later) || !(ends[c]>ends[c+1]*(last?1.07f:1.11f))){
                std::printf("side %d twist %d way %d stage %d: begins %.1f %.1f, stops %.1f %.1f, all at %.1f %.1f\n",side,twist,way,c+1,
                    begins[c],begins[c+1],stops[c],stops[c+1],ends[c],ends[c+1]);
                return false;
            }
            for(size_t k=0;k<=450;++k) if(value[c][k]>value[c+1][k]+.012f){std::printf("side %d way %d: %.1f degrees say %.3f with %d and %.3f with %d\n",side,way,k*step,value[c][k],c+1,value[c+1][k],c+2);return false;}
        }
        if(way<8 && !twist && way%2==0 || way==8){
            std::printf("  hand %d way %d: begins, 4/5 and all at",side,way);
            for(int c=0;c<4;++c){size_t k=0;while(value[c][k]<.8f) ++k;std::printf(" %.1f/%.1f/%.1f",begins[c],k*step,ends[c]);}
            std::printf(" (1 to 4)\n");
        }
    }
    return true;
}
}
// Another stage while the hand leans (the levers SENS are for the other hand): the answer goes over in a fifth of a second and never further than either says, and so
// does the stick that is seen. Where neither of the two says anything nothing is said on the way.
bool changes(){
    using leverfeel::stage;
    float most=0,seen=0,next=0;
    for(float hz:{45.f,72.f,90.f,144.f}) for(bool twist:{false,true}) for(int way=0;way<(twist?2:8);++way) for(float angle=1;angle<=32;angle+=.5f) for(int from=0;from<4;++from) for(int to=0;to<4;++to){
        if(from==to) continue;
        const float a=way*.7853982f,x=twist?0:std::cos(a),y=twist?0:std::sin(a),round=twist?1-2.f*way:0.f;
        XrVector2f says[2]{};
        for(int k:{0,1}){
            Hand h(1,twist);h.levers.side[1].stage=stage(1,k?to:from);
            for(int n=0;n<60;++n) h.lean(x*angle,y*angle,round*angle);
            says[k]=h.levers.says(1);
        }
        Hand h(1,twist);
        auto& s=h.levers.side[1];s.stage=stage(1,from);
        for(int n=0;n<60;++n) h.lean(x*angle,y*angle,round*angle);
        s.stage=stage(1,to);
        auto last=h.levers.says(1);auto stood=s.axis;
        REQUIRE(std::abs(last.x-says[0].x)<1e-5f && std::abs(last.y-says[0].y)<1e-5f);
        const auto between=[](float v,float p,float q){return v>=std::min(p,q)-1e-4f && v<=std::max(p,q)+1e-4f;};
        for(int n=0;n<int(.5f*hz);++n){
            h.step(1/hz);
            const auto v=h.levers.says(1);
            REQUIRE(between(v.x,says[0].x,says[1].x) && between(v.y,says[0].y,says[1].y));
            const float by=std::hypot(v.x-last.x,v.y-last.y)*hz;
            most=std::max(most,by);if(from+to==5 && from>1) next=std::max(next,by);
            seen=std::max(seen,std::hypot(s.axis.x-stood.x,s.axis.y-stood.y)*hz);
            last=v;stood=s.axis;
        }
        REQUIRE(std::abs(last.x-says[1].x)<1e-5f && std::abs(last.y-says[1].y)<1e-5f);
    }
    std::printf("  another stage in the hand: what it says changes by %.1f a second at most (3 and 4: %.1f), the stick that is seen by %.1f of its way\n",most,next,seen);
    REQUIRE(most<16 && next<6 && seen<12);          // all at once would be 144 times a second
    return true;
}
int main(){
    bool ok=true;
    const auto run=[&](const char* name,bool (*test)()){const bool good=test();std::printf("%-8s %s\n",name,good?"ok":"FAILED");ok=ok && good;};
    run("slides",slides);run("ends",ends);run("strays",strays);run("made",made);run("keeps",keeps);run("turns",turns);run("choice",choice);run("changes",changes);
    std::printf(ok?"lever angle OK\n":"lever angle FAILED\n");
    return ok?0:1;
}
