// src/eye_history.hpp: which pipelines draw a picture that is kept, and which texture it is.
#include "eye_history.hpp"
#include <cstdio>
namespace h=ac6::eyehistory;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}
int main(){
    // Names as the recorded frames have them, and the others of the family in the game's program.
    for(auto n:{"ScreenSpaceAO2_SeparatedReProj.ppo.pdb","ScreenSpaceAO2_ReProj.ppo.pdb","ScreenSpaceAO2_WithNormalReProj.ppo.pdb",
                "ScreenSpaceAO2_SeparatedReProjMotionTex.ppo.pdb","TempAA[StencilMask].ppo.pdb","TempAA.ppo.pdb","TempAAFirstFrame.ppo.pdb",
                "..\\..\\Dist\\GR\\WIN_D3D12_Pdb\\PostEffect\\TempAA.ppo.pdb","a/b/ScreenSpaceAO2_ReProj.ppo.pdb"}) check(h::writesHistory(n),n);
    for(auto n:{"","ScreenSpaceAO2_WithNormal.ppo.pdb","ScreenSpaceAO2_BilateralUpScale.ppo.pdb","Outline_TempAAResolvePS.ppo.pdb",
                "ToneMap_AdaptedLuminancePS.ppo.pdb","PointSampleColor1.ppo.pdb","CopyExternalAOTExtureReProj.ppo.pdb","TempAA\\Other.ppo.pdb"})
        check(!h::writesHistory(n),n);
    for(auto n:{"ToneMap_BrightPassTemporalPS.ppo.pdb","PostProcess/ToneMap_BrightPassTemporalPS.ppo.pdb"}) check(h::writesSecond(n) && !h::writesHistory(n),n);
    for(auto n:{"StencilAndMotionVectorPreprocess.ppo.pdb","..\\..\\..\\Dist\\FNR\\WIN_D3D12_Pdb\\PostProcess\\StencilAndMotionVectorPreprocess.ppo.pdb"})
        check(h::writesSecond(n) && h::writesHistory(n),n);        // both of its pictures
    for(auto n:{"","ToneMap_BrightPassPS.ppo.pdb","ToneMap_AdaptedLuminancePS.ppo.pdb","TempAA.ppo.pdb"}) check(!h::writesSecond(n),n);
    struct Handle{uint64_t ptr;} apart[]{{4096},{160}},none[]{{0},{0}};
    check(h::secondTarget(2,apart,false,32)==160,"two handles");
    check(h::secondTarget(2,apart,true,32)==4128,"a range from the first");
    check(!h::secondTarget(1,apart,false,32) && !h::secondTarget(0,apart,true,32) && !h::secondTarget(2,(Handle*)nullptr,false,32),"no second");
    check(!h::secondTarget(2,none,false,32) && !h::secondTarget(2,none,true,32) && !h::secondTarget(2,apart,true,0),"a null target, and a step that is not known yet");
    struct Desc{int Dimension;uint64_t Width;unsigned Height;unsigned short DepthOrArraySize;};
    const Desc glow{3,1280,720,1};
    check(h::together(glow,Desc{3,1280,720,1}),"two targets of one draw");
    check(!h::together(glow,Desc{3,2560,720,1}) && !h::together(glow,Desc{3,1280,1440,1}) && !h::together(glow,Desc{4,1280,720,1}) && !h::together(glow,Desc{3,1280,720,6}),"another picture under an old view");
    int p[40]{};
    h::Pipelines s;
    s.made(&p[0],false);s.made(nullptr,true);
    check(!s.has(&p[0]) && !s.has(nullptr),"none yet");
    s.made(&p[1],true);s.made(&p[1],true);s.made(&p[2],true);
    check(s.has(&p[1]) && s.has(&p[2]) && !s.has(&p[0]),"two");
    s.made(&p[1],false);
    check(!s.has(&p[1]) && s.has(&p[2]),"another pipeline made at the address of an old one");
    s.made(&p[3],true);
    check(s.has(&p[3]) && s.has(&p[2]),"its place is used again");
    for(int i=4;i<40;++i) s.made(&p[i],true);
    check(s.has(&p[2]) && s.has(&p[3]) && s.has(&p[17]) && !s.has(&p[39]),"full: the rest stay shared, nothing is lost");
    h::Views<int> v;int a{},b{};
    v.made(16,&a);v.made(48,&a);v.made(80,&b);
    check(v.find(16)==&a && v.find(48)==&a && v.find(80)==&b && !v.find(17),"views");
    v.made(16,&b);check(v.find(16)==&b,"a view made again");
    v.made(48,nullptr);check(!v.find(48),"a null view");
    v.made(48,&a);v.gone(&b);check(!v.find(16) && !v.find(80) && v.find(48)==&a,"a destroyed texture takes all its views with it");
    v.gone(&b);v.gone(nullptr);check(v.find(48)==&a,"one that had none");
    printf("%s\n",bad?"eye_history FAILED":"eye_history ok");
    return bad!=0;
}
