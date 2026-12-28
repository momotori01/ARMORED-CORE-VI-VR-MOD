// The emergency lamp of the dark cabin (src/night_lamp.hpp): its body and how steadily it burns. No GPU.
#include "night_lamp.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace ac6;
#define REQUIRE(c) do{if(!(c)){std::printf("line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)
int main(){
    const auto body=nightlamp::fixture();
    REQUIRE(!body.empty() && body.size()%3==0);
    const auto at=nightlamp::shines();
    float low[3]{9,9,9},high[3]{-9,-9,-9},glassLow[3]{9,9,9},glassHigh[3]{-9,-9,-9};
    size_t glass=0;
    for(size_t i=0;i<body.size();i+=3){
        const auto &a=body[i],&b=body[i+1],&c=body[i+2];
        REQUIRE(a.part==b.part && b.part==c.part);
        REQUIRE(a.part==float(nightlamp::metalPart) || a.part==float(nightlamp::lensPart));
        const float e[3]{b.pos.x-a.pos.x,b.pos.y-a.pos.y,b.pos.z-a.pos.z},f[3]{c.pos.x-a.pos.x,c.pos.y-a.pos.y,c.pos.z-a.pos.z};
        const float n[3]{e[1]*f[2]-e[2]*f[1],e[2]*f[0]-e[0]*f[2],e[0]*f[1]-e[1]*f[0]};
        const float area=std::sqrt(n[0]*n[0]+n[1]*n[1]+n[2]*n[2]);
        for(const auto* v:{&a,&b,&c}){
            const float length=std::sqrt(v->normal.x*v->normal.x+v->normal.y*v->normal.y+v->normal.z*v->normal.z);
            REQUIRE(std::abs(length-1)<1e-3f);
            // The cabin is drawn from both sides: only a normal along its own surface would be wrong.
            if(area>1e-9f) REQUIRE(std::abs(n[0]*v->normal.x+n[1]*v->normal.y+n[2]*v->normal.z)>.25f*area);
            const float p[3]{v->pos.x,v->pos.y,v->pos.z};
            const bool lens=v->part==float(nightlamp::lensPart);
            glass+=lens;
            for(int k=0;k<3;++k){
                REQUIRE(std::isfinite(p[k]));
                low[k]=(std::min)(low[k],p[k]);high[k]=(std::max)(high[k],p[k]);
                if(lens){glassLow[k]=(std::min)(glassLow[k],p[k]);glassHigh[k]=(std::max)(glassHigh[k],p[k]);}
            }
        }
    }
    REQUIRE(glass>0);
    // On the rim of the back wall, over the headrest with the seat at its highest, behind the pilot's head.
    REQUIRE(low[0]>-.14f && high[0]<.14f && low[1]>1.40f && high[1]<1.56f && low[2]>-.87f && high[2]<-.72f);
    // The light comes from inside the glass.
    REQUIRE(at.x>glassLow[0] && at.x<glassHigh[0] && at.y>glassLow[1] && at.y<glassHigh[1] && at.z>glassLow[2] && at.z<glassHigh[2]);
    // The shader has the same place and the same way out.
    const std::string text=nightlamp::shader;
    char place[80];
    std::snprintf(place,sizeof(place),"lampAt=float3(0,%.4f,-%.4f)",at.y,-at.z);
    std::string wanted=place;
    const auto zero=wanted.find("-0.");
    REQUIRE(zero!=std::string::npos);
    wanted.erase(zero+1,1);
    if(text.find(wanted)==std::string::npos){std::printf("%s\n",wanted.c_str());return 1;}
    // The head is between the eyes and behind them, and stays there while it looks around: its shadow must not swim.
    const nightlamp::P3 ahead=nightlamp::headOf({1,0,0},{0,1,0},{0,0,1},{-.032f,1.05f,-.28f});
    REQUIRE(std::abs(ahead.x)<1e-6f && std::abs(ahead.y-1.065f)<1e-6f && std::abs(ahead.z+.365f)<1e-6f);
    for(int i=-60;i<=60;i+=5){ // a turn about the neck, .10 below the eyes and .08 behind them
        const float s=std::sin(i*.0174533f),k=std::cos(i*.0174533f);
        const nightlamp::P3 r{k,0,-s},f{s,0,k},eye{f.x*.08f-r.x*.032f,1.05f,-.36f+f.z*.08f-r.z*.032f};
        const auto now=nightlamp::headOf(r,{0,1,0},f,eye);
        REQUIRE(std::abs(now.x-ahead.x)<.006f && std::abs(now.y-ahead.y)<1e-6f && std::abs(now.z-ahead.z)<.006f);
    }
    REQUIRE(text.find("float headSeen(float3 pos,float3 head)")!=std::string::npos);
    // A glove is never black in front of a lit panel: the way to the switches at the left is in the shadow of the stick.
    const auto hand=text.find("float handSeen(float seen){return lerp(");
    REQUIRE(hand!=std::string::npos);
    const float kept=float(std::atof(text.c_str()+hand+39));
    REQUIRE(kept>=.35f && kept<=.60f); // to be seen, and still darker than in the light
    // It breathes by a few percent and never jumps: neither eye nor the next picture may see a flicker.
    const XrTime start=940*1000000000LL; // over the end of its period
    float before=NightLamp::level(start),least=9,most=0;
    for(XrTime t=start;t<start+120*1000000000LL;t+=11111111){
        const float now=NightLamp::level(t);
        REQUIRE(now==NightLamp::level(t));
        REQUIRE(std::abs(now-before)<nightlamp::strength*.002f);
        least=(std::min)(least,now);most=(std::max)(most,now);before=now;
    }
    REQUIRE(least>nightlamp::strength*.96f && most<nightlamp::strength*1.04f && most-least>nightlamp::strength*.02f);
    std::printf("night lamp ok: %zu triangles\n",body.size()/3);
    return 0;
}
