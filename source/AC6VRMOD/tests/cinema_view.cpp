// A cutscene seen in the headset (cinema_view.hpp, BACKLOG 199): from cut to cut it fills the same opening, 70 degrees across, or more where the lens has more. What stands behind the
// opening is one space, nearer by as much, for both eyes and for a head that moves. The picture covers the opening, and each cut has nothing of the one before.
#include "cinema.hpp"
#include "cinema_view.hpp"
#include "picture_pose.hpp"
#include "unseen_rate.hpp"
#include <cstdio>
#include <cstring>
#include <limits>
#include <random>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("cinema_view line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float degree=.01745329f,aspect=16.f/9,world=1.15f;
Rot about(Vec axis,float angle){const float s=std::sin(angle*degree/2)/std::sqrt(dot(axis,axis));return {axis.x*s,axis.y*s,axis.z*s,std::cos(angle*degree/2)};}
float vertical(float across){return 2*std::atan(std::tan(across*degree/2)/aspect);}
float across(float vertical){return 2*std::atan(std::tan(vertical/2)*aspect)/degree;}
Camera filmed(float yaw,float pitch,Vec at){
    yaw*=degree;pitch*=degree;
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)};
    return {r,cross(f,r),f,at};
}
void look(XrView (&v)[2],Vec at,Rot q){
    for(int e=0;e<2;++e){
        v[e]={XR_TYPE_VIEW};
        v[e].pose={after(q,about({0,1,0},e?-5.f:5.f)),plus(at,rotate(q,{e?.032f:-.032f,0,0}))};
        v[e].fov=e?XrFovf{-.74f,.95f,.76f,-.93f}:XrFovf{-.95f,.74f,.76f,-.93f};
    }
}
struct Uv { float x,y,z; };
Uv through(const std::array<float,12>& w,float u,float v){
    const auto at=[&](int k){return w[size_t(k)]+u*w[size_t(k+4)]+v*w[size_t(k+8)];};
    return {at(0)/at(2),at(1)/at(2),at(2)};
}
struct Shot { std::optional<Pair> pair; std::optional<CinemaFrame> mask; };
Shot shoot(Seat& seat,const Camera& base,float fov,Vec head,Rot turn){
    XrView v[2];
    look(v,head,turn);
    Limits limits;
    limits.world=world;
    Shot s{seat.locate(1,base,v,aspect,limits),{}};
    if(!s.pair || !cinemaview::apply(*s.pair,base,fov,aspect)) return {};
    s.mask=projectCinema(*s.pair,base,s.pair->opening,aspect,s.pair->eye[0].units);
    return s;
}
bool same(const Pair& a,const Pair& b){
    for(int e=0;e<2;++e) if(std::memcmp(&a.eye[e].camera,&b.eye[e].camera,sizeof(Camera)) || a.eye[e].warp!=b.eye[e].warp) return false;
    return a.tanX==b.tanX && a.tanY==b.tanY && a.opening==b.opening && a.sight==b.sight;
}
}
int main(){
    std::mt19937 random(199);
    const auto any=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(random);};
    Seat seat;
    {   // The rest position.
        XrView v[2];
        look(v,{},{0,0,0,1});
        CHECK(seat.locate(1,{},v,aspect));
    }
    // The opening: the cuts of the user's own scene (10000010 and 10000015), the narrowest and the widest of the game.
    float smallest=1e9f,largest=0;
    for(const float lens:{45.f,69.f,17.6f,62.f,54.f,84.f,11.2f,6.9f,100.3f}){
        const auto s=shoot(seat,filmed(20,-5,{120,8,-300}),vertical(lens),{},{0,0,0,1});
        CHECK(s.pair && s.mask);
        const float seen=across(s.pair->opening);
        CHECK(std::abs(seen-std::max(lens,69.98f))<.05f);
        if(lens<70) smallest=std::min(smallest,seen),largest=std::max(largest,seen);
        CHECK(std::abs(cinemaview::nearer(vertical(lens),aspect)-std::max(1.f,.7f/std::tan(lens*degree/2)))<.001f);
        // The picture has 1.4 times the lens and no more while the head is at its place, whatever the lens is.
        CHECK(std::abs(s.pair->tanX/std::tan(lens*degree/2)-1.4f)<.001f && std::abs(s.pair->tanX/s.pair->tanY-aspect)<.0001f);
        // The eyes stand around the game's camera, half a pupil distance away each.
        const Vec mid=minus(scale(plus(s.pair->eye[0].camera.position,s.pair->eye[1].camera.position),.5f),Vec{120,8,-300});
        CHECK(std::sqrt(dot(mid,mid))<1e-4f);
    }
    CHECK(largest-smallest<.01f);
    std::printf("opening of every lens below 70 degrees: %.2f to %.2f across\n",smallest,largest);
    // 17.6 degrees, the AC 79 m away: that is what was "further and further away". Both eyes see it at 20.
    {
        const Camera base=filmed(-60,12,{-40,3,77});
        const auto s=shoot(seat,base,vertical(17.6f),{},{0,0,0,1});
        CHECK(s.pair);
        float side[2]{},high[2]{};
        for(int e=0;e<2;++e){
            const auto& c=s.pair->eye[e].camera;
            const auto picture=[&](Vec p){p=minus(p,c.position);const float z=dot(p,c.forward);return Uv{.5f+.5f*dot(p,c.right)/z/s.pair->tanX,.5f-.5f*dot(p,c.up)/z/s.pair->tanY,z};};
            const Uv foot=picture(plus(base.position,scale(base.forward,79))),head=picture(plus(base.position,plus(scale(base.forward,79),scale(base.up,10))));
            // Back to the eye: search its picture for the place that shows this point.
            const auto find=[&](Uv want){
                float u=.5f,v=.5f;
                for(int n=0;n<60;++n){
                    const auto& w=s.pair->eye[e].warp;
                    const Uv is=through(w,u,v),du=through(w,u+.001f,v),dv=through(w,u,v+.001f);
                    const float a=(du.x-is.x)*1000,b=(dv.x-is.x)*1000,c2=(du.y-is.y)*1000,d=(dv.y-is.y)*1000,det=a*d-b*c2,x=want.x-is.x,y=want.y-is.y;
                    u+=(d*x-b*y)/det;v+=(a*y-c2*x)/det;
                }
                return Uv{u,v,1};
            };
            const auto way=[&](Uv at){const auto& i=s.pair->eye[e];const Vec r=plus(i.cabin.forward,plus(scale(i.cabin.right,i.l+at.x*(i.r-i.l)),scale(i.cabin.up,i.u+at.y*(i.d-i.u))));return Vec{r.x/r.z,r.y/r.z,1};};
            const Vec f=way(find(foot)),h=way(find(head));
            side[e]=f.x;
            high[e]=h.y-f.y;
        }
        const float away=.064f/(side[0]-side[1]),tall=high[0]*away,wanted=79*world/(.7f/std::tan(8.8f*degree));
        std::printf("17.6 degrees: the AC 79 m away is seen at %.1f m (%.1f wanted), 10 m high as %.2f m\n",away,wanted,tall);
        CHECK(std::abs(away-wanted)<.4f && std::abs(tall-10*world)<.2f && std::abs(high[0]-high[1])<.002f);
    }
    // Any lens, any place in the world, any head: each point of the game is seen where the shortened space has it, and the opening is within the picture.
    float worst=0,least=1;
    unsigned seen=0,wider=0;
    for(int n=0;n<4000;++n){
        const float lens=any(6.9f,100);
        const Camera base=filmed(any(-180,180),any(-60,60),{any(-900,900),any(-90,90),any(-900,900)});
        const Vec head{any(-.3f,.3f),any(-.25f,.25f),any(-.35f,.25f)};
        const auto s=shoot(seat,base,vertical(lens),head,after(about({0,1,0},any(-35,35)),after(about({1,0,0},any(-25,25)),about({0,0,1},any(-20,20)))));
        CHECK(s.pair && s.mask);
        const auto& p=*s.pair;
        const float m=cinemaview::nearer(vertical(lens),aspect);
        CHECK(!std::memcmp(&p.eye[0].camera,&p.eye[1].camera,3*sizeof(Vec)) && p.eye[0].camera.usable());   // the copy for the right eye may only be moved
        CHECK(p.sight>0 && p.sight<=1);
        wider+=p.tanX/std::tan(lens*degree/2)>1.41f;
        const auto box=cinemaview::seen(p);
        const Uv lo=through(box,0,0),hi=through(box,1,1);
        for(int e=0;e<2;++e){
            const auto& eye=p.eye[e];
            for(int k=0;k<12;++k){
                // A point of the scene, as the shortened space has it from the seat, and from there into this eye's picture.
                const Vec at{any(-.68f,.68f)*std::max(1.f,.7f/m),any(-.38f,.38f),1};
                const float far_=any(2.2f,400)*m;
                const Vec game{at.x*far_/m,at.y*far_/m,far_},shown{game.x*world,game.y*world,game.z*world/m};
                const Vec d=minus(shown,eye.cabin.position);
                const float z=dot(d,eye.cabin.forward);
                if(!(z>.05f)) continue;
                const float u=(dot(d,eye.cabin.right)/z-eye.l)/(eye.r-eye.l),v=(eye.u-dot(d,eye.cabin.up)/z)/(eye.u-eye.d);
                if(!(u>0 && u<1 && v>0 && v<1)) continue;
                // Where the picture has it.
                const auto& c=eye.camera;
                const Vec g=minus(plus(base.position,plus(plus(scale(base.right,game.x),scale(base.up,game.y)),scale(base.forward,game.z))),c.position);
                const float gz=dot(g,c.forward);
                const Uv is=through(eye.warp,u,v);
                worst=std::max({worst,std::abs(is.x-(.5f+.5f*dot(g,c.right)/gz/p.tanX)),std::abs(is.y-(.5f-.5f*dot(g,c.up)/gz/p.tanY))});
            }
            for(int k=0;k<60;++k){
                const float u=any(0,1),v=any(0,1);
                if(!s.mask->eye[e].contains(u,v)) continue;
                const Uv is=through(eye.warp,u,v);
                ++seen;
                least=std::min({least,is.x,is.y,1-is.x,1-is.y});
                CHECK(is.z>0 && is.x>=lo.x-1e-4f && is.x<=hi.x+1e-4f && is.y>=lo.y-1e-4f && is.y<=hi.y+1e-4f);
            }
        }
    }
    std::printf("%u places in the opening: at least %.3f of the picture from its edge; a point is off by %.6f of the picture at most; wider than usual in %u of 4000\n",seen,least,worst,wider);
    CHECK(worst<.0015f && least>=0 && seen>50000 && wider<2400);
    // Without a cabin around it a head may go up to the opening itself: the picture gets four lenses wide and no more, and stays a picture.
    {
        XrView v[2];
        look(v,{0,0,-1.95f},{0,0,0,1});
        Limits limits;
        limits.open=true;
        auto p=seat.locate(1,{},v,aspect,limits);
        CHECK(p && cinemaview::apply(*p,{},vertical(40),aspect));
        CHECK(std::abs(p->tanX/std::tan(20*degree)-4)<.01f && p->sight==1 && p->eye[0].camera.usable() && p->verticalFov()<3);
    }
    // Nothing is carried from cut to cut: the tenth has what it would have as the first.
    {
        Seat fresh;
        XrView v[2];
        look(v,{},{0,0,0,1});
        CHECK(fresh.locate(1,{},v,aspect));
        const Vec head{.04f,-.02f,-.06f};
        const Camera last=filmed(170,3,{5,6,7});
        for(int n=0;n<9;++n) CHECK(shoot(seat,filmed(any(-180,180),any(-40,40),{any(-900,900),0,any(-900,900)}),vertical(any(7,100)),{any(-.2f,.2f),0,0},about({0,1,0},any(-30,30))).pair);
        const auto a=shoot(seat,last,vertical(30),head,about({0,1,0},12)),b=shoot(fresh,last,vertical(30),head,about({0,1,0},12));
        CHECK(a.pair && b.pair && same(*a.pair,*b.pair));
        // The head turns: the picture and the part of it that is needed stay, only the way into the eyes is another.
        const auto c=shoot(seat,last,vertical(30),head,about({1,2,0},-30));
        CHECK(c.pair && cinemaview::seen(*c.pair)==cinemaview::seen(*a.pair) && c.pair->tanX==a.pair->tanX && c.pair->eye[0].warp!=a.pair->eye[0].warp);
    }
    // The shading: all of the opening in full, and not all of the picture.
    {
        const auto s=shoot(seat,filmed(0,0,{}),vertical(40),{},{0,0,0,1});
        CHECK(s.pair);
        const auto plan=unseen::plan(cinemaview::seen(*s.pair),{2560,1440},16,2560.f/40,10);
        const float full=float(std::count(plan.begin(),plan.end(),uint8_t(0)))/plan.size();
        for(int e=0;e<2;++e) for(int k=0;k<4000;++k){
            const float u=any(0,1),v=any(0,1);
            if(!s.mask->eye[e].contains(u,v)) continue;
            const Uv at=through(s.pair->eye[e].warp,u,v);
            CHECK(plan[size_t(at.y*1440/16)*160+size_t(at.x*2560/16)]==0);
        }
        std::printf("in full: %.0f%% of the picture\n",100*full);
        CHECK(full>.5f && full<.78f);
    }
    // A picture that was still drawn with the game's own camera is none of ours, though that stands beside the eyes and looks the same way.
    {
        const Camera base=filmed(33,4,{8,9,10});
        const auto s=shoot(seat,base,vertical(40),{},{0,0,0,1});
        CHECK(s.pair);
        const auto with=[&](const Camera& drawn){
            picture::Line line;
            for(int n=0;n<4;++n) line.wrote({},false);
            line.wrote(s.pair,true);
            return line.find([&](auto&& take){for(int n=0;n<8;++n) if(!take(drawn)) return;});
        };
        CHECK(!with(base).pair && !with(base).eye && with(s.pair->eye[0].camera).pair);
    }
    // No lens, or none that could be: the pair stays as it was.
    {
        XrView v[2];
        look(v,{},{0,0,0,1});
        const auto p=seat.locate(1,{},v,aspect);
        CHECK(p && p->opening==0);
        for(const float bad:{0.f,-1.f,.01f,3.14f,std::numeric_limits<float>::quiet_NaN()}){
            Pair q=*p;
            CHECK(!cinemaview::apply(q,{},bad,aspect) && same(q,*p));
        }
        Pair q=*p;
        CHECK(!cinemaview::apply(q,{},.5f,0) && same(q,*p));
        CHECK(cinemaview::apply(q,{},.068f,aspect) && !same(q,*p));     // the narrowest cut of the game
        CHECK(std::abs(across(q.opening)-69.98f)<.05f);
    }
    // The lines of the log: a cut is a cut, a zoom and a camera that goes along are none.
    {
        cinemaview::Watch watch;
        cinemaview::Watch::Seen was;
        CHECK(!watch.end(was));
        unsigned cuts=0;
        for(int n=0;n<300;++n){
            const bool second=n>=100,third=n>=200;
            const Camera base=third?filmed(90,0,{0,0,0}):second?filmed(0,0,{50,0,0}):filmed(float(n)*.2f,0,{0,0,float(n)*.4f});
            const float lens=third?54.f-float(n-200)*.4f:second?17.6f:45.f;
            const auto s=shoot(seat,base,vertical(lens),{},{0,0,0,1});
            CHECK(s.pair);
            if(watch.add(base,vertical(lens),aspect,*s.pair,was)){
                ++cuts;
                CHECK(n%100==0 && was.frames==(n?100u:0u));
                if(n==200) CHECK(std::abs(was.lens[0]-17.6f)<.02f && std::abs(was.shown[0]-69.98f)<.05f && was.off<.001f && std::abs(was.nearer-4.523f)<.01f && std::abs(was.wide-1.4f)<.001f);
            }
        }
        CHECK(cuts==3 && watch.cuts==3 && watch.end(was) && was.frames==100 && !watch.end(was));
        for(const float yaw:{0.f,2.f,22.f}){       // the same place and the same lens: only the third looks elsewhere
            cinemaview::Watch::Seen before;
            const auto s=shoot(seat,filmed(yaw,0,{}),vertical(40),{},{0,0,0,1});
            CHECK(s.pair && watch.add(filmed(yaw,0,{}),vertical(40),aspect,*s.pair,before)==(yaw!=2));
        }
        CHECK(std::abs(was.lens[0]-14.4f)<.05f && std::abs(was.lens[1]-54)<.05f && was.shown[1]-was.shown[0]<.01f);
    }
    std::puts("cinema_view: ok");
}
