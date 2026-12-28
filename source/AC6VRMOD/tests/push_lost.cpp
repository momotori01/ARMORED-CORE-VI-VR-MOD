// A finger is on a button, or behind it, and its hand is not seen for a moment. Back at the same place it has pushed nothing anew: first the
// real finger has to come out (BACKLOG 142, HandStop::held). Every control of the bought cabin that has a face, as push_again has them.
//   push_lost cockpit.ac6mesh
#define pushAgain pushAgainMain
#include "push_again.cpp"
int main(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc<2 || !cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
    HandStop stop;
    HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh));
    Dice d{std::mt19937(1422)};
    Cabin c;
    c.voice.set(true);
    auto places=goals(c);
    std::erase_if(places,[](const Goal& g){return g.flick;});
    for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) places.push_back({40,AuxSwitches::buttons[k],AuxSwitches::push[k],false,{0,1,0}});
    int hands=0,anew=0,again=0,told=0,out=0,missed=0;
    for(const auto& p:places) for(int n=0;n<60;++n){
        const int side=p.face.x>0?1:0;
        const float in_=side?-1.f:1.f;
        const Setup turned{in_*d.in(-30,50),d.in(-70,15),in_*-1*d.in(-20,80),.15f,d.of(2)?1.f:d.in(.3f,1.f)};
        const GlovePose g=hand({},turned);
        if(dot(unit(g.basis.forward),p.push)<.30f) continue;
        const Vec tip=Ignition::fingertip(g,side),y{0,p.push.z,-p.push.y};
        const Vec to=plus(p.face,plus(scale(Vec{1,0,0},d.in(-.004f,.004f)),scale(y,d.in(-.004f,.004f))));
        const float deep=d.in(.004f,.030f),speed=d.in(.12f,.6f),dt=1/float(std::array{72,90,144}[size_t(d.of(3))]);
        const int gone=1+d.of(6);
        c.ready({Tab,0});stop.reset();
        c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();c.voice.release();
        SwitchMagnet magnet;
        FingerTouch on{};
        const float tremble=d.in(.0001f,.0005f),beat=d.in(8,12)*6.2831853f;
        float t=0,s=-.12f;
        const auto go=[&](float next,bool seen=true){
            s=next;t+=dt;
            const Vec shake{tremble*std::sin(beat*t),tremble*std::sin(1.13f*beat*t+1),tremble*std::sin(.91f*beat*t+2)};
            GlovePose real=g;
            real.basis.position=plus(shake,minus(plus(to,scale(p.push,s)),tip));
            real.visible=seen;
            picture(c,stop,magnet,side,real,dt,on);
        };
        const auto rest=[&](float seconds){for(float e=t+seconds;t<e;) go(s);};
        while(s<deep) go(std::min(deep,s+speed*dt));
        rest(d.in(.03f,.5f));
        ++hands;
        for(int k=0;k<gone;++k) go(s,false);
        c.count.fill(0);
        rest(1.6f);
        int sum=0;
        size_t which=0;
        for(size_t i=0;i<c.count.size();++i) if(c.count[i]){sum+=c.count[i];which=i;}
        if(sum && told++<8) std::printf("  at %s: yaw %.0f pitch %.0f roll %.0f, %.0f mm in, %d pictures not seen: pushed %s\n",Cabin::label(size_t(p.index)).c_str(),double(turned.yaw),double(turned.pitch),double(turned.roll),
                                               double(1000*deep),gone,Cabin::label(which).c_str());
        anew+=sum>0;
        // Out, and in again: that is a push. The rockers want to be held, and a tab is up already.
        while(s>-.035f) go(s-speed*dt);
        rest(.06f);
        c.ready({Tab,0});       // put down under the finger it would go up again on the way out
        c.count.fill(0);
        while(s<deep) go(std::min(deep,s+speed*dt));
        rest(p.index==40?1.0f:.10f);
        ++out;
        const bool works=c.count[size_t(p.index)]>0;
        again+=works;
        // Of the rockers these are hands whose thumb goes into another one at the same time: then neither counts.
        if(!works && missed++<12) std::printf("  not again: %s: yaw %.0f pitch %.0f roll %.0f, %.0f mm in, %.2f m/s\n",Cabin::label(size_t(p.index)).c_str(),double(turned.yaw),double(turned.pitch),
                                               double(turned.roll),double(1000*deep),double(speed));
    }
    std::printf("%d hands not seen for a moment: %d pushed something when they were back; out and in again %d of %d worked\n",hands,anew,again,out);
    const bool good=hands>=600 && !anew && again>=.98f*float(out);
    std::puts(good?"push lost OK":"push lost FAILED");
    return good?0:1;
}
