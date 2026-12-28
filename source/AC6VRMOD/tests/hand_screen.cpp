// The display that a hand meets (hand_screen.hpp): on the very surface that the lines lie on, and nowhere else.
#include "hand_stop.hpp"
#include <chrono>
#include <cstdio>
#include <random>
#include <vector>
using namespace ac6;
#define CHECK(x) do{if(!(x)){std::printf("line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static float length(Vec v){return std::sqrt(dot(v,v));}
static Vec about(Vec v,Vec k,float a){
    const float c=std::cos(a),s=std::sin(a);
    return plus(plus(scale(v,c),scale(cross(k,v),s)),scale(k,dot(k,v)*(1-c)));
}
// A hand with its index finger out, that points along an azimuth and an elevation, its fingertip at a place.
static GlovePose pointing(int i,Vec tip,float azimuth,float elevation){
    GlovePose g{};
    g.visible=true;
    const auto turn=[&](Vec v){return about(about(v,{1,0,0},-elevation*.01745329f),{0,1,0},azimuth*.01745329f);};
    g.basis={turn({1,0,0}),turn({0,1,0}),turn({0,0,1}),{}};
    g.index=.15f;g.grip=1;
    Vec at[HandStop::count];float r[HandStop::count];
    HandStop::place(i,g,at,r);
    g.basis.position=minus(tip,at[0]);
    return g;
}
// The free hand of the pilot goes out to the display and far beyond, along it, and back: on every core, all round.
static int hands(){
    float deepest=0,furthest=0,slowest=9,left=0;
    int runs=0;
    for(int row=0;row<int(MonitorSeams::count);++row) for(int side=0;side<2;++side) for(const auto& [azimuth,elevation]:{std::pair{25.f,5.f},{50.f,12.f},{78.f,20.f},{100.f,12.f},{20.f,45.f},{80.f,55.f},{140.f,30.f}})
    for(float speed:{.25f,1.f,4.f}){
        const float s=side?1.f:-1.f,dt=1/90.f;
        const auto d=MonitorSeams::toward(s*azimuth,elevation);
        const auto q=MonitorSeams::on(MonitorSeams::rows[row],d);
        const Vec way{d.x,d.y,d.z},glass{q.x,q.y,q.z};
        if(glass.y-HandScreen::sill(glass.z)<HandScreen::rise+.06f) continue;
        HandStop stop;
        stop.solid.add({-.1f,.2f,.5f},{.1f,.2f,.5f},{0,.25f,.5f});       // a cabin with next to nothing in it
        stop.solid.build();
        CHECK(stop.solid.screen.follow(row));
        const bool free[2]{true,true};
        Vec real=minus(glass,scale(way,.22f));
        Vec across=cross({0,1,0},way);across=scale(across,s/length(across));     // to the back, along the wall
        Vec at[HandStop::count];float r[HandStop::count];
        const auto frame=[&](Vec tip){
            GlovePose both[2]{};
            both[side]=pointing(side,tip,s*azimuth,elevation);
            stop.update(both,dt,free);
            HandStop::place(side,both[side],at,r);
            for(int k=0;k<HandStop::count;++k){
                CHECK(stop.solid.screen.before(at[k])>0);        // no ball has its middle on the other side
                HandSolid::Hit hit;
                if(stop.solid.nearest(at[k],r[k],hit)) deepest=std::max(deepest,r[k]-hit.distance);
            }
            return 0;
        };
        for(int k=0;k<20;++k) if(frame(real)) return 1;
        CHECK(length(stop.offset(side))<.0005f);                 // in the open it is the real hand
        for(float gone=0;gone<.40f;gone+=speed*dt) if(frame(plus(real,scale(way,gone)))) return 1;
        real=plus(real,scale(way,.40f));
        for(int k=0;k<30;++k) if(frame(real)) return 1;
        // Some part of it lies on the display, and all of the hand is on this side.
        float gap=9;
        for(int k=0;k<HandStop::count;++k) gap=std::min(gap,stop.solid.screen.before(at[k])-r[k]);
        furthest=std::max(furthest,gap);
        CHECK(length(stop.offset(side))>.05f);
        const Vec then=at[0];
        for(int k=0;k<45;++k) if(frame(plus(real,scale(across,.10f*float(k)/44)))) return 1;
        for(int k=0;k<20;++k) if(frame(plus(real,scale(across,.10f)))) return 1;
        // Along a wall the picture goes with the hand; into a corner it cannot.
        if(azimuth>45 && azimuth<110 && elevation<30) slowest=std::min(slowest,dot(minus(at[0],then),across)/.10f);
        real=plus(real,scale(across,.10f));
        for(float gone=0;gone<.46f;gone+=.8f*dt) if(frame(minus(real,scale(way,gone)))) return 1;
        real=minus(real,scale(way,.46f));
        for(int k=0;k<45;++k) if(frame(real)) return 1;
        left=std::max(left,length(stop.offset(side)));
        ++runs;
    }
    std::printf("%d hands on the display: %.1f mm in at the most, at rest %.1f mm before it, goes along with %.0f %% of the way, left over %.1f mm\n",runs,1000*double(deepest),1000*double(furthest),100*double(slowest),1000*double(left));
    CHECK(runs>600 && deepest<.0035f && furthest<.004f && slowest>.5f && left<.001f);
    // Under the trim there is no display: nothing stops a hand there.
    HandStop stop;
    stop.solid.add({-.1f,.2f,.5f},{.1f,.2f,.5f},{0,.25f,.5f});
    stop.solid.build();
    stop.solid.screen.follow(1);
    const bool free[2]{true,true};
    for(int k=0;k<200;++k){
        GlovePose both[2]{pointing(0,{-.35f-.002f*k,.33f,.05f},-90,0),{}};
        stop.update(both,1/90.f,free);
        CHECK(length(stop.offset(0))<.0005f);
    }
    // A hand over a deck that stands further out is drawn as far out: there the display is that much nearer to it.
    HandSolid::Hit hit;
    const Vec wall{.58f,1.05f,-.2f};
    stop.solid.screen.follow(0);
    CHECK(stop.solid.nearest(wall,.026f,hit) && !stop.solid.nearest({wall.x-.05f,wall.y,wall.z},.026f,hit));
    stop.solid.beside=.05f;
    CHECK(!stop.solid.nearest(wall,.026f,hit) && stop.solid.nearest({wall.x-.05f,wall.y,wall.z},.026f,hit));
    CHECK(std::abs(hit.at.x-(wall.x-.05f))<.012f);
    return 0;
}
int main(){
    HandScreen screen;
    float d{};Vec at{};
    CHECK(!screen.on() && !screen.nearest({.58f,.9f,-.1f},.026f,d,at));
    std::mt19937 random(156);
    std::uniform_real_distribution<float> any(-1,1);
    float worstAt=0,worstNear=0;
    for(int row=0;row<int(MonitorSeams::count);++row){
        const auto& of=MonitorSeams::rows[row];
        CHECK(screen.follow(row) && screen.on() && !screen.follow(row));
        // Where the lines are drawn, there it is. The trim of the canopy hides the lower end.
        unsigned met=0,all=0;
        for(int a=-176;a<=180;a+=4) for(int e=-40;e<=88;e+=4){
            const auto q=MonitorSeams::on(of,MonitorSeams::toward(float(a),float(e)));
            const Vec p{q.x,q.y,q.z};
            const float up=p.y-HandScreen::sill(p.z);
            const bool there=screen.nearest(p,.026f,d,at);
            if(up>HandScreen::rise+.03f){
                CHECK(there);
                CHECK(d<.0012f);
                ++met;
            }
            if(up<-HandScreen::under-.03f) CHECK(!there);
            // Nothing in the room between the seat and it.
            const Vec eye{0,MonitorSeams::eyeY,MonitorSeams::eyeZ};
            const float whole=length(minus(p,eye));
            for(float f=0;f<=whole-.10f;f+=.01f) CHECK(!screen.nearest(plus(eye,scale(minus(p,eye),f/whole)),.026f,d,at));
            ++all;
        }
        CHECK(met>all/3);
        // Against a cloud of points on it: as near, and the same place.
        for(int n=0;n<400;++n){
            const auto q=MonitorSeams::on(of,MonitorSeams::toward(180*any(random),24+62*any(random)));
            if(q.y-HandScreen::sill(q.z)<-.06f) continue;
            const Vec p{q.x+.025f*any(random),q.y+.025f*any(random),q.z+.025f*any(random)};
            const bool there=screen.nearest(p,.026f,d,at);
            if(!there) continue;
            CHECK(std::abs(length(minus(p,at))-d)<1e-5f);
            CHECK(std::abs(screen.before(at))<.0010f);
            CHECK(at.y>HandScreen::sill(at.z)-HandScreen::under-.0005f);
            worstAt=std::max(worstAt,std::abs(screen.before(at)));
            for(int k=0;k<60;++k){
                Vec o{at.x+.02f*any(random),at.y+.02f*any(random),at.z+.02f*any(random)};
                for(int s=0;s<4;++s){       // onto the display
                    constexpr float h=.0005f;
                    const float g=screen.before(o);
                    const Vec to{screen.before({o.x+h,o.y,o.z})-g,screen.before({o.x,o.y+h,o.z})-g,screen.before({o.x,o.y,o.z+h})-g};
                    const float size=length(to);
                    if(size<1e-6f) break;
                    o=minus(o,scale(to,g/size));
                }
                if(o.y<HandScreen::sill(o.z)-HandScreen::under || std::abs(screen.before(o))>.0005f) continue;
                worstNear=std::max(worstNear,d-length(minus(p,o)));
            }
        }
        // Nothing near it is left out. It bulges: seen from inside, before() is never less than the way there.
        for(int n=0;n<20000;++n){
            const Vec p{.62f*any(random),1+.62f*any(random),.1f+.85f*any(random)};
            const float gap=screen.before(p);
            if(p.y-HandScreen::sill(p.z)>HandScreen::rise+.03f && gap>=0 && gap<.0255f) CHECK(screen.nearest(p,.026f,d,at));
        }
        // Under the trim, in the footwell and far away there is nothing.
        for(Vec p:{Vec{0,.2f,.9f},Vec{.3f,.3f,.6f},Vec{.55f,.45f,-.2f},Vec{0,1.05f,-.28f},Vec{0,.9f,3},Vec{2,1,0}}) CHECK(!screen.nearest(p,.026f,d,at));
    }
    std::printf("%u displays: a point is off by %.2f mm, a nearer one %.2f mm\n",unsigned(MonitorSeams::count),1000*double(worstAt),1000*double(worstNear));
    CHECK(worstNear<.0035f);    // beyond the display, off an edge between two flat plates
    // What it costs: a hand asks some thousand times a picture.
    for(int row:{0,1,8}){
        screen.follow(row);
        std::vector<Vec> hand;
        for(int n=0;n<4000;++n) hand.push_back({.5f*any(random),1+.3f*any(random),.2f+.3f*any(random)});
        const auto from=std::chrono::steady_clock::now();
        unsigned hits=0;
        for(int k=0;k<50;++k) for(Vec p:hand) hits+=screen.nearest(p,.012f,d,at);
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-from).count()/50;
        std::printf("row %d: 4000 questions %.0f us, %u near\n",row,us,hits/50);
    }
    screen.follow(-1);
    CHECK(!screen.on() && !screen.nearest({.58f,.9f,-.1f},.026f,d,at));
    if(hands()) return 1;
    std::puts("hand_screen: OK");
}
