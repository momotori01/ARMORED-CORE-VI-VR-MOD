// PITCH LOCK (view_level.hpp, BACKLOG 177): the seat leans as it does without, the pilot's view does not. It is upright to the last bit that a float has, stays where
// the seat has the eyes and looks to where that looks. The cabin is drawn leaning about the resting eyes, and a hand meets it where it is seen. What a hand does that
// holds a stick, and the arm of an AC that follows a hand, know nothing of it. Without it not a bit is other than before.
#include "view_level.hpp"
#include "arm_trace.hpp"
#include "controls.hpp"
#include "hud_aim.hpp"
#include "pitch_lock.hpp"
#include "coop_squad_down.hpp"
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("view_level line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float degree=.01745329f,aspect=16.f/9;
float apart(Vec a,Vec b){const Vec d=minus(a,b);return std::sqrt(dot(d,d));}
Rot about(Vec axis,float angle){const float s=std::sin(angle*degree/2)/std::sqrt(dot(axis,axis));return {axis.x*s,axis.y*s,axis.z*s,std::cos(angle*degree/2)};}
// The seat: its heading, up by `pitch`, and over to the right by `roll`.
Camera seated(float yaw,float pitch,float roll,Vec at={3,4,5}){
    yaw*=degree;pitch*=degree;roll*=degree;
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)},u=cross(f,r);
    return {minus(scale(r,std::cos(roll)),scale(u,std::sin(roll))),plus(scale(u,std::cos(roll)),scale(r,std::sin(roll))),f,at};
}
void look(XrView (&v)[2],Vec at,Rot q){
    for(int e=0;e<2;++e){
        v[e]={XR_TYPE_VIEW};
        v[e].pose={after(q,about({0,1,0},e?-5.f:5.f)),plus(at,rotate(q,{e?.032f:-.032f,0,0}))};
        v[e].fov=e?XrFovf{-.74f,.95f,.76f,-.93f}:XrFovf{-.95f,.74f,.76f,-.93f};
    }
}
bool same(const Pair& a,const Pair& b){
    const auto eye=[](const Eye& x,const Eye& y){return !std::memcmp(&x.camera,&y.camera,sizeof(Camera)) && !std::memcmp(&x.optical,&y.optical,sizeof(Camera)) && !std::memcmp(&x.cabin,&y.cabin,sizeof(Camera)) && x.warp==y.warp;};
    return eye(a.eye[0],b.eye[0]) && eye(a.eye[1],b.eye[1]) && !std::memcmp(&a.panel,&b.panel,sizeof a.panel) && a.tanX==b.tanX && a.tanY==b.tanY;
}
bool same(const XrPosef& a,const XrPosef& b){return !std::memcmp(&a,&b,sizeof a);}
}
int main(){
    std::mt19937 random(177);
    const auto any=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(random);};
    float tilted=0,heading=0,moved=0,hangs=0,reach=0,rest=0,back=0;
    for(int n=0;n<20000;++n){
        // Somebody who has recentred anywhere in the room, with the seat pulled, and now looks about; in a seat that leans in any way.
        const Rot room=about({0,1,0},any(-180,180));
        const Vec origin{any(-2,2),any(-1,1),any(-2,2)};
        Limits limits;
        limits.unitsPerMetre=1;
        limits.world=n&1?1.15f:1.f;
        limits.home={0,any(-.1f,.2f),any(-.2f,.2f)};
        limits.fitProjection=(n&6)==6;
        XrView v[2];
        look(v,origin,room);
        Seat seat;
        CHECK(seat.locate(1,{},v,aspect,limits));
        const Vec went{any(-.1f,.1f),any(-.08f,.08f),any(-.1f,.1f)};
        const Rot head=after(about({0,1,0},any(-90,90)),after(about({1,0,0},any(-60,60)),about({0,0,1},any(-20,20))));
        look(v,plus(origin,rotate(room,went)),after(room,head));
        const Camera base=seated(any(-180,180),n%5?any(-60,60):any(-100,100),n%3?0.f:any(-45,45),{any(-900,900),any(-90,90),any(-900,900)});
        const auto off=seat.locate(2,base,v,aspect,limits);
        CHECK(off && !off->tilted() && same(off->anchor(),off->cabin()) && same(off->panel,off->board()));
        {const Camera u=off->upright(1);CHECK(!std::memcmp(&u,&off->eye[1].cabin,sizeof u));}
        // A turn that says nothing, and one that is none, change nothing.
        limits.tilt={0,0,0,1};{const auto p=seat.locate(2,base,v,aspect,limits);CHECK(p && same(*p,*off));}
        limits.tilt={.5f,0,0,.5f};{const auto p=seat.locate(2,base,v,aspect,limits);CHECK(p && same(*p,*off) && !p->tilted());}

        const auto lean=viewlevel::lean(base);
        CHECK(lean);
        limits.tilt=*lean;
        const auto on=seat.locate(2,base,v,aspect,limits);
        CHECK(on && on->tilted()==Pair::leans(*lean));
        // What a hand holds is measured as before, to the bit: neither the lean nor the seat is in it.
        CHECK(same(on->panel,off->panel) && same(on->anchor(),off->anchor()));
        // Upright: his own upright is that of the world, whatever the seat does. And where a seat that only nods looks, he looks.
        const Vec up=base.fromXR(rotate(*lean,{0,1,0})),ahead=base.fromXR(rotate(*lean,{0,0,-1}));
        tilted=std::max(tilted,std::hypot(up.x,up.z));
        CHECK(up.y>0);
        if(n%3 && std::abs(base.forward.y)<.99f) heading=std::max(heading,apart(ahead,scale({base.forward.x,0,base.forward.z},1/std::hypot(base.forward.x,base.forward.z)*(base.up.y<0?-1.f:1.f))));
        // The picture is the one of a level seat at the same place: the head's own way and turn, nothing else.
        Camera level{base.fromXR(rotate(*lean,{1,0,0})),up,ahead,base.position};
        level.position=plus(base.position,scale(minus(base.fromXR({limits.home.x,limits.home.y,-limits.home.z}),level.fromXR({limits.home.x,limits.home.y,-limits.home.z})),1/limits.world));
        Limits plain=limits;plain.tilt={0,0,0,1};
        const auto flat=seat.locate(2,level,v,aspect,plain);
        CHECK(flat);
        for(int e=0;e<2;++e){
            const auto& a=on->eye[e];const auto& b=flat->eye[e];
            moved=std::max({moved,apart(a.camera.position,b.camera.position),apart(a.optical.up,b.optical.up),apart(a.optical.forward,b.optical.forward),apart(a.camera.forward,b.camera.forward)});
            // The cabin hangs on the seat: a place in it is seen where the seat has it in the world.
            for(int k=0;k<4;++k){
                const Vec at{any(-1,1),any(-1,1),any(-1,1)};    // from the resting eye of the stock cabin
                const Vec world=plus(base.position,scale(plus(plus(scale(base.right,at.x),scale(base.up,at.y)),scale(base.forward,at.z)),a.units));
                const Vec in=minus(at,a.cabin.position),out=scale(minus(world,a.optical.position),1/a.units);
                hangs=std::max({hangs,std::abs(dot(in,a.cabin.right)-dot(out,a.optical.right)),std::abs(dot(in,a.cabin.up)-dot(out,a.optical.up)),std::abs(dot(in,a.cabin.forward)-dot(out,a.optical.forward))});
            }
            // A hand at the eye is where the eye is in the cabin that is seen; and in the cabin as it was, where the head is over an upright seat.
            HandInput h;h.position=a.view.pose.position;h.tracked=h.oriented=true;h.rotation=a.view.pose.orientation;
            reach=std::max(reach,apart(h.inSeat(on->cabin()),plus(eyePoint,a.cabin.position)));
            back=std::max(back,apart(on->upright(e).position,off->eye[e].cabin.position)+apart(on->upright(e).forward,off->eye[e].cabin.forward)+apart(on->upright(e).up,off->eye[e].cabin.up));
        }
        // It leans about the resting eyes: those are at the same place of the cabin whatever it does.
        HandInput still;still.position=origin;
        rest=std::max(rest,apart(still.inSeat(on->cabin()),plus(eyePoint,limits.home)));
        CHECK(same(Pair::leaned(on->panel,on->tilt),on->board()) && same(Pair::shifted(on->board(),on->home),on->cabin()));
        CHECK(on->shownAt(7).tilt.x==on->tilt.x && same(on->shownAt(7).cabin(),on->cabin()));
    }
    std::printf("upright within %.6f, its heading %.6f; the picture against a level seat's %.5f; the cabin on the seat %.5f; a hand in it %.5f, the resting eyes %.5f; the head over an upright seat %.5f\n",tilted,heading,moved,hangs,reach,rest,back);
    CHECK(tilted<2e-5f && heading<2e-4f && moved<4e-4f && hangs<6e-4f && reach<2e-5f && rest<2e-5f && back<3e-5f);

    // The lever: half a second, softly, and at both ends exactly that end. A film between: as the lever stands, at once.
    for(int hz:{72,75,90,120}){
        viewlevel::Level lock;
        const Camera base=seated(30,-40,10);
        XrTime t=1000;const XrTime step=1'000'000'000/hz;
        const auto of=[](Rot q){return viewlevel::angleOf(q)/degree;};
        const float whole=of(*viewlevel::lean(base));
        CHECK(!Pair::leans(lock.apply(t,false,base)));
        for(int i=0;i<50;++i) CHECK(!Pair::leans(lock.apply(t+=step,false,base)) && lock.share()==0);
        float was=0,most=0;int frames=0;
        for(;lock.share()<1 && frames<500;++frames){const float a=of(lock.apply(t+=step,true,base));CHECK(a>=was-1e-3f);most=std::max(most,a-was);was=a;}
        CHECK(std::abs(frames-hz/2)<=1 && std::abs(was-whole)<1e-3f && most<whole*3.2f/hz+.01f);
        const Rot q=lock.apply(t+=step,true,base),l=*viewlevel::lean(base);CHECK(!std::memcmp(&q,&l,sizeof q));
        // Thrown back halfway: it goes back from there.
        for(int i=0;i<hz/4;++i) (void)lock.apply(t+=step,false,base);
        was=of(lock.apply(t+=step,false,base));CHECK(was>whole*.2f && was<whole*.8f);
        for(int i=0;i<hz/2+2;++i){const float a=of(lock.apply(t+=step,false,base));CHECK(a<=was+1e-3f && was-a<whole*3.2f/hz+.01f);was=a;}
        CHECK(!Pair::leans(lock.apply(t+=step,false,base)));
        CHECK(std::abs(of(lock.apply(t+=3'000'000'000,true,base))-whole)<1e-3f);
        CHECK(!Pair::leans(lock.apply(t+=3'000'000'000,false,base)));
        viewlevel::Level fresh;CHECK(std::abs(of(fresh.apply(5,true,base))-whole)<1e-3f);
    }
    // A fall, a stagger, a jump, a somersault past the side: the view stays upright through all of it, and turns no faster than the seat does.
    {
        viewlevel::Level lock;XrTime t=1000;float worst=0,faster=0;Camera last{};Vec before{};bool first=true;
        for(int i=0;i<4000;++i){
            const float s=i/90.f;
            const Camera base=seated(20*std::sin(s),80*std::sin(1.7f*s),70*std::sin(2.9f*s));
            const Rot q=lock.apply(t+=11111111,true,base);
            const Vec up=base.fromXR(rotate(q,{0,1,0})),ahead=base.fromXR(rotate(q,{0,0,-1}));
            worst=std::max(worst,std::hypot(up.x,up.z));
            if(!first){
                const float seat=std::max({apart(base.right,last.right),apart(base.up,last.up),apart(base.forward,last.forward)});
                faster=std::max(faster,apart(ahead,before)-1.5f*seat);
            }
            first=false;last=base;before=ahead;
        }
        std::printf("in a tumble: upright within %.6f, turned beyond the seat by %.3f\n",worst,faster);
        CHECK(worst<2e-5f && faster<.01f);
        // Upside down there is no shortest way: the last one stays, and nothing breaks.
        const Rot q=lock.apply(t+=11111111,true,seated(0,180,0));CHECK(std::isfinite(q.w) && std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<1e-4f);
        Camera none;none.up={0,3,0};CHECK(!viewlevel::lean(none));
        // Nearly over there is still one.
        for(float r:{120.f,150.f,165.f}){const Camera over=seated(30,0,r);const auto l=viewlevel::lean(over);CHECK(l);const Vec u=over.fromXR(rotate(*l,{0,1,0}));CHECK(std::hypot(u.x,u.z)<1e-3f && u.y>.99f);}
    }
    // The log's line: what the seat leaned by, and nothing of it in the view.
    {
        XrView v[2];look(v,{},{0,0,0,1});Seat seat;Limits limits;const Camera base=seated(70,-38,0);limits.tilt=*viewlevel::lean(base);
        const auto p=seat.locate(1,base,v,aspect,limits);CHECK(p);
        viewlevel::Watch w;w.add(base,*p);CHECK(std::abs(w.seat-38)<.01f && w.view<.01f && w.frames==1);
        limits.tilt={0,0,0,1};const auto o=seat.locate(1,base,v,aspect,limits);CHECK(o);
        viewlevel::Watch f;f.add(base,*o);CHECK(std::abs(f.view-38)<.01f);
        // The sight is over the instruments where the AC aims: against the cabin it is where it was, whatever the view does.
        Pair a=*p,b=*o;a.gameBase=b.gameBase=seated(70,-38,0);
        const auto x=hudaim::seen(a),y=hudaim::seen(b);CHECK(std::abs(x.up-y.up)<1e-4f && std::abs(x.side-y.side)<1e-4f);
    }
    // The body in a seat that leans: the hips stay on the cushion and the back bends to the head. So the collar is behind the neck of somebody who looks straight
    // ahead, as in a level seat (3.4 cm), and never comes before it. A back that is strapped to the seat stands 1 cm before it at one end and 13 cm behind it at the other.
    {
        Seat seat;XrView v[2];look(v,{},{0,0,0,1});CHECK(seat.locate(1,seated(0,0,0),v,aspect));
        float before=-1,behind=1,under=0,rises=0,strapped=-1;
        const auto body=[&](const Pair& at,bool upright){
            GlovePose g[2];for(int i=0;i<2;++i){g[i].visible=true;g[i].onHandle(i,{});}
            Pilot b;b.nativeHands=true;b.update(at,g,0,upright);return b;
        };
        const auto collar=[](const Pair& at,const Pilot& b){
            const Vec eyes=plus(eyePoint,scale(plus(at.eye[0].cabin.position,at.eye[1].cabin.position),.5f)),n=rotate(at.tilt,{0,-.10f,.085f});
            return minus(b.bone[1].at({0,.521f,-.021f}),plus(eyes,Vec{n.x,n.y,-n.z}));
        };
        Limits limits;limits.home={0,-.08f,.01f};
        const auto level=seat.locate(2,seated(0,0,0),v,aspect,limits);CHECK(level);
        const float hips=body(*level,false).bone[0].p.y,usual=collar(*level,body(*level,false)).z;
        for(int p=-45;p<=45;p+=5) for(int r=-45;r<=45;r+=5) if(p||r){
            const Camera base=seated(0,float(p),float(r));
            limits.tilt=*viewlevel::lean(base);
            const auto at=seat.locate(2,base,v,aspect,limits);CHECK(at);
            const Pilot b=body(*at,false);const Vec d=collar(*at,b);
            before=std::max(before,d.z);behind=std::min(behind,d.z);under=std::min(under,d.y);rises=std::max(rises,std::abs(b.bone[0].p.y-hips));
            strapped=std::max(strapped,collar(*at,body(*at,true)).z);
        }
        CHECK(usual<-.03f && usual>-.04f);
        std::printf("the collar against the neck: %.1f to %.1f cm ahead, down to %.1f; the hips off their height %.2f cm; strapped to the seat up to %.1f cm ahead\n",behind*100,before*100,under*100,rises*100,strapped*100);
        CHECK(before<-.015f && behind>-.06f && under>-.25f && rises<.006f && strapped>.005f);
    }
    // The hands. The same way of the hands in the room twice: once in a seat that stands still, once in one that is thrown about by 45 degrees every way, hit by 20 in
    // one frame and falls over, with the lever thrown in the middle of it. What is held says the same to the last bit; so does the AC's arm that follows a hand.
    for(int style=0;style<8;++style){
        const bool touch=style&1,toggle=style&2,twist=style&4;
        Levers a,b;a.toggle=b.toggle=toggle;a.select(false,twist);b.select(false,twist);
        armtrace::Trace arm[2],fixed;
        armtrace::Rigs rigs;for(int i=0;i<2;++i){rigs[i].binding=5;rigs[i].low={-2,-2,-2,0};rigs[i].high={2,2,2,2.5f};rigs[i].current={.2f,.2f,0,1};}
        viewlevel::Level lock;Seat one,two;Pilot body;
        XrView v[2];const Rot room=about({0,1,0},33);const Vec origin{.4f,-.2f,.7f};
        look(v,origin,room);CHECK(one.locate(1,{},v,aspect) && two.locate(1,{},v,aspect));
        float lever=0,arms=0,follow=0;unsigned held=0;
        for(int n=0;n<1800;++n){
            const float s=n/90.f;const XrTime t=5'000'000'000+n*11'111'111ll;
            Limits limits;limits.home={0,.05f,.04f};
            const auto still=one.locate(t,{},v,aspect,limits);
            const Camera base=seated(40*std::sin(.3f*s),n%200<8?-45.f+20*float(n&1):n>1500?-90*std::min(1.f,(n-1500)/60.f):45*std::sin(2.1f*s),n>1500?0:45*std::sin(1.3f*s));
            limits.tilt=lock.apply(t,n>60 && (n<700 || n>900),base);
            const auto swung=two.locate(t,base,v,aspect,limits);
            CHECK(still && swung);
            HandInput hands[2];
            for(int i=0;i<2;++i){
                auto& h=hands[i];
                h.tracked=h.oriented=true;h.force=!touch;h.fingers=touch?-1.f:n>20?1.f:0.f;
                h.pressure=toggle?(n>20 && n<30?1.f:0.f):n>20?1.f:0.f;
                // Still at first, then about.
                const float w=n<400?0.f:1.f;
                const Vec at=plus(minus(grips[i],eyePoint),plus(Vec{limits.home.x*-1,-limits.home.y,-limits.home.z},scale({.05f*std::sin(3.1f*s+i),.01f*std::sin(s),.05f*std::cos(2.3f*s)},w)));
                h.position=plus(origin,rotate(room,{at.x,at.y,-at.z}));
                h.rotation=after(room,after(about({1,0,.6f},w*20*std::sin(2.3f*s+i)),about({.3f,1,.4f},w*14*std::sin(2.7f*s))));
            }
            a.update(hands,*still);b.update(hands,*swung);a.ease(1/90.f);b.ease(1/90.f);
            GlovePose glove[2],seen[2];
            for(int i=0;i<2;++i){
                CHECK(!std::memcmp(&a.side[i].axis,&b.side[i].axis,sizeof(XrVector2f)) && a.side[i].latched==b.side[i].latched && a.says(i).x==b.says(i).x && a.says(i).y==b.says(i).y);
                held+=b.side[i].latched;
                if(n<400) CHECK(b.side[i].axis.x==0 && b.side[i].axis.y==0);
                lever=std::max(lever,std::hypot(b.side[i].axis.x,b.side[i].axis.y));
                glove[i].update(hands[i],still->anchor());seen[i].update(hands[i],swung->cabin());
                CHECK(glove[i].visible && seen[i].visible);
            }
            Pilot c=body,d=body;c.update(*still,glove);d.update(*swung,seen);
            const auto x=arm[0].track(t,armtrace::both,rigs,c,glove,.1f,hands,*still),y=arm[1].track(t,armtrace::both,rigs,d,seen,.1f,hands,*swung),z=fixed.track(t,armtrace::both,rigs,d,seen,.1f);
            CHECK(x.enabled==y.enabled && x.driven==y.driven);
            for(int i=0;i<2;++i) for(int k=0;k<4;++k){arms=std::max(arms,std::abs(x.arm[i][k]-y.arm[i][k]));follow=std::max(follow,std::abs(x.arm[i][k]-z.arm[i][k]));}
            // As if both were upright the body is the same one, whatever the cabin does.
            Pilot e=body;e.update(*swung,glove,0,true);
            CHECK(apart(c.bone[0].p,e.bone[0].p)<1e-4f && apart(c.bone[1].at({0,.5f,0}),e.bone[1].at({0,.5f,0}))<1e-4f);
        }
        std::printf("style %d: held in %u, a stick to %.2f, the arms apart %.6f rad; by the drawn hands it would be %.2f\n",style,held,lever,arms,follow);
        CHECK(held>3000 && lever>.6f && arms<2e-4f && follow>.3f);
    }
    // Shot down with PITCH LOCK on the cockpit leans by 20 degrees, any way (191): a real hand finds the starter where it is seen and pushes it in, and so the restart is asked for; where the starter
    // was before, there is nothing. The way an AC goes down, ahead and to the right, it is no further from the shoulder than in a
    // cockpit that stands upright.
    {
        const auto place=[](const XrPosef& at,Vec p){return plus(at.position,rotate(at.orientation,{p.x,p.y,-p.z}));};      // of the cockpit, in the room
        float most=0,rest=0,low=0;
        for(int way=-1;way<16;++way) for(const bool leans:{true,false}) for(const float sidewards:{0.f,25.f}){
            const float a=way*22.5f*degree;const Camera seat=way<0?seated(30,0,0):[&]{
                pitchlock::Wreck w;w.step(1000,7,true,10001,true);const Camera level=seated(30,0,0);const Vec u=plus(scale(level.up,std::cos(.9f)),scale(plus(scale(level.right,std::sin(a)),scale(level.forward,std::cos(a))),std::sin(.9f)));
                Camera torso=level;torso.up=u;torso.right=cross(u,level.forward);torso.right=scale(torso.right,1/std::sqrt(dot(torso.right,torso.right)));torso.forward=cross(torso.right,u);return *w.seat(level,torso,level);}();
            Seat s;XrView v[2];look(v,{},{0,0,0,1});Limits limits;limits.home=SeatTravel::rest;limits.tilt=*viewlevel::lean(seat);
            const auto pair=s.locate(1,seat,v,aspect,limits);CHECK(pair && (way<0 || std::abs(viewlevel::angleOf(pair->tilt)/degree-20)<.1f));
            const XrPosef at=leans?pair->cabin():pair->anchor();
            // The controller in the room, as a hand holds it that points ahead, and so far from its fingertip.
            HandInput h[2];for(auto& x:h){x={};x.tracked=x.oriented=true;x.rotation=about({0,1,0},sidewards);x.position={0,-.4f,-.4f};}
            GlovePose probe;probe.update(h[1],at);CHECK(probe.visible);const Vec tip=Ignition::fingertip(probe,1);
            coopdown::SeatRestart keys;RestartHands key;key.lobby=key.session=key.sortie=key.pilot=key.lease=key.shutdown=key.actor=1;key.switches=true;key.when=1000000000;unsigned pressed=0;
            for(float d=-.08f;d<.03f;d+=.002f){
                const Vec to=plus(Ignition::buttons[Ignition::Starter],scale(Ignition::push[Ignition::Starter],d));
                HandInput now[2]{h[0],h[1]};now[0].tracked=false;now[1].position=plus(h[1].position,minus(place(at,to),place(at,tip)));
                key.when+=11111111;const auto sent=RestartHands::capture(key,pair->cabin(),now);CHECK(sent);
                pressed+=keys.step(sent,1,true).pressed;
            }
            CHECK(pressed==(leans || way<0?1u:0u));
            const Vec there=minus(place(pair->cabin(),Ignition::buttons[Ignition::Starter]),place(pair->cabin(),plus(eyePoint,SeatTravel::rest)));const float reach=apart(there,{.18f,-.24f,.06f});
            if(way<0) rest=reach; else{low=std::min(low,there.y);if(way<4) most=std::max(most,reach);}
        }
        std::printf("the starter: %.2f m from the shoulder upright, %.2f at most with the cockpit leaning by 20 degrees ahead and to the right, %.2f m under the eyes at most\n",rest,most,-low);
        CHECK(rest>.75f && rest<.85f && most<rest && low>-.79f);
    }
    return 0;
}
