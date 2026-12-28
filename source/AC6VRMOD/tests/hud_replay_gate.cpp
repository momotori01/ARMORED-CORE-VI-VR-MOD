// src/hud_replay_gate.hpp: which commands stay out of the second eye's run, and what that does to the pictures the
// UI keeps. The two frames below are the order of the recorded ones (ac-test-20261222-015920-33176, 9828 and 9829).
#include "hud_replay_gate.hpp"
#include <cstdio>
#include <functional>
#include <map>
#include <string>
#include <vector>
namespace gate=ac6::hudgate;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}

// A command: what it is, its target, the textures it reads, and a name for what a draw adds.
struct Cmd{int slot;int to;std::vector<int> from;std::string what;};
using Textures=std::map<int,std::string>;
enum{scene=0x10,frame=0x20,black=0x100,white=0x120,rawL=0x650,blurL=0xd40,rawR=0x180,blurR=0xd30,keptL=0xf50};
static void run(const std::vector<Cmd>& list,Textures& t){
    for(const auto& c:list){
        if(c.slot==gate::clearTarget){t[c.to]="";continue;}
        std::string s=c.what+"(";for(int f:c.from) s+="["+t[f]+"]";
        t[c.to]+=s+")";
    }
}
static bool leave(gate::List& l,const Cmd& c){
    switch(c.slot){
    case gate::setTargets: return gate::leaveOut<gate::setTargets>(l,c.to);
    case gate::clearTarget:return gate::leaveOut<gate::clearTarget>(l,c.to);
    default:               return gate::leaveOut<gate::drawInstanced>(l);
    }
}
// Records a list as the game does, with the shadow for the second eye: a draw is a binding and the draw itself.
static std::vector<Cmd> shadow(const std::vector<Cmd>& list,bool gated){
    gate::List l;std::vector<Cmd> out;
    for(const auto& c:list){
        if(c.slot!=gate::clearTarget) (void)leave(l,{gate::setTargets,c.to,{},{}});
        if(!leave(l,c) || !gated) out.push_back(c);
    }
    return out;
}
static void twoFrames(){
    const int draw=gate::drawInstanced,clear=gate::clearTarget;
    // The scene, on its own list, then the UI's list: first the panel, then the bars.
    const std::vector<Cmd> world{{clear,scene,{},{}},{draw,scene,{},"world"}};
    const std::vector<Cmd> first{{draw,frame,{scene},"resolve"},{clear,black,{},{}},{clear,white,{},{}},{draw,black,{},"ring"},
        {clear,rawL,{},{}},{draw,rawL,{},"left"},{clear,blurL,{},{}},{draw,blurL,{rawL},"blur"},{draw,black,{rawL,blurL},"glow"},
        {clear,rawR,{},{}},{draw,rawR,{},"right"},{clear,blurR,{},{}},{draw,blurR,{rawR},"blur"},{draw,black,{rawR,blurR},"glow"}};
    // The kept left bar is made of the raw one, whose texture then takes the kept right bar.
    const std::vector<Cmd> second{{draw,frame,{scene},"resolve"},{clear,black,{},{}},{clear,white,{},{}},{draw,black,{},"ring"},
        {clear,keptL,{},{}},{draw,keptL,{rawL,blurL},"glow"},{draw,black,{keptL},"copy"},
        {clear,rawL,{},{}},{draw,rawL,{rawR,blurR},"glow"},{draw,black,{rawL},"copy"}};
    // From then on nothing changes and the two kept pictures are only copied.
    const std::vector<Cmd> later{{draw,frame,{scene},"resolve"},{clear,black,{},{}},{clear,white,{},{}},{draw,black,{},"ring"},
        {draw,black,{keptL},"copy"},{draw,black,{rawL},"copy"}};
    Textures once,old,now;
    for(const auto* f:{&first,&second,&later,&later}){
        for(Textures* t:{&once,&old,&now}){run(world,*t);run(*f,*t);}                                    // the game's run
        for(bool gated:{false,true}){auto& t=gated?now:old;t[scene]="";run(shadow(world,gated),t);run(shadow(*f,gated),t);}
    }
    check(once[keptL].find("left")!=std::string::npos && once[keptL].find("right")==std::string::npos,"the game's own left bar");
    check(old[keptL].find("right")!=std::string::npos,"the second run of everything spoils it, as seen in the pictures");
    check(old[black]!=once[black],"and the panel with it");
    check(now[keptL]==once[keptL] && now[rawL]==once[rawL] && now[black]==once[black],"left out of the second run, all stays as the game made it");
    check(now[scene]==once[scene],"the scene is drawn again");
}
int main(){
    gate::List a,b;   // two recordings
    // Nothing is known yet: a zero view is never the panel.
    (void)gate::leaveOut<gate::setTargets>(a,0);
    check(!gate::leaveOut<gate::drawIndexed>(a) && !gate::leaveOut<gate::clearTarget>(a,0),"no panel");
    gate::own(black,white);
    // hud.cpp's order for one UI draw: clears, white target, draw, black target, the game's own draw.
    check(gate::leaveOut<gate::clearTarget>(a,black) && gate::leaveOut<gate::clearTarget>(a,white),"the panel's clears");
    check(!a.ui && !gate::leaveOut<gate::drawInstanced>(a),"a clear alone does not make it the UI's list");
    check(!gate::leaveOut<gate::setTargets>(a,white),"a binding is always recorded");
    check(gate::leaveOut<gate::drawInstanced>(a),"the draw over white");
    (void)gate::leaveOut<gate::setTargets>(a,black);
    check(gate::leaveOut<gate::drawIndexed>(a) && gate::leaveOut<gate::indirect>(a),"the game's draw, over black");
    check(gate::left.load()==5 && gate::kept.load()==0,"counted as the panel's");
    // The UI goes on to one of its own textures; the scene is drawn on another list.
    check(!gate::leaveOut<gate::setTargets>(a,0x900),"its texture is bound");
    check(gate::leaveOut<gate::clearTarget>(a,0x900) && gate::leaveOut<gate::drawInstanced>(a) && gate::leaveOut<gate::discard>(a),
          "clear, draw and discard of the UI's own texture");
    check(gate::left.load()==8 && gate::kept.load()==3,"counted apart");
    (void)gate::leaveOut<gate::setTargets>(b,0x900);
    check(!gate::leaveOut<gate::drawInstanced>(b) && !gate::leaveOut<gate::clearTarget>(b,0x900) && !gate::leaveOut<gate::discard>(b),"another list");
    // A render pass is left out whole, or not at all.
    check(!gate::leaveOut<gate::beginPass>(b,0x900) && !gate::leaveOut<gate::endPass>(b),"the scene's pass");
    check(gate::leaveOut<gate::beginPass>(a,0x900) && gate::leaveOut<gate::endPass>(a) && !gate::leaveOut<gate::endPass>(a),"the UI's pass, both ends");
    gate::List c;check(gate::leaveOut<gate::beginPass>(c,black) && gate::leaveOut<gate::drawInstanced>(c) && gate::leaveOut<gate::endPass>(c),"a pass on the panel");
    // A list that starts over is nobody's.
    a={};check(!gate::leaveOut<gate::drawInstanced>(a),"a new recording");
    // The panel is rebuilt at another size, or goes.
    gate::own(0x140,0x160);(void)gate::leaveOut<gate::setTargets>(a,black);check(!gate::leaveOut<gate::drawInstanced>(a),"the old panel's view");
    (void)gate::leaveOut<gate::setTargets>(a,0x160);check(gate::leaveOut<gate::drawInstanced>(a),"the new one");
    gate::own(0,0);a={};(void)gate::leaveOut<gate::setTargets>(a,0x160);
    check(!gate::leaveOut<gate::drawInstanced>(a) && !gate::leaveOut<gate::clearTarget>(a,0x160),"no panel any more");
    // Only one texture (brightness key): the second handle is zero and matches nothing.
    gate::own(0x200,0);(void)gate::leaveOut<gate::setTargets>(a,0);check(!gate::leaveOut<gate::drawInstanced>(a),"a list with no target");
    (void)gate::leaveOut<gate::setTargets>(a,0x200);check(gate::leaveOut<gate::drawInstanced>(a),"the single panel");
    gate::own(black,white);
    twoFrames();
    printf("%s\n",bad?"hud_replay_gate FAILED":"hud_replay_gate ok");
    return bad!=0;
}
