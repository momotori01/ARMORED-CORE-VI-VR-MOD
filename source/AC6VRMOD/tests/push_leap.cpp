// From one button to the next in three pictures of 10 ms: 64 mm before it, 14 mm before it, 12 mm behind its face, as deck_runtime goes.
// No finger goes so, but a hand that is found again does, and that tests do. Whatever the drawn hand still has to make up for, the finger
// has then left nothing that anybody watched: it counts where it is, and pushes (BACKLOG 142, HandStop::leapt).
//   push_leap cockpit.ac6mesh
#define pushAgain pushAgainMain
#include "push_again.cpp"
int main(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc<2 || !cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
    HandStop stop;
    HandSolidParts::fill(stop.solid,std::span<const Vertex>(mesh));
    const XrPosef seat{{0,0,0,1},{0,0,-2}};
    Dice d{std::mt19937(1425)};
    using I=Ignition;
    using B=PanelButtons;
    int pushes=0,lost=0,told=0;
    const auto say=[&](const std::string& s){if(told++<12) std::printf("  %s\n",s.c_str());};
    for(int round=0;round<60;++round){
        Cabin c;
        c.voice.set(true);
        c.ready({Tab,0});stop.reset();
        SwitchMagnet magnet[2];
        FingerTouch on{};
        float closed[2]{-1,-1};
        // The first round goes as deck_runtime does, to the tenth of a millimetre; the others have a hand of their own and are a little off.
        const float yaw=round?d.in(-12,12):0,pitch=round?d.in(-15,8):0,press=round?d.in(0,.08f):.04f,off=round?.003f:0;
        const float dt=round?1/float(std::array{72,90,100,120,144}[size_t(d.of(5))]):.01f;
        const auto tick=[&](int side,Vec p){
            HandInput h{};
            h.oriented=h.tracked=h.force=true;h.pressure=press;
            const float a=.0087266f*pitch,b=.0087266f*yaw;
            h.rotation={std::sin(a)*std::cos(b),std::cos(a)*std::sin(b),-std::sin(a)*std::sin(b),std::cos(a)*std::cos(b)};
            GlovePose g;
            g.update(h,seat);
            const Vec tip=minus(I::fingertip(g,side),g.basis.position);
            // Two rounds: the place of the grip in the glove goes with its turn.
            for(int k=0;k<2;++k){
                const Vec gone=minus(minus(p,tip),g.basis.position);
                h.position=plus(h.position,Vec{gone.x,gone.y,-gone.z});
                g.update(h,seat);
            }
            g.closing=closed[side];g.close(false,dt);closed[side]=g.closing;
            picture(c,stop,magnet[side],side,g,dt,on);
        };
        const auto rest=[&]{for(int i=0;i<2;++i) tick(i,{i?.2f:-.2f,.84f,0});};
        const auto go=[&](int side,Vec face,Vec in){
            const Vec near_=off>0?Vec{d.in(-off,off),d.in(-off,off),d.in(-off,off)}:Vec{};
            const Vec across=minus(near_,scale(in,dot(near_,in)));
            for(const float z:{-.064f,-.014f,.012f}) tick(side,plus(plus(face,across),scale(in,z)));
        };
        const auto push=[&](int side,Vec face,Vec in,int which,const char* after){
            const int was=c.count[size_t(which)];
            go(side,face,in);
            ++pushes;
            if(c.count[size_t(which)]==was){++lost;say("round "+std::to_string(round)+": "+Cabin::label(size_t(which))+" not pushed, "+after);}
        };
        for(int k=0;k<I::switches;++k) c.ignition.travel[k]=0;
        c.count.fill(0);
        rest();
        go(0,B::face(B::System),B::push);rest();
        push(0,B::face(B::Mute),B::push,Cabin::index(Mute,0),"from the air");rest();
        // The knob of the volume, half a circle against the clock.
        for(int j=0;j<=40;++j){
            const float a=-3.1f*float(j)/40;
            tick(0,plus(VoicePanel::knob,plus(Vec{.010f*std::sin(a),0,0},plus(scale(VoicePanel::up,.010f*std::cos(a)),scale(VoicePanel::out,.002f)))));
        }
        rest();
        for(int k=0;k<I::switches;++k) push(k>=I::BattLeft,I::buttons[k],I::push[k],k,k==0 || k==I::BattLeft?"from the air":"from the one before it");
        rest();
        // And the nine, from one to the next.
        c.ready({Nine,0});
        c.nine.release();
        rest();
        for(int k=0;k<9;++k) push(1,OptionPad::face(k),OptionPad::push,Cabin::index(Nine,k),k?"from the one before it":"from the air");
    }
    std::printf("%d pushes in three pictures each: %d did not count\n",pushes,lost);
    const bool good=pushes>500 && !lost;
    std::puts(good?"push leap OK":"push leap FAILED");
    return good?0:1;
}
