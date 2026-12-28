#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <openxr/openxr.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <vector>
#include "purge_mount.hpp"
// The emergency lamp on the rim above the headrest. Until the power is on it is the light of the cabin, and the only one:
// a small amber bulkhead lamp with a cage, whose light and shadows are worked out from where it hangs. It goes out as the
// power comes on. AC6VR_NIGHT_LAMP=0 leaves the cabin before the start as it was.
namespace ac6 {
namespace nightlamp {
constexpr UINT firstView=14; // t14: how far the lamp sees
constexpr UINT side=2048;
constexpr float wide=1.7f;   // what the lamp sees: the tangent of half the angle
constexpr int metalPart=64,lensPart=65;
constexpr float strength=.62f;
struct P3 {float x,y,z;};
struct Frame {P3 o,x,y,z;};
// 0 the lamp: z is where it shines. 1 the front of the rim, z away from it. Cabin metres.
constexpr Frame frames[2]={
    {{0,1.478f,-.790f},{1,0,0},{0,.6f,.8f},{0,-.8f,.6f}},
    {{0,1.503f,-.8395f},{1,0,0},{0,.925f,-.380f},{0,.380f,.925f}}};
// Where the light comes from: inside the glass. lampAt in the shader is the same place.
constexpr P3 shines(){return {0,frames[0].o.y+.0165f*frames[0].z.y,frames[0].o.z+.0165f*frames[0].z.z};}
static_assert(shines().y>1.4647f && shines().y<1.4649f && shines().z>-.7802f && shines().z<-.7800f);
// The middle of the wearer's head, from the left eye and its axes. Taken once for both eyes: a shadow is seen with two.
inline P3 headOf(P3 right,P3 up,P3 forward,P3 eye){
    const auto at=[](float r,float u,float f,float e){return e+r*.032f+u*.015f-f*.085f;};
    return {at(right.x,up.x,forward.x,eye.x),at(right.y,up.y,forward.y,eye.y),at(right.z,up.z,forward.z,eye.z)};
}
// kind: 0 painted, 1 bare steel, 2 rubber
struct Box {int frame,kind;float x,y,z,hx,hy,hz,bevel;};
constexpr Box boxes[]={
    {0,0, 0,0,-.007f, .084f,.031f,.013f, .006f},      // housing
    {0,0, 0,0,.0075f, .078f,.0262f,.0032f, .0018f},   // the ring that holds the glass
    {0,0, 0,.0325f,.013f, .080f,.0016f,.022f, .0012f},// hood
    {1,0, 0,0,.0030f, .066f,.0145f,.0030f, .0020f},   // foot on the rim
};
struct Rod {int frame,kind,sides;float ax,ay,az,bx,by,bz,r;};
constexpr Rod rods[]={
    // two arms from the foot to the housing
    {1,0,4, -.046f,-.002f,.004f, -.046f,-.020f,.044f, .0075f},{1,0,4, .046f,-.002f,.004f, .046f,-.020f,.044f, .0075f},
    // cage: four hoops and a bar along them
    {0,1,8, -.048f,-.0235f,.009f, -.048f,-.0220f,.0230f, .0017f},{0,1,8, -.048f,-.0220f,.0230f, -.048f,-.0110f,.0325f, .0017f},{0,1,8, -.048f,-.0110f,.0325f, -.048f,.0110f,.0325f, .0017f},{0,1,8, -.048f,.0110f,.0325f, -.048f,.0220f,.0230f, .0017f},{0,1,8, -.048f,.0220f,.0230f, -.048f,.0235f,.009f, .0017f},
    {0,1,8, -.016f,-.0235f,.009f, -.016f,-.0220f,.0230f, .0017f},{0,1,8, -.016f,-.0220f,.0230f, -.016f,-.0110f,.0325f, .0017f},{0,1,8, -.016f,-.0110f,.0325f, -.016f,.0110f,.0325f, .0017f},{0,1,8, -.016f,.0110f,.0325f, -.016f,.0220f,.0230f, .0017f},{0,1,8, -.016f,.0220f,.0230f, -.016f,.0235f,.009f, .0017f},
    {0,1,8, .016f,-.0235f,.009f, .016f,-.0220f,.0230f, .0017f},{0,1,8, .016f,-.0220f,.0230f, .016f,-.0110f,.0325f, .0017f},{0,1,8, .016f,-.0110f,.0325f, .016f,.0110f,.0325f, .0017f},{0,1,8, .016f,.0110f,.0325f, .016f,.0220f,.0230f, .0017f},{0,1,8, .016f,.0220f,.0230f, .016f,.0235f,.009f, .0017f},
    {0,1,8, .048f,-.0235f,.009f, .048f,-.0220f,.0230f, .0017f},{0,1,8, .048f,-.0220f,.0230f, .048f,-.0110f,.0325f, .0017f},{0,1,8, .048f,-.0110f,.0325f, .048f,.0110f,.0325f, .0017f},{0,1,8, .048f,.0110f,.0325f, .048f,.0220f,.0230f, .0017f},{0,1,8, .048f,.0220f,.0230f, .048f,.0235f,.009f, .0017f},
    {0,1,8, -.072f,0,.010f, -.063f,0,.0290f, .0017f},{0,1,8, -.063f,0,.0290f, -.048f,0,.0345f, .0017f},{0,1,8, -.048f,0,.0345f, .048f,0,.0345f, .0017f},{0,1,8, .048f,0,.0345f, .063f,0,.0290f, .0017f},{0,1,8, .063f,0,.0290f, .072f,0,.010f, .0017f},
    // screws of the ring and of the foot
    {0,1,8, -.0715f,-.0205f,.0100f, -.0715f,-.0205f,.0122f, .0030f},{0,1,8, .0715f,-.0205f,.0100f, .0715f,-.0205f,.0122f, .0030f},{0,1,8, -.0715f,.0205f,.0100f, -.0715f,.0205f,.0122f, .0030f},{0,1,8, .0715f,.0205f,.0100f, .0715f,.0205f,.0122f, .0030f},
    {1,1,8, -.058f,0,.0055f, -.058f,0,.0082f, .0034f},{1,1,8, .058f,0,.0055f, .058f,0,.0082f, .0034f},
    // the cable: out of the end of the housing, back to the rim and along it
    {0,1,8, .082f,0,-.007f, .094f,0,-.007f, .0062f},{0,2,8, .092f,0,-.007f, .108f,.001f,-.010f, .0036f},{0,2,8, .108f,.001f,-.010f, .119f,.003f,-.022f, .0036f},{0,2,8, .119f,.003f,-.022f, .126f,.004f,-.050f, .0036f},
};
// The glass: a rounded trough along x.
constexpr float glass[6]={0,0,.0085f,.062f,.0180f,.0185f};
inline std::vector<PurgeMount::Vertex> fixture(){
    std::vector<PurgeMount::Vertex> out;
    const auto place=[](const Frame& f,P3 p,bool point){
        const auto one=[&](float o,float x,float y,float z){return (point?o:0)+p.x*x+p.y*y+p.z*z;};
        return P3{one(f.o.x,f.x.x,f.y.x,f.z.x),one(f.o.y,f.x.y,f.y.y,f.z.y),one(f.o.z,f.x.z,f.y.z,f.z.z)};
    };
    const auto put=[&](const Frame& f,P3 p,P3 n,float worn,int kind,int part){
        const P3 q=place(f,p,true);P3 m=place(f,n,false);
        const float k=1/std::sqrt(m.x*m.x+m.y*m.y+m.z*m.z+1e-20f);
        PurgeMount::Vertex v{};
        float* to=reinterpret_cast<float*>(&v);
        const float all[]={q.x,q.y,q.z,m.x*k,m.y*k,m.z*k,worn,float(kind),float(part)};
        static_assert(sizeof(v)==sizeof(all));
        for(int i=0;i<9;++i) to[i]=all[i];
        out.push_back(v);
    };
    for(const auto& b:boxes){
        // Flat faces, and between them the bevels where the paint has gone.
        const float h[3]={b.hx,b.hy,b.hz},c[3]={b.x,b.y,b.z};
        const auto corner=[&](int sx,int sy,int sz,int axis){
            const int s[3]={sx,sy,sz};float p[3];
            for(int i=0;i<3;++i) p[i]=c[i]+s[i]*(h[i]-(i==axis?0:b.bevel));
            return P3{p[0],p[1],p[2]};
        };
        const auto face=[&](std::initializer_list<P3> p,P3 n,float worn){
            const P3* q=p.begin();
            for(size_t i=2;i<p.size();++i){put(frames[b.frame],q[0],n,worn,b.kind,metalPart);put(frames[b.frame],q[i-1],n,worn,b.kind,metalPart);put(frames[b.frame],q[i],n,worn,b.kind,metalPart);}
        };
        for(int a=0;a<3;++a) for(int s=-1;s<2;s+=2){
            const int u=(a+1)%3,v=(a+2)%3;
            const auto at=[&](int su,int sv,int axis){int k[3];k[a]=s;k[u]=su;k[v]=sv;return corner(k[0],k[1],k[2],axis);};
            float n[3]{};n[a]=float(s);
            face({at(-1,-1,a),at(1,-1,a),at(1,1,a),at(-1,1,a)},{n[0],n[1],n[2]},0);
            for(int t=-1;t<2;t+=2){ // the bevel between face a and face u
                float m[3]{};m[a]=float(s);m[u]=float(t);
                face({at(t,-1,a),at(t,1,a),at(t,1,u),at(t,-1,u)},{m[0],m[1],m[2]},1);
            }
        }
        for(int sx=-1;sx<2;sx+=2) for(int sy=-1;sy<2;sy+=2) for(int sz=-1;sz<2;sz+=2)
            face({corner(sx,sy,sz,0),corner(sx,sy,sz,1),corner(sx,sy,sz,2)},{float(sx),float(sy),float(sz)},1);
    }
    for(const auto& r:rods){
        const P3 a{r.ax,r.ay,r.az},b{r.bx,r.by,r.bz};
        P3 d{b.x-a.x,b.y-a.y,b.z-a.z};
        const float l=std::sqrt(d.x*d.x+d.y*d.y+d.z*d.z);
        d={d.x/l,d.y/l,d.z/l};
        P3 e=std::fabs(d.x)<.7f?P3{1,0,0}:P3{0,1,0};
        P3 s{d.y*e.z-d.z*e.y,d.z*e.x-d.x*e.z,d.x*e.y-d.y*e.x};
        const float k=1/std::sqrt(s.x*s.x+s.y*s.y+s.z*s.z);
        s={s.x*k,s.y*k,s.z*k};
        const P3 t{d.y*s.z-d.z*s.y,d.z*s.x-d.x*s.z,d.x*s.y-d.y*s.x};
        const auto dir=[&](float i){const float g=6.2831853f*(i+.5f)/r.sides,c=std::cos(g),q=std::sin(g);return P3{s.x*c+t.x*q,s.y*c+t.y*q,s.z*c+t.z*q};};
        const auto on=[&](P3 o,P3 n){return P3{o.x+n.x*r.r,o.y+n.y*r.r,o.z+n.z*r.r};};
        for(int i=0;i<r.sides;++i){
            const P3 n0=dir(float(i)),n1=dir(float(i+1)),flat=dir(i+.5f);
            const P3 m0=r.sides==4?flat:n0,m1=r.sides==4?flat:n1;
            const auto v=[&](P3 o,P3 n,P3 m){put(frames[r.frame],on(o,n),m,r.kind==1?1.f:0.f,r.kind,metalPart);};
            v(a,n0,m0);v(a,n1,m1);v(b,n1,m1);v(a,n0,m0);v(b,n1,m1);v(b,n0,m0);
            const P3 back{-d.x,-d.y,-d.z};
            put(frames[r.frame],b,d,1,r.kind,metalPart);put(frames[r.frame],on(b,n0),d,1,r.kind,metalPart);put(frames[r.frame],on(b,n1),d,1,r.kind,metalPart);
            put(frames[r.frame],a,back,1,r.kind,metalPart);put(frames[r.frame],on(a,n0),back,1,r.kind,metalPart);put(frames[r.frame],on(a,n1),back,1,r.kind,metalPart);
        }
    }
    constexpr int along=28,round=10;
    const auto shell=[](int i,int j){
        // A long rounded body: the ends close like a ball, the middle stays a tube.
        const float g=3.1415927f*i/along,h=3.1415927f*j/round;
        const float x=std::cos(g),w=std::pow((std::max)(std::sin(g),0.f),.45f);
        return std::array<P3,2>{P3{glass[3]*x,glass[4]*w*std::cos(h),glass[5]*w*std::sin(h)},
                                P3{x*std::fabs(x)*std::fabs(x)*.9f,w*std::cos(h),w*std::sin(h)}};
    };
    for(int i=0;i<along;++i) for(int j=0;j<round;++j)
        for(auto k:{std::array{0,0},std::array{1,0},std::array{1,1},std::array{0,0},std::array{1,1},std::array{0,1}}){
            const auto q=shell(i+k[0],j+k[1]);
            put(frames[0],{q[0].x+glass[0],q[0].y+glass[1],q[0].z+glass[2]},q[1],0,0,lensPart);
        }
    return out;
}
// For the cabin's pixel shader, after scenelight::shader.
inline constexpr char shader[]=R"hlsl(
#ifdef NIGHT_LAMP
Texture2D<float> lampDepth:register(t14);
static const float3 lampAt=float3(0,1.4648,-.7801),lampX=float3(1,0,0),lampY=float3(0,.6,.8),lampOut=float3(0,-.8,.6);
static const float lampWide=1.7,lampSide=2048;
static const float2 lampHalf=float2(.050,.014);
static const float3 lampColour=float3(1,.365,.072);
// The share of four neighbours in a direction (tangents) in which the lamp sees further than the depth `limit`.
float past(float2 t,float limit){
    float2 p=(float2(t.x,-t.y)/lampWide*.5+.5)*lampSide-.5,at=floor(p),f=p-at;
    float4 open=step(limit,lampDepth.Gather(surface,(at+1)/lampSide)); // read where the four meet: always these four
    return lerp(lerp(open.w,open.z,f.x),lerp(open.x,open.y,f.x),f.y);
}
float2 spot(uint i,uint n){
    float a=2.3999632*i;
    return sqrt((i+.5)/n)*float2(cos(a),sin(a));
}
// The share of the lamp that a place sees. The further behind an edge, the softer its shadow.
float lampSeen(float3 pos,float3 face){
    float3 d=pos-lampAt;
    float far=length(d),nl=-dot(d,face)/far;
    d+=face*(.0022+.0045*(1-saturate(nl)));
    float z=dot(d,lampOut);
    if(z<.04) return 1; // beside the lamp: the rim, with nothing in between
    if(nl<-.35 && far>.15) return 0; // turned away further than its relief can make up for
    float2 t=float2(dot(d,lampX),dot(d,lampY))/z;
    if(any(abs(t)>lampWide*.985)) return 1;
    z-=.0016+.0016*z;
    float limit=1.00250627-.02506266/z,sum=0,count=0;
    [loop] for(uint i=0;i<14;++i){
        float2 q=t+spot(i,14)*lampHalf*(1/.16-1/max(z,.17))*.62;
        float2 p=(float2(q.x,-q.y)/lampWide*.5+.5)*lampSide;
        float depth=lampDepth.Load(int3(p,0));
        if(depth<limit){sum+=.02506266/(1.00250627-depth);++count;}
    }
    // Only the edge of a shadow is worth a closer look. The search is wider than any such edge: all of it free is light,
    // all of it covered is shadow.
    [branch] if(count==0 || count==14) return count==0;
    float2 width=lampHalf*max(1/max(sum/count,.08)-1/z,0)+.0016;
    // The outer ring first: where it is lit or dark all round there is no edge to work out.
    float open=0;
    uint k;
    [loop] for(k=20;k<28;++k) open+=past(t+spot(k,28)*width,limit);
    [branch] if(open<=0 || open>=8) return open/8;
    [loop] for(k=0;k<20;++k) open+=past(t+spot(k,28)*width,limit);
    return open/28;
}
// The lamp hangs behind the wearer's head, and the body that is drawn has none. Without its shadow the chest was the
// brightest thing before the start. The body only: the switches in front must be found in this light.
float headSeen(float3 pos,float3 head){
    head-=lampAt;
    float3 d=pos-lampAt;
    float far=length(d),along=dot(head,d/far),past=sqrt(max(dot(head,head)-along*along,0));
    float soft=max(.040*(1-along/far),.006); // the lamp's own size, seen past the head
    return 1-(1-smoothstep(.112-soft,.112+soft,past))*saturate((far-along)/.03)*step(0,along);
}
// The way to the start-up switches at the left leads through the shadow of the stick. The panel behind stands above it in the light, and
// the hand that reached for a switch was a black shape in front of it. A glove keeps this much of the lamp in any shadow.
float handSeen(float seen){return lerp(.45,1,seen);}
// What a small light at `to` (from the surface) makes of a material: xyz the light that comes back per unit of light.
float3 answer(Skin s,float3 to,float3 eye,float spread){
    float nl=saturate(dot(s.n,to));
    float3 f0=lerp(float3(.045,.045,.045),max(s.paint,.10),s.metal),h=normalize(to+eye);
    float a=max(s.rough*s.rough,.045)+spread,nh=saturate(dot(s.n,h)),lh=saturate(dot(to,h)),d=nh*nh*(a*a-1)+1;
    float3 f=f0+(1-f0)*pow(1-lh,5)*(1-s.rough);
    return nl*(s.paint*(1-s.metal)+f*(a*a/(d*d*max(.1,lh*lh)*(4*a+2))));
}
// The glow in the air around a light, by how near the look passes it: it hangs where the light is, for either eye.
float haze(float3 from,float3 ray,float reach,float3 at,float size){
    float3 q=from-at;
    float b=dot(q,ray),c=dot(q,q)-b*b+size*size;
    // Far from the light, or with it well behind: less than a tenth of a step of the picture.
    [branch] if(c>size*size*80 || b>size*5) return 0;
    float r=1/sqrt(c);
    float2 t=float2(b,reach+b);
    float2 all=.5*(t/(c*(c+t*t))+atan(t*r)*r/c);
    return (all.y-all.x)*size*size*size;
}
static const float3 switchLamp[8]={float3(-.4686,.5493,.3798),float3(-.4418,.5493,.3798),float3(-.4150,.5493,.3798),float3(-.3815,.5493,.3798),
    float3(-.3555,.5493,.3798),float3(.3325,.5320,.3005),float3(.3650,.5320,.3005),float3(.3975,.5320,.3005)};
static const float3 comLamp=float3(-.4115,.6386,.4748),starterAt=float3(.262,.486,.482),panelAt=float3(0,.640,.536);
float3 switchColour(uint k){
    const float on=cabin[5u+(k>>2)][k&3u];
    return on>=1?float3(.05,1,.16):float3(1,.05,.02)*(on<=0?saturate(-2*on):1);     // below 0: after REBOOT, as bright as that
}
// The cabin before the power is on.
float3 night(Skin s,float3 pos,float3 face,float3 eye,bool hand,float reached){
    if(dot(s.n,eye)<.02) s.n=normalize(s.n+eye*(.02-dot(s.n,eye)));
    float3 d=lampAt-pos;
    float r2=dot(d,d);
    // The lamp is a short tube: what shines on a surface is its nearest point, for a glint along it.
    float3 to=d*rsqrt(r2),r=reflect(-eye,s.n);
    float u=clamp((dot(r,d)*r.x-d.x)/max(1-r.x*r.x,.02),-lampHalf.x,lampHalf.x);
    float3 near=normalize(d+lampX*u);
    // Forward and down; a little leaves the glass sideways and shows the rim it hangs on.
    float ahead=dot(-to,lampOut),beam=max(smoothstep(.18,.80,ahead),.085*smoothstep(-.62,.10,ahead));
    float corner=s.ao*s.ao;
    // It falls off faster than a real one: what is near reads well, the footwell and the far wall sink into the dark.
    float light=cabin[0].w*beam*reached/(r2*r2*.5+.24);
    float3 c=answer(s,near,eye,.012/sqrt(r2))*lampColour*(light*lerp(.08,1,corner));
    // What the lit wall and the seat send on. Next to nothing: a shadow stays black.
    c+=s.paint*lampColour*(cabin[0].w*.0006*corner*(.5+.5*s.n.y));
    // The small lamps on what is around them.
    [loop] for(uint k=0;k<8;++k){
        float3 l=switchLamp[k]+float3(k<5?0:cabin[16].y,0,0)-pos;       // MAIN POWER stands on the right deck
        float far2=dot(l,l),limit=k<5?.0056:.0100;
        [branch] if(far2<limit) c+=answer(s,l*rsqrt(far2+1e-6),eye,.10)*switchColour(k)*
                          ((k<5?.00030:.00125)/((k<5?.00020:.00055)+far2)*(1-far2/limit)*(1-far2/limit));
    }
    if(!hand){ // the gloves have no lamp of the radio in their constants
        float3 l=comLamp-pos;
        float far2=dot(l,l);
        [branch] if(far2<.0036) c+=answer(s,l*rsqrt(far2+1e-6),eye,.10)*(handX.w>.5?float3(.05,1,.16):float3(1,.05,.02))*(.00011/(.00012+far2)*(1-far2/.0036));
    }
    if(lamps.w>0){
        float3 l=starterAt-pos;
        float far2=dot(l,l);
        c+=answer(s,l*rsqrt(far2+1e-6),eye,.10)*float3(1,.07,.02)*(lamps.w*.0016/(.0012+far2)*saturate(1-far2/.03));
    }
    // The writing on the centre screen, on the frame around it.
    [branch] if(abs(cabin[0].x+1)<.5) return c;                             // -1: after REBOOT, no writing yet
    float3 l=float3(clamp(pos.x,-.055,.055),panelAt.yz)-pos;
    float far2=dot(l,l);
    c+=answer(s,l*rsqrt(far2+1e-6),eye,.3)*float3(1,.62,.36)*(.0010/(.004+far2)*saturate(dot(l,float3(0,.24,-.97))*-9+.05));
    return c;
}
// Half a step of the 8-bit picture, spread over the pixels: a slope this dark would show as rings.
float3 unringed(float3 c,float2 at){
    float n=frac(52.9829189*frac(dot(floor(at),float2(.06711056,.00583715))))-.5;
    return max(c+n/255*max(.0774,2.275*pow(pow(max(c,1e-7),1/2.2)*.948+.052,1.4)),0);
}
// Glow around whatever is lit, over the cabin and the dark monitor alike.
float3 nightHaze(float3 from,float3 ray,float reach,bool hand){
    float3 c=lampColour*(cabin[0].w*.011*haze(from,ray,reach,lampAt+lampOut*.012,.060));
    // The switches stand in two groups: most looks pass neither.
    [unroll] for(uint g=0;g<2;++g){
        const float3 slid=float3(g?cabin[16].y:0,0,0);
        float3 l=(g?float3(.3650,.5320,.3005):float3(-.4120,.5493,.3798))+slid-from;
        float b=dot(l,ray);
        [branch] if(b>0 && dot(l,l)-b*b<.0256){
            [loop] for(uint k=g*5;k<5+g*3;++k) c+=switchColour(k)*(.0075*haze(from,ray,reach,switchLamp[k]+slid,.011));
        }
    }
    if(!hand) c+=(handX.w>.5?float3(.05,1,.16):float3(1,.05,.02))*(.0040*haze(from,ray,reach,comLamp,.008));
    c+=float3(1,.07,.02)*(lamps.w>0?lamps.w*.010*haze(from,ray,reach,starterAt,.022):0);
    return c;
}
#endif
)hlsl";
}
class NightLamp {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    Ptr<ID3D12Resource> map,vertices;
    Ptr<ID3D12DescriptorHeap> heap;
    Ptr<ID3D12PipelineState> pipeline;
    UINT count{};
    bool made{},cast{};
public:
    static bool wanted(){
        wchar_t option[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_NIGHT_LAMP",option,4)==1 && option[0]==L'0');
    }
    bool ready() const {return made;}
    bool open(ID3D12Device* d){
        made=cast=false;
        if(!wanted()) return false;
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT},shared{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=desc.Height=nightlamp::side;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_R32_TYPELESS;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
        D3D12_CLEAR_VALUE clear{DXGI_FORMAT_D32_FLOAT};
        clear.DepthStencil.Depth=1;
        D3D12_DESCRIPTOR_HEAP_DESC one{D3D12_DESCRIPTOR_HEAP_TYPE_DSV,1,D3D12_DESCRIPTOR_HEAP_FLAG_NONE};
        if(FAILED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,&clear,IID_PPV_ARGS(&map))) ||
           FAILED(d->CreateDescriptorHeap(&one,IID_PPV_ARGS(&heap)))) return false;
        D3D12_DEPTH_STENCIL_VIEW_DESC depth{};
        depth.Format=DXGI_FORMAT_D32_FLOAT;depth.ViewDimension=D3D12_DSV_DIMENSION_TEXTURE2D;
        d->CreateDepthStencilView(map.Get(),&depth,heap->GetCPUDescriptorHandleForHeapStart());
        const auto body=nightlamp::fixture();
        D3D12_RESOURCE_DESC bytes{};
        bytes.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        bytes.Width=body.size()*sizeof(body[0]);
        bytes.Height=bytes.DepthOrArraySize=bytes.MipLevels=bytes.SampleDesc.Count=1;
        bytes.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        void* to{};
        D3D12_RANGE none{};
        if(FAILED(d->CreateCommittedResource(&shared,D3D12_HEAP_FLAG_NONE,&bytes,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&vertices))) ||
           FAILED(vertices->Map(0,&none,&to))) return false;
        std::memcpy(to,body.data(),size_t(bytes.Width));
        vertices->Unmap(0,nullptr);
        count=UINT(body.size());
        return made=true;
    }
    // From the cabin's own pipeline: the same vertices, the depth only.
    bool prepare(ID3D12Device* d,D3D12_GRAPHICS_PIPELINE_STATE_DESC p){
        p.PS={};p.NumRenderTargets=0;p.RTVFormats[0]=DXGI_FORMAT_UNKNOWN;
        p.BlendState={};
        p.RasterizerState.DepthBias=0;p.RasterizerState.SlopeScaledDepthBias=1.5f;
        return made=made && SUCCEEDED(d->CreateGraphicsPipelineState(&p,IID_PPV_ARGS(&pipeline)));
    }
    void view(ID3D12Device* d,D3D12_CPU_DESCRIPTOR_HANDLE at) const {
        D3D12_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format=DXGI_FORMAT_R32_FLOAT;v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
        v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;v.Texture2D.MipLevels=1;
        d->CreateShaderResourceView(map.Get(),&v,at);
    }
    // An old lamp on a tired battery: it breathes by a few percent, too slowly to be seen as a flicker.
    static float level(XrTime time){
        const double t=double(time%(1000*1000000000LL))*1e-9*(2*3.14159265358979/1000); // whole turns in 1000 s: no jump
        return nightlamp::strength*float(1+.018*std::sin(t*302)+.012*std::sin(t*748+1));
    }
    // What the lamp sees, once for both eyes. `draw` puts the cabin, the body and the hands with the constants it is given.
    template<class Draw> void see(ID3D12GraphicsCommandList* l,const float* view,bool first,Draw&& draw){
        if(!first && cast) return;
        float own[60];
        std::memcpy(own,view,sizeof(own));
        const auto& f=nightlamp::frames[0];
        const nightlamp::P3 at=nightlamp::shines();
        std::memcpy(own,&f.x,12);std::memcpy(own+4,&f.y,12);std::memcpy(own+8,&f.z,12);std::memcpy(own+12,&at,12);
        own[11]=0;
        own[16]=own[19]=-nightlamp::wide;own[17]=own[18]=nightlamp::wide;
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={map.Get(),0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_DEPTH_WRITE};
        l->ResourceBarrier(1,&b);
        const auto ds=heap->GetCPUDescriptorHandleForHeapStart();
        l->OMSetRenderTargets(0,nullptr,FALSE,&ds);
        l->ClearDepthStencilView(ds,D3D12_CLEAR_FLAG_DEPTH,1,0,0,nullptr);
        const D3D12_VIEWPORT port{0,0,float(nightlamp::side),float(nightlamp::side),0,1};
        const D3D12_RECT all{0,0,LONG(nightlamp::side),LONG(nightlamp::side)};
        l->RSSetViewports(1,&port);l->RSSetScissorRects(1,&all);
        l->SetPipelineState(pipeline.Get());
        l->SetGraphicsRoot32BitConstants(0,60,own,0);
        draw(own);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        l->ResourceBarrier(1,&b);
        cast=true;
    }
    void draw(ID3D12GraphicsCommandList* l) const {
        if(!made) return;
        const D3D12_VERTEX_BUFFER_VIEW v{vertices->GetGPUVirtualAddress(),count*UINT(sizeof(PurgeMount::Vertex)),UINT(sizeof(PurgeMount::Vertex))};
        l->IASetVertexBuffers(0,1,&v);
        l->DrawInstanced(count,1,0,0);
    }
};
}
