#pragma once
// The light of the game on the cabin, the gloves and the pilot (docs/cockpit_light.md).
//
// Until 41v the cabin had one lamp of its own, the same in every mission: a grey studio in front of a dark blue or an
// orange picture. Now the picture around the seat is its light. Once per stereo pair, before the first eye, the game's
// own wide picture is taken together to a small map of directions around the seat; what the picture does not show is
// kept from before, turned with the AC, and fades to what is seen around it. From that map come the light that falls on
// a surface, two blurred reflections and the strongest direction. Both eyes read the same result.
//
//   AC6VR_GAME_LIGHT=0      off: the shader, the textures and every pixel as before
//   AC6VR_GAME_LIGHT=1..200 on (1: 100). Below 100 so many percent of it over the old look, above 100 a brighter cabin
//   AC6VR_CABIN_WORN=0      the clean colour picture, without relief, roughness and metal
//   AC6VR_GAME_LIGHT_ALTERNATE=1..60   for pictures of before and after: that many seconds as before, as many with it
//
// The relief, roughness, metal and wear come with the cabin's own material: offline/addons/cockpit.ac6surf, made by
// tools/prepare_cockpit_surface.py. Without the file the light still works, on the colours alone.
#include "stereo.hpp"
#include "frame_cost.hpp"
#include "log.h"
#include "shader_cache.hpp"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>

namespace ac6 {
namespace scenelight {
inline int requested(){
    wchar_t v[8]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_GAME_LIGHT",v,8);
    if(!n || n>=8) return 100;
    wchar_t* end{};
    const long value=std::wcstol(v,&end,10);
    if(*end || value<0 || value>200) return 100;
    return value==1?100:int(value); // 1: simply on
}
inline bool worn(){
    wchar_t v[4]{};
    return !(GetEnvironmentVariableW(L"AC6VR_CABIN_WORN",v,4)==1 && v[0]==L'0');
}
inline unsigned alternate(){
    wchar_t v[4]{};
    const auto n=GetEnvironmentVariableW(L"AC6VR_GAME_LIGHT_ALTERNATE",v,4);
    const long s=n && n<4?std::wcstol(v,nullptr,10):0;
    return s>=1 && s<=60?unsigned(s):0;
}
// Registers of the cabin's pixel shader.
constexpr UINT firstView=9,views=5; // t9 directions, t10 numbers, t11 relief, t12 finish, t13 worn colours

}

namespace scenelight {
// Two reads of the picture, once per stereo pair. The directions are those of the seat, faces as D3D cubes have them.
inline constexpr char measure[]=
R"hlsl(
cbuffer Turn:register(b0){
    float4 toX,toY,toW;       // a direction of the seat to the picture; .w: seconds since, first, encoded
    float4 oldX,oldY,oldZ;    // a direction of the seat now to the seat then
    float4 window;            // the part of the picture that the eyes are shown: left, top, right, bottom
    float4 fromU,fromV,fromOne; // a place in the picture to its direction from the seat
};
Texture2D picture:register(t5);
Texture2D little:register(t1);
TextureCube before:register(t2);
Texture2DArray now:register(t4);
RWTexture2D<float4> outLittle:register(u0);
RWTexture2DArray<float4> outNow:register(u1);
RWTexture2DArray<float4> outSoft:register(u2);
RWStructuredBuffer<float4> facts:register(u3);
SamplerState edge:register(s0);
static const float side=16;
float bright(float3 c){return dot(c,float3(.2126,.7152,.0722));}
float3 way(uint face,float2 at){ // at: -1..1, down
    float3 d=face==0?float3(1,-at.y,-at.x):face==1?float3(-1,-at.y,at.x):face==2?float3(at.x,1,at.y):
             face==3?float3(at.x,-1,-at.y):face==4?float3(at.x,-at.y,1):float3(-at.x,-at.y,-1);
    return d;
}
// The picture in small pieces. A single glaring point must not carry a whole piece: it would flicker as it moves.
[numthreads(8,8,1)]
void shrink(uint3 id:SV_DispatchThreadID){
    float w,h;
    outLittle.GetDimensions(w,h);
    float2 size=float2(w,h);
    if(any(id.xy>=(uint2)size)) return;
    float3 sum=0;float weight=0;
    [unroll] for(uint k=0;k<48;++k){
        float2 uv=(id.xy+(float2(k%8u,k/8u)+.5)/float2(8,6))/size;
        float3 c=max(picture.SampleLevel(edge,uv,0).rgb,0);
        if(toW.w>.5) c=pow(c,2.2);
        c=min(c,8);
        float g=1/(1+2*bright(c));
        sum+=c*g;weight+=g;
    }
    outLittle[id.xy]=float4(sum/weight,1);
}
float3 soft(float2 uv){
    float2 s=float2(1.9/96.,1.9/54.);
    float3 c=little.SampleLevel(edge,uv,0).rgb*2;
    c+=little.SampleLevel(edge,uv+float2(s.x,0),0).rgb+little.SampleLevel(edge,uv-float2(s.x,0),0).rgb
      +little.SampleLevel(edge,uv+float2(0,s.y),0).rgb+little.SampleLevel(edge,uv-float2(0,s.y),0).rgb;
    return c/6;
}
// The game's picture is much wider than what the eyes are shown, and out there stand the shoulders and arms of the AC
// itself, white in many designs and lit by its own boosters. Nobody sees them in the headset, but taken for the light of the
// place they made every cabin grey and bright (41w). So: only the window that is shown, and next to nothing of the directions
// to the sides, where the AC has its own parts.
float place(float3 d){
    float ahead=d.z*rsqrt(max(dot(d.xz,d.xz),1e-8));
    return max(smoothstep(.62,.76,ahead),smoothstep(.72,.88,d.y*rsqrt(max(dot(d,d),1e-8))));
}
groupshared float4 pile[64];
groupshared float3 told[64];
// The times below are meant for what is seen of the light, and the cabin takes it as reachOfLight() does: in snow hardly
// more than in a lit hall. Followed as plain numbers a black cut left the snow on the consoles for ten seconds, and the first
// frame of a flash was already half of it.
float3 pressed(float3 c){return c/(1+14*bright(c));}
float3 opened(float3 c){return c/max(1-14*bright(c),.004);}
float3 kept(float3 c,float most){ // one glaring part does not carry the rest: as it is up to half of `most`, then less and less
    float x=bright(c)/most;
    return x<.5?c:c*((1-.5*exp(1-2*x))/x);
}
[numthreads(8,8,1)]
void gather(uint3 id:SV_DispatchThreadID,uint own:SV_GroupIndex){
    uint k;
    float4 heap=0;
    [loop] for(k=0;k<20;++k){
        float2 uv=lerp(window.xy,window.zw,(float2(own%8u*5+k%5u,own/8u*4+k/5u)+.5)/float2(40,32)); // an eighth by an eighth
        float w=.04+.96*place(fromU.xyz*uv.x+fromV.xyz*uv.y+fromOne.xyz);
        heap.xy+=float2(log(bright(little.SampleLevel(edge,uv,0).rgb)+.0004)*w,w);
    }
    pile[own]=heap;
    GroupMemoryBarrierWithGroupSync();
    heap=0;
    [loop] for(k=0;k<64;++k) heap+=pile[k];
    float usual=exp(heap.x/heap.y),most=usual*10+.004;
    GroupMemoryBarrierWithGroupSync();
    heap=0;
    float3 same=0;
    [loop] for(k=0;k<20;++k){
        float2 uv=lerp(window.xy,window.zw,(float2(own%8u*5+k%5u,own/8u*4+k/5u)+.5)/float2(40,32));
        float3 to=fromU.xyz*uv.x+fromV.xyz*uv.y+fromOne.xyz,c=kept(little.SampleLevel(edge,uv,0).rgb,most);
        float w=.04+.96*place(to);
        heap+=float4(c*w,w);
        // What was known of this very direction, if it is well known (.a, below).
        float4 was=before.SampleLevel(edge,float3(dot(oldX.xyz,to),dot(oldY.xyz,to),dot(oldZ.xyz,to)),0);
        same+=float3(bright(c),bright(was.rgb),1)*(max(w-.05,0)*smoothstep(.8,.95,was.a));
    }
    pile[own]=heap;told[own]=same;
    GroupMemoryBarrierWithGroupSync();
    heap=0;same=0;
    [loop] for(k=0;k<64;++k){
        heap+=pile[k];
        float3 one=told[k];
        same.xy+=float2(smoothstep(.35,1.2,abs(log2((one.x+.0005*one.z)/(one.y+.0005*one.z+1e-9)))),1)*one.z;
    }
    float3 mean=heap.rgb/heap.w;
    // The place itself is another one: the picture goes black, or the way leads from the snow into a dark hall. Then most
    // parts of the picture have less than half or more than twice the light they had. An explosion in half of it is not that,
    // nor is a turn: only the same directions are compared, and only while half of the view ahead is known.
    float other=toY.w>.5?0:smoothstep(.55,.85,same.x/max(same.y,1e-4))*smoothstep(.25,.45,same.y/1280);
    // It has gone down a moment ago and came up again: explosions one after the other, and in the dark each of them looks like
    // another place. Then the light waits (lampRef in sum()), if the picture has not really gone black.
    bool still=toY.w<.5 && facts[4].w>1 && !(bright(mean)<.12*facts[0].w && bright(mean)<.004);
    if(still) other=0;
    float3 d=normalize(way(id.z,(id.xy+.5)*2/side-1));
    float3 h=float3(dot(toX.xyz,d),dot(toY.xyz,d),dot(toW.xyz,d));
    // What lies outside the window: its nearest edge, and further behind more and more of its average.
    float2 middle=(window.xy+window.zw)*.5,half2=(window.zw-window.xy)*.5;
    float2 p=(h.xy-middle*h.z)/half2;
    float reach=max(abs(p.x),abs(p.y))/max(h.z,1e-4);
    bool seen=h.z>1e-4 && reach<1;
    float2 at=seen?p/h.z:.94*p/max(max(abs(p.x),abs(p.y)),1e-5);
    float3 c=kept(soft(middle+half2*at),most);
    float2 inner=middle+half2*at*(seen?1:.72);
    if(!seen){
        c=(c+kept(soft(inner),most))*.5;
        c=lerp(c,mean,.35+.5*saturate(.5-h.z*.35/max(length(h),1e-4)));
    }
    // Behind the AC's own parts, and at the edge of the window where they reach in: the average of the rest.
    c=lerp(mean,c,.15+.85*(seen?place(d):place(fromU.xyz*inner.x+fromV.xyz*inner.y+fromOne.xyz)));
    float4 have=before.SampleLevel(edge,float3(dot(oldX.xyz,d),dot(oldY.xyz,d),dot(oldZ.xyz,d)),0);
    // Light comes up at once for the eye, but not in one step, and goes down slower. The unseen keeps for some seconds.
    // In another place what is remembered of the first one holds no longer.
    float hold=!seen?lerp(6,.30,other):bright(c)>bright(have.rgb)?.12:still?4:.30;
    // With the head turned to the side hardly anything but the AC's own shoulder is shown: what is known stays for longer.
    hold=max(hold,lerp(2,.30,other)*(1-saturate((heap.w/1280-.04)*3)));
    float part=toY.w>.5?1:1-exp(-toX.w/hold);
    // .a: well known are the directions ahead that have been in sight for a second. Out of sight that is over at once, for the
    // colour drifts from then on.
    float sight=toY.w>.5?1:1-exp(-toX.w/(seen?.4:.1));
    outNow[id]=float4(opened(lerp(pressed(have.rgb),pressed(c),part)),lerp(have.a,seen?place(d):0,sight));
}
// The map in 6 times 8 by 8 pieces, read once by the 64 threads of a group: read by every thread for itself it was most of the
// time of what follows.
groupshared float3 piece[384];
groupshared float4 course[384]; // where a piece lies (unit length), and how much of the sphere it covers
groupshared float4 share1[64];
float3 pieceWay(uint k){return way(k/64u,(uint2(k%8u,(k/8u)%8u)+.5)*.25-1);}
void readPieces(uint own){
    [loop] for(uint k=own;k<384;k+=64){
        uint2 q=uint2(k%8u,(k/8u)%8u)*2;
        uint f=k/64u;
        float3 d=pieceWay(k);
        float l=rsqrt(dot(d,d));
        course[k]=float4(d*l,l*l*l);
        piece[k]=(now[uint3(q,f)].rgb+now[uint3(q+uint2(1,0),f)].rgb+now[uint3(q+uint2(0,1),f)].rgb+now[uint3(q+uint2(1,1),f)].rgb)*.25;
    }
    GroupMemoryBarrierWithGroupSync();
}
// The same map as rougher and rougher surfaces see it: as it is, satin, dull, and all the light that falls on a face.
[numthreads(8,8,1)]
void spread(uint3 id:SV_DispatchThreadID,uint own:SV_GroupIndex){
    readPieces(own);
    float3 n=normalize(way(id.z,(id.xy+.5)*2/side-1));
    float3 satin=0,dull=0,all=0;
    float3 w=0;
    [loop] for(uint k=0;k<384;++k){
        float4 d=course[k]; // worked out by every texel for itself this was most of the time
        float3 c=piece[k];
        float z=saturate(dot(n,d.xyz));
        float z4=z*z;z4*=z4;
        float z8=z4*z4,z32=z8*z8*z8*z8;
        float3 g=float3(z32,z4*z,z)*d.w;
        satin+=c*g.x;dull+=c*g.y;all+=c*g.z;w+=g;
    }
    outSoft[uint3(id.xy,id.z)]=float4(now[id].rgb,1);
    outSoft[uint3(id.xy,id.z+6)]=float4(satin/w.x,1);
    outSoft[uint3(id.xy,id.z+12)]=float4(dull/w.y,1);
    outSoft[uint3(id.xy,id.z+18)]=float4(all/w.z,1);
}
// [0] the average of all directions, [1] where most of the light comes from and how much of it (0..1), [2] that part.
float4 together(uint own,float4 mine){
    share1[own]=mine;
    GroupMemoryBarrierWithGroupSync();
    float4 heap=0;
    [loop] for(uint k=0;k<64;++k) heap+=share1[k];
    GroupMemoryBarrierWithGroupSync();
    return heap;
}
[numthreads(64,1,1)]
void sum(uint own:SV_GroupIndex){
    readPieces(own);
    float4 heap=0,most=0,lean=0;
    uint k;
    // All four of a piece count: with one of them a thin bright line counted double or not at all as it moved.
    [loop] for(k=own;k<384;k+=64){
        float3 d=pieceWay(k),c=piece[k];
        float l2=dot(d,d),a=1/(l2*sqrt(l2));
        heap+=float4(c,1)*a;
        most.xyz+=d*rsqrt(l2)*a*bright(c)*bright(c);
        lean.xyz+=d*rsqrt(l2)*a*bright(c);
    }
    heap=together(own,heap);
    float3 mean=heap.rgb/heap.w,to=together(own,most).xyz;
    float area=heap.w;
    lean=together(own,lean)/area; // the way to where the light is, as long as it is one-sided
    to=dot(to,to)>1e-12?normalize(to):float3(0,1,0);
    heap=0;
    [loop] for(k=own;k<384;k+=64){
        float3 d=pieceWay(k);
        float l2=dot(d,d),a=1/(l2*sqrt(l2));
        float z=saturate(dot(d*rsqrt(l2),to));
        z*=z;z*=z;
        // Above the average only, as a share of the light on a face that looks there.
        heap+=float4(max(piece[k]-mean,0)*a*z,a*z);
    }
    heap=together(own,heap);
    float3 key=heap.rgb/area*4;
    float part=heap.w;
    // [3] the direction of the lamps, nearly always above and outside the picture, drawn towards the brightest side of
    // what is seen, [4] the light that comes from there: the same for every pixel of the cabin.
    float3 lamps=normalize(float3(.24,.80,.26)+to*(.75*saturate(saturate(bright(key)/max(bright(mean),1e-5))*2.5)));
    heap=0;
    [loop] for(k=own;k<384;k+=64){
        float3 d=pieceWay(k);
        float l2=dot(d,d);
        heap+=float4(piece[k],1)*(saturate(dot(d*rsqrt(l2),lamps))/(l2*sqrt(l2)));
    }
    float4 above=together(own,heap);
    // How green the fire is, for an explosion below: the pieces whose colour is furthest from the light one is used to, in
    // the channel that has risen most. Two fifths of the usual light are taken off: a piece is seldom fire alone.
    float3 used=toY.w>.5?mean:facts[5].rgb,rise=mean-used;
    float3 risen=rise.r>=max(rise.g,rise.b)?float3(1,0,0):float3(0,rise.g>rise.b,rise.g<=rise.b);
    float lies=dot(used,risen)/max(bright(used),1e-5);
    heap=0;
    [loop] for(k=own;k<384;k+=64){
        float3 d=pieceWay(k),c=piece[k];
        float l2=dot(d,d),far=max(dot(c,risen)-bright(c)*lies,0);
        heap+=float4(max(c-used*.4,0),1)*(far*far/(l2*sqrt(l2)));
    }
    heap=together(own,heap);
    if(own) return;
    float green=heap.w>1e-9?heap.g/max(max(heap.r,heap.b),1e-9):1;
    facts[0]=float4(mean,bright(mean));
    facts[1]=float4(to,saturate(bright(key)/max(bright(mean),1e-5)));
    facts[2].rgb=key;
    // Of the light of explosions, see below: [3].w holds three things.
    float told3=toY.w>.5?0:facts[3].w,moved=floor(told3*.5);
    told3-=2*moved;moved=max(moved*.001-toX.w,0);
    float up=told3>=1?1:0,wait=max(told3-up-toX.w,0);
    float4 lampLight=float4(lerp(mean,above.rgb/above.w,.65),0);
    // An explosion fills the monitor with white and orange, and by the average of all directions, most of them only remembered,
    // the cabin hardly takes note of it in the snow. So what has come up within the last second or so lights it once more, from
    // where it is and in its own colour: the light now less the light one is used to. The remembered directions cancel out.
    // [5], [6] what one is used to: the average and its lean, [7] the light that comes on top; .w of the three: from where.
    float3 rest=toY.w>.5?lean.xyz:facts[6].xyz;
    float3 burst=max(mean-used*1.05,0),from=lean.xyz-rest+float3(0,.0004,.0008);
    // What was there before is taken off, and with it the green and blue that fire has as well: in the snow what is left of an
    // orange explosion is red. A third of the colour is that of the brightest side of the picture, where the fire is.
    {
        float strong=max(burst.r,max(burst.g,burst.b));
        float3 hue=pow(max(burst/max(strong,1e-5),0),.68)*pow(max(key/max(max(key.r,max(key.g,key.b)),1e-5),0),.32);
        burst=hue*(strong/max(max(hue.r,max(hue.g,hue.b)),1e-3));
        // In a blue night nothing is left of the green at all, and every hit made the cabin red as an alarm: a fire stays
        // orange. What is red itself, as Coral is, stays red.
        burst.g=max(burst.g,max(burst.r,burst.b)*clamp(1.1*green-.22,0,.38));
    }
    // In the dark the light above follows by itself: this is for bright places, where it is at its end.
    float bright2=bright(used)*bright(used);
    // Out of the dark into the snow is another place, and for some seconds more and more is known of it: that is no explosion.
    if(toY.w<.5 && bright(used)<.06 && bright(mean)>1.5*bright(used)) moved=3;
    bright2=bright2/(bright2+.03);
    burst*=34*28/(1+14*bright(used))*lerp(bright2,min(bright2,.012),saturate(moved));
    burst*=(1-exp(-bright(burst)/11))*11/max(bright(burst),1e-5);
    // It comes up at once and dies away slowly. One explosion after the other must not flicker over the whole cabin: from one
    // time it begins to go down to the next there is half a second at least, and until then it stays as bright as it was. So it
    // goes up and down twice a second at most, however fast they come. A little more light than what is dying away is none.
    // Only when the picture itself goes black it does not wait: there is nothing left that could light the cabin.
    // [3].w the time until it may go down again, one more if up was the last way it went, and twice the milliseconds that are
    // left of the time after a change of place.
    float3 glow=toY.w>.5?0:facts[7].rgb;
    float want=bright(burst),have=bright(glow),take=0;
    bool black=bright(mean)<.25*bright(used) && bright(mean)<.004;
    // All the other light goes up and down with it, and not in between: one state for both, or their turns would add up. It is
    // told by the light from above and from the brightest side, for eyes that are used to what was before, against the last
    // turning point ([2].w): a twentieth is a change. [4].w is for gather(): above 1 it waits.
    float lampNow=34*(bright(lampLight.rgb)+.5*bright(key))/(1+14*bright(used)),lampRef=toY.w>.5?lampNow:facts[2].w;
    if(up>.5) lampRef=max(lampRef,lampNow);
    else{
        lampRef=min(lampRef,lampNow);
        if(lampNow>lampRef*1.05){up=1;lampRef=lampNow;}
    }
    if(want>(up>.5?have:have*1.08+.06)){up=1;take=1-exp(-toX.w/.04);}
    else if(want<have && (up<.5 || wait<=0 || black)){
        // What dies away is a turn when it is a good part of all the light. A little of it, while the rest still comes up, is none:
        // the cabin would wait half a second more in the light when the picture then really goes dark.
        if(up>.5 && have>max(.06,.15*lampNow)){up=0;wait=.5;lampRef=lampNow;}
        take=1-exp(-toX.w/(black?.10:.35));
    }
    if(up>.5 && wait<=0 && lampNow<lampRef*.95){up=0;wait=.5;lampRef=lampNow;}
    facts[2].w=lampRef;
    facts[4]=float4(lampLight.rgb,wait+up);
    burst=lerp(glow,burst,take);
    // From where: a new one counts by how much light it adds, or two in turn at the left and the right would flicker as well.
    // The way is one of the seat, and turns when the AC turns.
    // Never a number that is none: it would stay for good, for these are read again with every picture.
    float3 was=toY.w>.5?0:oldX.xyz*facts[5].w+oldY.xyz*facts[6].w+oldZ.xyz*facts[7].w;
    float fresh=max(saturate((bright(burst)-have)/max(bright(burst),1e-5)),toY.w>.5?1:1-exp(-toX.w/1.2));
    from=lerp(was,from*rsqrt(max(dot(from,from),1e-12)),fresh);
    from*=rsqrt(max(dot(from,from),1e-12));
    facts[3]=float4(lamps,wait+up+2*floor(moved*1000));
    // Far more light than before is another place, the way out into the snow or the end of a black cut: one is used to it at once.
    float more=bright(mean)/max(bright(used),1e-5),settle=1-exp(-toX.w/(more>1?lerp(.7,.06,smoothstep(1.5,2.1,more)):.5));
    facts[5]=float4(lerp(used,mean,settle),from.x);
    facts[6]=float4(lerp(rest,lean.xyz,settle),from.y);
    facts[7]=float4(burst,from.z);
}
)hlsl";

// For the cabin's pixel shader, before ps(). The names with near and share come from cockpit_near.hpp.
inline constexpr char shader[]=R"hlsl(
#ifdef SCENE_LIGHT
TextureCubeArray around:register(t9);
StructuredBuffer<float4> aroundFacts:register(t10);
Texture2D relief:register(t11);
Texture2D finish:register(t12);
Texture2D wornPaint:register(t13);
#ifdef CABIN_NEAR
static const float screenGlow=.42;
// outsideShare() of cockpit_near.hpp for three directions with one pair of reads: x what the surface sees of the monitor, y
// how much of it lies towards the lamps. That is their shadow as well, and costs a quarter of lampShade(), which feels its way.
// z the same towards an explosion, with a deeper shadow.
float3 openAndShade(float3 pos,float3 n,float3 to,float3 flare){
    float3 p=pos-(nearOnSeat?nearShift:0)+n*(shareLift*(abs(n.x)+abs(n.y)+abs(n.z)));
    float3 c=clamp((p-nearOutFrom)*shareCells,0,nearOutLast)+.5;
    float4 a=shareMap.SampleLevel(nearClamp,c*shareTexel,0);
    float2 b=shareMap.SampleLevel(nearClamp,float3(c.xy,c.z+shareHalf)*shareTexel,0).xy;
    float3 w=n*n,v=to*to,q=flare*flare;
    float3 share=float3(w.x*(n.x>0?a.x:a.y)+w.y*(n.y>0?a.z:a.w)+w.z*(n.z>0?b.x:b.y),
                        v.x*(to.x>0?a.x:a.y)+v.y*(to.y>0?a.z:a.w)+v.z*(to.z>0?b.x:b.y),
                        q.x*(flare.x>0?a.x:a.y)+q.y*(flare.y>0?a.z:a.w)+q.z*(flare.z>0?b.x:b.y));
    // The share is small, .42 on the average: brought back to the light the cabin had before it was known.
    return float3(min(1.15,share.x*1.7),saturate(.12+share.y*1.5),smoothstep(.10,.60,share.z));
}
// nearShade() with its first distance only, for the file has no weight on the others.
float nearby(float3 pos,float3 n){
    if(nearWeights.y+nearWeights.z+nearWeights.w>0) return nearShade(pos,n);
    return saturate(1-saturate(1-nearDistance(pos+n*nearTaps.x)/nearTaps.x)*nearWeights.x);
}
#else
static const float screenGlow=.30;
float outsideShare(float3 pos,float3 n){
    // The monitor is above and ahead: the lower and the further back, the less of it is seen.
    float height=smoothstep(.02,.72,pos.y);
    return lerp(.22,1,height)*(.62+.38*saturate(.55+.6*n.y));
}
float3 openAndShade(float3 pos,float3 n,float3 to,float3 flare){float h=smoothstep(.05,.62,pos.y);return float3(outsideShare(pos,n),lerp(.35,1,h),lerp(.15,1,h));}
float nearby(float3 pos,float3 n){return 1;}
#endif
struct Skin {float3 paint;float rough,metal,ao;float3 n;float reach;}; // reach: made for the hands, to be found in the dark
// Relief from the picture, without stored tangents: the change of place and picture from pixel to pixel.
float3 bump(float3 n,float3 pos,float2 uv,float2 slope){
    float3 px=ddx(pos),py=ddy(pos);
    float2 ux=ddx(uv),uy=ddy(uv);
    float3 a=cross(py,n),b=cross(n,px);
    float turn=dot(px,a)<0?-1:1;
    float3 t=(a*ux.x+b*uy.x)*turn,s=(a*ux.y+b*uy.y)*turn;
    float m=max(dot(t,t),dot(s,s));
    if(!(m>1e-20)) return n;
    float k=rsqrt(m);
    return normalize(n+(t*slope.x+s*slope.y)*k);
}
float3 seen(float3 r,float rough){
    // The four layers stand for a roughness of .12, .38, .66 and 1.
    float at=rough<.38?(rough-.12)/.26:rough<.66?1+(rough-.38)/.28:2+(rough-.66)/.34;
    at=clamp(at,0,3);
    float low=min(floor(at),2);
    return lerp(around.SampleLevel(surface,float4(r,low),0).rgb,around.SampleLevel(surface,float4(r,low+1),0).rgb,at-low);
}
// The light of the picture is what its surfaces send back, a small part of what falls on them. It has
// also taken their colour: the light itself is nearer to white. The brighter the place, the nearer the picture
// already is to its own white, and the less there is to make up for.
float reachOfLight(){return 34/(1+14*dot(aroundFacts[0].rgb,float3(.2126,.7152,.0722)));}
float3 paler(float3 c){return lerp(dot(c,float3(.2126,.7152,.0722)),c,.90);}
static const float flareGain=3.8; // how strongly an explosion lights the cabin
static float ownLight=0;          // how much a place shines by itself, a screen or a lamp: set before lit()
float3 lit(Skin s,float3 pos,float3 face,float3 eye){
    const float given=reachOfLight();
    float3 n=s.n;
    s.paint*=float3(.92,.98,1.07); // the cool white the paint has always been looked at under
    if(dot(n,eye)<.02) n=normalize(n+eye*(.02-dot(n,eye)));
    float nv=saturate(dot(n,eye));
    float3 all=around.SampleLevel(surface,float4(n,3),0).rgb;
    // The lamps: half of the light comes from there. This is what gives things their shape.
    float3 to=aroundFacts[3].xyz,lamp=aroundFacts[4].rgb;
    // An explosion on the monitor lights from where it is and from above, for the monitor goes over the head.
    float3 flare=float3(aroundFacts[5].w,aroundFacts[6].w+.75,aroundFacts[7].w);
    flare*=rsqrt(dot(flare,flare)+1e-6);
    float3 seenOut=openAndShade(pos,face,to,flare);
    float near=nearby(pos,face),open=seenOut.x;
    float nl=saturate(dot(n,to)),shade=seenOut.y*lerp(.45,1,near)*lerp(.5,1,s.ao);
    float3 direct=paler(lamp)*(given*1.25*nl*shade);
    float3 light=paler(all)*(given*.46*open*near*s.ao)+direct;
    float3 f0=lerp(float3(.04,.04,.04),s.paint,s.metal);
    float3 h=normalize(to+eye);
    // The lamps are as wide as the monitor: paint, rubber and plastic carry a broad and faint sheen, not a hot spot.
    float a=max(s.rough*s.rough,.05)+.3*(1-s.metal),d=pow(saturate(dot(n,h)),2)*(a*a-1)+1,lh=dot(to,h);
    float3 gloss=f0*direct*(a*a/(d*d*max(.1,lh*lh)*(4*a+2)));
    // The centre display is a lamp of its own, and a little light goes round in a closed cabin: writing stays legible.
    float3 l=float3(clamp(pos.x,-.24,.24),.63,.54)-pos;
    float r2=dot(l,l);
    l*=rsqrt(r2+1e-6);
    float shine=saturate(dot(n,l)*.8+.2)*saturate(dot(l,float3(0,-.55,.83))*.8+.2);
    light+=cabin[9].yzw*(shine*.35/(r2+.05)*near);
    // The screens at the sides glow a little even where their picture is black, in the colour of what they show, and less
    // in a dark place. It reaches the consoles and the hands.
    float usual=dot(aroundFacts[0].rgb,float3(.2126,.7152,.0722)),less=lerp(.42,1,smoothstep(.001,.022,usual));
    float3 tone=clamp(aroundFacts[0].rgb/max(usual,1e-4),.25,2.6);
    light+=lerp(float3(.62,.84,1),tone*.82,.70*smoothstep(.0002,.002,usual))*(screenGlow*less*s.reach*(.55+.45*n.y)*lerp(.4,1,open)*near*lerp(.35,1,s.ao));
    light+=(float3(.0125,.0150,.0170)*less+aroundFacts[0].rgb*.35)*((.6+.4*n.y)*near*s.ao);
    // What is mirrored is the picture itself, a little brighter for the lamps it does not show.
    float4 k=s.rough*float4(-1,-.0275,-.572,.022)+float4(1,.0425,1.04,-.04);
    float g=min(k.x*k.x,exp2(-9.28*nv))*k.x+k.y;
    float2 ab=float2(-1.04,1.04)*g+k.zw;
    float3 mirror=paler(seen(reflect(-eye,n),s.rough))*(f0*ab.x+ab.y);
    mirror*=open*near*s.ao*lerp(.8+given*.03,.8+given*.18,s.metal);
    float3 c=s.paint*(1-s.metal)*light+gloss+mirror+s.paint*s.metal*light*.22;
    // What has just flared up out there: strong on what looks at it, with a shadow and a broad sheen along the edges, and next
    // to nothing on what looks away. A white one is told by its brightness, not by its colour.
    float3 give=paler(aroundFacts[7].rgb);
    float top=max(give.r,max(give.g,give.b));
    [branch] if(top>.01){
        give*=saturate(top*50-.5)*flareGain*(1+.25*smoothstep(.40,.70,min(give.r,min(give.g,give.b))/top));
        float3 key=give*(saturate(dot(n,flare)*.83+.17)*seenOut.z*lerp(.25,1,near)*lerp(.5,1,s.ao));
        float3 middle=normalize(flare+eye);
        float nm=saturate(dot(n,middle)),fm=dot(flare,middle),e=1-.64*nm*nm;
        float3 more=s.paint*(1-.78*s.metal)*(key*2.4+give*(.14*open*near*s.ao))+f0*key*(.082/(e*e*max(.1,fm*fm)));
        c*=1-.32*saturate(top/6); // the eye closes a little: what the explosion does not reach is darker for a moment
        // Never so much that the writing drowns in it, and least of all where a screen or a lamp has light of its own.
        c+=more*((1-.75*ownLight)/(1+2*dot(more,float3(.2126,.7152,.0722))));
    }
    return lerp(c,1-.6*exp((.4-c)/.6),step(.4,c)); // white paint in full light keeps its drawing
}
#endif
)hlsl";
}

class SceneLight {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr UINT side=16,smallW=96,smallH=54,slots=3,numbers=8;
    // Per slot: the picture. Then one set for each half of the ping-pong.
    enum : UINT { sPicture,sSmall,sBefore,sSoft,uSmall,uNow,uSoft,uNumbers,sNow,setSize };
    ID3D12Device* device{};
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> shrink,gather,spread,sum;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12Resource> piece,around[2],soft,list;
    struct Picture { Ptr<ID3D12Resource> texture,upload; D3D12_PLACED_SUBRESOURCE_FOOTPRINT levels[13]{}; UINT count{}; DXGI_FORMAT format{}; } maps[3];
    unsigned mapAge{};bool large{}; // the pictures of cockpit-fine.ac6surf (cabin_sharp.hpp)
    UINT increment{},half{};
    bool fresh{true},copied{},settled{},measured{};
    bool laid{},proven{}; // soft and list rest as PIXEL_SHADER_RESOURCE; that is sure
    int percent{100};
    unsigned period{};
    bool shown{true},told{};
    XrTime last{};
    Camera before{};   // seat to world, of the last measurement

    bool texture(DXGI_FORMAT format,UINT w,UINT h,UINT layers,Ptr<ID3D12Resource>& out){
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=w;desc.Height=h;desc.DepthOrArraySize=UINT16(layers);
        desc.MipLevels=desc.SampleDesc.Count=1;desc.Format=format;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
        return SUCCEEDED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_UNORDERED_ACCESS,nullptr,IID_PPV_ARGS(&out)));
    }
    D3D12_CPU_DESCRIPTOR_HANDLE cpu(UINT set,UINT i) const {
        auto h=heap->GetCPUDescriptorHandleForHeapStart();
        h.ptr+=SIZE_T(set*setSize+i)*increment;
        return h;
    }
    bool maps3(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);
        char tag[8]{};
        if(!in.read(tag,8)) return false;
        const bool fine=!memcmp(tag,"AC6SRF02",8); // twice the size, and the clean colours before the others: the cabin has those
        if(!fine && memcmp(tag,"AC6SRF01",8)) return false;
        const UINT size=fine?4096:2048,most=fine?13:12;
        if(fine){
            UINT first[3]{};
            if(!in.read(reinterpret_cast<char*>(first),sizeof(first)) || !in.seekg(first[2],std::ios::cur)) return false;
        }
        constexpr DXGI_FORMAT formats[]{DXGI_FORMAT_BC1_UNORM_SRGB,DXGI_FORMAT_BC5_UNORM,DXGI_FORMAT_BC7_UNORM};
        for(int i=0;i<3;++i){
            UINT meta[3]{};
            if(!in.read(reinterpret_cast<char*>(meta),sizeof(meta)) || meta[0]!=size || meta[1]!=most) return false;
            auto& m=maps[i];
            m.count=meta[1];m.format=formats[i];
            D3D12_RESOURCE_DESC desc{};
            desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            desc.Width=desc.Height=meta[0];desc.DepthOrArraySize=desc.SampleDesc.Count=1;
            desc.MipLevels=UINT16(m.count);desc.Format=m.format;
            D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT},up{D3D12_HEAP_TYPE_UPLOAD};
            if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,IID_PPV_ARGS(&m.texture)))) return false;
            UINT rows[13];UINT64 sizes[13],total{};
            device->GetCopyableFootprints(&desc,0,m.count,0,m.levels,rows,sizes,&total);
            D3D12_RESOURCE_DESC flat{};
            flat.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;flat.Width=total;flat.Height=1;
            flat.DepthOrArraySize=flat.MipLevels=flat.SampleDesc.Count=1;flat.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            if(total>32*1024*1024 || FAILED(device->CreateCommittedResource(&up,D3D12_HEAP_FLAG_NONE,&flat,
                D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&m.upload)))) return false;
            char* dest{};
            D3D12_RANGE none{};
            if(FAILED(m.upload->Map(0,&none,reinterpret_cast<void**>(&dest)))) return false;
            UINT64 used=0;
            for(UINT j=0;j<m.count;++j){
                for(UINT k=0;k<rows[j];++k) in.read(dest+m.levels[j].Offset+k*m.levels[j].Footprint.RowPitch,std::streamsize(sizes[j]));
                used+=sizes[j]*rows[j];
            }
            m.upload->Unmap(0,nullptr);
            if(!in || used!=meta[2]) return false;
        }
        large=fine;
        return true;
    }
    // As the blitter reads the same picture (SrvFormat).
    static DXGI_FORMAT readable(DXGI_FORMAT f){
        switch(f){
        case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
        case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
        case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
        case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
        default: return f;
        }
    }
    bool pipeline(const char* entry,Ptr<ID3D12PipelineState>& out){
        Ptr<ID3DBlob> code,error;
        const std::string text=scenelight::measure;
        if(FAILED(shadercache::compile(text.data(),text.size(),"scene light",entry,"cs_5_0",0,&code,&error))){
            LOGE("Scene light shader: %s",error?static_cast<char*>(error->GetBufferPointer()):"error");
            return false;
        }
        D3D12_COMPUTE_PIPELINE_STATE_DESC p{};
        p.pRootSignature=root.Get();
        p.CS={code->GetBufferPointer(),code->GetBufferSize()};
        return SUCCEEDED(device->CreateComputePipelineState(&p,IID_PPV_ARGS(&out)));
    }
public:
    bool ready() const {return sum!=nullptr;}
#if defined(AC6VR_SIMULATED_XR)
    static constexpr UINT cubeSide=side; // tests/scene_light.cpp
    ID3D12Resource* directions() const {return soft.Get();}
    ID3D12Resource* facts() const {return list.Get();}
#endif
    bool hasMaps() const {return maps[2].texture!=nullptr;}
    // A picture has been measured: the cabin may use the light.
    bool live() const {return measured;}
    float amount() const {return shown?float(percent)*.01f:0.f;}
    void turn(XrTime time){
        if(!period) return;
        const bool now=(time/1'000'000'000/period)&1;
        framecost::variant=now; // tells the frames of the two apart in the table of frame_cost.hpp
        if(now==shown && told) return;
        shown=now;told=true;
        LOGI("Cabin light: %s tick=%llu",shown?"on":"off",GetTickCount64());
    }
    void forget(){measured=false;fresh=true;last=0;}

    bool open(ID3D12Device* d,const std::filesystem::path& file,const std::filesystem::path& full={}){
        percent=scenelight::requested();
        period=scenelight::alternate();
        if(!percent) return false;
        device=d;
        increment=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        D3D12_DESCRIPTOR_RANGE range[2]{{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,4,0,0,0},{D3D12_DESCRIPTOR_RANGE_TYPE_UAV,4,0,0,4}};
        D3D12_DESCRIPTOR_RANGE now{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,4,0,0};
        D3D12_DESCRIPTOR_RANGE seen{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,1,5,0,0};
        D3D12_ROOT_PARAMETER p[4]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,40};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[1].DescriptorTable={2,range};
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[2].DescriptorTable={1,&now};
        p[3].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[3].DescriptorTable={1,&seen};
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxLOD=D3D12_FLOAT32_MAX;
        D3D12_ROOT_SIGNATURE_DESC desc{4,p,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,error;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        // Sets 0..slots-1 hold the picture of a slot, the two behind them the maps for each half.
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,(slots+2)*setSize,D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&heap)))) return false;
        constexpr auto half4=DXGI_FORMAT_R16G16B16A16_FLOAT;
        if(!texture(half4,smallW,smallH,1,piece) || !texture(half4,side,side,6,around[0]) || !texture(half4,side,side,6,around[1]) ||
           !texture(half4,side,side,24,soft)) return false;
        {
            D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC b{};
            b.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;b.Width=numbers*16;b.Height=1;
            b.DepthOrArraySize=b.MipLevels=b.SampleDesc.Count=1;b.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            b.Flags=D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
            if(FAILED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&b,D3D12_RESOURCE_STATE_COMMON,nullptr,IID_PPV_ARGS(&list)))) return false;
        }
        for(UINT k=0;k<2;++k){
            const UINT set=slots+k;
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Format=half4;
            v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
            d->CreateShaderResourceView(nullptr,&v,cpu(set,sPicture));
            d->CreateShaderResourceView(piece.Get(),&v,cpu(set,sSmall));
            v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBE;v.TextureCube.MostDetailedMip=0;v.TextureCube.MipLevels=1;v.TextureCube.ResourceMinLODClamp=0;
            d->CreateShaderResourceView(around[1-k].Get(),&v,cpu(set,sBefore));
            v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;v.TextureCubeArray={0,1,0,4,0};
            d->CreateShaderResourceView(soft.Get(),&v,cpu(set,sSoft));
            v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;v.Texture2DArray={0,1,0,6,0,0};
            d->CreateShaderResourceView(around[k].Get(),&v,cpu(set,sNow));
            D3D12_UNORDERED_ACCESS_VIEW_DESC u{};
            u.Format=half4;
            u.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2D;
            d->CreateUnorderedAccessView(piece.Get(),nullptr,&u,cpu(set,uSmall));
            u.ViewDimension=D3D12_UAV_DIMENSION_TEXTURE2DARRAY;u.Texture2DArray={0,0,6,0};
            d->CreateUnorderedAccessView(around[k].Get(),nullptr,&u,cpu(set,uNow));
            u.Texture2DArray={0,0,24,0};
            d->CreateUnorderedAccessView(soft.Get(),nullptr,&u,cpu(set,uSoft));
            u={};u.ViewDimension=D3D12_UAV_DIMENSION_BUFFER;u.Buffer.NumElements=numbers;u.Buffer.StructureByteStride=16;
            d->CreateUnorderedAccessView(list.Get(),nullptr,&u,cpu(set,uNumbers));
        }
        if(scenelight::worn() && (full.empty() || !maps3(full)) && !maps3(file)) for(auto& m:maps) m={};
        if(!pipeline("shrink",shrink) || !pipeline("gather",gather) || !pipeline("spread",spread) || !pipeline("sum",sum)){sum.Reset();return false;}
        LOGI("Cabin light from the game's picture: %d %%, %s",percent,hasMaps()?"worn surface":"plain surface");
        return true;
    }
    // t9..t13 of the cabin's table.
    void bind(D3D12_CPU_DESCRIPTOR_HANDLE to,UINT step) const {
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Format=DXGI_FORMAT_R16G16B16A16_FLOAT;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;v.TextureCubeArray={0,1,0,4,0};
        device->CreateShaderResourceView(soft.Get(),&v,to);to.ptr+=step;
        v={};v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.ViewDimension=D3D12_SRV_DIMENSION_BUFFER;v.Buffer.NumElements=numbers;v.Buffer.StructureByteStride=16;
        device->CreateShaderResourceView(list.Get(),&v,to);to.ptr+=step;
        for(int i:{1,2,0}){
            v={};v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Format=i==0?DXGI_FORMAT_BC1_UNORM_SRGB:i==1?DXGI_FORMAT_BC5_UNORM:DXGI_FORMAT_BC7_UNORM;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
            v.Texture2D.MipLevels=hasMaps()?maps[i].count:1;
            device->CreateShaderResourceView(hasMaps()?maps[i].texture.Get():nullptr,&v,to);
            to.ptr+=step;
        }
    }
    void upload(ID3D12GraphicsCommandList* l){
        if(!hasMaps()) return;
        if(copied){ // the list with the copies has gone out, or resend() had been called
            settled=true;
            if(large && mapAge<=60 && ++mapAge>60) for(auto& m:maps) m.upload.Reset(); // 56 MB: the copy is long done
            return;
        }
        for(auto& m:maps){
            for(UINT i=0;i<m.count;++i){
                D3D12_TEXTURE_COPY_LOCATION src{},dst{};
                src.pResource=m.upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=m.levels[i];
                dst.pResource=m.texture.Get();dst.SubresourceIndex=i;
                l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={m.texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            l->ResourceBarrier(1,&b);
        }
        copied=true;
    }
    // A list was never submitted. If it was the one with the pictures, send them again with the next.
    void resend(){if(!settled) copied=false;if(!proven) laid=false;forget();}

    // picture: the game's wide picture of the first eye, PIXEL_SHADER_RESOURCE before and after. encoded: gamma storage.
    void take(ID3D12GraphicsCommandList* l,int slot,ID3D12Resource* picture,bool encoded,const Eye& eye,XrTime time){
        if(!ready() || !picture || slot<0 || slot>=int(slots)) return;
        if(readable(picture->GetDesc().Format)==DXGI_FORMAT_UNKNOWN) return;
        if(laid) proven=true; // the first measurement has gone out, or resend() had been called
        const float dt=last && time>last?float(time-last)*1e-9f:0.f;
        if(!last || dt>1.f) fresh=true;
        last=time;
        // Seat to world: the eye's own axes in both.
        const auto world=[&](Vec v){
            return plus(plus(scale(eye.optical.right,dot(v,eye.cabin.right)),scale(eye.optical.up,dot(v,eye.cabin.up))),
                        scale(eye.optical.forward,dot(v,eye.cabin.forward)));
        };
        Camera turn{world({1,0,0}),world({0,1,0}),world({0,0,1}),{}};
        if(!turn.usable() || !before.usable()) fresh=true;
        float c[40]{};
        // A direction of the seat to the picture, homogeneous: rows for x, y and weight.
        const float wide=eye.r-eye.l,high=eye.u-eye.d;
        for(int i=0;i<3;++i){
            const float o=eye.warp[i],u=eye.warp[4+i]/wide,v=eye.warp[8+i]/high;
            const Vec row=plus(plus(scale(eye.cabin.right,u),scale(eye.cabin.up,-v)),
                               scale(eye.cabin.forward,o-u*eye.l+v*eye.u));
            memcpy(c+4*i,&row,12);
        }
        // A direction of the seat now to the seat of the last measurement.
        for(int i=0;i<3;++i){
            const Vec axis=i==0?before.right:i==1?before.up:before.forward;
            const Vec row{dot(axis,turn.right),dot(axis,turn.up),dot(axis,turn.forward)};
            memcpy(c+12+4*i,&row,12);
        }
        {   // The way back, and the window that the two eyes are shown: the first eye's own, as wide on both sides.
            const Vec x{c[0],c[1],c[2]},y{c[4],c[5],c[6]},w{c[8],c[9],c[10]};
            const Vec a=cross(y,w),b=cross(w,x),o=cross(x,y);
            const float det=dot(x,a);
            const float side2=(std::max)(-eye.l,eye.r);
            float box[4]{1,1,0,0};
            bool whole=!(std::abs(det)>1e-12f);
            for(int i=0;i<4 && !whole;++i){
                const Vec d=plus(plus(scale(eye.cabin.right,i&1?side2:-side2),scale(eye.cabin.up,i&2?eye.u:eye.d)),eye.cabin.forward);
                const float z=dot(w,d);
                if(z<=1e-4f){whole=true;break;}
                const float u=std::clamp(dot(x,d)/z,0.f,1.f),v=std::clamp(dot(y,d)/z,0.f,1.f);
                box[0]=(std::min)(box[0],u);box[1]=(std::min)(box[1],v);box[2]=(std::max)(box[2],u);box[3]=(std::max)(box[3],v);
            }
            if(whole || box[2]-box[0]<.1f || box[3]-box[1]<.1f){box[0]=box[1]=0;box[2]=box[3]=1;}
            memcpy(c+24,box,16);
            const float k=whole && !(std::abs(det)>1e-12f)?0.f:1/det;
            const Vec back[3]{scale(a,k),scale(b,k),scale(o,k)};
            for(int i=0;i<3;++i) memcpy(c+28+4*i,&back[i],12);
        }
        before=turn;
        c[3]=dt;c[7]=fresh?1.f:0.f;c[11]=encoded?1.f:0.f;
        fresh=false;
        half^=1;
        const UINT set=slots+half;
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        v.Format=readable(picture->GetDesc().Format);v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=1;
        device->CreateShaderResourceView(picture,&v,cpu(UINT(slot),0));
        ID3D12DescriptorHeap* heaps[]{heap.Get()};
        l->SetDescriptorHeaps(1,heaps);
        l->SetComputeRootSignature(root.Get());
        l->SetComputeRoot32BitConstants(0,40,c,0);
        auto gpu=[&](UINT s,UINT i){auto h=heap->GetGPUDescriptorHandleForHeapStart();h.ptr+=UINT64(s*setSize+i)*increment;return h;};
        l->SetComputeRootDescriptorTable(1,gpu(set,0));
        l->SetComputeRootDescriptorTable(2,gpu(set,sNow));
        l->SetComputeRootDescriptorTable(3,gpu(UINT(slot),0));
        constexpr auto write=D3D12_RESOURCE_STATE_UNORDERED_ACCESS,read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                       pixel=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        D3D12_RESOURCE_BARRIER b[4]{};
        const auto move=[&](int i,ID3D12Resource* r,D3D12_RESOURCE_STATES from,D3D12_RESOURCE_STATES to){
            b[i]={};b[i].Transition={r,D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,from,to};
        };
        // Everything rests as UNORDERED_ACCESS, except soft and list between a measurement and the next: PIXEL_SHADER_RESOURCE.
        move(0,picture,pixel,read);
        move(1,around[1-half].Get(),write,read);
        UINT n=2;
        if(laid) move(n++,soft.Get(),pixel,read);
        else move(n++,soft.Get(),write,read);
        move(int(n++),list.Get(),laid?pixel:D3D12_RESOURCE_STATE_COMMON,write); // gather() reads what sum() found the last time
        l->ResourceBarrier(n,b);
        l->SetPipelineState(shrink.Get());
        l->Dispatch((smallW+7)/8,(smallH+7)/8,1);
        move(0,piece.Get(),write,read);
        l->ResourceBarrier(1,b);
        l->SetPipelineState(gather.Get());
        l->Dispatch(side/8,side/8,6);
        move(0,around[half].Get(),write,read);
        move(1,soft.Get(),read,write);
        b[2]={};b[2].Type=D3D12_RESOURCE_BARRIER_TYPE_UAV;b[2].UAV.pResource=list.Get();
        l->ResourceBarrier(3,b);
        l->SetPipelineState(spread.Get());
        l->Dispatch(side/8,side/8,6);
        l->SetPipelineState(sum.Get());
        l->Dispatch(1,1,1);
        move(0,soft.Get(),write,pixel);
        move(1,list.Get(),write,pixel);
        move(2,piece.Get(),read,write);
        l->ResourceBarrier(3,b);
        move(0,picture,read,pixel);
        move(1,around[half].Get(),read,write);
        move(2,around[1-half].Get(),read,write);
        l->ResourceBarrier(3,b);
        measured=laid=true;
    }
};
}
