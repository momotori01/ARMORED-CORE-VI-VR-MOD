#pragma once
// The stairs along the edges of the game's picture (AC6VR_SMAA): SMAA 1x, for each eye by itself.
//
// In a headset session the game's own antialiasing is off (tools/Graphics.cs), so nothing smooths the world. This runs in
// the blitter, between its copy of the game's picture and the draw that lays it out for the lens: before the cabin, the
// markers and the HUD, whose lines and letters stay as they are, and before the sharpening. Of one picture alone, so nothing
// can trail behind; a wire thinner than a pixel that the game has drawn as dots stays dots.
//
// With narrow_view.hpp the game draws fewer columns and its last pass stretches them to the full width, in between
// neighbours. An edge that stands upright is no longer an edge there, but a slope. So the columns are first taken back
// (Back): the stretching is known to the last digit, and what went into it can be solved for. The headset's picture is
// then drawn from the columns themselves, stretched once and not twice.
//
// Only what the lens can show is worked on: the box around it, from the eye's own warp.
//
// The three passes (edges, weights, blending) are SMAA's, and so are the two sets of patterns behind the table of areas:
//
//   Copyright (C) 2013 Jorge Jimenez (jorge@iryoku.com)
//   Copyright (C) 2013 Jose I. Echevarria (joseignacioechevarria@gmail.com)
//   Copyright (C) 2013 Belen Masia (bmasia@unizar.es)
//   Copyright (C) 2013 Fernando Navarro (fernandn@microsoft.com)
//   Copyright (C) 2013 Diego Gutierrez (diegog@unizar.es)
//
//   Permission is hereby granted, free of charge, to any person obtaining a copy this software and associated documentation
//   files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use,
//   copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom
//   the Software is furnished to do so, subject to the following conditions:
//
//   The above copyright notice and this permission notice shall be included in all copies or substantial portions of the
//   Software. As clarification, there is no requirement that the copyright notice and permission be included in binary
//   distributions of the Software.
//
//   THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE
//   WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR
//   COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR
//   OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
//
// Changed here: the areas are worked out at the start, from the lines themselves, instead of being read from a picture; the
// ends of a search are told from the bits of the last sample, without the second picture; the blending is done in light, not
// in stored values; no subpixel offsets, no prediction, no earlier frame.
//
//   AC6VR_SMAA=0   off     =1 on     =1a four seconds off, four on     =s34 on while the third or fourth set of AC6VR_QUALITY is
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <future>
#include <string>
#include <string_view>
#include <vector>
#include "log.h"
#include "shader_cache.hpp"

namespace ac6::smaa {
// ---- the choice ------------------------------------------------------------------------------------------------------------
struct Choice {
    static constexpr uint64_t kTurn=4000;   // milliseconds, as in game_quality.hpp
    bool wanted{},turns{};
    unsigned sets{};                        // of AC6VR_QUALITY, a bit for each, 1 to 9; none: whatever the game draws with
    static Choice parse(std::wstring_view s) noexcept {
        Choice c;
        if(s==L"1") c.wanted=true;
        else if(s==L"1a") c.wanted=c.turns=true;
        else if(s.size()>1 && s[0]==L's' && s.find_first_not_of(L"123456789",1)==s.npos){
            c.wanted=true;
            for(wchar_t d:s.substr(1)) c.sets|=1u<<(d-L'0');
        }
        return c;
    }
    static const Choice& own() {
        static const Choice c=[]{
            wchar_t v[8]{};
            const auto n=GetEnvironmentVariableW(L"AC6VR_SMAA",v,8);
            return n && n<8?parse({v,n}):Choice{};
        }();
        return c;
    }
    // quality: the set that the game draws with now.
    [[nodiscard]] bool now(uint64_t milliseconds,int quality) const noexcept {
        return wanted && !(turns && !(milliseconds/kTurn%2)) && (!sets || (quality>0 && quality<10 && sets>>quality&1));
    }
};
// In and out while the game runs, from any thread. What it needs is made the first time that it is in.
inline std::atomic<bool> on{Choice::own().wanted};
// AC6VR_SMAA=1a or sN: by the clock, whatever `on` says; these are for the runs that compare.
[[nodiscard]] inline bool now(uint64_t milliseconds,int quality) noexcept {
    const auto& c=Choice::own();
    return c.turns || c.sets?c.now(milliseconds,quality):on.load(std::memory_order_relaxed);
}

// ---- the areas -------------------------------------------------------------------------------------------------------------
// What a pixel beside an edge gets of the other side, by how far the edge goes on to both sides and how it ends there.
// Left half of the picture: level and upright edges, 5x5 kinds of ends with 16x16 lengths, whose squares they stand for.
// Right half: slanting ones, 4x4 kinds of ends with 20x20 lengths.
namespace area {
struct Two { double a{},b{}; };
struct Dot { double x{},y{}; };
inline constexpr int kLevel=16,kSlant=20,kWidth=160,kHeight=80;
inline Two operator+(Two p,Two q) noexcept { return {p.a+q.a,p.b+q.b}; }
inline Two half(Two p) noexcept { return {p.a/2,p.b/2}; }

// Between the line and the edge (y 0), over the pixel at..at+1: below, above.
inline Two under(Dot p,Dot q,double at) noexcept {
    const double dx=q.x-p.x,dy=q.y-p.y,end=at+1;
    if(!((at>=p.x && at<q.x) || (end>p.x && end<=q.x))) return {};
    const double y1=p.y+dy*(at-p.x)/dx,y2=p.y+dy*(end-p.x)/dx;
    if(std::signbit(y1)==std::signbit(y2) || std::abs(y1)<1e-4 || std::abs(y2)<1e-4){
        const double a=(y1+y2)/2;
        return a<0?Two{-a,0}:Two{0,a};
    }
    const double x=-p.y*dx/dy+p.x,part=x-std::floor(x);
    const double a1=x>p.x?y1*part/2:0,a2=x<q.x?y2*(1-part)/2:0;
    return (std::abs(a1)>std::abs(a2)?a1:-a2)<0?Two{std::abs(a1),std::abs(a2)}:Two{std::abs(a2),std::abs(a1)};
}
// A short edge with both ends on one side is a dent, not a slope: rounder than the lines would make it.
inline Two dent(double d,Two t) noexcept {
    const double p=std::clamp(d/32,0.,1.);
    const auto f=[&](double v){return std::lerp(std::sqrt(v*2)/2,v,p);};
    return {f(t.a),f(t.b)};
}
// ends: 1 left below, 2 right below, 4 left above, 8 right above.
inline Two level(int ends,double left,double right) noexcept {
    const double d=left+right+1,up=.5,down=-.5;
    const Dot middle{d/2,0};
    const auto from=[&](double y){return under({0,y},middle,left);};
    const auto to=[&](double y){return under(middle,{d,y},left);};
    const auto over=[&](double y,double z){return under({0,y},{d,z},left);};
    switch(ends){
    case 1: return left<=right?from(down):Two{};
    case 2: return left>=right?to(down):Two{};
    case 3: return dent(d,from(down))+dent(d,to(down));
    case 4: return left<=right?from(up):Two{};
    case 6: case 7: case 14: return over(up,down);
    case 8: return left>=right?to(up):Two{};
    case 9: case 11: case 13: return over(down,up);
    case 12: return dent(d,from(up))+dent(d,to(up));
    default: return {};                     // nothing at either end, or a wall across
    }
}
// How much of the pixel from (x,y) lies on the right hand of the line.
inline double beside(Dot p,Dot q,double x,double y) noexcept {
    if(p.x==q.x && p.y==q.y) return 1;
    const Dot m{(p.x+q.x)/2,(p.y+q.y)/2};
    const double a=q.y-p.y,b=p.x-q.x;
    const Dot corner[4]{{x,y},{x+1,y},{x+1,y+1},{x,y+1}};
    Dot kept[8];
    int n=0;
    for(int i=0;i<4;++i){
        const Dot u=corner[i],v=corner[(i+1)%4];
        const double s=a*(u.x-m.x)+b*(u.y-m.y),t=a*(v.x-m.x)+b*(v.y-m.y);
        if(s>=0) kept[n++]=u;
        if((s>0 && t<0) || (s<0 && t>0)) kept[n++]={u.x+(v.x-u.x)*s/(s-t),u.y+(v.y-u.y)*s/(s-t)};
    }
    double sum=0;
    for(int i=0;i<n;++i) sum+=kept[i].x*kept[(i+1)%n].y-kept[(i+1)%n].x*kept[i].y;
    return std::abs(sum)/2;
}
// ends as above. The line may leave the last step by its middle, its top or its foot; where that is not known, the mean of two.
inline Two slant(int ends,double left,double right) noexcept {
    const double d=left+right+1;
    const auto line=[&](double x,double y,double u,double v){
        const Dot p{x,y},q{u+d,v+d};
        return Two{1-beside(p,q,1+left,left),beside(p,q,1+left,1+left)};
    };
    const auto mean=[](Two p,Two q){return half(p+q);};
    switch(ends){
    case 0:  return mean(line(1,1,1,1),line(1,0,1,0));
    case 1:  return mean(line(1,0,0,0),line(1,0,1,0));
    case 2:  return mean(line(0,0,1,0),line(1,0,1,0));
    case 3:  return line(1,0,1,0);
    case 4:  return mean(line(1,1,0,0),line(1,1,1,0));
    case 5:  return mean(line(1,1,0,0),line(1,0,1,0));
    case 6:  return line(1,1,1,0);
    case 7:  return mean(line(1,1,1,0),line(1,0,1,0));
    case 8:  return mean(line(0,0,1,1),line(1,0,1,1));
    case 9:  return line(1,0,1,1);
    case 10: return mean(line(0,0,1,1),line(1,0,1,0));
    case 11: return mean(line(1,0,1,1),line(1,0,1,0));
    case 12: return line(1,1,1,1);
    case 13: return mean(line(1,1,1,1),line(1,0,1,1));
    case 14: return mean(line(1,1,1,1),line(1,1,1,0));
    default: return mean(line(1,1,1,1),line(1,0,1,0));
    }
}
inline std::vector<uint8_t> table() {
    std::vector<uint8_t> t(size_t(kWidth)*kHeight*2);
    const auto put=[&](int x,int y,Two v){
        const auto byte=[](double f){return uint8_t(std::clamp(f,0.,1.)*255+.5);};
        uint8_t* at=t.data()+(size_t(y)*kWidth+x)*2;
        at[0]=byte(v.a);at[1]=byte(v.b);
    };
    for(int ends=0;ends<16;++ends){
        // As the bilinear samples tell them: a quarter for above, three for below.
        const int l=(ends&1?3:0)+(ends&4?1:0),r=(ends&2?3:0)+(ends&8?1:0);
        for(int y=0;y<kLevel;++y) for(int x=0;x<kLevel;++x) put(l*kLevel+x,r*kLevel+y,level(ends,x*x,y*y));
        const int u=(ends&1?1:0)+(ends&4?2:0),v=(ends&8?1:0)+(ends&2?2:0);
        for(int y=0;y<kSlant;++y) for(int x=0;x<kSlant;++x) put(kWidth/2+u*kSlant+x,v*kSlant+y,slant(ends,x,y));
    }
    return t;
}
} // namespace area

// ---- the columns before they were stretched --------------------------------------------------------------------------------
// `columns` of 80 were stretched to all of them. Every column of the wide picture is a mean of two neighbours; the eight around a
// column that went in tell what it was. Least squares, held back a little: ten bits of a value are not many.
namespace back {
inline constexpr int kSteps=80,kTaps=8,kBefore=3;
// Up to here they come back (off by .02 at most). With 73 of 80 and more, some of the wide columns are nearly the plain mean of two over
// a stretch longer than the eight, and nothing tells the two apart; the wide picture is then smoothed as it is.
inline constexpr int kMost=72;
using Row=std::array<float,kTaps>;
inline Row row(int columns,int i) {
    const auto base=[&]{return ((2*i+1)*kSteps-columns)/(2*columns)-kBefore;}();
    double a[kTaps][kTaps+4]{};         // what each of the eight has of the columns around i
    const int first=i-kBefore*columns/kSteps-2;
    for(int k=0;k<kTaps;++k){
        const double s=(base+k+.5)*columns/kSteps-.5,f=s-std::floor(s);
        const int n=int(std::floor(s))-first;
        if(n>=0 && n<kTaps+4) a[k][n]+=1-f;
        if(n+1>=0 && n+1<kTaps+4) a[k][n+1]+=f;
    }
    double m[kTaps][kTaps+1]{};
    for(int j=0;j<kTaps;++j){
        for(int k=0;k<kTaps;++k) for(int n=0;n<kTaps+4;++n) m[j][k]+=a[j][n]*a[k][n];
        m[j][j]+=1e-3;
        m[j][kTaps]=a[j][i-first];
    }
    for(int j=0;j<kTaps;++j){
        int p=j;
        for(int k=j+1;k<kTaps;++k) if(std::abs(m[k][j])>std::abs(m[p][j])) p=k;
        std::swap(m[j],m[p]);
        for(int k=0;k<kTaps;++k) if(k!=j){
            const double f=m[k][j]/m[j][j];
            for(int n=j;n<=kTaps;++n) m[k][n]-=f*m[j][n];
        }
    }
    double sum=0;
    for(int j=0;j<kTaps;++j) sum+=m[j][kTaps]/m[j][j];
    Row out;
    for(int j=0;j<kTaps;++j) out[j]=float(m[j][kTaps]/m[j][j]/sum);
    return out;
}
inline std::array<Row,kSteps> rows(int columns) {
    std::array<Row,kSteps> all{};
    for(int i=0;i<columns;++i) all[i]=row(columns,i);
    return all;
}
} // namespace back

// ---- the shaders -----------------------------------------------------------------------------------------------------------
inline constexpr char kShader[]=R"hlsl(
Texture2D<float4> picture : register(t0);
Texture2D<float2> edgeTex : register(t1);
Texture2D<float2> areaTex : register(t2);
Texture2D<float4> weightTex : register(t3);
SamplerState smooth_ : register(s0);
cbuffer Size : register(b0) { float4 rt; int2 last; int columns; float threshold; };  // rt: 1/size, size of the textures
cbuffer Taps : register(b1) { float4 taps[160]; };

float4 vs(uint id : SV_VertexID) : SV_Position {
    float2 t=float2((id<<1)&2,id&2);
    return float4(t.x*2-1,1-t.y*2,0,1);
}
float3 at(int2 p){ return picture.Load(int3(clamp(p,0,last),0)).rgb; }

float4 backPS(float4 pos : SV_Position) : SV_Target {
    int2 p=int2(pos.xy);
    int i=min(p.x,columns*(int)rt.z/80-1);
    int base=((2*i+1)*80-columns)/(2*columns)-3;
    uint row=(uint)i%(uint)columns;
    float3 c=0;
    [unroll] for(uint k=0;k<8;++k) c+=taps[row*2+k/4][k%4]*at(int2(base+(int)k,p.y));
    return float4(saturate(c),1);
}

float bright(int2 p){ return dot(at(p),float3(.2126,.7152,.0722)); }
float2 edgesPS(float4 pos : SV_Position) : SV_Target {
    int2 p=int2(pos.xy);
    float l=bright(p),left=bright(p-int2(1,0)),top=bright(p-int2(0,1));
    float2 delta=abs(l-float2(left,top));
    float2 edges=step(threshold,delta);
    if(edges.x+edges.y==0) discard;
    float2 most=max(delta,abs(l-float2(bright(p+int2(1,0)),bright(p+int2(0,1)))));
    most=max(most,abs(float2(left,top)-float2(bright(p-int2(2,0)),bright(p-int2(0,2)))));
    // A weak edge beside one more than twice as strong is not seen.
    return edges*step(max(most.x,most.y),2*delta);
}

static const int kSteps=32,kSlant=16;
float2 edge(float2 uv){ return edgeTex.SampleLevel(smooth_,uv,0); }
float2 edge(float2 uv,int2 by){ return edgeTex.SampleLevel(smooth_,uv+by*rt.xy,0); }

// Two edges in one bilinear sample a quarter aside: .25 or 1 for the red one, .75 or 1 for the green.
float2 apart(float2 e){ e.r=e.r*abs(5*e.r-3.75); return round(e); }
float4 apart(float4 e){ e.rb=e.rb*abs(5*e.rb-3.75); return round(e); }

float2 slant1(float2 uv,float2 dir,out float2 e){
    float2 n=float2(-1,1);
    e=0;
    [loop] while(n.x<kSlant-1 && n.y>.9){ uv+=dir*rt.xy; n.x+=1; e=edge(uv); n.y=dot(e,.5); }
    return n;
}
float2 slant2(float2 uv,float2 dir,out float2 e){
    float2 n=float2(-1,1);
    uv.x+=.25*rt.x;
    e=0;
    [loop] while(n.x<kSlant-1 && n.y>.9){ uv+=dir*rt.xy; n.x+=1; e=apart(edge(uv)); n.y=dot(e,.5); }
    return n;
}
static const float2 kArea=1/float2(160,80);
float2 slantArea(float2 d,float2 e){
    return areaTex.SampleLevel(smooth_,(20*e+d+.5)*kArea+float2(.5,0),0);
}
float2 levelArea(float2 d,float e1,float e2){
    return areaTex.SampleLevel(smooth_,(16*round(4*float2(e1,e2))+d+.5)*kArea,0);
}
float2 slanting(float2 uv,float2 e){
    float2 w=0,end;
    float4 d=0;
    if(e.r>0){ d.xz=slant1(uv,float2(-1,1),end); d.x+=end.y>.9; }
    d.yw=slant1(uv,float2(1,-1),end);
    [branch] if(d.x+d.y>2){
        float4 at_=float4(-d.x+.25,d.x,d.y,-d.y-.25)*rt.xyxy+uv.xyxy,c;
        c.xy=edge(at_.xy,int2(-1,0));
        c.zw=edge(at_.zw,int2(1,0));
        c.yxwz=apart(c.xyzw);
        float2 cc=2*c.xz+c.yw;
        cc=d.zw>=.9?0:cc;                   // the end was not reached
        w+=slantArea(d.xy,cc);
    }
    d.xz=slant2(uv,float2(-1,-1),end);
    d.yw=0;
    if(edge(uv,int2(1,0)).r>0){ d.yw=slant2(uv,float2(1,1),end); d.y+=end.y>.9; }
    [branch] if(d.x+d.y>2){
        float4 at_=float4(-d.x,-d.x,d.y,d.y)*rt.xyxy+uv.xyxy,c;
        c.x=edge(at_.xy,int2(-1,0)).g;
        c.y=edge(at_.xy,int2(0,-1)).r;
        c.zw=edge(at_.zw,int2(1,0)).gr;
        float2 cc=2*c.xz+c.yw;
        cc=d.zw>=.9?0:cc;
        w+=slantArea(d.xy,cc).gr;
    }
    return w;
}
// The last sample of a search holds four edges, as 1, 3, 7 and 21 parts of 32. How many of its two pixels still belong to the edge.
bool4 four(float v){
    int n=(int)round(v*32);
    bool4 b;
    b.w=n>=21; n-=b.w?21:0;
    b.z=n>=7;  n-=b.z?7:0;
    b.y=n>=3;  n-=b.y?3:0;
    b.x=n>=1;
    return b;
}
float beyond(float2 e,bool forward){        // e: across, along
    bool4 a=four(e.x),l=four(e.y);
    if(forward) return l.w && !a.y && !a.w ? (l.z && !a.x && !a.z ? 2 : 1) : 0;
    return l.w ? (l.z && !a.y && !a.w ? 2 : 1) : 0;
}
float2 along(float2 uv,float2 dir,float end,bool upright,bool forward){
    float2 e=float2(0,1);                   // across, along
    float s=forward?1:-1;
    [loop] while(s*(end-(upright?uv.y:uv.x))>0 && e.y>.8281 && e.x==0){
        float2 v=edge(uv);
        e=upright?v.gr:v.rg;
        uv+=2*s*dir*rt.xy;
    }
    return uv-s*dir*rt.xy*(3.25-beyond(e,forward));
}
static const float kCorner=.25;             // how much of a corner is rounded off
float2 corners(float2 w,float2 d,float4 e){ // e: at the left and the right end, near side then far side
    float2 lr=step(d.xy,d.yx);
    float2 r=(1-kCorner)*lr/(lr.x+lr.y);
    return w*saturate(float2(1-r.x*e.x-r.y*e.y,1-r.x*e.z-r.y*e.w));
}
float4 weightsPS(float4 pos : SV_Position) : SV_Target {
    float2 uv=pos.xy*rt.xy,e=edgeTex.Load(int3(pos.xy,0));
    float4 w=0;
    [branch] if(e.g>0){                     // above this pixel
        w.rg=slanting(uv,e);
        [branch] if(w.r==-w.g){
            float2 q=uv+float2(-.25,-.125)*rt.xy,r=uv+float2(1.25,-.125)*rt.xy;
            float3 c;
            c.x=along(q,float2(1,0),q.x-2*kSteps*rt.x,false,false).x;
            c.y=uv.y-.25*rt.y;
            c.z=along(r,float2(1,0),r.x+2*kSteps*rt.x,false,true).x;
            float2 d=abs(round(rt.zz*c.xz-pos.xx));
            w.rg=levelArea(sqrt(d),edge(c.xy).r,edge(c.zy,int2(1,0)).r);
            w.rg=corners(w.rg,d,float4(edge(float2(c.x,uv.y),int2(0,1)).r,edge(float2(c.z,uv.y),int2(1,1)).r,
                                       edge(float2(c.x,uv.y),int2(0,-2)).r,edge(float2(c.z,uv.y),int2(1,-2)).r));
        } else e.r=0;
    }
    [branch] if(e.r>0){                     // left of it
        float2 q=uv+float2(-.125,-.25)*rt.xy,r=uv+float2(-.125,1.25)*rt.xy;
        float3 c;
        c.y=along(q,float2(0,1),q.y-2*kSteps*rt.y,true,false).y;
        c.x=uv.x-.25*rt.x;
        c.z=along(r,float2(0,1),r.y+2*kSteps*rt.y,true,true).y;
        float2 d=abs(round(rt.ww*c.yz-pos.yy));
        w.ba=levelArea(sqrt(d),edge(c.xy).g,edge(c.xz,int2(0,1)).g);
        w.ba=corners(w.ba,d,float4(edge(float2(uv.x,c.y),int2(1,0)).g,edge(float2(uv.x,c.z),int2(1,1)).g,
                                   edge(float2(uv.x,c.y),int2(-2,0)).g,edge(float2(uv.x,c.z),int2(-2,1)).g));
    }
    return w;
}

float3 light(float3 c){ return lerp(pow(max(c+.055,1e-5)/1.055,2.4),c/12.92,step(c,.04045)); }
float3 stored(float3 c){ return lerp(1.055*pow(max(c,1e-7),1/2.4)-.055,c*12.92,step(c,.0031308)); }
float4 blendPS(float4 pos : SV_Position) : SV_Target {
    int2 p=int2(pos.xy);
    float4 a;
    a.x=weightTex.Load(int3(min(p+int2(1,0),last),0)).a;
    a.y=weightTex.Load(int3(min(p+int2(0,1),last),0)).g;
    a.wz=weightTex.Load(int3(p,0)).xz;
    float3 c=at(p);
    [branch] if(dot(a,1)<1e-5) return float4(c,1);
    bool side=max(a.x,a.z)>max(a.y,a.w);
    float2 w=side?a.xz:a.yw;
    int2 by=side?int2(1,0):int2(0,1);
    float3 m=light(c);
    float3 r=(w.x*lerp(m,light(at(p+by)),w.x)+w.y*lerp(m,light(at(p-by)),w.y))/(w.x+w.y);
    return float4(stored(r),1);
}
)hlsl";

// ---- the passes -----------------------------------------------------------------------------------------------------------
struct Box { LONG left{},top{},right{},bottom{}; };
// The part of a picture of w by h that the lens shows (Eye::warp: u and v times z over the headset's picture), and `more` around it.
inline Box seen(const float* warp,uint32_t w,uint32_t h,int more) noexcept {
    const Box all{0,0,LONG(w),LONG(h)};
    if(!warp) return all;
    float lo[2]{1,1},hi[2]{0,0};
    for(int k=0;k<4;++k){
        const float x=float(k&1),y=float(k>>1),z=warp[2]+x*warp[6]+y*warp[10];
        if(!(z>1e-5f)) return all;
        for(int i=0;i<2;++i){
            const float v=(warp[i]+x*warp[4+i]+y*warp[8+i])/z;
            if(!std::isfinite(v)) return all;
            lo[i]=std::min(lo[i],v);hi[i]=std::max(hi[i],v);
        }
    }
    const auto down=[&](float v,uint32_t n){return LONG(std::clamp(std::floor(v*n)-more,0.f,float(n)));};
    const auto up=[&](float v,uint32_t n){return LONG(std::clamp(std::ceil(v*n)+more,0.f,float(n)));};
    const Box b{down(lo[0],w),down(lo[1],h),up(hi[0],w),up(hi[1],h)};
    return b.right>b.left && b.bottom>b.top?b:all;
}

// What the headset's picture is drawn from instead of the game's.
struct Smoothed { ID3D12Resource* picture{}; DXGI_FORMAT format{}; std::array<float,12> warp{}; };

class Pass {
    template<class T> using Com=Microsoft::WRL::ComPtr<T>;
    static constexpr int kSlots=3,kViews=4,kStages=4;           // slots: Dx12Blitter::kRing
    enum { Native,Edges,Weights,Smooth,kTargets };
    ID3D12Device* dev{};
    Com<ID3D12RootSignature> root;
    std::array<Com<ID3D12PipelineState>,kStages> pso;
    Com<ID3D12DescriptorHeap> views,targets;
    std::array<Com<ID3D12Resource>,kTargets> tex;
    Com<ID3D12Resource> areas,areasUpload,taps;
    unsigned char* tapsAt{};
    std::array<int,kSlots> tapsFor{};
    bool areasReady{},failed{};
    UINT viewStep{},targetStep{};
    uint32_t width{},height{};
    DXGI_FORMAT format{};
    // The textures of a picture of another size, until the GPU is through with them: every slot has come round again by then.
    std::vector<std::pair<int,Com<IUnknown>>> old;
    // The compiler works beside the game: until it is through, the pictures are drawn as before.
    struct Code { Com<ID3DBlob> vs; std::array<Com<ID3DBlob>,kStages> ps; std::string error; };
    std::future<Code> work;
    Code code;
    // How long it takes: two stamps a slot, read when the slot comes round.
    Com<ID3D12QueryHeap> stamps;
    Com<ID3D12Resource> stampsBack;
    std::array<int,kSlots> stampEye{-1,-1,-1};
    double tick{};
    std::array<double,2> sum{};
    std::array<unsigned,2> count{};

    static D3D12_RESOURCE_BARRIER change(ID3D12Resource* r,D3D12_RESOURCE_STATES a,D3D12_RESOURCE_STATES b) noexcept {
        D3D12_RESOURCE_BARRIER x{};
        x.Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,a,b};
        return x;
    }
    static DXGI_FORMAT readable(DXGI_FORMAT f) noexcept {
        switch(f){
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        default: return f;
        }
    }
    Com<ID3D12Resource> buffer(D3D12_HEAP_TYPE type,UINT64 bytes,D3D12_RESOURCE_STATES state) const {
        D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        d.Width=bytes;d.Height=d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;
        d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        Com<ID3D12Resource> r;
        dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,nullptr,IID_PPV_ARGS(&r));
        return r;
    }
    Com<ID3D12Resource> texture(uint32_t w,uint32_t h,DXGI_FORMAT f,bool target,D3D12_RESOURCE_STATES state) const {
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC d{};
        d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width=w;d.Height=h;d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Format=f;
        if(target) d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        const D3D12_CLEAR_VALUE none{f,{}};
        Com<ID3D12Resource> r;
        dev->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,state,target?&none:nullptr,IID_PPV_ARGS(&r));
        return r;
    }
    static Code compile() {
        static constexpr const char* kEntry[kStages]{"backPS","edgesPS","weightsPS","blendPS"};
        Code c;
        const auto one=[&](const char* entry,const char* target,Com<ID3DBlob>& to){
            Com<ID3DBlob> error;
            if(SUCCEEDED(shadercache::compile(kShader,sizeof(kShader)-1,"smaa",entry,target,0,&to,&error))) return;
            to.Reset();
            c.error=error?static_cast<const char*>(error->GetBufferPointer()):entry;
        };
        one("vs","vs_5_0",c.vs);
        for(int i=0;i<kStages;++i) one(kEntry[i],"ps_5_0",c.ps[i]);
        return c;
    }
    bool pipelines(DXGI_FORMAT out) {
        const DXGI_FORMAT to[kStages]{out,DXGI_FORMAT_R8G8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM,out};
        for(int i=0;i<kStages;++i){
            D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
            d.pRootSignature=root.Get();
            d.VS={code.vs->GetBufferPointer(),code.vs->GetBufferSize()};
            d.PS={code.ps[i]->GetBufferPointer(),code.ps[i]->GetBufferSize()};
            d.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
            d.SampleMask=UINT_MAX;
            d.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;
            d.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
            d.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            d.NumRenderTargets=1;d.RTVFormats[0]=to[i];d.SampleDesc.Count=1;
            if(pso[i]) old.emplace_back(kSlots+1,std::move(pso[i]));
            if(FAILED(dev->CreateGraphicsPipelineState(&d,IID_PPV_ARGS(&pso[i])))) return say(nullptr);
        }
        return true;
    }
    static bool say(ID3DBlob* error) {
        LOGE("SMAA: no pipeline: %s",error?static_cast<const char*>(error->GetBufferPointer()):"-");
        return false;
    }
    bool create() {
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,kViews,0,0,0};
        D3D12_ROOT_PARAMETER p[3]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        p[0].DescriptorTable={1,&range};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        p[1].Constants={0,0,8};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_CBV;
        p[2].Descriptor={1,0};
        for(auto& x:p) x.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        const D3D12_ROOT_SIGNATURE_DESC rs{3,p,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Com<ID3DBlob> blob,error;
        if(FAILED(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&blob,&error)) ||
           FAILED(dev->CreateRootSignature(0,blob->GetBufferPointer(),blob->GetBufferSize(),IID_PPV_ARGS(&root)))) return say(error.Get());
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,kSlots*2*kViews,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
        if(FAILED(dev->CreateDescriptorHeap(&h,IID_PPV_ARGS(&views)))) return false;
        h={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,kTargets,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
        if(FAILED(dev->CreateDescriptorHeap(&h,IID_PPV_ARGS(&targets)))) return false;
        viewStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        targetStep=dev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        areas=texture(area::kWidth,area::kHeight,DXGI_FORMAT_R8G8_UNORM,false,D3D12_RESOURCE_STATE_COPY_DEST);
        areasUpload=buffer(D3D12_HEAP_TYPE_UPLOAD,512*area::kHeight,D3D12_RESOURCE_STATE_GENERIC_READ);
        taps=buffer(D3D12_HEAP_TYPE_UPLOAD,kTapBytes*kSlots,D3D12_RESOURCE_STATE_GENERIC_READ);
        if(!areas || !areasUpload || !taps) return false;
        unsigned char* to{};
        const D3D12_RANGE nothing{};
        if(FAILED(areasUpload->Map(0,&nothing,reinterpret_cast<void**>(&to)))) return false;
        const auto t=area::table();
        for(int y=0;y<area::kHeight;++y) std::memcpy(to+512*y,t.data()+size_t(y)*area::kWidth*2,area::kWidth*2);
        areasUpload->Unmap(0,nullptr);
        if(FAILED(taps->Map(0,&nothing,reinterpret_cast<void**>(&tapsAt)))) return false;
        const D3D12_QUERY_HEAP_DESC q{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,kSlots*2,0};
        if(SUCCEEDED(dev->CreateQueryHeap(&q,IID_PPV_ARGS(&stamps)))) stampsBack=buffer(D3D12_HEAP_TYPE_READBACK,kSlots*16,D3D12_RESOURCE_STATE_COPY_DEST);
        return true;
    }
    static constexpr UINT64 kTapBytes=2560;      // 80 rows of eight, and a multiple of 256
    static_assert(kTapBytes==sizeof(std::array<back::Row,back::kSteps>) && kTapBytes%256==0);
    bool size(const D3D12_RESOURCE_DESC& d) {
        const auto f=readable(d.Format);
        if(tex[Smooth] && width==d.Width && height==d.Height && format==f) return true;
        for(auto& t:tex) if(t) old.emplace_back(kSlots+1,std::move(t));
        if(format!=f && !pipelines(f)) return false;
        width=uint32_t(d.Width);height=d.Height;format=f;
        const DXGI_FORMAT form[kTargets]{f,DXGI_FORMAT_R8G8_UNORM,DXGI_FORMAT_R8G8B8A8_UNORM,f};
        auto at=targets->GetCPUDescriptorHandleForHeapStart();
        for(int i=0;i<kTargets;++i,at.ptr+=targetStep){
            tex[i]=texture(width,height,form[i],true,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            if(!tex[i]) return false;
            dev->CreateRenderTargetView(tex[i].Get(),nullptr,at);
        }
        LOGI("SMAA: ready for %ux%u, format %u",width,height,unsigned(f));
        return true;
    }
    void readStamps(int slot) {
        const int eye=std::exchange(stampEye[slot],-1);
        if(eye<0 || !stampsBack || !(tick>0)) return;
        const D3D12_RANGE r{SIZE_T(slot)*16,SIZE_T(slot)*16+16},none{};
        void* p{};
        if(FAILED(stampsBack->Map(0,&r,&p))) return;
        uint64_t t[2];
        std::memcpy(t,static_cast<char*>(p)+slot*16,16);
        stampsBack->Unmap(0,&none);
        if(t[1]<t[0]) return;
        sum[eye]+=double(t[1]-t[0])*tick;++count[eye];
    }
public:
    // Asked before the first eye of a pair, so that both are drawn alike. The first time it sets the compiler to work.
    bool ready() {
        using namespace std::chrono_literals;
        if(failed) return false;
        if(code.vs) return true;
        if(!work.valid()) work=std::async(std::launch::async,compile);
        if(work.wait_for(0s)!=std::future_status::ready) return false;
        code=work.get();
        failed=!code.error.empty();
        if(failed) LOGE("SMAA: %s",code.error.c_str());
        return !failed;
    }
    // On the blitter's list, its slot free again. The game's picture is readable for pixel shaders and stays so. columns: of 80,
    // that the game has drawn. Changes heaps, root signature, targets: the blitter sets its own behind it. Empty: draw as before.
    Smoothed record(ID3D12Device* d,ID3D12CommandQueue* queue,ID3D12GraphicsCommandList* l,ID3D12Resource* source,int slot,int eye,
                    int columns,const float* warp,float threshold=.05f) {
        if(failed || !code.vs || !d || !l || !source || slot<0 || slot>=kSlots) return {};
        if(dev!=d){
            if(dev){
                auto kept=std::move(code);
                release();
                code=std::move(kept);
            }
            dev=d;
            if(!create()){failed=true;return {};}
            uint64_t hz{};
            if(queue && SUCCEEDED(queue->GetTimestampFrequency(&hz)) && hz) tick=1000./double(hz);
        }
        std::erase_if(old,[](auto& o){return --o.first<=0;});
        if(!size(source->GetDesc())){failed=true;return {};}
        readStamps(slot);
        const bool fewer=columns>=16 && columns<=back::kMost && width%back::kSteps==0;
        const uint32_t used=fewer?width/back::kSteps*columns:width;
        if(stamps && stampsBack) l->EndQuery(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,UINT(slot*2));
        if(!areasReady){
            D3D12_TEXTURE_COPY_LOCATION to{areas.Get(),D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,{}},from{areasUpload.Get(),D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,{}};
            from.PlacedFootprint={0,{DXGI_FORMAT_R8G8_UNORM,area::kWidth,area::kHeight,1,512}};
            l->CopyTextureRegion(&to,0,0,0,&from,nullptr);
            const auto b=change(areas.Get(),D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            l->ResourceBarrier(1,&b);
            areasReady=true;
        }
        if(fewer && std::exchange(tapsFor[slot],columns)!=columns){
            const auto rows=back::rows(columns);
            std::memcpy(tapsAt+kTapBytes*slot,rows.data(),kTapBytes);
        }
        auto cpu=views->GetCPUDescriptorHandleForHeapStart();
        auto gpu=views->GetGPUDescriptorHandleForHeapStart();
        cpu.ptr+=SIZE_T(slot)*2*kViews*viewStep;
        gpu.ptr+=UINT64(slot)*2*kViews*viewStep;
        const auto view=[&](ID3D12Resource* r,DXGI_FORMAT f){
            D3D12_SHADER_RESOURCE_VIEW_DESC s{f,D3D12_SRV_DIMENSION_TEXTURE2D,D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,{}};
            s.Texture2D.MipLevels=1;
            dev->CreateShaderResourceView(r,&s,cpu);
            cpu.ptr+=viewStep;
        };
        for(auto* first:{source,fewer?tex[Native].Get():source}){
            view(first,format);
            view(tex[Edges].Get(),DXGI_FORMAT_R8G8_UNORM);
            view(areas.Get(),DXGI_FORMAT_R8G8_UNORM);
            view(tex[Weights].Get(),DXGI_FORMAT_R8G8B8A8_UNORM);
        }
        ID3D12DescriptorHeap* heaps[]{views.Get()};
        l->SetDescriptorHeaps(1,heaps);
        l->SetGraphicsRootSignature(root.Get());
        const struct { float rt[4]; int last[2]; int columns; float threshold; } k{{1.f/width,1.f/height,float(width),float(height)},
            {int(width)-1,int(height)-1},fewer?columns:back::kSteps,threshold};
        static_assert(sizeof(k)==32);
        l->SetGraphicsRoot32BitConstants(1,8,&k,0);
        l->SetGraphicsRootConstantBufferView(2,taps->GetGPUVirtualAddress()+kTapBytes*slot);
        const D3D12_VIEWPORT vp{0,0,float(width),float(height),0,1};
        l->RSSetViewports(1,&vp);
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        const auto start=targets->GetCPUDescriptorHandleForHeapStart();
        const auto draw=[&](int stage,int to,int more,bool clear){
            const auto b=seen(warp,used,height,more);
            // Two columns more than there are: what is drawn from here reads between neighbours.
            const D3D12_RECT rect{b.left,b.top,std::min<LONG>(b.right==LONG(used)?b.right+2:b.right,LONG(width)),b.bottom};
            auto barrier=change(tex[to].Get(),D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            l->ResourceBarrier(1,&barrier);
            const D3D12_CPU_DESCRIPTOR_HANDLE rtv{start.ptr+SIZE_T(to)*targetStep};
            l->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
            const float zero[4]{};
            if(clear) l->ClearRenderTargetView(rtv,zero,0,nullptr);
            l->RSSetScissorRects(1,&rect);
            l->SetPipelineState(pso[stage].Get());
            l->SetGraphicsRootDescriptorTable(0,{gpu.ptr+(stage?UINT64(kViews)*viewStep:0)});
            l->DrawInstanced(3,1,0,0);
            std::swap(barrier.Transition.StateBefore,barrier.Transition.StateAfter);
            l->ResourceBarrier(1,&barrier);
        };
        if(fewer) draw(0,Native,8,false);
        draw(1,Edges,6,true);
        draw(2,Weights,4,true);
        draw(3,Smooth,3,false);
        if(stamps && stampsBack){
            l->EndQuery(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,UINT(slot*2+1));
            l->ResolveQueryData(stamps.Get(),D3D12_QUERY_TYPE_TIMESTAMP,UINT(slot*2),2,stampsBack.Get(),UINT64(slot)*16);
            stampEye[slot]=eye&1;
        }
        Smoothed out{tex[Smooth].Get(),format,{}};
        if(warp){
            std::copy_n(warp,12,out.warp.begin());
            for(int i:{0,4,8}) out.warp[i]*=float(used)/float(width);
        }
        return out;
    }
    // Milliseconds of the GPU for one eye's picture, the mean since the last call; negative: none.
    double cost(int eye) noexcept {
        const auto n=std::exchange(count[eye&1],0u);
        const auto s=std::exchange(sum[eye&1],0.);
        return n?s/n:-1;
    }
    // The GPU must be through with it.
    void release() {
        if(taps && tapsAt) taps->Unmap(0,nullptr);
        *this={};
    }
};
} // namespace ac6::smaa
