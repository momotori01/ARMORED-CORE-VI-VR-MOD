// The drawn hand and the surfaces of the cabin (BACKLOG 107). hand_stop_test [cockpit.ac6mesh]: with the bought cabin its own panels,
// else a made-up one. No render device, no game.
// First, as in the add-on itself: windows.h takes names such as "far" and "near" away.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "hand_stop.hpp"
#include "finger_push.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "purge_mount.hpp"
#include "scan_mesh.hpp"
#include "seat_mount.hpp"
#include "start_deck.hpp"
#include "switch_near.hpp"
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
using namespace ac6;
namespace {
int failed{};
void check(bool ok,const char* what){if(!ok){++failed;std::printf("FAIL %s\n",what);}}
using Vertex=PurgeMount::Vertex;
constexpr float deg=57.29578f;

bool cabin(const char* path,std::vector<Vertex>& mesh){
    std::ifstream in(path,std::ios::binary);
    char tag[8]{};
    unsigned count=0;
    if(!in.read(tag,8) || std::memcmp(tag,"AC6CAB03",8) || !in.read(reinterpret_cast<char*>(&count),4) || count!=PurgeMount::stockVertices) return false;
    mesh.resize(count);
    if(!in.read(reinterpret_cast<char*>(mesh.data()),std::streamsize(36)*count)) return false;
    // As Cockpit::open numbers them.
    struct Range {unsigned first,end; int part;};
    constexpr Range ranges[]={{25999,26125,48},{26125,26251,49},{26251,26377,50},{31690,31728,51},{31728,31766,52},
        {32662,32680,53},{32818,32836,54},{32800,32818,55},{61228,61266,24},{31490,31530,56},{31530,31570,57},{31570,31610,58},
        {31610,31650,59},{31650,31690,60},{32680,32720,61},{32720,32760,62},{32760,32800,63},{32278,32296,34},{32368,32464,35},
        {34162,34208,46},{34208,34254,47}};
    if(!ScanMount::map(mesh) || !PurgeMount::map(mesh)) return false;
    for(auto r:ranges) for(unsigned j=r.first*3;j<r.end*3;++j) mesh[j].part=float(r.part);
    if(!SeatMount::map(mesh)) return false;
    OptionPad::map(mesh);
    PanelButtons::map(mesh);
    if(!DeskKeys::map(mesh)) return false;
    StartDeck::move(mesh.data(),mesh.size());
    return true;
}
// A panel across, a deck below it, and a rail in the air.
void madeUp(HandSolid& s){
    s.clear();
    const auto quad=[&](Vec a,Vec b,Vec c,Vec d){s.add(a,b,c);s.add(a,c,d);};
    quad({-.6f,.45f,.45f},{.6f,.45f,.45f},{.6f,.95f,.55f},{-.6f,.95f,.55f});
    quad({-.6f,.45f,.10f},{.6f,.45f,.10f},{.6f,.45f,.46f},{-.6f,.45f,.46f});
    s.build();
}
struct Setup {float yaw{},pitch{},roll{},index=.15f,grip=1.f;};
Vec about(Vec v,Vec k,float a){
    const float c=std::cos(a),s=std::sin(a);
    return plus(plus(scale(v,c),scale(cross(k,v),s)),scale(k,dot(k,v)*(1-c)));
}
GlovePose hand(Vec at,const Setup& p){
    GlovePose g{};
    g.visible=true;
    const auto turn=[&](Vec v){return about(about(about(v,{0,0,1},p.roll/deg),{1,0,0},-p.pitch/deg),{0,1,0},p.yaw/deg);};
    g.basis={turn({1,0,0}),turn({0,1,0}),turn({0,0,1}),at};
    g.index=p.index;g.grip=p.grip;
    return g;
}
// How deep the drawn hand is in a surface, metres. Distances alone cannot tell the two sides apart: that is what the way is for.
float inside(const HandSolid& s,int i,const GlovePose& g){
    Vec at[HandStop::count];float r[HandStop::count];
    HandStop::place(i,g,at,r);
    float worst=0;
    for(int k=0;k<HandStop::count;++k){
        HandSolid::Hit hit;
        if(s.nearest(at[k],r[k],hit)) worst=std::max(worst,r[k]-hit.distance);
    }
    return worst;
}
Vec tipOf(int i,const GlovePose& g){
    Vec at[HandStop::count];float r[HandStop::count];
    HandStop::place(i,g,at,r);
    return at[0];
}
// A finger that slips over an edge between two pictures is not through it: there is a way round within a centimetre.
// Through a panel there is none.
bool around(const HandSolid& s,Vec a,Vec b){
    const auto open=[&](Vec p,Vec q){
        const Vec way=minus(q,p);
        const int n=1+int(std::sqrt(dot(way,way))/.002f);
        HandSolid::Hit h;
        for(int j=0;j<=n;++j) if(s.nearest(plus(p,scale(way,float(j)/float(n))),.004f,h)) return false;
        return true;
    };
    const Vec mid=scale(plus(a,b),.5f);
    for(int x=-1;x<=1;++x) for(int y=-1;y<=1;++y) for(int z=-1;z<=1;++z) if(x || y || z){
        const Vec m=plus(mid,scale({float(x),float(y),float(z)},.010f/std::sqrt(float(x*x+y*y+z*z))));
        if(open(a,m) && open(m,b)) return true;
    }
    return false;
}
// Has a ball of the hand gone through a surface on its way? The middle of a ball never comes near one that it only touches.
struct Watch {
    Vec last[HandStop::count]{};
    bool any{};
    int through{},told{};
    bool tell{};
    void look(const HandSolid& s,int i,const GlovePose& g){
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(i,g,at,r);
        for(int k=0;k<HandStop::count;++k){
            if(any){
                const Vec way=minus(at[k],last[k]);
                const int n=1+int(std::sqrt(dot(way,way))/.002f);
                bool hit=false;
                HandSolid::Hit h;
                for(int j=0;j<=n && !hit;++j) hit=s.nearest(plus(last[k],scale(way,float(j)/float(n))),.0022f,h);
                hit=hit && !around(s,last[k],at[k]);
                through+=hit;
                if(hit && tell && told++<12) std::printf("    ball %d from %.4f %.4f %.4f to %.4f %.4f %.4f over %.4f %.4f %.4f\n",k,last[k].x,last[k].y,last[k].z,at[k].x,at[k].y,at[k].z,h.at.x,h.at.y,h.at.z);
            }
            last[k]=at[k];
        }
        any=true;
    }
};
struct Push {const char* name; Vec face,in; int side; float yaw;};
}
int main(int argc,char** argv){
    HandStop stop;
    std::vector<Vertex> mesh;
    const bool real=argc>1 && cabin(argv[1],mesh);
    if(argc>1) check(real,"the cabin is the known one");
    const auto begun=std::chrono::steady_clock::now();
    if(real) HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh)); else madeUp(stop.solid);
    const double took=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begun).count();
    std::printf("%s: %zu faces, %zu entries, %.0f ms\n",real?"cabin":"made up",stop.solid.size(),stop.solid.entries(),took);
    check(stop.solid.ready(),"there are surfaces");
    const bool free[2]{true,true};
    constexpr float dt=1/90.f;

    std::vector<Push> places;
    if(real){
        for(int k=0;k<Ignition::Count;++k) places.push_back({"start-up",Ignition::buttons[k],Ignition::push[k],Ignition::buttons[k].x>0,0});
        for(int k=0;k<AuxSwitches::Count;++k) places.push_back({"aux",AuxSwitches::buttons[k],AuxSwitches::push[k],AuxSwitches::buttons[k].x>0,0});
        for(int k=AuxSwitches::Tag;k<AuxSwitches::Keys;++k) places.push_back({"key",AuxSwitches::keyFace[k],AuxSwitches::keyPush[k],1,0});
        places.push_back({"radio",VoicePanel::knob,scale(VoicePanel::out,-1),0,0});
        const Vec down{0,-.67070f,.74173f};
        // Where the surface is on the way of a finger from here.
        const auto meet=[&](const char* name,Vec from,Vec in,int side,float yaw){
            for(float t=0;t<.7f;t+=.001f){
                HandSolid::Hit h;
                if(stop.solid.nearest(plus(from,scale(in,t)),.0015f,h)){places.push_back({name,h.at,in,side,yaw});return;}
            }
            std::printf("  nothing ahead of %.2f %.2f %.2f\n",from.x,from.y,from.z);
            check(false,"the surfaces are where a hand meets them");
        };
        for(float x:{-.30f,-.15f,0.f,.15f,.30f}) meet("main panel",{x,.75f,.27f},down,x>0,0);
        meet("left console",{-.45f,.75f,.05f},{0,-1,0},0,0);
        meet("right console",{.45f,.75f,.0f},{0,-1,0},1,0);
        // The monitor and its frame end .81 up (107/where.py: rays through the file); above them there is no surface, only the view.
        for(int side:{0,1}) meet("monitor",{side?.2f:-.2f,.65f,.2f},{0,0,1},side,0);
        for(int side:{0,1}) meet("frame above",{side?.2f:-.2f,.75f,.2f},{0,0,1},side,0);
        meet("box on the monitor",{.0f,.80f,.2f},{0,0,1},1,0);
        for(float z:{.45f,.49f}) for(int side:{0,1}) meet("frame beside",{side?.2f:-.2f,.60f,z},{side?1.f:-1.f,0,0},side,side?60.f:-60.f);
    }else places={{"panel",{.1f,.7f,.5f},{0,-.196f,.981f},1,0},{"deck",{.1f,.45f,.3f},{0,-1,0},1,0},{"panel left",{-.2f,.6f,.48f},{0,-.196f,.981f},0,0}};

    // 1. In at a slow and at a fast hand, 12 cm behind the surface, a while there, a slide along it, and out again.
    int runs=0,throughNow=0,throughBefore=0,far_=0,late=0;
    float deepest=0,longest=0,jumpiest=0;
    for(const auto& p:places) for(const float speed:{.15f,.8f,2.5f}) for(const Setup pose:{Setup{p.yaw,-25,0,.15f,1},Setup{p.yaw,-10,0,.15f,.15f},Setup{p.yaw,-45,p.side?-35.f:35.f,.15f,1}}){
        GlovePose first=hand({},pose);
        const Vec tip=tipOf(p.side,first);
        // `slide` sideways; before the surface it comes from the pilot, over what stands between.
        const auto at=[&](float depth,float slide){
            Vec to=plus(plus(p.face,scale(p.in,depth)),{slide,0,0});
            if(depth<-.04f){
                const Vec chest{p.side?.20f:-.20f,.86f,.08f};
                const float part=std::min(1.f,(-.04f-depth)/.12f);
                const Vec before=plus(p.face,scale(p.in,-.04f));
                to=plus(before,scale(minus(chest,before),part));
            }
            return hand(minus(to,tip),pose);
        };
        if(inside(stop.solid,p.side,at(-.16f,0))>0){std::printf("  %s: no room in front of the chest\n",p.name);check(false,"a free place to start from");continue;}
        stop.reset();
        Watch drawn,raw;
        drawn.tell=true;
        std::vector<std::pair<float,float>> way;
        for(float d=-.16f;d<.12f;d+=speed*dt) way.push_back({d,0});
        for(int k=0;k<20;++k) way.push_back({.12f,0});
        for(int k=0;k<40;++k) way.push_back({.12f,(p.side?-1:1)*.04f*std::sin(k*.157f)});
        for(float d=.12f;d>-.16f;d-=speed*dt) way.push_back({d,0});
        for(int k=0;k<30;++k) way.push_back({-.16f,0});
        GlovePose was{};Vec wasReal{};bool any=false;
        for(const auto& [depth,slide]:way){
            GlovePose poses[2]{};
            poses[p.side]=at(depth,slide);
            const Vec want=poses[p.side].basis.position;
            stop.update(poses,dt,free);
            const auto& g=poses[p.side];
            const float into=inside(stop.solid,p.side,g);
            if(into>.0035f && into>deepest) std::printf("  %s %.2f %.2f %.2f, %.2f m/s, pitch %.0f: %.1f mm in at depth %.3f\n",p.name,p.face.x,p.face.y,p.face.z,speed,pose.pitch,into*1000,depth);
            deepest=std::max(deepest,into);
            drawn.look(stop.solid,p.side,g);
            raw.look(stop.solid,p.side,at(depth,slide));
            if(any){
                // The picture never goes further between two pictures than the hand did, but for a few centimetres where it slips over an edge.
                const float a=Pilot::norm(minus(g.basis.position,was.basis.position)),b=Pilot::norm(minus(want,wasReal));
                jumpiest=std::max(jumpiest,a-b);
            }
            was=g;wasReal=want;any=true;
        }
        const float rest=Pilot::norm(minus(was.basis.position,wasReal));
        longest=std::max(longest,rest);
        late+=rest>.004f;
        throughNow+=drawn.through;throughBefore+=raw.through;
        far_+=drawn.through>0;
        if(drawn.through || rest>.004f) std::printf("  %s %.2f %.2f %.2f, %.2f m/s, pitch %.0f: through %d, left over %.1f mm\n",p.name,p.face.x,p.face.y,p.face.z,speed,pose.pitch,drawn.through,rest*1000);
        ++runs;
    }
    std::printf("%d pushes: balls through a surface %d (without the stop %d), deepest %.1f mm, jump %.1f mm, left over %.1f mm\n",runs,throughNow,throughBefore,deepest*1000,jumpiest*1000,longest*1000);
    check(throughBefore>runs*20,"without the stop the hands go through: the test sees it");
    check(!throughNow,"no part of the drawn hand goes through a surface");
    check(deepest<.0035f,"it lies on the surface, not in it");
    check(!late && !far_,"out again it is the real hand");
    check(jumpiest<.030f,"no leaps");

    // 2. In the open nothing happens to it, and it touches with the fingertip: no gap, no hand held off early.
    {
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> u(0,1);
        int moved=0;
        for(int n=0;n<2000;++n){
            const int i=n&1;
            GlovePose poses[2]{};
            poses[i]=hand({(i?1:-1)*(.02f+.25f*u(rng)),.78f+.25f*u(rng),-.05f+.20f*u(rng)},{40*u(rng)-20,-40*u(rng),40*u(rng)-20,.15f+.85f*u(rng),.15f+.85f*u(rng)});
            const Vec p=poses[i].basis.position;
            stop.reset();
            stop.update(poses,dt,free);
            moved+=Pilot::norm(minus(p,poses[i].basis.position))>1e-6f;
        }
        check(!moved,"in front of the chest the hand is where the real one is");
    }
    for(const auto& p:places){
        const Setup pose{p.yaw,-30,0,.15f,1};
        const Vec tip=tipOf(p.side,hand({},pose));
        stop.reset();
        GlovePose g{};
        for(int k=0;k<60;++k){
            GlovePose poses[2]{};
            poses[p.side]=hand(minus(plus(p.face,scale(p.in,-.12f+.16f*std::min(1.f,k/40.f))),tip),pose);
            stop.update(poses,dt,free);
            g=poses[p.side];
        }
        HandSolid::Hit hit;
        const bool near_=stop.solid.nearest(tipOf(p.side,g),.0115f,hit);
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(p.side,g,at,r);
        float gap=1;
        for(int k=0;k<HandStop::count;++k) if(stop.solid.nearest(at[k],HandSolid::reach,hit)) gap=std::min(gap,hit.distance-r[k]);
        if(!near_) std::printf("  %s %.2f %.2f %.2f: not the fingertip rests on it, something else %.1f mm off\n",p.name,p.face.x,p.face.y,p.face.z,gap*1000);
        check(gap<.001f,"pushed in, the hand lies on the surface");
    }

    // 3. A finger on a cap that goes in: on its face, wherever that is now.
    {
        const Push p=real?Push{"scan",AuxSwitches::buttons[AuxSwitches::Scan],AuxSwitches::push[AuxSwitches::Scan],0,0}:places[0];
        const Setup pose{p.yaw,-30,0,.15f,1};
        const Vec tip=tipOf(p.side,hand({},pose));
        stop.reset();
        float worst=0;
        for(int k=0;k<120;++k){
            const float depth=-.10f+.14f*std::min(1.f,k/50.f),sunk=std::clamp(depth,0.f,.006f);
            GlovePose poses[2]{};
            poses[p.side]=hand(minus(plus(p.face,scale(p.in,depth)),tip),pose);
            stop.touch[p.side]={depth>0,plus(p.face,scale(p.in,sunk)),p.in};
            stop.update(poses,dt,free);
            if(depth>.004f){
                const float off=dot(minus(tipOf(p.side,poses[p.side]),stop.touch[p.side].face),p.in)+HandStop::balls[0].r;
                worst=std::max(worst,std::abs(off));
            }
        }
        stop.touch[p.side]={};
        std::printf("fingertip on a moving cap: %.1f mm off at the most\n",worst*1000);
        check(worst<.0012f,"the fingertip stays on the cap as it goes in");
    }
    // 4. Stopped, it leaves as soon as the real hand draws back, goes in again while that is still behind, and meets it in the end.
    {
        int out_=0,lag=0,again=0,sunk=0,met=0,caps=0,seated=0;
        float leap=0;
        for(const auto& p:places) for(const float deep:{.012f,.03f,.06f}) for(const float speed:{.12f,.5f,1.5f}) for(const bool cap:{false,true}){
            if(cap && p.in.x!=0) continue;
            const Setup pose{p.yaw,-30,0,.15f,1};
            const Vec tip=cap?Ignition::fingertip(hand({},pose),p.side):tipOf(p.side,hand({},pose));
            const PushSpot spot{0,p.face,p.in,.01f,.01f,.01f,.01f};
            PushFinger finger;
            stop.reset();
            stop.touch[0]=stop.touch[1]={};
            float depth=-.16f,shown=0,was=0;
            bool pushed=!cap;
            Vec last{},went{};bool any=false;
            const auto go=[&](float to){
                depth=to;
                GlovePose poses[2]{};
                Vec to_=plus(p.face,scale(p.in,depth));
                if(depth<-.04f){        // to and from the chest, over what stands between
                    const Vec chest{p.side?.20f:-.20f,.86f,.08f},before_=plus(p.face,scale(p.in,-.04f));
                    to_=plus(before_,scale(minus(chest,before_),std::min(1.f,(-.04f-depth)/.12f)));
                }
                poses[p.side]=hand(minus(to_,tip),pose);
                if(cap){
                    finger.step(plus(Ignition::fingertip(poses[p.side],p.side),stop.held(p.side)),std::span<const PushSpot>(&spot,1));
                    pushed=pushed || finger.depth>=PushFinger::fires;
                    stop.touch[p.side]={finger.on,plus(p.face,scale(p.in,.0035f*finger.part())),p.in,finger.depth>=PushFinger::fires};
                }
                stop.toSwitch[p.side]=SwitchNear::of(Ignition::fingertip(poses[p.side],p.side));      // as Cockpit::track
                stop.update(poses,dt,free);
                was=shown;
                shown=dot(minus(tipOf(p.side,poses[p.side]),p.face),p.in);      // so deep the drawn finger is
                const Vec at=poses[p.side].basis.position;
                if(any) leap=std::max(leap,Pilot::norm(minus(at,last))-Pilot::norm(minus(to_,went)));
                went=to_;
                last=at;any=true;
            };
            while(depth<deep) go(std::min(deep,depth+speed*dt));
            for(int k=0;k<20;++k) go(deep);
            const float rest=shown;
            // Pushed, and the finger seen on it: else something else of the hand lies on what is there, or the finger flew past beside it.
            const bool first=pushed && rest>-.0045f;
            caps+=cap;seated+=cap && first;
            // It trembles on the panel: 1 mm to each side. It stays there.
            for(int k=0;k<90;++k){go(deep+.0009f*std::sin(k*.7f));}
            const bool stays=std::abs(shown-rest)<.0025f;
            go(deep);
            // Back by a centimetre, the real finger still behind the panel or just out of it.
            const float back=.010f;
            const float from=shown;
            int n=0;
            while(depth>deep-back){go(std::max(deep-back,depth-speed*dt));++n;}
            const float left=from-shown;
            const bool leaves=left>.6f*back && left<back+.002f;     // what it brushes on its way may push it on a little
            out_+=leaves && stays;
            // There it trembles for two seconds and does not come down.
            for(int k=0;k<3;++k) go(deep-back);     // no finger turns round faster than that
            bool there=true;
            if(deep-back>.012f){for(int k=0;k<10;++k) go(deep-back);there=std::abs(from-left-shown)<.003f;}
            const float hover=shown;
            float most=0;
            if(deep-back>.012f){for(int k=0;k<180;++k){go(deep-back+.0015f*std::sin(k*.7f));most=std::max(most,shown-hover);}go(deep-back);}
            sunk+=most>.0035f || !there;
            // In again by the same: it is on it.
            pushed=!cap;
            for(float d=depth;d<deep;) go(d=std::min(deep,d+speed*dt));
            for(int k=0;k<4;++k) go(deep);
            again+=(pushed || !first) && shown>from-.0035f;
            // And all the way out: the real hand within .3 s.
            while(depth>-.16f) go(depth-speed*dt);
            for(int k=0;k<30;++k) go(depth);
            const float rest_=Pilot::norm(stop.offset(p.side));
            const bool meets=rest_<.001f;
            met+=meets;
            ++lag;
            if(!leaves || !stays || most>.0035f || !there || !meets) std::printf("  %s %.2f %.2f %.2f, %.0f mm deep, %.2f m/s%s: back by %.1f of 10 mm, %s, down by %.1f, %.1f mm from the real one\n",
                p.name,p.face.x,p.face.y,p.face.z,deep*1000,speed,cap?", on its button":"",left*1000,stays?"still":"NOT still",most*1000,rest_*1000);
        }
        stop.touch[0]=stop.touch[1]={};stop.toSwitch[0]=stop.toSwitch[1]=0;
        std::printf("%d ways back: %d leave at once, %d come down by themselves, %d go in again, %d meet the real hand, leap %.1f mm; of %d buttons %d are pushed with the finger seen on them\n",lag,out_,sunk,again,met,leap*1000,caps,seated);
        check(out_==lag,"a hand that draws back leaves the surface at once");
        check(!sunk,"and does not come back by itself");
        check(again==lag,"it can go in again before the real one is out");
        check(met==lag,"out, it is the real hand");
        check(leap<.030f,"without a leap");
        check(seated*10>caps*9,"the finger is seen on what it pushes");
    }
    {   // Not free: not touched. And let go behind a panel, the picture starts in front of it.
        const Push p=places[0];
        const Setup pose{p.yaw,-30,0,.15f,1};
        const Vec tip=tipOf(p.side,hand({},pose));
        GlovePose poses[2]{};
        poses[p.side]=hand(minus(plus(p.face,scale(p.in,.10f)),tip),pose);
        const Vec at=poses[p.side].basis.position;
        const bool none[2]{};
        stop.reset();
        stop.update(poses,dt,none);
        check(Pilot::norm(minus(at,poses[p.side].basis.position))==0,"a hand that holds something is left alone");
        stop.update(poses,dt,free);
        // In front is what the pilot sees: nothing between the eyes and the fingertip. The panel slopes, so the way in of the switch
        // does not tell (ws-stick/107b/see.py: the same with rays through the file).
        const Vec eye{0,1.05f,-.28f};
        check(stop.solid.blocked(eye,tipOf(p.side,hand(at,pose))),"the real fingertip is behind the panel: the test sees it");
        const bool behind=stop.solid.blocked(eye,tipOf(p.side,poses[p.side]));
        const float into=inside(stop.solid,p.side,poses[p.side]);
        if(behind || !(into<.0035f)){
            const Vec t=tipOf(p.side,poses[p.side]),o=stop.offset(p.side);
            std::printf("  let go: %s, %.1f mm in, at %.3f %.3f %.3f, off %.3f %.3f %.3f\n",behind?"behind":"in front",into*1000,t.x,t.y,t.z,o.x,o.y,o.z);
        }
        check(!behind,"let go behind a panel, it comes from the front");
        check(into<.0035f,"and lies on it");
    }
    {   // Without surfaces, and with nonsense: nothing, and nothing bad.
        HandStop none;
        GlovePose poses[2]{hand({-.2f,.6f,.6f},{}),hand({.2f,.6f,.6f},{})};
        const Vec a=poses[0].basis.position;
        none.update(poses,dt,free);
        check(Pilot::norm(minus(a,poses[0].basis.position))==0,"no cabin, no stop");
        stop.reset();
        stop.touch[1]={true,{NAN,0,0},{0,0,1}};
        stop.update(poses,-1,free);
        stop.touch[1]={};
        check(finite(poses[1].basis.position),"nothing that is not a number");
    }
    {   // What it costs: both hands on the panel, sliding.
        const auto t=std::chrono::steady_clock::now();
        constexpr int n=2000;
        stop.reset();
        for(int k=0;k<n;++k){
            GlovePose poses[2]{};
            for(int i=0;i<2;++i) poses[i]=hand({(i?.2f:-.2f)+.05f*std::sin(k*.05f),.62f,.40f},{0,-30,0,.15f,1});
            stop.update(poses,dt,free);
        }
        const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count()/n;
        std::printf("two hands sliding on a panel: %.0f us a picture\n",us);
        check(us<400,"it costs next to nothing");
    }
    {   // And the slowest single picture: it is made between two of the headset. The same way eight times, the best of each picture,
        // so that another program on this PC does not count.
        struct Case {const char* name; float deep,speed; int again; float use=0;};
        for(const Case c:{Case{"15 cm behind the panel, sliding",.15f,.6f,0},Case{"in and out at 3 m/s",.25f,3.f,0},Case{"turning up behind it",.15f,.0f,1},
                           Case{"about to push, 15 cm behind the panel",.15f,.6f,0,1},Case{"about to push, in and out at 3 m/s",.25f,3.f,0,1},
                           Case{"about to push, turning up behind it",.15f,.0f,1,1}}){
            stop.toSwitch[0]=stop.toSwitch[1]=c.use;
            constexpr int n=240;
            std::vector<double> best(n,1e9);
            for(int round=0;round<8;++round){
                stop.reset();
                for(int k=0;k<n;++k){
                    if(c.again && k%6==0) stop.reset();
                    const float swing=c.again?c.deep:c.speed>1?c.deep*std::sin(k*dt*c.speed/c.deep):c.deep;
                    const float x=.08f*std::sin(k*dt*c.speed/.08f);
                    GlovePose poses[2]{};
                    for(int i=0;i<2;++i){
                        const Setup pose{0,-30,0,.15f,1};
                        const Vec tip=tipOf(i,hand({},pose));
                        const Vec face=real?Vec{i?.15f:-.15f,.60f,.44f}:Vec{i?.2f:-.2f,.7f,.5f};
                        poses[i]=hand(minus(plus(face,{x,0,swing}),tip),pose);
                    }
                    const auto t=std::chrono::steady_clock::now();
                    stop.update(poses,dt,free);
                    best[size_t(k)]=std::min(best[size_t(k)],std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-t).count());
                }
            }
            const double worst=*std::max_element(best.begin(),best.end());
            double all=0;for(double v:best) all+=v;
            std::printf("%s: %.0f us, the slowest picture %.0f us\n",c.name,all/n,worst);
            check(worst<1000,"no picture waits for a hand");
        }
    }
    std::printf(failed?"%d checks failed\n":"hand stop ok\n",failed);
    return failed!=0;
}
