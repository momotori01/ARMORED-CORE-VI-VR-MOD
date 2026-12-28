// The narrow view: what the lenses see is the same place of the world, in as many pixels as before.
#include "narrow_view.hpp"
#include "shadow_fit.hpp"
#include "stereo.hpp"
#include <cstdio>
#include <memory>
#include <random>
#include <span>
#include <vector>
using namespace ac6;
static int bad=0;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++bad; } }while(0)
struct Look { XrTime time=1; XrView eyes[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}}; float aspect=2560.f/1440; };
static Look index(){
    Look t;
    for(int i=0;i<2;++i){
        t.eyes[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
        t.eyes[i].fov=i?XrFovf{-.742f,.950f,.759f,-.933f}:XrFovf{-.959f,.735f,.769f,-.925f};
    }
    return t;
}
// The lenses of a headset by the tangents of their edges: outer, inner, up, down, and how far each is turned outwards (degrees).
struct Lens { const char* name; float out,in,up,down,cant; };
static Look worn(const Lens& l,float ipd=.064f,float aspect=2560.f/1440){
    Look t;t.aspect=aspect;
    for(int i=0;i<2;++i){
        const float s=i?1.f:-1.f,a=-s*l.cant*.0174533f*.5f;          // about the axis upwards, the left one to the left
        t.eyes[i].pose={{0,std::sin(a),0,std::cos(a)},{s*ipd*.5f,0,0}};
        const float o=std::atan(l.out),n=std::atan(l.in);
        t.eyes[i].fov={i?-n:-o,i?o:n,std::atan(l.up),-std::atan(l.down)};
    }
    return t;
}
// How far a lens reaches in the game's picture, over a fine grid of the lens and not by its corners: 1 = the edge.
static float reach(const Pair& p,bool upright=false){
    float most=0;
    for(const auto& e:p.eye) for(int i=0;i<=24;++i) for(int j=0;j<=24;++j){
        const float u=i/24.f,v=j/24.f;
        const auto at=[&](int k){return e.warp[k]+u*e.warp[k+4]+v*e.warp[k+8];};
        most=std::max(most,std::abs(2*at(upright?1:0)/at(2)-1));
    }
    return most;
}
// Nothing a lens shows is left out, whatever headset it is. Says how many of the 80 steps are drawn.
static int shown(const Lens& l,bool fit,float aspect=2560.f/1440,bool say=false){
    const auto t=worn(l,.064f,aspect);
    Limits limits;limits.fitProjection=fit;
    Seat seat;
    const auto wide=seat.locate(t.time,Camera{},t.eyes,t.aspect,limits);
    if(!wide) return 0;                                               // no such picture at all: the game's own one stays
    const float share=shadowfit::share(*wide),part=narrow::part(share,aspect);
    auto thin=*wide;
    if(part<1){ CHECK(narrow::apply(thin,part)); }
    const float side=reach(thin);
    CHECK(share>=1 || std::abs(reach(*wide)-share)<1e-3f);             // the corners reach furthest
    CHECK(part<1?side*part<=part-narrow::kBorder+2e-3f:part==1 && side<=1.001f);   // the border is there on both sides
    CHECK(reach(thin,true)<=1.001f);                                  // and nothing is missing above or below
    CHECK(part==1 || !narrow::square(part,aspect));
    CHECK(part==1 || std::abs(1/thin.tanX-1/thin.tanY)>2e-3f);         // what CSFindScene looks at, with twice its room
    if(say) std::printf("%-34s fit=%d: the lenses reach %.3f, drawn %2.0f of 80 steps%s\n",l.name,fit,share,part*narrow::kSteps,part<1?"":" (whole)");
    return int(std::lround(part*narrow::kSteps));
}
int main(){
    const auto t=index();
    // Shapes of lenses, near those of headsets that are sold (as remembered, not measured): it is the range that counts.
    for(const auto& l:{Lens{"Index",.959f,.742f,.759f,.933f,5},Lens{"Quest 3",1.38f,.84f,.97f,1.43f,0},Lens{"Quest 2",1.19f,.90f,1.11f,1.19f,0},
                       Lens{"Pico 4",1.28f,1.28f,1.28f,1.28f,0},Lens{"Vive",1.39f,1.25f,1.46f,1.47f,0},Lens{"Reverb G2",1.15f,1.02f,1.f,1.f,0},
                       Lens{"Beyond",1.2f,.85f,1.05f,1.05f,0},Lens{"wide",1.73f,1.f,1.1f,1.1f,0},Lens{"wide, canted",1.9f,1.1f,1.f,1.f,10},
                       Lens{"very wide, canted",2.4f,1.2f,.9f,.9f,10},Lens{"narrow and high",.7f,.7f,1.3f,1.3f,0},Lens{"a little higher than wide",1.f,.9f,1.2163f,1.2163f,0}})
        for(bool fit:{false,true}) CHECK(shown(l,fit,2560.f/1440,true)>=16);
    {   // Any headset, any shape of the game's picture. Some need all of it, most do not.
        std::mt19937 dice(81);
        const auto any=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(dice);};
        int whole=0,less=0,none=0;
        for(int i=0;i<20000;++i){
            const Lens l{"any",any(.6f,2.6f),any(.4f,1.5f),any(.6f,1.6f),any(.6f,1.6f),any(0,14)};
            const int n=shown(l,i%2==0,i%3==0?1.6f:i%3==1?2560.f/1440:64.f/27);
            ++(n==0?none:n==narrow::kSteps?whole:less);
        }
        std::printf("20000 headsets by chance: %d with fewer columns, %d with the whole width, %d without a picture\n",less,whole,none);
        CHECK(less>5000 && whole>100 && none<2000);
    }
    {   // The square picture: exactly the step that would make one is passed over, and only that one.
        const float wide=2560.f/1440;
        CHECK(narrow::part(45.f/80-narrow::kBorder,wide)==46.f/80 && narrow::part(44.f/80-narrow::kBorder,wide)==44.f/80);
        CHECK(narrow::part(46.f/80-narrow::kBorder,wide)==46.f/80 && narrow::part(50.f/80-narrow::kBorder,1.6f)==51.f/80);
        // The width stays when the angles tremble at the edge of a step, and follows when the lenses are moved.
        const auto part=[&](float s){return narrow::part(s,wide);};
        const float edge=60.f/80-narrow::kBorder+1e-3f/80;
        float had=1;
        int changes=0;
        for(int i=0;i<2000;++i){
            const float now=narrow::held(had,part(edge+(i%2?1e-5f:-1e-5f)),wide);
            CHECK(now>=part(edge+(i%2?1e-5f:-1e-5f)));
            changes+=now!=had; had=now;
        }
        CHECK(changes<=2 && had==61.f/80);
        CHECK(narrow::held(had,part(.7f),wide)==part(.7f) && narrow::held(had,part(.5f),wide)==part(.5f));
        CHECK(narrow::held(1,part(.5f),wide)==part(.5f) && narrow::held(had,1,wide)==1 && narrow::held(45.f/80,44.f/80,wide)==44.f/80);
    }
    for(bool fit:{false,true}){
        Limits limits;limits.fitProjection=fit;
        Seat seat;
        const auto wide=seat.locate(t.time,Camera{},t.eyes,t.aspect,limits);
        CHECK(wide);
        if(!wide) return 1;
        const float share=shadowfit::share(*wide),left=narrow::part(share,t.aspect);
        std::printf("fit=%d share %.4f, columns left %.4f = %.0f of 2560, angle %.4f\n",fit,share,left,left*2560,wide->verticalFov());
        // What the lenses reach, the border, and less than one step more. (It said "< .85" while the border was .02.)
        CHECK(left>=share+narrow::kBorder-1e-4f && left<share+narrow::kBorder+1.f/narrow::kSteps && left<1);
        auto thin=*wide;
        thin.gameAspect=t.aspect;
        CHECK(narrow::left(thin)==1);
        CHECK(narrow::apply(thin,left));
        CHECK(std::abs(narrow::left(thin)-left)<1e-5f);
        const auto v=narrow::view(thin.verticalFov(),left,100);
        CHECK(v.part==v.columns && v.rows==narrow::kRows && std::abs(float(v.part)/narrow::kSteps-left)<1e-6f);
        CHECK(std::abs(narrow::drawn(thin,1,v)[4]-thin.eye[1].warp[4]*left)<1e-5f && narrow::drawn(thin,1,v)[5]==thin.eye[1].warp[5]);
        CHECK(narrow::drawn(thin,1,{})==thin.eye[1].warp);
        CHECK(shadowfit::share(thin)<1.f-.5f*narrow::kBorder);
        for(int e=0;e<2;++e) for(float u=0;u<=1;u+=.125f) for(float v=0;v<=1;v+=.125f){
            const auto at=[&](const Pair& p,int k){return p.eye[e].warp[k]+u*p.eye[e].warp[k+4]+v*p.eye[e].warp[k+8];};
            // The ray through that point of the game's picture, from the picture's own angles.
            const auto ray=[&](const Pair& p){return Vec{(2*at(p,0)/at(p,2)-1)*p.tanX,(1-2*at(p,1)/at(p,2))*p.tanY,1};};
            const Vec a=ray(*wide),b=ray(thin);
            CHECK(std::abs(a.x-b.x)<2e-4f && std::abs(a.y-b.y)<2e-4f);
        }
        // As many pixels to the angle as before: columns over width.
        CHECK(std::abs((2560*left/thin.tanX)/(2560/wide->tanX)-1)<1e-4f);
        // A wide view is never taken for a narrow one, and the other way round.
        unsigned char camera[0x100]{},view[0x100]{};
        const auto put=[&](size_t at,float f){std::memcpy(camera+at,&f,4);};
        const auto get=[&](size_t at){float f;std::memcpy(&f,camera+at,4);return f;};
        const auto put2=[](auto& to,std::initializer_list<float> from){std::copy(from.begin(),from.end(),std::begin(to));};
        float scales[11]{};
        scales[narrow::kOutput]=1;
        std::array<float,4> game{};
        narrow::Marks marks;
        put2(scales,{1,1,.9f,.9f,1,1,.9f,.9f});
        put(narrow::kVertical,wide->verticalFov());put(narrow::kRatio,t.aspect);
        CHECK(!narrow::begin(view,camera,scales,game,v,marks) && !view[narrow::kScaled] && scales[0]==1 && scales[2]==.9f);
        CHECK(!narrow::shape(camera,v) && get(narrow::kRatio)==t.aspect);
        put(narrow::kVertical,thin.verticalFov());
        CHECK(narrow::begin(view,camera,scales,game,v,marks) && view[narrow::kScaled]==1);
        for(float f:std::span(scales).first(8)) CHECK(std::abs(narrow::scale(f).x-left)<1e-6f && narrow::scale(f).y==1 && std::abs(f-1)<.0013f && f!=1);
        CHECK(narrow::begin(view,camera,scales,game,v,marks) && game[2]==.9f);   // the sign is still there: not taken for the game's
        CHECK(narrow::shape(camera,v) && std::abs(get(narrow::kRatio)-thin.tanX/thin.tanY*narrow::kMark)<1e-3f);
        put(narrow::kVertical,wide->verticalFov());
        CHECK(!narrow::begin(view,camera,scales,game,v,marks) && scales[0]==1 && scales[2]==.9f && scales[7]==.9f);
        CHECK(!view[narrow::kScaled]);                                     // its own word again
        {   // The game reads its four numbers while signs stand there, changes the first and writes them back; it makes the last four of them.
            const auto writes=[&](float first){for(int i=0;i<4;++i) scales[i]=i?scales[i]:first; for(int i=0;i<4;++i) scales[i+4]=scales[i]*scales[narrow::kOutput];};
            for(float first:{.85f,1.f}){
                put(narrow::kVertical,thin.verticalFov());
                CHECK(narrow::begin(view,camera,scales,game,v,marks));
                writes(first);
                CHECK(narrow::begin(view,camera,scales,game,v,marks) && game[0]==first && game[1]==1 && game[2]==.9f);
                for(float f:std::span(scales).first(8)) CHECK(f==narrow::sign(v));
                writes(first);
                put(narrow::kVertical,wide->verticalFov());
                CHECK(!narrow::begin(view,camera,scales,game,v,marks));
                CHECK(scales[0]==first && scales[1]==1 && scales[2]==.9f && scales[3]==.9f && scales[4]==first && scales[6]==.9f);
            }
            // An output of another size than the buffers: the whole width, and the last four made the game's way.
            put(narrow::kVertical,thin.verticalFov());
            CHECK(narrow::begin(view,camera,scales,game,v,marks));
            scales[narrow::kOutput]=.5f;
            writes(1);
            CHECK(!narrow::begin(view,camera,scales,game,v,marks) && scales[0]==1 && scales[2]==.9f && scales[4]==.5f && scales[6]==.45f);
            scales[narrow::kOutput]=1;
            writes(1);
        }
        {   // two views in turns, one of them scaled by the game itself, and one the game writes to meanwhile
            unsigned char other[0x100]{},never[0x100]{};
            other[narrow::kScaled]=2;never[narrow::kScaled]=3;
            put(narrow::kVertical,thin.verticalFov());
            for(int i=0;i<5;++i) for(auto* p:{view,other}) CHECK(narrow::begin(p,camera,scales,game,v,marks) && p[narrow::kScaled]==1);
            other[narrow::kScaled]=4;
            CHECK(narrow::begin(other,camera,scales,game,v,marks) && other[narrow::kScaled]==1);
            put(narrow::kVertical,wide->verticalFov());
            for(int i=0;i<2;++i) for(auto* p:{view,other,never}) CHECK(!narrow::begin(p,camera,scales,game,v,marks));
            CHECK(view[narrow::kScaled]==0 && other[narrow::kScaled]==4 && never[narrow::kScaled]==3);
            marks.narrow(other);                                           // it stays narrow while the other one changes often
            for(int i=0;i<40;++i){marks.narrow(view);marks.wide(view);}
            marks.wide(other);
            CHECK(view[narrow::kScaled]==0 && other[narrow::kScaled]==4);
        }
        CHECK(!narrow::begin(view,camera,scales,game,{},marks) && !narrow::begin(nullptr,camera,scales,game,v,marks) && !narrow::shape(camera,{}));
        // What the game's function answers.
        struct { struct { float f[4]; } xmm[16]; uint64_t rsp; } r{};
        float stack[32]{};
        r.rsp=reinterpret_cast<uint64_t>(stack);
        r.xmm[6].f[0]=narrow::sign(v);
        narrow::scaling(&r,nullptr);
        CHECK(stack[18]==left && stack[19]==1);
        stack[18]=stack[19]=.5f;r.xmm[6].f[0]=.5f;
        narrow::scaling(&r,nullptr);
        CHECK(stack[18]==.5f && stack[19]==.5f);
    }
    for(float s:{.1f,1.f,1.5f,NAN}) CHECK(narrow::part(s,t.aspect)==1);
    for(int w:{1920,2560,3200,3840}) for(int n=20;n<narrow::kSteps;++n) CHECK(w*n%narrow::kSteps==0 && w*n/narrow::kSteps%8==0);
    for(float f:{1.f,.99f,.95f,.9f,.85f,.5f,.01f,0.f}) CHECK(narrow::scale(f).x==0);   // the game's own steps of a hundredth
    for(int n=16;n<=narrow::kSteps;++n) for(int m=(narrow::kRows+1)/2;m<=narrow::kRows;++m){
        const auto v=narrow::View{1,80,uint8_t(n),uint8_t(m)};
        const auto back=narrow::scale(narrow::sign(v));
        if(n==narrow::kSteps && m==narrow::kRows) CHECK(back.x==0);   // the whole picture needs no sign
        else CHECK(back.x==float(n)/narrow::kSteps && back.y==float(m)/narrow::kRows);
    }
    // A fineness: fewer columns and rows of the same picture, and the pair stays as wide as it is.
    {
        const auto v=narrow::view(1,1,90),w=narrow::view(1,.6125f,90);
        CHECK(v.part==80 && v.columns==72 && v.rows==41 && w.part==49 && w.columns==45 && w.rows==41);
        CHECK(!narrow::view(1,1,100).columns && !narrow::view(1,1,300).columns && narrow::view(1,1,10).rows==23);
        CHECK(narrow::fineness()==100 && narrow::requested()==1 && narrow::wantsAny() && !narrow::takesTurns());   // on from the start
        Limits limits; Seat seat;
        auto p=*seat.locate(t.time,Camera{},t.eyes,t.aspect,limits);
        const auto was=p; p.gameAspect=t.aspect;
        CHECK(narrow::apply(p,1) && p.tanX==was.tanX && p.tanY>was.tanY && narrow::left(p)==1);
        CHECK(std::abs(narrow::drawn(p,0,v)[5]-p.eye[0].warp[5]*41/45)<1e-5f);
    }
    CHECK(narrow::fits(1920) && narrow::fits(2560) && narrow::fits(3200) && narrow::fits(3840));
    CHECK(!narrow::fits(0) && !narrow::fits(3440) && !narrow::fits(1600) && !narrow::fits(1366) && !narrow::fits(1680));
    {   // A picture begins while the camera of the next one is written already.
        narrow::Recent recent;
        unsigned char a[0x100]{},b[0x100]{},c[0x100]{};
        const auto put=[](unsigned char* to,float f){std::memcpy(to+narrow::kVertical,&f,4);};
        put(a,1.f);put(b,1.1f);put(c,1.2f);
        const narrow::View va{1.f,50,50,45},vb{1.1f,52,52,45};
        CHECK(!recent.match(a,1000).columns);
        CHECK(!recent.put(va,1000).columns && recent.match(a,1000)==va && !recent.match(b,1000).columns);
        CHECK(recent.put(vb,1010)==va && recent.match(a,1010)==va && recent.match(b,1010)==vb);
        CHECK(recent.put({},1020)==vb && recent.match(a,1020)==va && recent.match(b,1020)==vb && !recent.match(c,1020).columns);
        CHECK(!recent.match(a,1300).columns && !recent.match(b,1300).columns);   // long ago
        (void)recent.put(va,2000);
        CHECK(recent.match(a,9000)==va && !recent.steady(9000) && !recent.steady(2400));   // the newest one stays, however long a picture takes
        for(uint64_t t=2000;t<2600;t+=11) (void)recent.put(va,t);
        CHECK(recent.steady(2600) && !recent.steady(2800));
        for(int i=0;i<40;++i) (void)recent.put(narrow::View{2.f+float(i)*.01f,50,50,45},3000+uint64_t(i));
        CHECK(!recent.match(a,3040).columns);
        (void)recent.put({},4000);
        CHECK(!recent.steady(5000));
    }
    {   // Other pictures beside the cockpit's.
        narrow::Traffic traffic;
        for(int i=0;i<1000;++i) traffic.picture(true,true);
        CHECK(!traffic.several && traffic.others==0);
        for(int i=0;i<1000;++i) traffic.picture(i%2==0,false);                // while it is changing nothing is counted
        CHECK(!traffic.several);
        for(int i=0;i<1000;++i) traffic.picture(i%50!=0,true);                // one now and then
        CHECK(!traffic.several && traffic.others==20);
        for(int i=0;i<64;++i) traffic.picture(i%2==0,true);
        CHECK(traffic.several);
    }
    {   // And back again when they have ended. A picture is 11 ms; the cockpit's camera is written before each.
        constexpr float seat=1.8664f,parts=.7854f;
        struct Game {
            narrow::Traffic traffic; uint64_t now=1000;
            void frame(bool seatDrawn,int others,float angle=.7854f,bool written=true){
                now+=11;
                const bool off=traffic.several;
                if(off && written) traffic.camera(seat,now);
                if(seatDrawn) traffic.picture(!off,true,off?seat:seat*narrow::kMark,now);
                for(int i=0;i<others;++i) traffic.picture(false,true,angle,now);
            }
            // Milliseconds until it is narrow again, 0 = not in that time.
            uint64_t back(uint64_t most){ const auto t=now; while(now-t<most){ frame(true,0); if(!traffic.several) return now-t; } return 0; }
        };
        {
            Game g;
            for(int i=0;i<500;++i) g.frame(true,0);
            CHECK(!g.traffic.several);
            int n=0; while(!g.traffic.several && n<100){ g.frame(true,1); ++n; }
            CHECK(n>=9 && n<=17 && g.traffic.times==1);                    // the ninth of a count that begins anew every 64 pictures: 8 may fall before that
            Game h; n=0; while(!h.traffic.several && n<100){ h.frame(true,1); ++n; }
            CHECK(n==9 && h.traffic.times==1);                             // with a fresh count the ninth, not the end of the 64
            for(int i=0;i<6000;++i) g.frame(true,1);
            CHECK(g.traffic.several);                                      // a minute with the parts menu open
            const auto t=g.back(20000);
            CHECK(t>=narrow::Traffic::kWait && t<narrow::Traffic::kWait+100);
            for(int i=0;i<9;++i) g.frame(true,1);
            CHECK(g.traffic.several && g.traffic.times==2);
            CHECK(g.back(20000)>=2*narrow::Traffic::kWait);                // twice as long the second time
            for(int k=0;k<9;++k){ for(int i=0;i<9;++i) g.frame(true,1); CHECK(g.traffic.several && g.back(60000)); }
            CHECK(g.traffic.wait()==16*narrow::Traffic::kWait);            // and never longer than this
        }
        const auto gone=[&]{ auto g=std::make_unique<Game>(); for(int i=0;i<9;++i) g->frame(true,1); CHECK(g->traffic.several); return g; };
        { auto g=gone(); for(int i=0;i<9000;++i) g->frame(true,i%200==0); CHECK(g->traffic.several && g->traffic.times==1); }       // one other picture every 2.2 s  // times: it did not come back in between either
        { auto g=gone(); for(int i=0;i<9000;++i) g->frame(true,1,seat); CHECK(g->traffic.several && g->traffic.times==1); }         // a second one with the cockpit's own angle
        { auto g=gone(); for(int i=0;i<9000;++i) g->frame(true,0,parts,false); CHECK(g->traffic.several && g->traffic.times==1); }  // the cockpit's camera is not written: nothing is known
        { auto g=gone(); for(int i=0;i<100;++i) g->frame(true,0); for(int i=0;i<9000;++i) g->frame(true,0,parts,false); CHECK(g->traffic.several && g->traffic.times==1); }  // it was written, and is not any more
        { auto g=gone(); for(int i=0;i<9000;++i) g->frame(false,1); CHECK(g->traffic.several && g->traffic.times==1); }             // only the other one
        { auto g=gone(); for(int i=0;i<9000;++i){ g->frame(true,0); if(i%100==0) g->now+=400; } CHECK(g->traffic.several && g->traffic.times==1); }   // it stops again and again (a menu, loading)
        {   // By chance: it never comes back within the wait after another picture, and always soon after the last one.
            std::mt19937 dice(174);
            int returns=0;
            for(int k=0;k<300;++k){
                auto g=gone(); uint64_t lastOther=g->now;
                const int every=std::uniform_int_distribution<int>(2,900)(dice);
                for(int i=0;i<3000 && g->traffic.several;++i){
                    const bool one=dice()%unsigned(every)==0;
                    g->frame(true,one);
                    if(one && g->traffic.several) lastOther=g->now;         // in the picture it comes back with, the other one begins after that
                }
                if(!g->traffic.several){ ++returns; CHECK(g->now-lastOther>=narrow::Traffic::kWait); }
                else CHECK(g->back(narrow::Traffic::kWait+200));
            }
            CHECK(returns>20 && returns<300);
        }
    }
    CHECK(narrow::resting(2,3000) && !narrow::resting(2,2999) && !narrow::resting(1,3000));
    std::printf(bad?"%d FAILED\n":"narrow_view ok\n",bad);
    return bad!=0;
}
