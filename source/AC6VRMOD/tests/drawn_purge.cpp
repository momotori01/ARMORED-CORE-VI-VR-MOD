// A short tap and a sustained press both issue a single command.
 // Measure the pad that actually fired. Both digits can reach the same cap,
 // and a thumb can arrive behind a fully extended index on that same key.
//   drawn_purge cockpit.ac6mesh
#define DRAWN_MAIN drawnPushMain
#include "drawn_push.cpp"
namespace {
struct Tally {int hands{},none{},twice{},others{},early{};std::vector<float> late;};
Tally rockers(HandStop& stop,int thumb,int k,bool plain){
    using A=AuxSwitches;
    Tally all_;
    Dice d{std::mt19937(unsigned(70+10*thumb+k))};
    for(int n=0;n<4000 && all_.hands<150;++n){
        const int side=d.of(5)?0:1;
        const float in_=side?-1.f:1.f;      // towards the middle of the cabin
        Setup p{in_*d.in(-40,60),d.in(-90,20),in_*-1*d.in(-30,100),thumb?d.of(4)?.9f:.15f:.15f,thumb?d.in(.2f,1.f):d.of(2)?1.f:d.in(.3f,1.f)};
        if(thumb){p.pitch=d.in(-60,40);p.roll=in_*-1*d.in(-180,180);}
        const GlovePose g=hand({},p);
        const Vec tip=thumb?A::thumbtip(g,side):Ignition::fingertip(g,side),push=A::push[k];
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(side,g,at,r);
        const Vec point=thumb?unit(minus(at[20],at[22])):unit(g.basis.forward);
        if(dot(point,push)<.5f || (thumb && dot(unit(minus(at[20],at[30])),push)<.3f)) continue;
        ++all_.hands;
        const Vec to=plus(A::buttons[k],{.008f*d.in(-1,1),0,.010f*d.in(-1,1)}),way=unit(plus(push,{d.in(-.3f,.3f),0,d.in(-.3f,.3f)}));
        const float past=d.in(.010f,.040f),speed=d.in(.10f,.8f),dt=1/float(std::array{72,75,80,90}[size_t(d.of(4))]);
        const bool sustained=d.of(4)!=0;
        const float hold=sustained?1.3f:0.f;
        Cabin c;
        for(int j=0;j<Ignition::switches;++j) c.ignition.travel[j]=1;
        c.ignition.powered=true;c.ignition.reveal=1;c.ignition.seconds=Ignition::endAt;
        stop.reset();
        const float deepest=past/dot(way,push),start=-.13f,inTime=(deepest-start)/speed,cross_=-start/speed;
        const float a_=d.in(0,6.28f),tremble=d.in(.0003f,.0015f),beat=d.in(8,12)*6.2831853f;
        int hit=0;
        bool touching=false;
        for(float t=0;t<2*inTime+hold;t+=dt){
            const float s=t<inTime?start+t*speed:t<inTime+hold?deepest:deepest-(t-inTime-hold)*speed;
            const Vec shake{tremble*std::sin(beat*t+a_),tremble*std::sin(1.13f*beat*t),tremble*std::sin(.91f*beat*t+2*a_)};
            GlovePose pose[2]{};
            pose[side]=g;
            pose[side].basis.position=plus(shake,minus(plus(to,scale(way,s)),tip));
            const GlovePose real=pose[side];
            // As in Cockpit::track.
            Vec held{};
            const float nearPanel=PanelGuide::nearButton(real,side);
            if(!plain && Ignition::point(pose[side],side,touching)) held=scale(stop.held(side),1-nearPanel);
            pose[side].basis.position=plus(pose[side].basis.position,held);
            c.aux.held[0]=c.aux.held[1]={};
            c.aux.held[side]=held;
            c.ignition.update(pose,dt);
            c.aux.update(pose,dt,true,true);
            if(c.aux.pulse!=A::None){
                if(int(c.aux.pulse)!=k) ++all_.others;
                else if(++hit==1){
                    const bool byThumb=c.aux.byThumb(side);
                    const Vec pad=byThumb?A::thumbtip(g,side):Ignition::fingertip(g,side);
                    const Vec actual=byThumb?A::thumbtip(pose[side],side):Ignition::fingertip(pose[side],side);
                    const float when=cross_-dot(minus(pad,tip),push)/(speed*dot(way,push));
                    all_.late.push_back(t-when);
                    all_.early+=c.aux.travel[k]<1 || dot(minus(actual,A::buttons[k]),push)+.00001f<fingerfeel::now().fires;
                }
            }
            pose[side]=real;
            FingerTouch on=c.ignition.touch(side);
            if(!on.on) on=c.aux.touch(side);
            touching=on.on;
            stop.touch[0]=stop.touch[1]={};
            stop.touch[side]={on.on,on.face,on.push,on.depth>=PushFinger::fires};
            const auto end=Ignition::point(pose[side],side,on.on);
            stop.toSwitch[side]=end?SwitchNear::of(*end):0.f;
            const bool free[2]{nearPanel<1,nearPanel<1};
            stop.update(pose,dt,free);
        }
        all_.none+=!hit;all_.twice+=hit>1;
    }
    std::sort(all_.late.begin(),all_.late.end());
    return all_;
}
}
int main(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc<2 || !cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
    HandStop stop;
    HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh));
    int bad=0;
    everySize([&]{
        for(int thumb:{0,1}) for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k){
            const auto a=rockers(stop,thumb,k,true),b=rockers(stop,thumb,k,false);
            const float x=a.late.empty()?0:a.late.back(),y=b.late.empty()?9:b.late.back();
            std::printf("%s rocker %d: %d hands, not worked %d (with nothing in between %d), twice %d, others %d, below threshold %d, at the latest %.0f ms after its time (%.0f)\n",
                        thumb?"thumb":"index",k,b.hands,b.none,a.none,b.twice,b.others,b.early,double(1000*y),double(1000*x));
            bad+=std::max(0,b.none-a.none)+b.twice+b.others+b.early+(b.hands<100)+(b.none>b.hands/8)+(y>x+.030f)+(!b.late.empty() && b.late.front()<-.001f);
        }
    });
    std::puts(bad?"FAIL":"drawn purge OK");
    return bad!=0;
}
