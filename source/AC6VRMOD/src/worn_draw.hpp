#pragma once
// What stands on the free ground of the cabin's 4096 picture (docs/cockpit_sharp.md): the small labels, drawn anew, and the grain of the
// seat's cover. Not in the addon: cabin_sharp_test --draw draws it, tools/prepare_cockpit_fine.py puts it into cockpit-fine.ac6surf, and
// cabin_sharp_test looks whether the file has what is drawn here.
// Places, sizes and colours are those of the picture. The words that can be read in it are words here too, but for those of an aircraft;
// what cannot be read stays small print that cannot be read (wornScrawl).
namespace ac6 {
// After purgeLabelShader (the letters), cabinSharpShader (grainHash, grainPlace) and wornPrintShader (the places).
inline constexpr char wornDrawShader[]=R"hlsl(
static const float wornRound[11]={.7,.15,1.5,.15,.15,.15,.15,3.4,.1,.1,.15}; // the orange one narrows towards its top (wornSlope)
// The colours, as light: orange, black of the red ones, white, its darker frame, red, white of the four, black of the four, grey print
static const float3 wornInk[8]={float3(.418,.040,.012),float3(.009,.0095,.010),float3(.34,.35,.34),float3(.105,.108,.105),float3(.115,.0026,.0026),
    float3(.42,.41,.42),float3(.0050,.0040,.0050),float3(.15,.15,.145)};
// Fields, one over the other: left, top, right, bottom.
static const uint wornFieldEnd[8]={0,2,11,18,20,22,24,26};
static const float4 wornField[26]={
    float4(-11.9,-2.6,11.7,2.8),float4(-11.9,-2.6,11.7,.05),
    float4(-11.9,-8.4,11.6,8.3),float4(-11.45,-7.95,11.15,7.85),float4(-6.4,-2.3,10.6,-1.0),float4(-6.0,-.45,10.6,.85),float4(-3.5,1.4,2.0,2.7),
    float4(-3.5,3.25,2.0,4.55),float4(6.4,1.4,10.6,2.7),float4(6.4,3.25,10.6,4.55),float4(-3.5,5.1,10.6,6.4),
    float4(-6.4,-10.2,8.9,15.8),float4(-5.05,-9,7.5,14.4),float4(-4.05,-8,6.5,13.4),float4(-3.6,-7.4,5.6,2.0),float4(.35,-6.4,2,-2.95),
    float4(.35,-2.55,2,-1.1),float4(-3.6,8.0,5.5,12.6),
    float4(-12.2,-3.4,12.5,3.1),float4(-11.05,-2.1,11.4,1.95),
    float4(-12.2,-3.4,12.5,3.1),float4(-11.05,-2.1,11.4,1.95),
    float4(-12.2,-3.4,12.5,3.1),float4(-11.05,-2.1,11.4,1.95),
    float4(-12.2,-3.4,12.5,3.1),float4(-11.05,-2.1,11.4,1.95)};
static const uint wornFieldInk[26]={1,0,3,1,2,2,2,2,2,2,2,4,5,1,4,5,5,5,5,6,5,6,5,6,5,6};
// Print that cannot be read: left end, middle, right end, height; its colour.
static const uint wornScrawlEnd[8]={0,5,14,21,21,21,21,21};
static const float4 wornScrawls[21]={
    float4(-9.2,-1.3,-6.4,1.35),float4(-2.4,-1.3,2.0,1.35),float4(5.6,-1.3,9.1,1.35),float4(-11.4,1.25,-8.8,1.45),float4(8.5,1.4,11.2,1.2),
    float4(-5.6,-1.65,2.6,.8),float4(-5.2,.2,5.0,.8),float4(-2.8,2.05,1.2,.8),float4(-2.8,3.9,.6,.8),float4(7.1,2.05,9.9,.8),float4(7.1,3.9,9.6,.8),
    float4(-2.7,5.75,1.5,.95),float4(4.2,5.75,8.8,.8),float4(-8.6,7.15,8.4,.55),
    float4(-2.6,.05,4.8,1.1),float4(-1,2.65,3.3,.62),float4(-2.6,3.55,5,.62),float4(-2,4.4,4,.62),float4(-2.5,9.2,4.5,.62),float4(-.5,10.2,2.6,.62),
    float4(-2,11.2,4,.62)};
static const uint wornScrawlInk[21]={1,1,1,0,0,1,1,1,1,1,1,1,1,7,5,7,7,7,1,1,1};
// The words: CAUTION; the four black ones; of the orange one CLOSED SYSTEM, REMOVE CAP, SLOWLY; IMPORTANT; those of the name plate.
// The bought cabin was a light aircraft's: AUX FUEL, FUEL PUMP and the plate of an amateur-built aircraft became an AC's words (request 122).
// Letters of purgeGlyphDistance, 99 the space between two words.
static const uint wornText[151]={
    12,2,18,1,11,9,3, 2,18,22,99,14,9,19,8,7, 8,3,99,7,8,0,8,7,21,8, 5,2,1,1,8,7,6, 12,9,9,10,99,14,18,17,14, 12,10,9,0,8,4,99,0,6,0,1,8,17,
    7,8,17,9,21,8,99,12,2,14, 0,10,9,19,10,6, 11,17,14,9,7,1,2,3,1, 2,7,17,9,7,8,4,99,12,9,7,8, 12,9,12,20,14,11,1,99,18,3,11,1, 17,9,4,8,10,
    0,8,7,11,2,10, 8,3,99,9,18,1,14,18,1, 17,2,0,0, 10,9,2,4,99,10,11,17,11,1, 12,9,7,8, 11,3,0,14,8,12,1,8,4};
static const uint wornWordAt[8]={0,0,0,7,16,26,33,42},wornWordLong[7]={7,0,0,9,10,7,9};
static const float4 wornWord[7]={float4(-7.5,1.32,7.2,2.35),(float4)0,(float4)0, // left end, middle, right end, height
    float4(-8.1,.02,8.3,2.55),float4(-9,.02,9.35,2.55),float4(-6,.02,6.9,2.55),float4(-6.6,.02,9,2.55)};
float wornBox(float2 p,float4 r,float aa){
    const float2 d=.5*(r.zw-r.xy)-abs(p-.5*(r.xy+r.zw)),c=saturate(.5+d/aa)*min(1,(r.zw-r.xy)/aa);
    return c.x*c.y;
}
float wornHash(float2 p){float3 q=frac(p.xyx*.1031);q+=dot(q,q.yzx+33.33);return frac((q.x+q.y)*q.z);}
// Broken upright strokes with a short dash here and there: small print that nobody can read, and no letter of any kind.
float wornScrawl(float2 p,float4 r,float aa){
    const float wide=.46*r.w,count=max(1,round((r.z-r.x)/wide)),step_=(r.z-r.x)/count,x=(p.x-r.x)/step_,y=(p.y-r.y)/r.w+.5;
    if(x<=-.2 || x>=count+.2 || y<-.6 || y>1.6) return 0;
    const float i=clamp(floor(x),0,count-1),a=aa/r.w,k=wornHash(float2(i,r.x*7+r.y)),l=wornHash(float2(i+31,r.y*5+r.x)),wall=step_/r.w;
    const float2 q=float2((x-i)*wall,y);
    const float high=k<.62?0:.34,low=k>.22 && k<.40?.62:1;
    const float upright=l<.10?0:wornBox(q,float4(.10*wall,high,.10*wall+.21,low),a),dash=.41*floor(l*2.99);
    return max(upright,k>.45?wornBox(q,float4(.1*wall,dash,.92*wall,dash+.18),a):0);
}
// A line of writing: r left end, middle, right end, height. How much of it is there.
float wornLine(float2 p,float4 r,uint first,uint count,float aa){
    uint i;
    float whole=-20,at=0;
    [loop] for(i=0;i<count;++i){const uint id=wornText[min(first+i,150u)];whole+=id==11u?58.:id==99u?74.:132.;}
    const float2 scale=float2(whole/(r.z-r.x),100/r.w),q=float2((p.x-r.x)*scale.x,(p.y-r.y)*scale.y+50);
    if(q.y<-30 || q.y>130) return 0;
    uint mine=99u;float from=0;
    [loop] for(i=0;i<count;++i){
        const uint id=wornText[min(first+i,150u)];
        const float wide=id==11u?58.:id==99u?74.:132.;
        if(q.x>=at-10 && q.x<at+wide-10){mine=id;from=at;}
        at+=wide;
    }
    if(mine==99u) return 0;
    return saturate(.5+(11-purgeGlyphDistance(float2(q.x-from-(mine==11u?11.:0.),q.y),mine))/max(aa*max(scale.x,scale.y),.01));
}
// How far a place lies outside the orange one, whose sides lean.
float wornSlope(float2 p,float within){
    const float side=(abs(p.x)-(20.3+.26*p.y))*.9678,top=abs(p.y)-10.2;
    const float2 q=float2(side,top)+within+wornRound[7]-within*.4;
    return length(max(q,0))+min(max(q.x,q.y),0)-(wornRound[7]-within*.4);
}
float3 wornCaution(float2 p,float aa){
    const float3 black=wornInk[1];
    float3 c=lerp(float3(.75,.100,.014),black,saturate(.5+(.45-abs(wornSlope(p,1.45)))/aa)*min(1,.9/aa));
    const float ink=max(max(wornBox(p,float4(-16.4,-2.05,16.5,-1.55),aa),wornLine(p,float4(-13,-4.8,13.6,4.2),0u,7u,aa)),
        max(wornLine(p,float4(-10.7,.4,9.7,1.7),42u,13u,aa),max(wornLine(p,float4(-16,4.6,-.4,1.8),55u,10u,aa),wornLine(p,float4(.9,3.9,14.2,3),65u,6u,aa))));
    return lerp(lerp(c,black,ink),black,.6*wornScrawl(p,float4(-6.2,7,4.5,.9),aa));
}
// The extinguisher: a blue one with a white head, and a white one with a table on it. The left end is the darker underside.
float3 wornImportant(float2 p,float aa){
    const float3 white=float3(.44,.44,.435),blue=float3(.018,.011,.115);
    float3 c=lerp(white,blue,saturate(.5+(p.y+2.98)/aa));
    c=lerp(c,blue,wornLine(p,float4(-9.7,-4.88,9.75,2),71u,9u,aa));
    const float at=clamp(round((p.y+1.47)/2.365),0,3),ends[4]={21.9,20,21.2,17.1};
    return lerp(c,float3(.20,.18,.36),wornScrawl(p,float4(-ends[uint(at)],-1.47+2.365*at,ends[uint(at)],1.15),aa));
}
static const float wornColumn[11]={-15.75,-10.9,-6,-3.6,-2.4,1,6.75,12,13.2,14.4,18.25};
static const float4 wornSmall[20]={float4(-9.5,-7.47,10,.85),float4(-5,-6.5,5.5,.6),float4(-17.5,-5.1,20,.6),float4(-17.5,-4.25,19,.6),float4(-17.5,-3.35,20,.6),
    float4(-17,-1.5,-14.5,.6),float4(-13,-1.5,-9,.6),float4(-7.1,-1.5,-5,.6),float4(-3.6,-1.5,-2.2,.6),float4(-.5,-1.5,2.5,.6),float4(4,-1.5,9,.6),float4(10.25,-1.5,16,.6),
    float4(17,-1.5,19.5,.6),float4(-17.5,3.5,13.5,.6),float4(-17.5,4.35,19.7,.6),float4(-17.5,5.2,-4.5,.6),float4(8.5,5.2,19.7,.6),float4(-17,6.1,-10,.5),float4(11,6.1,19.7,.55),
    float4(-6.5,7.45,7.5,.6)};
float3 wornTable(float2 p,float aa){
    float ink=0;
    uint i;
    [loop] for(i=0;i<20u;++i) if(abs(p.y-wornSmall[i].y)<1+aa) ink=max(ink,wornScrawl(p,wornSmall[i],aa));
    const float row=clamp(round((p.y+.6)/.8),0,4);
    [loop] for(i=0;i<11u;++i) if(abs(p.x-wornColumn[i])<1+aa) ink=max(ink,wornScrawl(p,float4(wornColumn[i]-.5,-.6+.8*row,wornColumn[i]+.5,.55),aa));
    const float rule[4]={-5.72,-2.12,2.88,6.77};
    [loop] for(i=0;i<4u;++i) ink=max(ink,.7*wornBox(p,float4(-17.75,rule[i]-.06,21,rule[i]+.06),aa));
    ink=max(ink,max(wornBox(p,float4(18.2,-7.9,18.35,-6),aa),wornBox(p,float4(18.8,-7.4,19.6,-6.5),aa)));
    const float2 q=abs(p)-float2(20.5,6.37);
    const float plate=saturate(.5-(length(max(q,0))+min(max(q.x,q.y),0)-2)/aa);
    return lerp(float3(.155,.0014,.0010),lerp(float3(.42,.42,.41),float3(.012,.012,.012),ink),plate);
}
// The yellow one: a ring with three ticks, a triangle, the word and small print between them.
float3 wornYellow(float2 p,float aa){
    const float3 yellow=float3(.43,.305,.004),black=float3(.012,.012,.010);
    const float2 q=abs(p),ring=p-float2(-8.3,-.33);
    float ink=saturate(.5+(max(q.x-11.62,q.y-3.95))/aa)*saturate(.5-(max(q.x-12.17,q.y-4.5))/aa);
    ink=max(ink,saturate(.5+(.25-abs(length(ring)-1.95))/aa)*min(1,.5/aa));
    float tick=0;
    [unroll] for(int i=0;i<3;++i){
        const float2 way=i==0?float2(0,1):i==1?float2(-.866,-.5):float2(.866,-.5);
        tick=max(tick,wornBox(float2(dot(ring,way),dot(ring,float2(-way.y,way.x))),float4(1,-.27,2.55,.27),aa));
    }
    ink=max(ink,tick);
    const float2 t=float2(abs(p.x-7.6),p.y);
    const float in_=max(t.y-2.15,(t.x-(t.y+2.85)*.595)*.859); // how far outside the triangle
    ink=max(ink,saturate(.5-in_/aa)*saturate(.5+(in_+.62)/aa));
    ink=max(ink,wornLine(p,float4(-4.5,-2.77,4.4,1.5),0u,7u,aa));
    const float at=clamp(round((p.y+.85)/1.08),0,3),from[4]={-2.6,-2,-4.2,-4.6},to[4]={2.1,1.6,3.6,3.7};
    ink=max(ink,.75*wornScrawl(p,float4(from[uint(at)],-.85+1.08*at,to[uint(at)],.62),aa));
    return lerp(yellow,black,ink);
}
// The words of the name plate: ARMORED CORE, COCKPIT UNIT, MODEL, SERIAL, EN OUTPUT, MASS, LOAD LIMIT, CORE, INSPECTED. What is stamped
// into its white fields cannot be read.
float wornPlate(float2 p,float aa){
    float ink=max(wornLine(p,float4(-9.32,-6.25,9.02,2.1),80u,12u,aa),
                  wornLine(p,float4(-5.47,-3.65,5.16,1.35),92u,12u,aa));
    ink=max(ink,wornLine(p,float4(-10.8,-1.65,-6.75,1.15),104u,5u,aa));
    ink=max(ink,wornLine(p,float4(-10.8,0.2,-6.3,1.15),109u,6u,aa));
    ink=max(ink,wornLine(p,float4(-10.8,2.05,-3.85,1.15),115u,9u,aa));
    ink=max(ink,wornLine(p,float4(2.7,2.05,5.97,1.15),124u,4u,aa));
    ink=max(ink,wornLine(p,float4(-10.8,3.9,-3.85,1.15),128u,10u,aa));
    ink=max(ink,wornLine(p,float4(2.7,3.9,5.97,1.15),138u,4u,aa));
    ink=max(ink,wornLine(p,float4(-10.8,5.75,-3.85,1.15),142u,9u,aa));
    return ink;
}
float3 wornPicture(uint k,float2 p,float aa){
    float3 c=wornInk[1];
    [branch] if(k==7u) c=wornCaution(p,aa);
    else [branch] if(k==10u) c=wornYellow(p,aa);
    else [branch] if(k>7u) c=(k==8u?wornImportant(p,aa):wornTable(p,aa))*lerp(.62,1,smoothstep(-17.6,-17.1,p.x));
    else{
        const uint own=min(k,6u);
        uint i;
        [loop] for(i=wornFieldEnd[own];i<wornFieldEnd[own+1u];++i){
            const float4 r=wornField[min(i,25u)];
            c=lerp(c,wornInk[wornFieldInk[min(i,25u)]],wornBox(p,r,aa));
        }
        if(own==2u){ // white slanting stripes
            const float d=abs(frac((p.x+.62*(p.y-6.3)+2.6)/2.55)-.5)*2.55;
            c=lerp(c,wornInk[5]*.8,saturate(.5+(d-.55)/aa)*wornBox(p,float4(-3.5,5,5.4,7.55),aa));
        }
        [loop] for(i=wornScrawlEnd[own];i<wornScrawlEnd[own+1u];++i){
            const float4 r=wornScrawls[min(i,20u)];
            c=lerp(c,wornInk[wornScrawlInk[min(i,20u)]],wornScrawl(p,r,aa));
        }
        [branch] if(own==1u) c=lerp(c,wornInk[5],wornPlate(p,aa));
        [branch] if(wornWordLong[own]>0u) c=lerp(c,wornInk[own==0u?0u:5u],wornLine(p,wornWord[own],wornWordAt[own],wornWordLong[own],aa));
    }
    return c;
}
// Label k on the 4096 picture, `at` in its points: rgb, and in a how much of what lies under it stays (1 at the ground around it).
float4 wornDraw(uint k,float2 at){
    const float wide=1/wornPlace[k].z,aa=.6*wide;
    const float2 middle=wornSize[k].xy,half_=wornSize[k].zw;
    float4 sum=0;
    [loop] for(uint j=0;j<4;++j){
        const float2 p=(at-wornPlace[k].xy+float2(j&1?.25:-.25,j&2?.25:-.25))*wide,q=abs(p)-half_+wornRound[k];
        const float edge=k==7u?wornSlope(p+middle,0):length(max(q,0))+min(max(q.x,q.y),0)-wornRound[k];
        sum+=float4(wornPicture(k,clamp(p,.5*wide-half_,half_-.5*wide)+middle,aa),saturate(.5+edge/aa));
    }
    return sum/4;
}
// The grain: value noise that repeats after 32 cells of 2.4 mm, four points a cell. Red and green how it leans, blue how light it is.
float4 grainDraw(float2 at){
    const float2 x=(at-grainPlace)/4,i=floor(x),f=x-i,u=f*f*(3-2*f),du=6*f*(1-f),i0=i-32*floor(i/32),i1=i+1-32*floor((i+1)/32);
    const float a=grainHash(float3(i0,7)),b=grainHash(float3(i1.x,i0.y,7)),c=grainHash(float3(i0.x,i1.y,7)),d=grainHash(float3(i1,7));
    // .86: a cut through noise of three dimensions varies that much less
    const float3 s=.86*float3(2*du*float2(b-a+(a-b-c+d)*u.y,c-a+(a-b-c+d)*u.x),2*(a+(b-a)*u.x+(c-a)*u.y+(a-b-c+d)*u.x*u.y)-1);
    return float4(saturate(.5+float3(s.xy,.55-1.6*abs(s.z))/6),1);
}
)hlsl";
} // namespace ac6
