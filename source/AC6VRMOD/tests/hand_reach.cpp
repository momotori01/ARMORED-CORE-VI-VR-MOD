// The gloves of the own body are where the hands are, whatever the pilot measures (BACKLOG 138). CPU only.
#include "ally_button.hpp"
#include "arm_trace_controls.hpp"
#include "aux_switches.hpp"
#include "ignition.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "pilot.hpp"
#include "scan_panel.hpp"
#include "voice_panel.hpp"
#include <cstdio>
#include <vector>

using namespace ac6;
#define CHECK(x) do { if(!(x)){ std::fprintf(stderr,"hand_reach:%d %s\n",__LINE__,#x); return 1; } } while(0)

int main(){
    // A real arm from the shoulder to the wrist, for each height of the settings: the usual 0.32 of it, and one of a pilot with long
    // arms (0.36), with a shoulder that comes 9 cm forward. The head stays where it is, or goes along.
    const Vec ways[]={{0,0,1},{.35f,0,.94f},{-.45f,.2f,.87f},{0,.6f,.8f},{0,-.4f,.92f},{.95f,.05f,.3f},{.2f,.95f,.25f},{0,.1f,-1}};
    const Vec homes[]={SeatTravel::rest,{0,.15f,-.10f},{0,-.15f,-.10f},{0,.15f,.30f},{0,-.15f,.30f}};
    for(int step=0;step<int(bodysize::kCm.size());++step){
        bodysize::step=step;
        const float tall=bodysize::kCm[size_t(step)]*.01f;
        float off=0,longest=0,stepElbow=0,shoulder=0;
        for(const Vec& home:homes) for(int i=0;i<2;++i) for(Vec way:ways) for(bool other:{false,true}){
            const float s=i?1.f:-1.f;
            way.x*=s;way=Pilot::unit(way,{0,0,1});
            Pair pair{1};
            pair.home=home;
            for(auto& e:pair.eye) e.cabin.position=home;
            // The shoulder of somebody this tall, who sits upright under these eyes.
            const Vec real=plus(plus(eyePoint,home),{s*.105f*tall,-.135f*tall,-.09f});
            Vec last{};
            const float whole=.36f*tall+.09f;
            for(int n=0;n<=400;++n){
                const float d=.20f+(whole-.20f)*n/400;
                GlovePose g[2]{};
                g[i].visible=true;
                g[i].index=.3f;g[i].grip=.4f;
                g[i].basis={{1,0,0},{0,1,0},{0,0,1},plus(real,scale(way,d))};
                if(other){g[1-i].visible=true;g[1-i].onHandle(1-i,{});}
                Pilot p;
                p.nativeHands=p.newStick=true;
                p.update(pair,g);
                const auto& fore=p.bone[3+5*i];
                const Vec elbow=fore.at({s*.378035f,.283092f,-.084452f}),wrist=fore.at({s*.586532f,.065954f,-.074236f});
                CHECK(finite(elbow) && finite(wrist));
                off=std::max(off,Pilot::norm(minus(wrist,Pilot::nativeWrist(g[i],i,true))));
                if(other) off=std::max(off,Pilot::norm(minus(p.bone[3+5*(1-i)].at({-s*.586532f,.065954f,-.074236f}),Pilot::nativeWrist(g[1-i],1-i,true))));
                longest=std::max(longest,p.arm(i)/p.size);
                shoulder=std::max(shoulder,Pilot::norm(p.shouldered(i)));
                if(n) stepElbow=std::max(stepElbow,Pilot::norm(minus(elbow,last))/((whole-.20f)/400));
                last=elbow;
            }
        }
        std::printf("%d cm: hand to glove %.2f mm at most, arms up to %.2f as long, shoulder %.0f mm, elbow %.1f times as fast as the hand\n",
                    bodysize::kCm[size_t(step)],1000*off,longest,1000*shoulder,stepElbow);
        CHECK(off<.0005f && stepElbow<6);
    }
    // At every switch of the cabin, and on the way there: either hand, the other one on its stick or free, for each size and seat.
    std::vector<Vec> all;
    VoicePanel radio;
    all.push_back(radio.tip());all.push_back(radio.knob);all.push_back(AllyButton::face);all.push_back(ScanPanel::upper);
    for(int k=0;k<PanelButtons::Count;++k) all.push_back(PanelButtons::face(k));
    for(int k=0;k<AuxSwitches::Count;++k) all.push_back(AuxSwitches::buttons[k]);
    for(const Vec v:AuxSwitches::keyFace) all.push_back(v);
    for(int k=0;k<Ignition::Count;++k) all.push_back(Ignition::buttons[k]);
    for(int k=0;k<9;++k) all.push_back(OptionPad::face(k));
    for(int k=0;k<2;++k) all.push_back(armtrace::Panel{}.tip(k));
    for(int step=0;step<int(bodysize::kCm.size());++step){
        bodysize::step=step;
        float off=0,longest=0;
        for(const Vec& home:homes) for(const Vec& to:all) for(int i=0;i<2;++i) for(bool other:{false,true}) for(int back=0;back<=20;++back){
            const Vec from=plus(home,{i?.20f:-.20f,.80f,-.25f});
            const Vec f=Pilot::unit(minus(to,from),{0,0,1}),r=Pilot::unit(cross({0,1,0},f),{1,0,0});
            Pair pair{1};
            pair.home=home;
            for(auto& e:pair.eye) e.cabin.position=home;
            GlovePose g[2]{};
            g[i].visible=true;
            g[i].index=.15f;g[i].grip=.8f;
            g[i].basis={r,cross(f,r),f,{}};
            g[i].basis.position=minus(minus(to,scale(f,.015f*back)),Ignition::fingertip(g[i],i));
            if(other){g[1-i].visible=true;g[1-i].onHandle(1-i,{});}
            Pilot p;
            p.nativeHands=p.newStick=true;
            p.update(pair,g);
            for(int j=0;j<2;++j) if(g[j].visible){
                const float s=j?1.f:-1.f;
                const Vec wrist=Pilot::nativeWrist(g[j],j,true),shoulder=p.bone[2+5*j].at({s*.202785f,.476719f,-.049944f});
                if(Pilot::norm(minus(wrist,shoulder))<.12f) continue;    // drawn back into the shoulder itself: no hand gets there
                // Only the two scan keys hold the finger at their face (Pilot::scanFit): up to 18 mm back along the way of the key.
                const Vec miss=minus(p.bone[3+5*j].at({s*.586532f,.065954f,-.074236f}),wrist);
                float key=0;
                if(p.scanFit(j,g[j],key)>0 || key>0){
                    const float back=-dot(miss,ScanPanel::push);
                    CHECK(back>-.0005f && back<.0185f && Pilot::norm(plus(miss,scale(ScanPanel::push,back)))<.0005f);
                }else off=std::max(off,Pilot::norm(miss));
                longest=std::max(longest,p.arm(j)/p.size);
            }
        }
        std::printf("%d cm: at the switches %.2f mm at most, arms up to %.2f as long\n",bodysize::kCm[size_t(step)],1000*off,longest);
        CHECK(off<.0005f && longest<2.3f);
    }
    // The chest comes along with both hands far ahead, by 3 cm at the shoulders, but not under eyes that look straight down (BACKLOG 115).
    for(int step=0;step<int(bodysize::kCm.size());++step) for(float down:{0.f,.45f,1.31f}){
        bodysize::step=step;
        Vec neck[2];
        for(int far_=0;far_<2;++far_){
            Pair pair{1};
            pair.home=SeatTravel::rest;
            for(auto& e:pair.eye){
                e.cabin.forward={0,-std::sin(down),std::cos(down)};e.cabin.up={0,std::cos(down),std::sin(down)};
                e.cabin.position=plus(pair.home,minus(plus(scale(e.cabin.up,.10f),scale(e.cabin.forward,.085f)),{0,.10f,.085f}));
            }
            GlovePose g[2]{};
            for(int i=0;i<2;++i){
                g[i].visible=true;
                if(far_) g[i].basis={{1,0,0},{0,1,0},{0,0,1},plus(pair.home,{i?.18f:-.18f,.85f,.42f})};
                else g[i].onHandle(i,{});
            }
            Pilot p;
            p.nativeHands=p.newStick=true;
            p.update(pair,g);
            neck[far_]=p.bone[1].at({0,.476719f,0});
        }
        const float came=neck[1].z-neck[0].z;
        CHECK(std::abs(neck[1].y-neck[0].y)<.0001f && came<.0301f && came>(down<1?.012f:-.0001f) && (down<1 || came<.0005f));
    }
    // A table that has been slid takes its stick along: the elbow goes over it as it did at the stock place (BACKLOG 141).
    for(int i=0;i<2;++i) for(float deck:{-.05f,.05f}) for(int n=0;n<40;++n){
        const float s=i?1.f:-1.f;
        const Vec by{deck,0,0},socket{s*.20f,.80f,-.10f},goal{s*(.25f+.005f*n),.62f,.30f},pole{s*.48f,-1.f,-.35f};
        GlovePose g{};
        g.visible=true;
        g.basis.position=goal;
        const Vec stock=Pilot::overStick(i,g,socket,goal,pole,.277f,.306f,1);
        g.basis.position=plus(goal,by);
        CHECK(Pilot::norm(minus(Pilot::overStick(i,g,plus(socket,by),plus(goal,by),pole,.277f,.306f,1,deck),stock))<.0005f);
    }
    return 0;
}
