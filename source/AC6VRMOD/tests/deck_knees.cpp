// The knees make room for a side deck that has come in (BACKLOG 148). CPU only.
#include "pilot.hpp"
#include <cstdio>
#include <cstring>

using namespace ac6;
#define CHECK(x) do { if(!(x)){ std::fprintf(stderr,"deck_knees:%d %s (%d cm, seat up %.3f ahead %.3f, decks %.3f %.3f)\n",__LINE__,#x,bodysize::kCm[size_t(bodysize::step)],seat.y,seat.z,in[0],in[1]); return 1; } } while(0)

namespace {
Vec seat{},head{};
float in[2]{};          // how far each deck has come in
bool told=true;         // whether the body knows of it. The hands are on the decks either way
Pilot pose(){
    Pair pair{1};
    pair.home=seat;
    for(auto& e:pair.eye) e.cabin.position=plus(seat,head);
    GlovePose g[2]{};
    Pilot p;
    p.nativeHands=p.newStick=true;
    for(int i=0;i<2;++i){
        const float off=i?-in[1]:in[0];
        p.decks[i]=told?off:0.f;
        g[i].visible=true;
        g[i].onHandle(i,{});
        g[i].basis.position.x+=off;
    }
    p.update(pair,g);
    return p;
}
constexpr Vec collar{0,.521f,-.021f};   // of the bound suit, as in pilot_follow.cpp
float side(int i){return i?1.f:-1.f;}
Vec hip(const Pilot& p,int i){return p.bone[4+5*i].at({side(i)*.114288f,-.059385f,0});}
Vec knee(const Pilot& p,int i){return p.bone[4+5*i].at({side(i)*.140219f,-.466948f,.019598f});}
Vec foot(const Pilot& p,int i){return p.bone[5+5*i].at({side(i)*.169634f,-.888631f,-.082694f});}
float room(const Pilot& p,int i){return Pilot::legRoom(side(i),hip(p,i),knee(p,i),foot(p,i),p.size);}
bool same(const Pilot& a,const Pilot& b,int from,int to){return !std::memcmp(a.bone+from,b.bone+from,sizeof(a.bone[0])*size_t(to-from));}
float apart(Vec a,Vec b){return Pilot::norm(minus(a,b));}
}

int main(){
    float most=0,least=1,between=1,step1=0,step2=0,step3=0,neck=0,neckStock=0,most2=0;
    int moved=0,places=0;
    for(int step=0;step<int(bodysize::kCm.size());++step){
        bodysize::step=step;
        const float size=bodysize::scale(),deep=Pilot::deckRoom(size);
        CHECK(deep>.07f && deep<=.100f);
        for(int y=-6;y<=6;++y) for(int z=-8;z<=8;++z){
            seat={0,.025f*y,.10f+.025f*z};
            head={};
            in[0]=in[1]=0;
            const Pilot stock=pose();
            for(const float d:{-.010f,.025f,.050f,.075f,deep}){
                if(d>deep) continue;
                in[0]=in[1]=d;
                const Pilot p=pose();
                ++places;
                CHECK(same(p,stock,0,1));                                     // the hips stay
                for(int i=0;i<2;++i){
                    CHECK(apart(foot(p,i),foot(stock,i))<.00002f);            // and so do the soles on the pedals
                    CHECK(same(p,stock,6+5*i,7+5*i) || apart(p.bone[6+5*i].p,stock.bone[6+5*i].p)<.00002f);
                    CHECK(std::abs(apart(hip(p,i),knee(p,i))-apart(hip(stock,i),knee(stock,i)))<.00002f);
                    const float went=side(i)*(knee(stock,i).x-knee(p,i).x);   // inwards
                    CHECK(went>-.00002f && went<.080f);
                    if(d<=0) CHECK(same(p,stock,4+5*i,7+5*i));
                    // The deck finds its place at each seat. By the balls it is 1.3 mm short at 175 and 180 cm with the seat at its
                    // highest; by the mesh of the suit 4 mm are left there.
                    if(d>0) CHECK(room(p,i)>=d-.002f);
                    // Nothing that has room anyway goes anywhere.
                    if(room(stock,i)>d+.0115f) CHECK(same(p,stock,4+5*i,7+5*i));
                    if(d>.02f && room(stock,i)<d+.0105f){++moved;CHECK(went>0);}
                    const float x=side(i)*knee(p,i).x;
                    CHECK(x>.085f);
                    most=std::max(most,went);
                    between=std::min(between,x);
                    if(d>0) least=std::min(least,room(p,i)-d);
                }
                CHECK(std::abs(knee(p,0).x+knee(p,1).x)<.00002f && std::abs(knee(p,0).y-knee(p,1).y)<.00002f);
            }
            // One deck, one leg.
            in[0]=deep;in[1]=0;
            CHECK(same(pose(),stock,9,12));
            in[0]=0;in[1]=deep;
            CHECK(same(pose(),stock,4,7));
        }
        // At the usual place of the seat no deck asks for anything.
        seat=SeatTravel::rest;
        in[0]=in[1]=0;
        const Pilot usual=pose();
        in[0]=in[1]=deep;
        const Pilot wide=pose();
        CHECK(same(wide,usual,4,7) && same(wide,usual,9,12));
        // The deck comes in by a millimetre at a time, and goes back: the knee comes along, and ends where it was.
        for(const float up:{.05f,.10f,.15f}) for(const float ahead:{-.10f,.10f,.30f}){
            seat={0,up,ahead};
            in[0]=in[1]=0;
            const Pilot stock=pose();
            Vec last=knee(stock,0);
            float lastWent=0;
            for(int k=1;k<=int(deep*1000);++k){
                in[0]=in[1]=k*.001f;
                const Vec now=knee(pose(),0);
                const float went=now.x-knee(stock,0).x;
                CHECK(went>=lastWent-.00005f);
                step1=std::max(step1,apart(now,last));
                last=now;lastWent=went;
            }
            in[0]=in[1]=0;
            CHECK(same(pose(),stock,0,12));
        }
        // The seat goes up and to the front by a millimetre at a time under the deepest deck.
        in[0]=in[1]=deep;
        for(int way=0;way<2;++way){
            Vec last{};
            for(int k=0;k<=(way?400:300);++k){
                seat=way?Vec{0,.10f,-.10f+.001f*k}:Vec{0,-.15f+.001f*k,.10f};
                const Vec now=knee(pose(),1);
                if(k) step2=std::max(step2,apart(now,last));
                last=now;
            }
        }
        // The head leans over a deck: the hips stop before the thigh is in it, and the back bends the rest, so the neck goes on.
        for(const float d:{.050f,.075f,deep}) for(const float up:{-.05f,0.f,.05f,.10f,.15f}) for(const float ahead:{-.10f,.10f,.30f}) for(const float to:{-.27f,-.10f,.10f,.27f}){
            if(d>deep) continue;
            seat={0,up,ahead};
            head={to,0,0};
            in[0]=in[1]=d;
            told=false;                                                       // with the same hands: they carry the chest too
            const Pilot stock=pose();
            told=true;
            const Pilot p=pose();
            const int i=to>0;
            CHECK(room(p,i)>=d-.002f);
            const float hips=side(i)*p.bone[0].p.x,before=side(i)*stock.bone[0].p.x;
            CHECK(hips>=-.00002f && hips<=before+.00002f);
            // A back that bends lowers the collar a little: by half of what the hips are held back, all in all. So the neck
            // is that much longer at most (how long it may be: pilot_follow.cpp).
            const Vec top=p.bone[1].at(collar);
            const float held=before-hips;
            CHECK(apart(top,stock.bone[1].at(collar))<.6f*held+.0005f);
            CHECK(side(i)*top.x>.65f*std::abs(to));
            head={};
            const float seated=apart(pose().bone[1].at(collar),plus(eyePoint,seat));
            head={to,0,0};
            neck=std::max(neck,apart(top,plus(eyePoint,plus(seat,head)))-seated);
            neckStock=std::max(neckStock,apart(stock.bone[1].at(collar),plus(eyePoint,plus(seat,head)))-seated);
            most2=std::max(most2,held);
            in[i]=0;                                                          // the deck of the other side has no say in it
            CHECK(same(pose(),stock,0,1));
        }
        // It leans by a millimetre at a time.
        in[0]=in[1]=deep;
        for(const float up:{0.f,.15f}){
            seat={0,up,.10f};
            Vec last{},lastHip{};
            for(int k=-270;k<=270;++k){
                head={.001f*k,0,0};
                const Pilot p=pose();
                if(k>-270){step3=std::max(step3,apart(knee(p,1),last));CHECK(apart(p.bone[0].p,lastHip)<.0004f);}
                last=knee(p,1);lastHip=p.bone[0].p;
            }
        }
        // Wherever the head goes, it is a leg.
        seat={0,.15f,.10f};
        for(const Vec to:{Vec{.27f,0,0},Vec{-.27f,0,0},Vec{0,.35f,.1f},Vec{0,-.3f,.2f},Vec{0,0,.45f}}){
            head=to;
            const Pilot p=pose();
            for(int i=0;i<2;++i) CHECK(finite(knee(p,i)) && finite(foot(p,i)) && side(i)*knee(p,i).x>.03f);
        }
        head={};
    }
    std::printf("%d poses, a knee gave way in %d of the legs, by %.0f mm at most, %.0f mm from the middle at least; %.1f mm were left to the deck at least. A millimetre of the deck: %.1f mm of the knee, one of the seat: %.1f, of the head: %.1f\n",
                places,moved,1000*most,1000*between,1000*least,1000*step1,1000*step2,1000*step3);
    std::printf("leaning over a deck: the hips are held back by %.0f mm at most, the neck +%.1f cm (without the deck +%.1f)\n",1000*most2,100*neck,100*neckStock);
    if(step1>.004f || step2>.008f || step3>.004f){std::fprintf(stderr,"deck_knees: the knee jumps\n");return 1;}
    return moved>500?0:1;
}
