#pragma once
#include "monitor_seams.hpp"

namespace ac6 {
inline const std::string monitorShader = MonitorSeams::shader() + R"AC6MON(
// The old common display. The cabin's own parts are still cut to it.
static const float nose=.7371+.27*.4894;
static const float eave=1.385,lid=1.62,floorY=-.035;
static const float curve=(.6029-.4647)/(.8634*.8634);
static const float waist=.6029-(.6029-.4647)*.25;
static const float bow=.29;
float4 monitorRoom(float3 p){
    float side=waist-curve*(p.z+.1263)*(p.z+.1263);
    return float4(nose-p.z-.27*p.y-bow*p.x*p.x,.89+p.z,side-p.x,side+p.x);
}
float monitorClearance(float3 p){
    float4 room=monitorRoom(p);
    float2 gap=min(room.xy,room.zw);
    return min(min(p.y-floorY,lid-p.y),min(gap.x,gap.y)-max(0,p.y-eave));
}
// The display of one core and how it is divided (MonitorSeams::Row).
struct Seams {
    float4 ink;      // half the width of a line, radians; share of its faint light
    float corner;    // how round the core is
    float lean;
    float4 size;     // 1 over side, ahead, behind, high
    uint first,last;
};
Seams seamsOf(float style){
    // MonitorSettings::style: row, one width for all, width in percent.
    uint pick=uint(style+.5),k=2*(pick&31),force=(pick>>5)&3,width=pick>>8;
    float4 a=seamRows[k],b=seamRows[k+1];
    Seams g;
    g.ink=float4(a.x*(force==1?.8:force==3?1.3:1)*(width>0?width*.01:1),.036,0,0);
    g.corner=a.y;g.lean=a.w;g.size=b;
    uint span=uint(a.z+.5);
    g.first=span>>5;g.last=g.first+(span&31);
    return g;
}
// 0..1 inside the display, more outside.
float monitorFill(float3 p,Seams g){
    float most=0;
    [branch] if(g.lean<0){
        // Flat plates.
        uint span=uint(.5-g.lean);
        [loop] for(uint i=span>>5;i<(span>>5)+(span&31);++i) most=max(most,dot(seamPlates[i].xyz,p-float3(0,1.05,-.28)));
    }else{
        float h=max(0,p.y-.49),s=p.z+.28+.27*h;
        float3 u=float3(p.x*g.size.x,s*(s>0?g.size.y:g.size.z),h*g.size.w),four=u*u*u*u;
        most=four.x+four.y+lerp(four.z,u.z,g.lean);
    }
    return p.y<floorY?2:most;
}
// The way along the ray to a round one, from inside. From where the ray leaves the box
// round it, three steps of Newton's: over the foot the function is convex, so
// they never pass the surface. Under the foot the walls are upright.
float monitorRound(float ground,float3 eye,float3 ray,Seams g){
    float3 o=float3(eye.x*g.size.x,eye.z+.28+.27*(eye.y-.49),(eye.y-.49)*g.size.w);
    float3 v=float3(ray.x*g.size.x,ray.z+.27*ray.y,ray.y*g.size.w);
    float along=ray.y>=0?v.y:ray.z<0?ray.z:max(0,v.y);
    float3 near=max(1e-5,float3(abs(v.x),abs(along),v.z));
    float t=min((1-(v.x<0?-o.x:o.x))/near.x,along<0?(1/g.size.z+o.y)/near.y:(1/g.size.y-o.y)/near.y);
    t=min(t,v.z>0?(1-o.z)/near.z:ground);
    const float back=.27/g.size.w;
    [unroll] for(int i=0;i<3;++i){
        float3 q=o+v*t,w=v;
        if(q.z<0){q.y-=back*q.z;w.y-=back*w.z;q.z=w.z=0;}
        float k=q.y>0?g.size.y:g.size.z;
        q.y*=k;w.y*=k;
        float3 cube=q*q*q*float3(1,1,1-g.lean);
        t-=max(0,dot(cube,q)+g.lean*q.z-1)/max(1e-3,4*dot(cube,w)+g.lean*w.z);
    }
    return t;
}
float monitorReach(float3 eye,float3 ray,Seams g){
    float t=(eye.y-floorY)/max(1e-5,-ray.y);
    [branch] if(g.lean<0){
        // Flat plates: the first one in the way.
        uint span=uint(.5-g.lean);
        [loop] for(uint i=span>>5;i<(span>>5)+(span&31);++i){
            float3 plate=seamPlates[i].xyz;
            t=min(t,(1-dot(plate,eye-float3(0,1.05,-.28)))/max(1e-5,dot(plate,ray)));
        }
    }else t=monitorRound(t,eye,ray,g);
    return t;
}
// Where this eye's ray meets the display, and which panel it is on.
struct MonitorPoint {
    float3 p;
    float4 lines;  // metres to the edge of the nearest line (inside it
                   // negative), 9, 9, height over the canopy trim
    float3 more;   // 9, 9, 9 (kept for the start-up picture)
    float2 thin;   // half the nearest line and the light beside it, metres
    float2 bolt;   // metres to the edge of the nearest fastener, and one pixel
    float2 wrap;   // along and up the panel, metres
    uint panel;    // MonitorSeams::Row
};
// whole: false where only the lines themselves are wanted. Then a line further
// than `near_` counts for nothing, and neither panel nor wrap is told.
MonitorPoint monitorPoint(float3 eye,float3 ray,Seams g,bool whole=true){
    MonitorPoint m;
    m.p=eye+ray*monitorReach(eye,ray,g);
    // The lines lie on the display, seen from the fixed eye of the seat: the
    // same place for both eyes. As MonitorSeams::nearest.
    float3 p=m.p,d=p-float3(0,1.05,-.28);
    float reach=length(d);d/=reach;
    float2 pixel=float2(length(ddx(d)),length(ddy(d)));
    bool port=d.x<0;
    d.x=abs(d.x);
    const float near_=.04; // over the widest line and the furthest fastener
    float far_=whole?9:near_,best=far_;
    uint one=g.first,two=0;
    float beside=1;
    [loop] for(uint i=g.first;i<g.last;++i){
        float4 n=seamLine[i];
        float side=dot(n.xyz,d)-n.w;
        // Most are further away than one that was found: the way to an arc is
        // no shorter than `side` over the length of its n.
        [branch] if(side*side>best*best*dot(n.xyz,n.xyz)) continue;
        float4 from=seamFrom[i];
        if(port && from.w>65535.5) continue;
        float past=max(dot(from.xyz,d),dot(seamTo[i].xyz,d)),apart=abs(side);
        if(past>0) apart=sqrt(max(0,2-2*max(dot(seamHead[i].xyz,d),dot(seamTail[i].xyz,d))));
        far_=min(far_,apart);
        // Beyond an end that two lines share, the one that is more square to
        // the way there has the right side.
        float score=apart+.05*max(0,past);
        if(score<best){best=score;one=i;beside=side;two=uint(from.w+.5);}
    }
    if(port) two>>=8;
    m.panel=beside>0?two&15:(two>>4)&15;
    // A small fastener in every corner of a panel: `off` from both lines, lying
    // along the one that is more level.
    const float off=.02705,long_=.00733,half_=.00297;
    float bolt=9;
    [branch] if(abs(far_-off)<.0095){
        float4 n1=seamLine[one];
        float3 u1=normalize(n1.xyz-d*dot(n1.xyz,d))*(beside>0?1:-1);
        float s1=abs(beside)-off;
        [loop] for(uint k=g.first;k<g.last;++k){
            float4 n=seamLine[k],from=seamFrom[k];
            float side=dot(n.xyz,d)-n.w,s2=abs(side)-off;
            if(k==one || abs(s2)>.0095 || (port && from.w>65535.5)) continue;
            if(dot(from.xyz,d)>0 || dot(seamTo[k].xyz,d)>0) continue;
            float3 u2=normalize(n.xyz-d*dot(n.xyz,d))*(side>0?1:-1);
            float turn=dot(u1,u2);
            // Neither one line cut in two, nor a sharp tip.
            if(turn>.927 || turn<-.766) continue;
            bool level=abs(cross(u1,d).y)<abs(cross(u2,d).y);
            float across=level?s1:s2,along=((level?s2:s1)-turn*across)/sqrt(1-turn*turn);
            bolt=min(bolt,length(float2(max(0,abs(along)-(long_-half_)),across))-half_);
        }
    }
    float sill=p.y-(.4894+(.7371-p.z)*((.6747-.4894)/(.7371+.1263)));
    m.lines=float4((far_-g.ink.x)*reach,9,9,sill);
    m.more=9;
    m.thin=float2(g.ink.x,seamLip)*reach;
    m.bolt=float2(bolt,max(max(pixel.x,pixel.y),1e-6))*reach;
    m.wrap=0;
    [branch] if(whole) m.wrap=d.y>.84?float2(p.x,p.z):float2(.62*atan2(p.x,p.z+.28),p.y);
    return m;
}
float monitorHash(float2 p){return frac(sin(dot(p,float2(12.9898,78.233)))*43758.5453);}
// The lines between the panels: thin and black, .3 degree at any distance.
// In a dark picture they would be lost: beside them it is a trace lighter,
// which a bright picture does not show.
float4 monitorPanels(MonitorPoint m,float4 ink){
    float e=m.lines.x,fw=max(fwidth(e),1e-6);
    // Tuck the ends behind the visible canopy trim, even with IPD.
    float above=saturate(.5+(m.lines.w+.055)/max(fwidth(m.lines.w),1e-6));
    float dark=.95*saturate(min(.5-e/fw,2*m.thin.x/fw));
    dark=max(dark,.86*saturate(.5-m.bolt.x/m.bolt.y));
    float lit=ink.y*saturate(min((m.thin.y-e)/fw+.5,m.thin.y/fw))*saturate(e/fw+.5)*(1-dark);
    float a=dark+lit;
    return float4((float3(.0023,.0026,.0031)*dark+float3(.62,.80,.90)*lit)/max(1e-4,a),a*above);
}
)AC6MON" R"AC6MON(// The neck and shoulder sockets, processed out of the picture. The inner area
// stays opaque whatever `upset` (0..1, a heavy hit) does to the pattern.
// The size only moves the rim: cells and frayed edge keep their size in metres.
// The lid of the legs in two numbers, for the pictures without a row to spare: 8*(200*radius) + height + 4, and the depth. 0: none.
float4 monitorWaist(float2 two){
    float n=floor(two.x/8);
    return float4(0,two.x-8*n-4,two.y,n/200);
}
// The patch at the neck, in its own plane: it leans ahead with the neck of the core. CoreCover::patch: 128 for every 5
// degrees, 1 for every centimetre it is longer than wide, the radius. x that length in metres, y the radius.
float2 monitorNeck(float packed,inout float3 from,inout float3 ray){
    float steps=floor(packed/128),rest=packed-128*steps,s,c;
    sincos(steps*.0872665,s,c);
    from.yz=float2(c*from.y+s*from.z,c*from.z-s*from.y);
    ray.yz=float2(c*ray.y+s*ray.z,c*ray.z-s*ray.y);
    return float2(floor(rest)*.01,frac(rest));
}
float4 monitorSockets(float3 eye,float3 ray,float3 neckEye,float3 neckRay,float2 scanRadii,float3 port,float3 starboard,
                      float4 collar,float4 waist,float4 hangLeft,float4 hangRight,float phase,float upset,float seconds,float seed)
{
    if(collar.w<=0) return 0;
    // Reuse the collar scan on forward sockets. Select the nearer valid
    // plane in seat space before taking derivatives for both eyes.
    // An arm's hub lies outside the joint: the plane between its claws and its
    // rim keeps the patch on it as the viewer moves.
    const float neckUnit=.16,armUnit=.19,armDepth=.07,armDrop=.02;
    neckEye-=collar.xyz;
    float2 lid=monitorNeck(collar.w,neckEye,neckRay)/neckUnit;
    float t=-neckEye.y/max(.0001,neckRay.y);
    float grow=lid.y-1,tall=1,longer=lid.x; // a hub is wider than it is high
    float2 uv=(neckEye.xz+neckRay.xz*t)/neckUnit;
    bool hit=neckRay.y>.0001 && t>0 && all(abs(uv)<=float2(1.68,1.24+longer)+max(0,grow)*float2(1.14,1));
    // Under the seat, between the feet: the lid of the legs, in the AC's frame.
    if(waist.w>0 && ray.y<-.0001){
        float below=(waist.y-eye.y)/ray.y;
        float2 local=(eye.xz+ray.xz*below-waist.xz)/neckUnit;
        float wider=waist.w/neckUnit-1;
        if(below>0 && all(abs(local)<=float2(1.68,1.24)+wider*float2(1.14,1))){
            uv=local;
            t=below;
            grow=wider;
            longer=0;
            hit=true;
        }
    }
    if(any(scanRadii>0)){
        float3 socket=ray.x<0?port-float3(armDepth,armDrop,0):starboard+float3(armDepth,-armDrop,0);
        float radius=ray.x<0?scanRadii.x:scanRadii.y;
        float distanceX=abs(socket.x-eye.x)/max(.0001,abs(ray.x));
        float2 local=(eye.zy+ray.zy*distanceX-socket.zy)/armUnit;
        float wider=radius/armUnit-1;
        if(radius>0 && abs(ray.x)>.0001 && (!hit || distanceX<t) &&
           all(abs(local)<=float2(1.68,1.24)+max(0,wider)*float2(1.14,1))){
            uv=local;
            grow=wider;
            tall=1.1;
            longer=0;
            hit=true;
        }
    }
    // Behind the pilot: the end of the drum a shoulder weapon hangs by, in its own plane, as the hub of an arm. Where two
    // patches meet, the one whose middle is nearer.
    float4 hang=ray.x<0?hangLeft:hangRight;
    float to=(hang.x-eye.x)/(abs(ray.x)>.0001?ray.x:.0001);
    if(hang.w>0 && to>0){
        float2 local=(eye.zy+ray.zy*to-hang.zy)/armUnit;
        float wider=hang.w/armUnit-1;
        if(all(abs(local)<=float2(1.68,1.24)+max(0,wider)*float2(1.14,1)) &&
           (!hit || length(local)-wider<length(float2(uv.x,max(0,abs(uv.y)-longer)))-grow)){
            uv=local;
            grow=wider;
            tall=1.1;
            longer=0;
            hit=true;
        }
    }
    float2 pixel=clamp(fwidth(uv),.0001,.2);
    if(!hit) return 0;
    // Quantisation stays fixed to the joint as the viewer moves.
    float2 cells=uv*float2(8,16);
    float2 cell=floor(cells);
    // A step of the pattern: opaque inside, irregular at the rim.
    float row=frac((cell.y+18)*.618034);
    float2 extent=abs((cell+.5)/float2(8,16));
    extent.y=max(0,extent.y-longer);
    // A stepped octagonal crop with irregular row lengths avoids a physical
    // round bezel. Its inscribed ellipse remains entirely opaque.
    float dist=max(max(extent.y*tall,extent.x*.88),dot(extent,float2(.67,.68)))-grow;
    float inner=step(dist,1.046+.115*row);
    float jump=0;
    if(upset>0){
        // Rows of the pattern slip sideways. `inner` was taken before.
        float tick=floor(seconds*5.);               // it adds light: as slow as the blocks on the panels
        float slip=monitorHash(float2(cell.y+seed*3.7,tick+91));
        jump=step(slip,.75*upset)*(monitorHash(float2(tick,cell.y+17.3+seed))-.5);
        uv.x+=jump*.9*upset;
        cells=uv*float2(8,16);
        cell=floor(cells);
        extent=abs((cell+.5)/float2(8,16));
        extent.y=max(0,extent.y-longer);
        dist=max(max(extent.y*tall,extent.x*.88),dot(extent,float2(.67,.68)))-grow;
    }
    float2 edgeCell=abs(frac(cells)-.5);
    float id=frac(dot(cell+float2(20,24),float2(.382,.743))+row*.345);
    float scanline=1-smoothstep(.038,.04+pixel.y*9,abs(frac(uv.y*12-phase*2)-.5));
    float fine=saturate(1-pixel.y*14);
    float horizontal=1-smoothstep(.34,.35+pixel.y*6,edgeCell.y);
    float block=horizontal*(1-smoothstep(.4,.41+pixel.x*4,edgeCell.x));
    float broken=step(.69-.42*upset,id)*step(dist,1.22+.34*row+.22*upset)*step(extent.y,1.12+grow);
    float strip=step(.86-.30*upset,row)*step(dist,1.40+.2*upset)*step(extent.y,.98+grow)*horizontal;
    float rim=step(.92+.08*row,dist);
    // Independently refresh small data fragments, never the entire field.
    // Integer turns keep the wrap continuous. Limit opacity modulation to
    // the outer fringe. The masked area below it stays opaque at all times.
    float cycle=frac(phase*(3+floor(id*5))+row*1.4+id);
    float update=smoothstep(.12,.28,cycle)*(1-smoothstep(.53,.79,cycle));
    float sweep=abs(frac(uv.y*.34-phase*2+.5)-.5);
    float sweepLine=1-smoothstep(.002,.012+pixel.y*.34,sweep);
    float trail=1-smoothstep(.006,.076,sweep);
    float halo=max(block*broken,strip)*(.15+.85*update);
    float coverage=max(inner,halo*.82);
    if(coverage<=0) return 0;
    float diag=abs(frac((uv.x-uv.y)*5)-.5);
    float hatching=(1-smoothstep(.08,.08+pixel.x*5,diag))*step(.42,dist+grow)*fine;
    float3 signal=float3(.003,.011,.020)+float3(.006,.024,.037)*(row*.5+id*.42+block*.4);
    signal+=float3(.012,.062,.089)*(hatching*.7+scanline*fine*.63);
    signal+=float3(.048,.231,.286)*(rim*(.16+halo*.72)+strip*update*.53);
    signal+=float3(.052,.204,.232)*(sweepLine*.74+trail*.28)*(.45+.55*id);
    signal+=float3(.008,.050,.075)*block*update*step(.67,id);
    // Two short data strokes traverse the masked patch. No outline or bezel.
    float stroke=min(abs(uv.y-.22)+max(0,abs(uv.x+.21)-.46),
                     abs(uv.y-.28)+max(0,abs(uv.x+.43)-.24));
    float packet=frac(phase*3+uv.x*.49);
    signal+=float3(.13,.45,.50)*(1-smoothstep(.009,.011+pixel.y,stroke))*
        (.24+.76*smoothstep(.18,.56,packet)*(1-smoothstep(.62,.97,packet)));
    // Slipped rows lose colour alignment as well.
    signal=lerp(signal,dot(signal,float3(.3,.4,.3))*float3(1.5,1.35,1.4),saturate(abs(jump)*2.2)*upset*.8);
    signal+=float3(.030,.105,.120)*block*step(.02,abs(jump))*upset*step(.55,id);
    return float4(signal,coverage);
}
// `upset`: strength 0..1, seconds since the hit, its number, 1 = world copy.
// The picture on the panels fails, not the panels: only samples move, in the
// seat frame, by the same angle for both eyes. Straight ahead stays readable.
float4 monitorGlitch(MonitorPoint m,float3 ray,float2 uv,float4 upset,float4x4 view,
                     Texture2D source,SamplerState s,bool encoded){
    if(upset.x<=0 || upset.w<.5) return 0;
    float k=saturate(upset.x),t=upset.y,seed=frac(upset.z*.6180340)*97;
    // Panel and tick. What takes light away, blocks and thick bands, changes five times a second: no wide part may flash more than
    // three times. The thin bands change fifteen times, and leave the light where it is.
    float2 q=float2(m.panel*13.7+seed,floor(t*5+m.panel*.37)),f=float2(q.x,floor(3*(t*5+m.panel*.37))+100);
    float live=monitorHash(q);
    // Every panel fails on its own: some ticks it holds, more so later on.
    float hold=step(live,.30+.62*k);
    float3 d=normalize(ray);
    // The aiming area, 7 to 17 degrees around straight ahead.
    float clear=1-smoothstep(.956,.9925,d.z);
    float calm=pow(k,.75),a=hold*calm*(.55+.45*monitorHash(q.yx+5.1));
    float2 w=m.wrap;
    // 1. Bands of lines slip sideways: thin ones, and now and then a thick one.
    float band=floor(w.y/.044+monitorHash(f+2.3)),nest=floor(w.y/.044+monitorHash(q+2.3));
    float wide=floor(w.y/.150+monitorHash(q+8.9))+500;
    float torn=step(monitorHash(float2(band*3.1+f.x,f.y+11)),.40*a);
    float nested=step(monitorHash(float2(nest*3.1+q.x,q.y+11)),.40*a);  // where the blocks gather
    float heavy=step(monitorHash(float2(wide*3.1+q.x,q.y+13)),.26*a*a)*clear;
    float source_=heavy>0?wide:band;
    float2 own=heavy>0?q:f;
    torn=heavy>0?heavy:torn;
    float slide=torn*(monitorHash(float2(source_+own.x,own.y+23))-.5)*2;
    float shift=slide*lerp(.008,.062,clear)*a;
    float rowLine=floor(w.y/.0065);
    shift+=torn*(monitorHash(float2(rowLine+own.x,own.y+31))-.5)*.012*a*clear;
    // 2. Blocks: missing, coarse, or stale. They gather in the slipped bands.
    // A block never fails twice running.
    float2 size=float2(.030+.085*monitorHash(float2(floor(w.y/.022),q.x+3)),.022);
    float stagger=monitorHash(float2(floor(w.y/size.y),q.x+6))*size.x;
    float2 cell=floor(float2(w.x+stagger,w.y)/size);
    float turn=fmod(q.y+floor(2*monitorHash(cell+q.x+.5)),2);
    float pick=monitorHash(cell*float2(1.31,2.17)+q);
    float bad=step(turn,.5)*step(pick,(.10+.62*max(nested,heavy))*a*sqrt(a)*lerp(.10,1,clear));
    if(bad>0 && heavy<=0){torn=0;slide=0;shift=0;}  // a block that failed keeps still while the thin bands pass
    float kind=monitorHash(cell+q.yx*1.7);
    float missing=bad*step(kind,.42)*step(.5,clear);
    float coarse=max(bad*step(.42,kind)*step(kind,.78),torn*step(.62,monitorHash(float2(source_+own.x,own.y+47)))*clear);
    if(bad>0 && kind>.78) shift+=(monitorHash(cell+q+9)-.5)*.16*clear;
    // 3. Sample directions as angles, shared by both eyes.
    float az=atan2(d.x,d.z),el=asin(clamp(d.y,-1.,1.));
    if(coarse>0){
        const float cellSize=.0135;
        az=(floor(az/cellSize)+.5)*cellSize;
        el=(floor(el/cellSize)+.5)*cellSize;
    }
    float split=coarse>0?0:(.0014+.0020*clear)*calm+.0058*clear*torn*a;
    float3 c;
    [unroll] for(int i=0;i<3;++i){
        float x=az+shift+(1-i)*split,cosEl=cos(el);
        float3 r=float3(sin(x)*cosEl,sin(el),cos(x)*cosEl);
        float3 v=float3(dot(r,view[0].xyz),dot(r,view[1].xyz),dot(r,view[2].xyz));
        float2 at=float2(v.x/max(v.z,1e-4)-view[3].x,view[3].z-v.y/max(v.z,1e-4))/
                  float2(view[3].y-view[3].x,view[3].z-view[3].w);
        if(v.z<=1e-4 || any(at<.001) || any(at>.999)) at=uv;
        c[i]=source.SampleLevel(s,at,0)[i];
    }
    float3 still=source.SampleLevel(s,uv,0).rgb;
    if(encoded){c=pow(saturate(c),2.2);still=pow(saturate(still),2.2);}
    // 4. Uneven raster, and a band that rolls down the panel.
    float2 fw=max(fwidth(w),1e-6);
    float raster=.5+.5*sin((w.y+(heavy>0?slide:0)*.004)*6.2831853/.0088);
    raster=lerp(.5,raster,saturate(1.6-3*fw.y/.0088));
    float lines=1+(raster-.5)*(.12*calm+.16*max(nested,heavy)*a);  // at the slow tick: it is not held near the picture's light below
    float roll=frac(w.y/1.7+t*.55+m.panel*.31+.5)-.5;
    lines*=1+.14*calm*exp(-roll*roll*900)*clear;
    // A missing block shows the layer that hides the core, as at the neck.
    if(missing>0){
        lines=1;
        float id=monitorHash(cell+3);
        float2 at=frac(float2(w.x+stagger,w.y)/size);
        c=float3(.002,.007,.012)+float3(.004,.016,.024)*id;
        c+=float3(.006,.030,.043)*(.5+.5*sin(w.y*6.2831853/.0052));
        c+=float3(.026,.125,.155)*step(.88,at.y)*step(at.x,.15+.6*id);
    }
    // No flashes: brightness stays near the undisturbed picture, whatever the
    // scene. Detail, colour and position fail instead.
    const float3 weigh=float3(.2126,.7152,.0722);
    float now=dot(c,weigh),was=dot(still,weigh),room=max(bad,heavy)>0?.048:.0095;
    if(now>was+room) c*=(was+room)/now;             // by a factor: taken off evenly, a red or orange light would stay
    else c+=max(0.,was-room-now)*float3(.92,1.02,1.04);
    c*=lines;
    return float4(max(c,0),1);
}
// The whole monitor pass, linear or display encoded as the target needs.
// The seat is pitched about the eye point by an angle with this sine, the AC is
// not: a point or a way of the seat, in the frame the joints are kept in.
float3 monitorUntilted(float3 v,float tilt){
    float k=sqrt(max(0,1-tilt*tilt));
    return float3(v.x,v.y*k+v.z*tilt,v.z*k-v.y*tilt);
}
// While the seat keeps to the sight (seat_steady.hpp) it stands in any way against the AC: the turn from its axes to the AC's, as
// xyz of a rotation whose w is not negative. .w: 0 the sines hold, 1 this for the arms, 2 for the neck as well.
#define MONITOR_TURNED 1
static float4 monitorTurned=float4(0,0,0,0);
float3 monitorRotated(float3 v){
    float3 q=monitorTurned.xyz,t=2*cross(q,v);
    return v+sqrt(max(0,1-dot(q,q)))*t+cross(q,t);
}
// The covers as the seat sees them. The sines for the arms and for the neck: 0
// for a neck that goes with the seat.
float4 monitorSocketsTilted(float3 eye,float3 ray,float2 tilt,float2 scanRadii,float3 port,float3 starboard,
                            float4 collar,float4 waist,float4 hangLeft,float4 hangRight,float phase,float upset,float seconds,float seed){
    const float3 centre=float3(0,1.05,-.28),from=eye-centre;
    float3 armEye=monitorUntilted(from,tilt.x),armRay=monitorUntilted(ray,tilt.x);
    float3 neckEye=monitorUntilted(from,tilt.y),neckRay=monitorUntilted(ray,tilt.y);
    if(monitorTurned.w>.5){
        armEye=monitorRotated(from);
        armRay=monitorRotated(ray);
        if(monitorTurned.w>1.5){neckEye=armEye;neckRay=armRay;}
    }
    return monitorSockets(centre+armEye,armRay,centre+neckEye,neckRay,
                          scanRadii,port,starboard,collar,waist,hangLeft,hangRight,phase,upset,seconds,seed);
}
float4 monitorPicture(float3 eye,float3 ray,float2 uv,float2 scanRadii,float3 port,float3 starboard,
                      float4 collar,float4 waist,float4 hangLeft,float4 hangRight,float2 tilt,float linearOutput,float phase,float style,float4 upset,
                      float4x4 view,Texture2D source,SamplerState s)
{
    Seams g=seamsOf(style);
    if(monitorFill(eye,g)>=1) return float4(0,0,0,1);
    // The faint light in the space the blender works in.
    if(linearOutput<.5) g.ink.y=.14;
    MonitorPoint m=monitorPoint(eye,ray,g,upset.x>0 && upset.w>=.5); // panels matter to a hit
    float4 panel=monitorPanels(m,g.ink);
    float4 socket=monitorSocketsTilted(eye,ray,tilt,scanRadii,port,starboard,collar,waist,hangLeft,hangRight,phase,upset.x,upset.y,upset.z);
    float4 c=monitorGlitch(m,ray,uv,upset,view,source,s,linearOutput<.5);
    if(linearOutput<.5){
        // Mix where the blender does, so a seam looks the same either way.
        panel.rgb=pow(saturate(panel.rgb),1/2.2);
        socket.rgb=pow(saturate(socket.rgb),1/2.2);
        c.rgb=pow(saturate(c.rgb),1/2.2);
    }
    // The sockets are part of the picture. The seams belong to the display, so
    // they come last: in front of picture, sockets and disturbance.
    c.rgb=lerp(c.rgb,socket.rgb,socket.a/max(1e-4,socket.a+c.a*(1-socket.a)));
    c.a=socket.a+c.a*(1-socket.a);
    c.rgb=lerp(c.rgb,panel.rgb,panel.a/max(1e-4,panel.a+c.a*(1-panel.a)));
    c.a=panel.a+c.a*(1-panel.a);
    return c;
}
)AC6MON";
} // namespace ac6
