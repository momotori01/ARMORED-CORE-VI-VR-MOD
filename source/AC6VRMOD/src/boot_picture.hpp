#pragma once
// The outer monitor while it comes up: 3.75 seconds from the starter button to the picture, in step with the start sound
// (docs/boot_picture.md). Ignition keeps the time; nothing of this runs before the button or after the picture stands.
//
// Everything lies on the glass of the monitor or in a direction from the seat, never on the screen of one eye: the picture is
// the same thing for both eyes, and the view itself does not move.
#include "monitor.hpp"
#include "boot_names.hpp"
#include "purge_label.hpp"
#include "startup_panel.hpp"
#include "log.h"
#include "shader_cache.hpp"
#include "cabin_wreck.hpp"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <future>
#include <string>

namespace ac6 {
// Behind purgeLabelShader: words for the monitor and for the centre display (the cabin's shader has it too).
inline constexpr char bootWordsShader[]=R"hlsl(
float rise(float a,float b,float t){return smoothstep(a,b,t);}
float hump(float x){return exp(-x*x);}
static const uint bootLetters[87]={
    17,2,11,3,          // 0 MAIN
    1,9,14,             // 4 TOP
    10,8,13,1,          // 7 LEFT
    7,11,15,16,1,       // 11 RIGHT
    7,8,2,7,            // 16 REAR
    12,16,8,12,20,      // 20 CHECK
    9,20,               // 25 OK
    11,3,14,18,1,       // 27 INPUT
    0,6,3,12,           // 32 SYNC
    9,3,10,11,3,8,      // 36 ONLINE
    10,9,12,20,         // 42 LOCK
    7,8,2,4,6,          // 46 READY
    5,2,1,1,8,7,6,      // 51 BATTERY
    15,8,3,8,7,2,1,9,7, // 58 GENERATOR
    5,9,9,0,1,8,7,      // 67 BOOSTER
    13,12,0,            // 74 FCS
    2,12,0,             // 77 ACS
    17,9,3,11,1,9,7     // 80 MONITOR
};
static const float bootLead=2.75;       // Ignition::lead: before the sound, T below 0
// p: right and down from the first letter's corner, in cap heights. fw: one pixel in the same measure.
float bootWord(float2 p,uint first,uint n,float fw){
    p*=100;
    if(any(p<-14) || p.y>114 || p.x>132*float(n)) return 0;
    uint col=min(uint(max(p.x+10,0)/132),n-1u),id=bootLetters[first+col];
    p.x-=132*float(col)+(id==11u?48:0);
    return saturate(.5+(7.5-purgeGlyphDistance(p,id))/max(1.5,fw*100));
}
// The centre display while the monitor comes up (seconds of BootClock).
// again: the AC was down, and an ally has brought it back (panel_reboot.hpp). It says so before the instruments come.
float3 bootDisplay(float2 uv,float T,bool again){
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    const float cap=.074,wide=cap*.375;             // the display is 2.67 times as wide as high
    float fw=max(aa.x/wide,aa.y/cap);
    bool up=again && T>=3.02;
    uint word=up?46u:T<1.86?20u:T<2.62?27u:32u,n=T<2.62 || up?5u:4u;
    float2 p=float2((uv.x-.5)/wide+.66*float(n)-.10,(uv.y-.405)/cap);
    float ink=bootWord(p,word,n,fw)*rise(.78,.90,T);
    // One bar for all of it, in eight parts like the switches that began it.
    float2 q=float2((uv.x-.5)/.30,uv.y-.560);
    float at=(q.x+.5)*8,part=abs(frac(at)-.5),full=saturate((T-.80)/2.95)*8;
    float cell=saturate(.5+(.46-part)/max(fwidth(at),.001))*saturate(.5+(.0085-abs(q.y))/aa.y)*(abs(q.x)<.5);
    float lit_=saturate((full-floor(at))*3);
    float3 c=(up?float3(.10,.62,.22)*(1+.5*exp(-(T-3.02)*6)):float3(.33,.62,.68))*ink+cell*lerp(float3(.012,.026,.030),float3(.20,.42,.47),lit_)*rise(.70,.85,T);
    // The light behind it, first.
    c+=float3(.50,.76,1)*.010*rise(.25,.60,T)*(1+.7*hump((T-.42)/.10));
    return c;
}
// Before the first swell of the sound: the display goes through what hangs on the current, a row for each (Ignition::relay).
float3 bootTest(float2 uv,float T){
    static const uint2 names[6]={uint2(51,7),uint2(58,9),uint2(67,7),uint2(74,3),uint2(77,3),uint2(80,7)};
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    const float cap=.056,wide=cap*.375,first=.200,each=.108;
    int k=clamp(int(floor((uv.y-first+.026)/each)),0,5);
    float t=T+bootLead-.24-.33*k;                   // since its relay has closed
    float y=uv.y-first-each*k,fw=max(aa.x/wide,aa.y/cap);
    float name=bootWord(float2((uv.x-.215)/wide,y/cap),names[k].x,names[k].y,fw);
    float ok=bootWord(float2((uv.x-.745)/wide,y/cap),25u,2u,fw);
    // Its bar runs up in fits and starts, and stands.
    float run=saturate(t/.30),full=run<1?run*run*(3-2*run)*.92+.08*step(.5,frac(run*5)):1;
    float2 q=float2((uv.x-.605)/.095,y-.5*cap);
    float bar=saturate(.5+(.0100-abs(q.y))/aa.y)*saturate(.5+(1-abs(q.x))*.095/aa.x),lit_=saturate(.5+(full*2-1-q.x)*.095/aa.x);
    float sure=saturate((t-.32)/.03);
    float3 c=float3(.33,.62,.68)*name*(.72+.6*exp(-max(t,0)*9))
            +bar*lerp(float3(.012,.026,.030),float3(.20,.42,.47),lit_)
            +float3(.10,.62,.22)*ok*sure*(1+.8*exp(-max(t-.32,0)*9));
    return c*saturate(t/.04)*(1-rise(-.30,-.06,T));
}
// The lamps of the cabin: which place comes when, in cells of 6 cm. The same for both eyes.
float bootLampOn(float3 p,float T){
    float3 cell=floor(p/.06);
    float when=.10+2.2*frac(dot(cell,float3(.3819,.6180,.2360))),t=T+bootLead-when;
    return t<=0?0:saturate(t/.05)*(1+.5*exp(-t*8));
}
// The instruments come up one after another, then the word.
float3 bootGauges(float2 uv,float3 c,float T,bool again){
    float2 aa=max(fwidth(uv),float2(.0005,.0013));
    float start=uv.y<.235?3.76:uv.y<.340?3.84:uv.y<.470?3.94:uv.y<.612?4.02:uv.x<.47?4.10:4.16;
    float p=saturate((T-start)/.26);
    p=1-(1-p)*(1-p);
    float front=lerp(-.06,1.08,p);
    c=c*smoothstep(0,.05,front-uv.x)+float3(.54,.95,1)*(.13*hump((uv.x-front+.02)/.022)*step(.001,p)*step(p,.999)*step(.02,uv.y)*step(uv.y,.98)+.004);
    if(uv.x<.46 && uv.y>.835){
        const float cap=.074,wide=cap*.375;
        bool sure=T>=4.30;
        uint n=sure && !again?6u:5u;
        float2 at=float2((uv.x-.240)/wide+.66*float(n)-(sure && !again?.42:.10),(uv.y-.872)/cap);
        float ink=bootWord(at,again?46u:sure?36u:20u,n,max(aa.x/wide,aa.y/cap));
        c+=float3(.54,.95,1)*ink*(sure?.62+.80*exp(-(T-4.30)*7):.20*rise(3.80,3.95,T))*(1-rise(5.5,6.05,T));
    }
    return c;
}
)hlsl";
inline constexpr char bootPictureShader[]=R"hlsl(
// Behind startupPanelShader, purgeLabelShader, monitorShader and BootNames::shader().
cbuffer Boot:register(b0){
    float4 rightAxis,upAxis,forwardAxis,origin,frustum; // as in the cabin's shader
    float4 collar;                  // the neck: seat position, radius
    float4 port,starboard;          // the shoulders: seat position, radius
    float4 clock;                   // seconds of BootClock, 1 = there is a picture, seams style, phase of the sockets
    float4 tilt;                    // the sine of the seat's tilt against the AC, for the arms and for the neck; height and depth of the lid of the legs, 0 none
    float4 hangLeft,hangRight;      // the ends of the holders of the shoulder weapons: seat position, radius
};
Texture2D sharp:register(t0);       // this eye's picture of the game
Texture2D soft:register(t1);        // the same, linear, half the size and smaller
SamplerState taps:register(s0);
struct Screen { float4 clip:SV_Position; float3 ray:TEXCOORD0; float2 uv:TEXCOORD1; };
Screen vs(uint id:SV_VertexID){
    float2 p=float2(id==1?3:-1,id==2?3:-1);
    Screen v;
    v.clip=float4(p,1,1);           // the far end, as the monitor
    v.uv=float2(.5+.5*p.x,.5-.5*p.y);
    v.ray=rightAxis.xyz*lerp(frustum.x,frustum.y,v.uv.x)+upAxis.xyz*lerp(frustum.z,frustum.w,v.uv.y)+forwardAxis.xyz;
    return v;
}
// Smooth noise in steps of one unit, 0..1.
float drift(float2 p){
    float2 i=floor(p),f=p-i;
    f=f*f*(3-2*f);
    return lerp(lerp(monitorHash(i),monitorHash(i+float2(1,0)),f.x),lerp(monitorHash(i+float2(0,1)),monitorHash(i+1),f.x),f.y);
}
// The picture out of focus. A cubic between the texels: no squares, however small the level.
float3 cubic(float2 uv,float level){
    float w,h,n;
    soft.GetDimensions(uint(level),w,h,n);
    float2 size=float2(w,h),at=uv*size-.5,i=floor(at),f=at-i;
    float2 a=f*f,b=a*f;
    float2 w0=(1-f)*(1-f)*(1-f)/6,w1=(4-6*a+3*b)/6,w3=b/6,w2=1-w0-w1-w3;
    float2 g0=w0+w1,g1=w2+w3,p0=(i+w1/g0-.5)/size,p1=(i+1.5+w3/g1)/size;
    return (soft.SampleLevel(taps,p0,level).rgb*g0.x+soft.SampleLevel(taps,float2(p1.x,p0.y),level).rgb*g1.x)*g0.y+
           (soft.SampleLevel(taps,float2(p0.x,p1.y),level).rgb*g0.x+soft.SampleLevel(taps,p1,level).rgb*g1.x)*g1.y;
}
float3 crisp(float2 uv){
    float3 c=sharp.SampleLevel(taps,uv,0).rgb;
    return origin.w<.5?pow(saturate(c),2.2):c;
}
// 0 = as it is, 1 = half the size, 2 = a quarter ..
float3 blurred(float2 uv,float amount){
    if(amount<=.001) return crisp(uv);
    if(amount<1) return lerp(crisp(uv),cubic(uv,0),amount);
    float level=min(amount-1,7),whole=floor(level);
    return lerp(cubic(uv,whole),cubic(uv,whole+1),level-whole);
}
// Where a direction from the seat lies in this eye's picture. A way that both eyes share: as if far away.
float2 seenAt(float az,float el){
    float3 r=float3(sin(az)*cos(el),sin(el),cos(az)*cos(el));
    float3 v=float3(dot(r,rightAxis.xyz),dot(r,upAxis.xyz),dot(r,forwardAxis.xyz));
    float z=max(v.z,.02);
    return clamp(float2((v.x/z-frustum.x)/(frustum.y-frustum.x),(frustum.z-v.y/z)/(frustum.z-frustum.w)),.002,.998);
}
// The inside of the core, where the monitor stands in front of it: hoops, stringers, plates and rivets.
// rgb: lit from the front. a: how far round from straight ahead, 0..1.
float4 hull(float3 eye,float3 ray,float corner){
    const float3 mid=float3(0,1.02,-.18),size=float3(1.16,.90,1.55);
    float n=lerp(5,2.4,corner);
    float3 e=(eye-mid)/size,r=ray/size;
    float t=1/pow(dot(pow(abs(r),n),1),1/n);
    [unroll] for(int i=0;i<5;++i) t/=max(.2,pow(dot(pow(abs(e+r*t)+1e-6,n),1),1/n));
    float3 p=eye+ray*t-mid,q=p/size;
    float round=atan2(p.x,p.y+.35),arc=round*1.05;
    // Along: a hoop every 34 cm, every second one heavy. Around: a stringer every 12 degrees.
    float hoop=p.z/.34,ring=floor(hoop+.5),z=(hoop-ring)*.34,heavy=step(.5,frac(ring*.5+.25)*1.0);
    float bar=arc/.22,rib=floor(bar+.5),x=(bar-rib)*.22;
    float hw=lerp(.020,.040,heavy);
    const float calm=smoothstep(.10,.30,acos(clamp(normalize(p).z,-1.,1.))/3.14159265); // straight ahead they would all meet
    float fz=max(fwidth(p.z),1e-4),fx=max(fwidth(arc),1e-4);
    fx=min(fx,.02);
    float onHoop=saturate(.5+(hw-abs(z))/fz),onBar=calm*saturate(.5+(.011-abs(x))/fx);
    float near=min(abs(z)-hw,abs(x)-.011);
    float2 plate=float2(floor(hoop),floor(bar));
    float tone=.42+.30*monitorHash(plate+9);
    // Plates sit behind the frame: dark along it. A step across some of them, an access panel on others.
    float c=tone*(.38+.62*lerp(1,smoothstep(0,.055,near),calm));
    float2 in_=float2(frac(hoop)-.5,frac(bar)-.5);
    float pick=monitorHash(plate+31);
    if(pick>.55){
        float2 box=abs(in_)-float2(.26,.24);
        float side=max(box.x*.34,box.y*.22);
        c*=1-.45*saturate(.5+(.0028-abs(side))/max(fz,fx));
        c*=side<0?1.18:1;
    }
    // The frame catches the light on the side that looks ahead.
    float hoopTone=.70+.55*saturate(z/hw*.5+.5)*(1-saturate((abs(z)-hw*.62)/(hw*.38)))-.30*saturate((-z-hw*.55)/(hw*.45));
    c=lerp(c,.80,onBar);
    c=lerp(c,hoopTone,onHoop);
    // Rivets in two rows on every hoop.
    float along=frac(arc/.055)-.5;
    float2 dot_=float2(along*.055,abs(z)-hw*.68);
    c+=.35*onHoop*saturate(.5+(.0042-length(dot_))/max(fz,fx));
    float3 normal=normalize(pow(abs(q)+1e-4,n-1)*sign(q)/size);
    float ahead=saturate(.5+.5*p.z/size.z);
    float light=(.10+.90*ahead*ahead)*(.45+.55*saturate(.6-.55*normal.y));
    return float4(c*light*float3(.86,.98,1.06),0);
}
// Each panel of the monitor: its own share (brightness, order of the blocks), and how late it comes.
// Numbers, not monitorHash: every GPU rounds the sine of a large number in its own way, and the look is agreed with these.
static const float2 panelOwn[16]={
    float2(0.175781,0.000000),float2(0.201172,0.620606),float2(0.281128,0.705566),float2(0.453125,0.607422),
    float2(0.144531,0.625000),float2(0.867188,0.906250),float2(.38,.66),float2(.52,.74),
    float2(.30,.42),float2(.47,.50),float2(.62,.82),float2(.36,.88),
    float2(.24,.33),float2(.42,.60),float2(.55,.95),float2(.42,.60)};
)hlsl" R"hlsl(
float4 bootPicture(float3 eye,float3 ray,float2 uv)
{
    const float T=clock.x;
    Seams g=seamsOf(clock.z);
    if(monitorFill(eye,g)>=1) return float4(0,0,0,1);
    MonitorPoint m=monitorPoint(eye,ray,g);
    const bool there=clock.y>.5;
    // Which panel, how late it is, and where on it. All of this lies on the glass: the same for both eyes.
    const float2 own_=panelOwn[min(m.panel,15u)];
    const float id=own_.x,late=own_.y;
    float3 s=normalize(m.p-float3(0,1.05,-.28));
    float2 w=m.wrap,fw=max(fwidth(w),1e-5);
    if(any(fw>.05)) fw=.001;                // across the edge of two ways to unroll it
    float3 gap=abs(m.lines.xyz);
    const bool out_=m.lines.x>0,below=m.lines.y<0;
    float edge=min(gap.x,abs(m.lines.w)+.02);
    if(out_) edge=min(edge,min(gap.y,below?min(gap.z,abs(m.more.x)):min(abs(m.more.y),abs(m.more.z))));
    const float round=acos(clamp(s.z,-1.,1.))/3.14159265;
    float3 c=0;

    // 1. Power. The light behind each panel comes up on its own: from its edges, unevenly, not all at once.
    float on=T-.03-.50*late;
    float lamp=on>0?(1-exp(-on*8))*(1+.35*hump((on-.16)/.07)-(m.panel==0?0:.42)*hump((on-.27)/.026)):0;
    float cloud=.55*drift(w*6.5+id*40)+.45*drift(w*17+id*90);
    float leak=.62*exp(-edge/.030)+.38*exp(-edge/.15);
    float idle=lerp(1,.45,rise(.62,1.15,T))*(1-.80*rise(2.0,2.9,T))*(1-rise(3.0,3.55,T));
    c+=float3(.50,.76,1)*lamp*idle*(.0032+.066*leak*(.35+1.05*cloud*cloud)+.020*cloud*cloud*cloud);
    // Before that, as the current reaches it: the rim of each panel, one after another, still without a picture.
    float rim_=T+1.32-1.15*late;
    if(rim_>0) c+=float3(.50,.76,1)*(.60*exp(-edge/.0045)+.10*exp(-edge/.030))*saturate(rim_/.06)*(.10+.12*exp(-rim_*5))*(1-rise(.10,.75,T));
    // The line of the picture tube, as a glow that opens and is gone.
    {
        float open_=rise(.04,.62,T),wide=lerp(.008,.34,open_*open_),reach=3.5*rise(.02,.42,T);
        float az=abs(atan2(s.x,s.z));
        float power=rise(.02,.24,T)*(1-rise(.28,.78,T));
        float line_=hump(s.y/wide)*(.36*.040/(.040+wide)+.004)+.022*hump(s.y/(wide*2.2+.05));
        c+=float3(.66,.86,1)*line_*power*(1-smoothstep(reach*.45,reach,az))*(.82+.36*cloud);
    }

    // 3. The outside. Per panel: when it comes, how bright it is.
    float own=T-.26*late*(1-rise(2.25,2.9,T));
    float feed=there?rise(1.80,2.20,own):0,hint=there?.085*rise(1.0,1.5,own)*(1-feed):0;
    if(feed+hint>0){
        float3 d=normalize(ray);
        float az=atan2(d.x,d.z),el=asin(clamp(d.y,-1.,1.));
        // Rows that slip, less and less.
        float tick=floor(T*11),torn=1-rise(2.05,3.0,own);
        float row=floor(w.y/.034+7*id),slip=monitorHash(float2(row,tick+id*31));
        az+=torn*step(.66,slip)*(slip-.83)*.24;
        // Coarse squares first, then finer ones.
        float cell=own<2.02?.050:own<2.22?.028:own<2.44?.015:own<2.66?.0075:0;
        if(cell>0){az=(floor(az/cell)+.5)*cell;el=(floor(el/cell)+.5)*cell;}
        // Focus: far out, through, a little past it, there.
        float blur=T<3.02?lerp(6.2,0,pow(rise(1.7,3.02,T),.85)):T<3.24?2.5*rise(3.02,3.24,T):2.5*(1-rise(3.24,3.64,T));
        blur+=1.1*(1-rise(1.9,2.8,own))*id;
        float split=.017*(1-rise(2.2,3.45,T))+.0022*(1-rise(3.3,3.66,T));
        float3 p;
        p.g=blurred(seenAt(az,el),blur).g;
        p.r=blurred(seenAt(az+split,el),blur).r;
        p.b=blurred(seenAt(az-split,el),blur).b;
        // Too much light first. Never more of it than a bright day: the mean of the picture sets the limit.
        float mean=max(.004,dot(soft.SampleLevel(taps,.5,20).rgb,float3(.2126,.7152,.0722)));
        float stops=(id-.42)*2.6*(1-rise(1.95,2.75,T))+1.55*rise(1.9,2.35,T)*(1-rise(2.45,3.42,T))-.30*hump((T-3.46)/.10);
        float gain=min(exp2(stops),max(1,.26/mean));
        float haze=saturate(gain-1);
        p=p*gain+haze*.30*max(0,cubic(seenAt(az,el),5)-.02);
        // Bright parts bend instead of clipping, until the exposure is right.
        float3 bent=p/(1+max(0,p-.45)*.9);
        p=lerp(p,bent,1-rise(3.3,3.7,T));
        float y=dot(p,float3(.2126,.7152,.0722));
        float colour=rise(2.50,3.30,T)*(1+.16*hump((T-3.34)/.16));
        p=max(0,lerp(y*lerp(float3(.84,1.0,1.10),1,rise(2.6,3.2,T)),p,colour));
        c+=p*feed+y*hint*float3(.7,.95,1.1);
    }

    // 4. The core itself is in the way first. Then it is taken out of the picture, from straight ahead to the back:
    // what is left at the end are the patches on the neck and the shoulders.
    float shell=there?rise(2.22,2.62,T-.12*late):0,signal=0;
    if(shell>0 && T<3.62){
        float2 grid=float2(.024,.012),cellAt=floor(w/grid),in2=frac(w/grid);
        float h=monitorHash(cellAt+5),band=monitorHash(float2(cellAt.y,41));
        float gone=(T-2.66)/.88*1.42-(1.10*round+.10*h+.12*band+.02);
        if(gone<.10){
            float3 wall=hull(eye,normalize(ray),g.corner.x).rgb;
            float keep=gone<0?1:step(gone*11+.10,h);
            c=lerp(c,wall*.105+c*.10,shell*.86*keep);
            // The front of it: cells that light up, a few ahead of the others.
            float front=hump((gone+.012)/.030);
            float2 rim=min(in2,1-in2)*grid;
            float frame_=1-smoothstep(.0008,.0008+max(fw.x,fw.y),min(rim.x,rim.y));
            signal=front*(.10+.55*step(.62,h)+.40*frame_)*shell;
            c+=float3(.035,.190,.235)*signal*(keep>0?1:.4);
        }
    }

)hlsl" R"hlsl(
    // Lines of the panel, and grain that sits on the glass.
    float rough=there?lerp(.62,.05,rise(1.9,3.45,T))*rise(.9,1.4,T):0;
    if(rough>0){
        float2 grain=floor(w/.0027);
        float n=monitorHash(grain+floor(T*12)*float2(17,31))-.5;
        float fine=saturate(.0040/max(fw.x,fw.y)-.6);
        c*=1+1.5*rough*n*fine;
        float lines_=.5+.5*sin(w.y*6.2831853/.0088);
        c*=1+(lines_-.5)*.55*rough*saturate(1.6-3*fw.y/.0088);
        float roll=frac(w.y/1.9-T*.42+id)-.5;
        c*=1+.16*rough*hump(roll/.07);
    }

    // 2. The test of each panel: a thin grid, marks to line up, a word. It opens from the middle.
    float test=T-.84-.30*late,marks=rise(0,.05,test)*(1-rise(3.72,3.75,T));
    if(marks>0){
        float far=length(float2(w.x*.85,(w.y-1.06)*1.15)),front=test*1.9,shown=smoothstep(0,.10,front-far);
        float faint=1-.55*rise(1.8,2.3,T)-.45*rise(2.5,3.2,T);
        float2 a=abs(frac(w/.15+.5)-.5)*.15,b=abs(frac(w/.03+.5)-.5)*.03;
        float2 la=saturate(.5+(.00055-a)/fw)*saturate(.0011/fw),lb=saturate(.5+(.0003-b)/fw)*saturate(.0006/fw)*saturate(1.5-fw/.010);
        float ink=.075*max(la.x,la.y)+.020*max(lb.x,lb.y)*(.4+.6*cloud);
        // The edge of the opening is brighter for a moment.
        float lead=hump((front-far-.03)/.045)*(1-rise(1.5,1.9,T));
        float3 light_=float3(.42,.86,1)*(ink*faint*shown*(1+2.2*lead)+.010*lead);
        // Crosses at every second corner of the grid, in two colours until the picture is one.
        float off=.0085*(1-rise(2.6,3.58,T)*(1+.18*hump((T-3.36)/.09)));
        float keepCross=rise(.10,.30,front-far)*(1-.55*rise(2.0,2.6,T));
        [unroll] for(int i=0;i<2;++i){
            float2 at=abs(frac((w-float2(i?off:-off,0))/.30)-.5)*.30;
            float2 arm=float2(max(at.x-.0090,0)+at.y,max(at.y-.0090,0)+at.x);
            float cross_=saturate(.5+(.00085-min(arm.x,arm.y))/max(fw.x,fw.y));
            light_+=(i?float3(.10,.62,.85):float3(.85,.34,.16))*cross_*.34*keepCross;
        }
        c+=light_*marks;
        // Name and state, once on every panel that has room for them.
        float2 way=float2(atan2(s.x,s.z),asin(clamp(s.y,-1.,1.)))*.8;
        // MonitorSettings::style: the row of the core. One panel at the back (4) is named on both sides.
        float2 home=bootNames[16*(uint(clock.z+.5)&31u)+(m.panel==4 && way.x>0?5u:m.panel)];
        float2 t=float2(way.x-home.x,home.y-way.y);
        if(t.x>-.01 && t.x<.20 && t.y>-.01 && t.y<.080){
            const float cap=.0140;
            float2 fine=fwidth(way);
            float pix=any(fine>.05)?.001:max(fine.x,fine.y);
            bool top=m.panel==1 || m.panel==12,rear=m.panel==4 || m.panel==5,right=(m.panel&1u)!=0;
            uint name=m.panel==0?0u:top?4u:rear?16u:right?11u:7u;
            uint length_=top?3u:m.panel>0 && !rear && right?5u:4u;
            uint word=test<.55?20u:own<1.86?25u:own<2.62?27u:32u,letters=test<.55?5u:own<1.86?2u:own<2.62?5u:4u;
            float full=saturate(test<.55?test/.55:own<1.86?1:own<2.62?(own-1.86)/.76:(own-2.62)/1.0);
            float a1=bootWord(t/cap,name,length_,pix/cap),b1=bootWord((t-float2(0,.0270))/cap,word,letters,pix/cap);
            float2 bar=abs(t-float2(.045,.0520))-float2(.045,.0022);
            float box=saturate(.5-max(bar.x,bar.y)/pix),fill=t.x<.09*full?1:.16;
            float good=word==25u?1:0;
            c+=(float3(.30,.50,.56)*a1+lerp(float3(.42,.66,.72),float3(.30,.95,.52),good)*b1+float3(.24,.52,.60)*box*fill)*.62*rise(.02,.10,test);
        }
    }
    float4 result=float4(max(c,0),1);

    // The patches that stay, and the seams, as the monitor draws them from now on.
    float4 socket=monitorSocketsTilted(eye,ray,tilt.xy,float2(port.w,starboard.w),port.xyz,starboard.xyz,collar,monitorWaist(tilt.zw),hangLeft,hangRight,clock.w,0,0,0);
    float4 panel=monitorPanels(m,g.ink);
    socket.a*=rise(2.75,3.45,T-.4*round);
    panel.a*=rise(.0,.55,on)*.999;
    result.rgb=lerp(result.rgb,socket.rgb,socket.a);
    result.rgb=lerp(result.rgb,panel.rgb*lerp(.55,1,rise(2.0,3.4,T)),panel.a);
    return result;
}
float4 ps(Screen v):SV_Target{
    float4 c=bootPicture(origin.xyz,v.ray,v.uv);
    if(origin.w<.5) c.rgb=pow(saturate(c.rgb),1/2.2);
    return c;
}
)hlsl";
class BootPicture {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr UINT constants=48,more=8,levels=12;
    static constexpr DXGI_FORMAT softFormat=DXGI_FORMAT_R11G11B10_FLOAT;
    // The next smaller size, wide enough that nothing crawls. Linear light.
    static constexpr char smaller[]=R"hlsl(
cbuffer Size:register(b0){float2 texel;float2 into;float encoded;};
Texture2D from:register(t0);
SamplerState taps:register(s0);
float4 vs(uint id:SV_VertexID):SV_Position{return float4(id==1?3:-1,id==2?3:-1,0,1);}
float3 tap(float2 uv){
    float3 c=from.SampleLevel(taps,uv,0).rgb;
    return encoded>.5?pow(saturate(c),2.2):c;
}
float4 ps(float4 pos:SV_Position):SV_Target{
    float2 uv=pos.xy*into,d=texel*.75;
    return float4((tap(uv-d)+tap(uv+d)+tap(uv+float2(d.x,-d.y))+tap(uv+float2(-d.x,d.y)))*.25,1);
}
)hlsl";
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> picture,half,down;
    Ptr<ID3D12DescriptorHeap> views,targets;
    Ptr<ID3D12Resource> soft;
    ID3D12Resource* source{};
    UINT increment{},step{},count{};
    bool refused{};
    D3D12_GPU_DESCRIPTOR_HANDLE pair(UINT n) const {
        auto at=views->GetGPUDescriptorHandleForHeapStart();
        at.ptr+=UINT64(n)*2*increment;
        return at;
    }
    // The blurred sizes of the copy. Once: the cabin never replaces its copy.
    bool reserve(ID3D12Device* d,ID3D12Resource* copy,DXGI_FORMAT format){
        if(source==copy) return true;
        if(source || refused) return false;
        const auto from=copy->GetDesc();
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=std::max<UINT64>(1,from.Width/2);desc.Height=std::max<UINT>(1,from.Height/2);
        desc.DepthOrArraySize=desc.SampleDesc.Count=1;
        desc.Format=softFormat;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        for(count=1;count<levels && (std::max<UINT64>(desc.Width,desc.Height)>>count);++count);
        desc.MipLevels=UINT16(count);
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                                             nullptr,IID_PPV_ARGS(&soft)))){
            refused=true;
            LOGE("Monitor power-up: no memory for the blurred picture");
            return false;
        }
        auto cpu=views->GetCPUDescriptorHandleForHeapStart();
        cpu.ptr+=SIZE_T(2)*increment;                                        // pair 0 stays without a picture
        auto rtv=targets->GetCPUDescriptorHandleForHeapStart();
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        const auto put=[&](ID3D12Resource* r,DXGI_FORMAT f,UINT first,UINT n){
            v.Format=f;v.Texture2D.MostDetailedMip=first;v.Texture2D.MipLevels=n;
            d->CreateShaderResourceView(r,&v,cpu);cpu.ptr+=increment;
        };
        put(copy,format,0,1);put(soft.Get(),softFormat,0,count);             // 1: the picture
        put(copy,format,0,1);put(nullptr,softFormat,0,1);                    // 2: the first half size
        for(UINT i=1;i<count;++i){put(soft.Get(),softFormat,i-1,1);put(nullptr,softFormat,0,1);}
        for(UINT i=0;i<count;++i){
            D3D12_RENDER_TARGET_VIEW_DESC t{softFormat,D3D12_RTV_DIMENSION_TEXTURE2D};
            t.Texture2D.MipSlice=i;
            d->CreateRenderTargetView(soft.Get(),&t,rtv);rtv.ptr+=step;
        }
        source=copy;
        return true;
    }
    void bind(ID3D12GraphicsCommandList* l,ID3D12PipelineState* p,UINT n){
        l->SetPipelineState(p);
        l->SetGraphicsRootSignature(root.Get());
        ID3D12DescriptorHeap* heaps[]{views.Get()};
        l->SetDescriptorHeaps(1,heaps);
        l->SetGraphicsRootDescriptorTable(1,pair(n));
        l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
    struct Code {Ptr<ID3DBlob> vs,ps,smallVs,smallPs,wreck;std::string error,wreckError;};
    static Code compile(){
        Code c;
        const std::string text=std::string(startupPanelShader)+purgeLabelShader+monitorShader+BootNames::shader()+bootWordsShader+bootPictureShader;
        const auto one=[&](const char* s,size_t n,const char* entry,const char* target,Ptr<ID3DBlob>& out){
            Ptr<ID3DBlob> error;
            if(FAILED(shadercache::compile(s,n,"boot picture",entry,target,0,&out,&error)) && c.error.empty())
                c.error=error?static_cast<char*>(error->GetBufferPointer()):"error";
        };
        one(text.data(),text.size(),"vs","vs_5_0",c.vs);one(text.data(),text.size(),"ps","ps_5_0",c.ps);
        one(smaller,sizeof(smaller)-1,"vs","vs_5_0",c.smallVs);one(smaller,sizeof(smaller)-1,"ps","ps_5_0",c.smallPs);
        const std::string more=text+wreckShader;
        std::string before;
        std::swap(before,c.error);
        one(more.data(),more.size(),"wreckPs","ps_5_0",c.wreck);             // without it the AC still starts
        c.wreckError=c.error;c.error=before;
        return c;
    }
    std::future<Code> work;
public:
    // The compiler takes about a second: beside that of the cabin's own shader.
    void prepare(){work=std::async(std::launch::async,compile);}
    bool ready() const {return picture!=nullptr;}
    bool open(ID3D12Device* d,DXGI_FORMAT format){
        if(!work.valid()) prepare();
        const Code code=work.get();
        if(!code.error.empty()){
            LOGE("Monitor power-up shader: %s",code.error.c_str());
#ifdef AC6VR_SIMULATED_XR
            std::fputs(code.error.c_str(),stderr);
#endif
            return false;
        }
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV,2,0,0,0};
        D3D12_ROOT_PARAMETER p[3]{};
        p[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[0].Constants={0,0,constants};
        p[1].ParameterType=D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;p[1].DescriptorTable={1,&range};p[1].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        p[2].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;p[2].Constants={1,0,more};p[2].ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC s{};
        s.Filter=D3D12_FILTER_MIN_MAG_MIP_LINEAR;s.AddressU=s.AddressV=s.AddressW=D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        s.MaxLOD=D3D12_FLOAT32_MAX;s.ShaderVisibility=D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC desc{3,p,1,&s,D3D12_ROOT_SIGNATURE_FLAG_NONE};
        Ptr<ID3DBlob> data,error;
        if(FAILED(D3D12SerializeRootSignature(&desc,D3D_ROOT_SIGNATURE_VERSION_1,&data,&error)) ||
           FAILED(d->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        increment=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        step=d->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,2*(levels+2),D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&views)))) return false;
        // Pair 0: no picture yet.
        D3D12_SHADER_RESOURCE_VIEW_DESC none{};
        none.Format=DXGI_FORMAT_R8G8B8A8_UNORM;none.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        none.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;none.Texture2D.MipLevels=1;
        auto cpu=views->GetCPUDescriptorHandleForHeapStart();
        for(UINT i=0;i<h.NumDescriptors;++i,cpu.ptr+=increment) d->CreateShaderResourceView(nullptr,&none,cpu);
        h={D3D12_DESCRIPTOR_HEAP_TYPE_RTV,levels,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        if(FAILED(d->CreateDescriptorHeap(&h,IID_PPV_ARGS(&targets)))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC g{};
        g.pRootSignature=root.Get();
        g.RasterizerState.FillMode=D3D12_FILL_MODE_SOLID;g.RasterizerState.CullMode=D3D12_CULL_MODE_NONE;
        g.BlendState.RenderTarget[0].RenderTargetWriteMask=D3D12_COLOR_WRITE_ENABLE_ALL;
        g.PrimitiveTopologyType=D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        g.SampleMask=UINT_MAX;g.SampleDesc.Count=g.NumRenderTargets=1;
        g.VS={code.smallVs->GetBufferPointer(),code.smallVs->GetBufferSize()};
        g.PS={code.smallPs->GetBufferPointer(),code.smallPs->GetBufferSize()};
        g.RTVFormats[0]=softFormat;
        if(FAILED(d->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&half)))) return false;
        // At the far end, behind the cabin, as the monitor.
        g.VS={code.vs->GetBufferPointer(),code.vs->GetBufferSize()};
        g.PS={code.ps->GetBufferPointer(),code.ps->GetBufferSize()};
        g.RasterizerState.DepthClipEnable=TRUE;
        g.DepthStencilState.DepthEnable=TRUE;g.DepthStencilState.DepthWriteMask=D3D12_DEPTH_WRITE_MASK_ZERO;
        g.DepthStencilState.DepthFunc=D3D12_COMPARISON_FUNC_LESS_EQUAL;
        g.DSVFormat=DXGI_FORMAT_D32_FLOAT;g.RTVFormats[0]=format;
        if(FAILED(d->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&picture)))) return false;
        if(code.wreckError.empty()){
            g.PS={code.wreck->GetBufferPointer(),code.wreck->GetBufferSize()};
            if(FAILED(d->CreateGraphicsPipelineState(&g,IID_PPV_ARGS(&down)))) down.Reset();
        }
        if(!down){
            LOGE("Emergency camera picture unavailable: %s",code.wreckError.c_str());
#ifdef AC6VR_SIMULATED_XR
            std::fputs(code.wreckError.c_str(),stderr);
#endif
        }
        return true;
    }
    // copy: this eye's picture of the game, PIXEL_SHADER_RESOURCE. Changes the target, the viewport and the root state.
    bool spread(ID3D12Device* d,ID3D12GraphicsCommandList* l,ID3D12Resource* copy,DXGI_FORMAT format,bool encoded){
        if(!ready() || !copy || !reserve(d,copy,format)) return false;
        auto size=copy->GetDesc();
        UINT64 w=size.Width;UINT h=size.Height;
        auto rtv=targets->GetCPUDescriptorHandleForHeapStart();
        for(UINT i=0;i<count;++i,rtv.ptr+=step){
            const UINT64 tw=std::max<UINT64>(1,w/2);const UINT th=std::max<UINT>(1,h/2);
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={soft.Get(),i,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET};
            l->ResourceBarrier(1,&b);
            l->OMSetRenderTargets(1,&rtv,FALSE,nullptr);
            const D3D12_VIEWPORT port{0,0,float(tw),float(th),0,1};
            const D3D12_RECT all{0,0,LONG(tw),LONG(th)};
            l->RSSetViewports(1,&port);l->RSSetScissorRects(1,&all);
            bind(l,half.Get(),2+i);
            const float c[]{1.f/float(w),1.f/float(h),1.f/float(tw),1.f/float(th),!i && encoded?1.f:0.f};
            l->SetGraphicsRoot32BitConstants(0,5,c,0);
            l->DrawInstanced(3,1,0,0);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            l->ResourceBarrier(1,&b);
            w=tw;h=th;
        }
        const D3D12_VIEWPORT port{0,0,float(size.Width),float(size.Height),0,1};
        const D3D12_RECT all{0,0,LONG(size.Width),LONG(size.Height)};
        l->RSSetViewports(1,&port);l->RSSetScissorRects(1,&all);
        return true;
    }
    // view: the constants of the cabin. The target and the depth are bound. The caller puts its own root state back.
    void draw(ID3D12GraphicsCommandList* l,const float (&view)[60],float seconds,bool seen,float seams,const float* tilt){
        put(l,picture.Get(),view,seconds,seen,seams,tilt);
        l->DrawInstanced(3,1,0,0);
    }
    // The monitor of an AC that is down (cabin_wreck.hpp). The same terms as draw().
    struct Wreck {float phase,seconds,running,ran;const float* flash;};      // flash: the light of a spark, position and power
    bool wreckReady() const {return down!=nullptr;}
    void wreck(ID3D12GraphicsCommandList* l,const float (&view)[60],const Wreck& w,bool seen,float seams,const float* tilt){
        put(l,down.Get(),view,w.seconds,seen,seams,tilt);
        const float c[more]{w.phase,w.running,w.ran,0,w.flash[0],w.flash[1],w.flash[2],w.flash[3]};
        l->SetGraphicsRoot32BitConstants(2,more,c,0);
        l->DrawInstanced(3,1,0,0);
    }
private:
    void put(ID3D12GraphicsCommandList* l,ID3D12PipelineState* with,const float (&view)[60],float seconds,bool seen,float seams,const float* tilt){
        float c[constants];
        memcpy(c,view,20*sizeof(float));                                     // the eye and its frame
        memcpy(c+20,view+28,4*sizeof(float));                                // the neck
        memcpy(c+24,view+32,3*sizeof(float));c[27]=view[25];                 // the shoulders
        memcpy(c+28,view+36,3*sizeof(float));c[31]=view[26];
        c[32]=seconds;c[33]=seen?1.f:0.f;c[34]=seams;c[35]=view[24];
        memset(c+36,0,4*sizeof(float));
        c[36]=tilt[0]; c[37]=tilt[2];                                        // the seat against the AC, sines: cabinState[40] and [42]
        if(tilt[7]>0){c[38]=8*std::round(tilt[7]*200)+tilt[5]+4;c[39]=tilt[6];}                          // the lid of the legs: cabinState[44]
        memcpy(c+40,tilt+28,8*sizeof(float));                                // the holders of the shoulder weapons: cabinState[68]
        bind(l,with,seen?1:0);
        l->SetGraphicsRoot32BitConstants(0,constants,c,0);
    }
};
} // namespace ac6
