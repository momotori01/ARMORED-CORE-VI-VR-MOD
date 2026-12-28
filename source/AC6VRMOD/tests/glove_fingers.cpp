// The fingers of a hand that holds no stick, for the grips of the four controllers.
#include "controls.hpp"
#include "switch_near.hpp"
#include "hand_stop.hpp"
#include "finger_point.hpp"
#include <cstdio>
using namespace ac6;
static int failures=0;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);++failures;}}while(0)
int main(){
    XrPosef anchor{{0,0,0,1},{0,0,0}};
    auto hand=[](float pressure,bool force,float fingers){
        HandInput h{{0,-.3f,1.7f},pressure,true,force};      // the eye is at {0,0,2}
        h.oriented=true;h.fingers=fingers;
        return h;
    };
    auto shown=[&](HandInput h){GlovePose g;g.update(h,anchor);CHECK(g.visible);g.close(false,.011f);return g.grip;};
    // Index: the hand on the grip shows before it squeezes, and a squeeze closes the hand whatever the touch says.
    CHECK(shown(hand(0,true,0))<.16f && shown(hand(0,true,1))>.99f && shown(hand(.08f,true,0))>.99f);
    const float half=shown(hand(0,true,.5f));
    CHECK(half>.5f && half<.65f);
    // A controller that feels no fingers is as it was: Quest by travel, a wand by its switch.
    CHECK(std::abs(shown(hand(.4f,false,-1))-.575f)<.001f && shown(hand(1,false,-1))>.99f && shown(hand(0,false,-1))<.16f);
    // The switch of a wand: no jump, most of the way within 0.1 s, all of it in the end, and the same back.
    GlovePose g;
    g.update(hand(0,false,-1),anchor);g.close(false,.011f);
    float last=g.grip;
    for(int k=0;k<60;++k){
        g.update(hand(1,false,-1),anchor);g.close(false,.011f);
        CHECK(g.grip>=last && g.grip-last<.28f);
        if(k==9) CHECK(g.grip>.95f);
        last=g.grip;
    }
    CHECK(last>.999f);
    for(int k=0;k<60;++k){
        g.update(hand(0,false,-1),anchor);g.close(false,.011f);
        CHECK(g.grip<=last && last-g.grip<.28f);
        last=g.grip;
    }
    CHECK(last<.151f);
    // From the stick the fingers open, they do not jump; on it they are closed at once. A hand that was not seen starts anew.
    g.update(hand(1,false,-1),anchor);g.onHandle(1,{});g.close(true,.011f);
    CHECK(g.grip==1);
    g.update(hand(0,false,-1),anchor);g.close(false,.011f);
    CHECK(g.grip>.7f && g.grip<1);
    g.visible=false;g.close(false,.011f);
    g.update(hand(0,false,-1),anchor);g.close(false,.011f);
    CHECK(g.grip<.16f);
    // Ignore the old 8% full-force shortcut. Pressure on the physical
    // controls stays unchanged. Test the final displayed values instead.
    const auto seen=[](HandInput h){return FingerPoint::squeeze(h);};
    CHECK(std::abs(seen(hand(0,true,1))-.55f)<.0001f);
    CHECK(std::abs(seen(hand(.08f,true,1))-.55f)<.0001f);
    CHECK(std::abs(seen(hand(.4f,true,1))-.775f)<.0001f);
    CHECK(seen(hand(.70f,true,1))==1.f && seen(hand(.70f,true,0))==1.f);
    CHECK(seen(hand(.05f,false,-1))==.15f && seen(hand(.95f,false,-1))==1.f);
    CHECK(std::abs(seen(hand(.50f,false,-1))-.575f)<.0001f);
    // 227: measure the drawn hand, not just the normalized input.
    // All three fingers curl toward the palm. The index is independent,
    // and the little and ring fingers no longer fan apart at rest.
    for(int i:{0,1}){
        const float s=i?1.f:-1.f;
        Vec index{};
        float lastReach[3]{};
        for(int n=0;n<=10;++n){
            GlovePose free;
            HandInput sample=hand(.05f+.09f*n,false,-1);
            sample.touch=0;
            free.update(sample,anchor);
            free.basis=Camera{};
            Pilot rig;
            FingerPoint visual;
            rig.fold[i]=visual.draw(i,free,sample,true,.011f);
            rig.poseHand(i,free,{s*.586532f,.065954f,-.074236f},{});
            Vec tips[4]{};
            for(int d=0;d<4;++d){
                auto ball=HandStop::balls[5*d];
                ball.at.x*=s;
                tips[d]=rig.fingers[i*16+ball.bone].at(ball.at);
            }
            if(n==10){
                CHECK(rig.fold[i]>.99f && free.index==.15f);
                const auto& thumb=rig.fingers[16*i+15];
                const Vec tip=thumb.at({s*.6513f,-.0075f,.0232f});
                CHECK(-s*tip.x>.055f && tip.y<.036f);
                CHECK(tips[1].z<.09f && tips[2].z<.09f && tips[3].z<.09f);
            }
            if(n==0){
                index=tips[0];
                CHECK(rig.cup[i]==1);
                const Vec root=rig.fingers[16*i+10].at({s*.64090f,.00402f,-.10555f});
                CHECK(-s*root.x>.008f && -s*root.x<.010f);
            }
            if(n==10) CHECK(rig.cup[i]==0);
            CHECK(Pilot::norm(minus(index,tips[0]))<.00001f);
            for(int d=1;d<=3;++d){
                const float curl=-s*tips[d].x;
                if(n==0) CHECK(curl>.025f && curl<.075f);
                if(n>0) CHECK(tips[d].z<lastReach[d-1]);
                lastReach[d-1]=tips[d].z;
                if(n==0 && d>=2){
                    float gap=tips[d-1].y-tips[d].y;
                    CHECK(gap>.016f && gap<.032f);
                }
            }
        }
    }
    // Toggle only the touch sensor while the squeeze is held. Neither
    // this gesture nor a light rest may generate any trigger travel.
    for(int i:{0,1}) for(int hz:{72,90,120,144}){
        FingerPoint shape;
        GlovePose display;
        auto h=hand(.7f,true,1);
        float dt=1.f/hz;
        auto frame=[&](float touch){
            h.touch=touch;
            display.update(h,anchor);
            display.close(false,dt);
            shape.update(i,display,h,anchor,true,false,dt);
            shape.draw(i,display,h,true,dt);
            CHECK(display.actuator[2]==0 && h.trigger==0);
        };
        frame(1);
        CHECK(display.grip==1 && display.index==1);
        frame(0);
        CHECK(display.index==1);
        for(int n=0;n<hz/8;++n) frame(0);
        CHECK(display.grip==1 && display.index==FingerPoint::straight);
        frame(1);
        CHECK(display.grip==1 && display.index==1);
        h.pressure=0;
        for(int n=0;n<hz/2;++n) frame(1);
        CHECK(std::abs(display.grip-.55f)<.001f && std::abs(display.index-.405f)<.001f);
        h.fingers=0;
        for(int n=0;n<hz/2;++n) frame(0);
        CHECK(display.grip==.15f && display.index==.15f);
    }
    for(int i:{0,1}) for(int hz:{72,90,120,144}){
        const float s=i?1.f:-1.f,dt=1.f/hz;
        HandInput h=hand(.7f,true,1);
        h.touch=1;h.thumb=0;
        FingerPoint fp;
        GlovePose g;Pilot p;
        auto step=[&](){
            g.update(h,anchor);g.basis=Camera{};
            fp.off[i]=h.touch?0.f:FingerPoint::lifts;
            p.fold[i]=fp.draw(i,g,h,true,dt);
            p.poseHand(i,g,{s*.586532f,.065954f,-.074236f},{});
        };
        for(int k=0;k<hz/2;++k) step();
        const Vec thumb=p.fingers[16*i+15].at({s*.6513f,-.0075f,.0232f});
        CHECK(p.fold[i]<-.99f && thumb.y>.085f && thumb.y<.115f && thumb.z>.068f && g.index==1 && g.grip==1);
        h.touch=0;step();CHECK(g.index==.15f && p.fold[i]<-.99f);
        h.thumb=1;
        for(int k=0;k<hz/2;++k) step();
        CHECK(p.fold[i]>.99f);
        h.thumb=0;step();CHECK(p.fold[i]>.99f);
        h.thumb=-1;step();CHECK(p.fold[i]>.99f);
        CHECK(fp.draw(i,g,h,false,dt)==0);
        for(bool useThumb:{false,true}){
            PanelGuide guide;
            for(int j=0;j<2*hz;++j) guide.step(1,useThumb,{.012f,0,0},dt);
            CHECK(guide.offset.x>.00299f && guide.offset.x<=.003001f);
            Pilot q=p;
            q.assist[i]=guide.offset;q.assistThumb[i]=useThumb;
            q.poseHand(i,g,{s*.586532f,.065954f,-.074236f},{});
            const int first=useThumb?13:1;
            for(int k=0;k<16;++k) if(k<first || k>first+2)
                CHECK(Pilot::norm(minus(p.fingers[16*i+k].p,q.fingers[16*i+k].p))==0);
            Vec pad=HandStop::balls[useThumb?20:0].at;pad.x*=s;
            const Vec shift=minus(q.fingers[16*i+first+2].at(pad),p.fingers[16*i+first+2].at(pad));
            CHECK(shift.x>0 && Pilot::norm(shift)<=.00301f);
            const Vec prev=guide.offset;
            guide.step(1,useThumb,{-.012f,0,0},dt);
            CHECK(Pilot::norm(minus(prev,guide.offset))<.0017f);
            guide.step(0,useThumb,{},dt);CHECK(Pilot::norm(guide.offset)==0);
        }
    }
    if(failures) return 1;
    std::puts("glove fingers OK");
}
