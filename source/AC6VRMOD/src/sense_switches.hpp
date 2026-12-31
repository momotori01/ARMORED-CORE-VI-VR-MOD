#pragma once
// SENS, the four small levers before each control stick (BACKLOG 246, docs/cabin_functions.md): how that stick answers, 1 to 4 from the left to the right, as numbers are read
// on both sides (leverfeel::stages). One of the four always stands up, and the lamp behind it is lit. A finger or a thumb that lifts another one brings that up, and the one
// that stood falls. Pushed down, the one that stands gives way a little and comes back: there is no stage without a lever.
// They stand as the setting does (viewchoice::SenseLeft, SenseRight), whoever changes it. Here the levers and the finger; what a stage is, is not known here.
// They lie where a hand goes by on its way to the stick and back. That one goes across in one move. Who means a lever stops at it before he lifts it, so only a finger that has
// been slow at the end of a lever, no higher than that, has it. What counts from there is the way of the hand itself: a finger that only straightens or bends lifts nothing.
#include "voice_panel.hpp"
#include "purge_mount.hpp"

namespace ac6 {
struct SenseSwitches {
    static constexpr int part=89,Count=4;               // of the mesh: all eight are one part, which of them it is says the place
    // Their axis, one bar on the near edge of the pedestal, and where the levers are on it, from the inner one outwards (CAB03).
    static constexpr float at[Count]={.347575f,.365575f,.383575f,.401575f},pitch=.018f,axisY=.514915f,axisZ=.056780f;
    // Radians up from level, towards the pilot: where the stock levers lie, how much further up they stand; and the end of one from the axis.
    static constexpr float flat=-.064f,over=1.75f,stock=1.0559f,length=.0125f;
    static constexpr Vec hinge(int side,int k){return {side?at[k]:-at[Count-1-k],axisY,axisZ};}
    static Vec end(int side,int k,float share){
        const float a=flat+over*share;
        return plus(hinge(side,k),{0,length*std::sin(a),-length*std::cos(a)});
    }

    int stage[2]{};             // 0..3, which of them stands: the left four, the right four
    float shown[2][Count]{};    // 0 down, 1 up: for the eye, on their way
    int by=-1;                  // the hand that has just brought one up, for one update, and where that is
    Vec place{};
    bool rests[2]{};            // hands that have only just let go of something, or have a finger in another switch. Before each update.
    Vec held[2]{};              // so far the hands come here from the real ones, for the index finger (HandStop::held). Before each update.
    // What a hand has put it to since the add-on asked last, or -1.
    int take(int side){return std::exchange(asked[side],-1);}
    // As the setting has it. The levers go there whoever has changed it.
    void follow(int side,int to){
        stage[side]=asked[side]>=0?asked[side]:std::clamp(to,0,Count-1);
        if(!seen[side]) for(int k=0;k<Count;++k) shown[side][k]=k==stage[side]?1.f:0.f;
        seen[side]=true;
    }
    void release(){for(auto& f:fingers) f={};by=-1;}
    bool busy(int hand) const {return fingers[hand].lever>=0 || fingers[hand+2].lever>=0;}
    // The eye sees one go over in 60 ms, also when the hand is away. A finger that has one takes it along.
    void swing(float dt){
        if(!(dt>0)) return;
        const float way=std::min(dt,.1f)/.06f;
        for(int side=0;side<2;++side) for(int k=0;k<Count;++k){
            const bool up=k==stage[side];
            float to=up?1.f:0.f;
            for(const auto& f:fingers) if(f.lever==side*Count+k) to=up?std::min(to,1-f.lean):std::max(to,f.lean);
            shown[side][k]+=std::clamp(to-shown[side][k],-way,way);
        }
    }
    // Once per stereo pair, with the hands as they are.
    void update(const GlovePose (&poses)[2],float dt,bool live){
        by=-1;
        if(!live || !(dt>0 && dt<=.20f)){release();return;}
        for(float& t:done) t=std::max(0.f,t-dt);
        for(int i=0;i<4;++i){                           // both index fingers, both thumbs
            const int hand=i%2;
            const bool thumb=i>=2;
            const auto& g=poses[hand];
            auto& f=fingers[i];
            // The thumb counts as well while the finger points: a hand that means a lever may be either way.
            const auto tip=rests[hand] || done[hand]>0?std::nullopt:thumb?thumbOf(g,hand):Ignition::point(g,hand);
            if(!tip || !finite(*tip)){f={};continue;}
            const int up=step(f,g,hand,thumb,*tip,dt);
            // The finger and the thumb of a hand rise together. When both are at a lever, the one that has been nearer to its own means it.
            if(const auto& other=fingers[(i+2)%4];up<0 || (other.lever>=0 && other.close<f.close)) continue;
            const int side=up/Count;
            stage[side]=asked[side]=up%Count;
            place=hinge(side,up%Count);
            release();
            by=hand;done[hand]=next;
            return;
        }
    }
    // For the shader, one side in one float: six bits a lever. Below 0: without current, no lamp is lit.
    float packed(int side,bool power) const {
        unsigned all=0;
        for(int k=0;k<Count;++k) all|=unsigned(std::clamp(shown[side][k],0.f,1.f)*63.f+.5f)<<(6*k);
        return power?float(all):-1-float(all);
    }
#if defined(AC6VR_SIMULATED_XR) || defined(AC6VR_SENSE_TEST)
    void preview(int side,int to){asked[side]=-1;seen[side]=false;follow(side,to);}
#endif
    // The levers as the shader knows them, in the copy that is drawn (see PanelButtons::map): all of them down. In the bought cabin the outer two stand on
    // both sides. On another mesh they stay decoration.
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()<PurgeMount::stockVertices) return false;
        const auto each=[&](auto&& what){
            for(const auto& l:levers) for(unsigned t=l.first;t<l.end;++t) for(unsigned i=3*t;i<3*t+3;++i) if(!what(mesh[i],l)) return false;
            return true;
        };
        if(!each([](const PurgeMount::Vertex& v,const Lever& l){
            const float x=std::abs(v.pos.x)-at[l.k],y=v.pos.y-axisY,z=v.pos.z-axisZ;
            return v.part==0 && finite(v.pos) && std::abs(x)<.0060f && y*y+z*z<.0134f*.0134f && y>-.0076f;
        })) return false;
        return each([](PurgeMount::Vertex& v,const Lever& l){
            v.part=float(part);
            if(!l.stands) return true;
            const float c=std::cos(stock),s=std::sin(stock);
            const auto lies=[&](float& y,float& z){const float up=y,out=-z;y=up*c-out*s;z=-(out*c+up*s);};
            float y=v.pos.y-axisY,z=v.pos.z-axisZ;
            lies(y,z);lies(v.normal.y,v.normal.z);
            v.pos.y=axisY+y;v.pos.z=axisZ+z;
            return true;
        });
    }
private:
    struct Lever {unsigned first,end;int k;bool stands;};
    static constexpr Lever levers[Count]={{26421,26669,0,false},{26745,26993,1,false},{26993,27245,2,true},{27245,27497,3,true}};   // triangles, left and right in turn
    // Metres. A finger has a lever from `near_` of its end, or of the way from there to the axis; it is over it up to the middle to the next one, and beside the last by `wide`.
    static constexpr float near_=.015f,wide=.0122f,stays=.013f,away=.028f;
    static constexpr float slow=.25f;                   // m/s: a finger that goes by is faster
    static constexpr float lifts=.006f,past=.004f;      // so far it has to go up by itself, and past the end of the lever as that lies
    static constexpr float high=.006f;                  // and from no higher over that end than this
    static constexpr float next=.30f;                   // seconds: then a hand that has brought one up can have another. Its other finger is on its way up as well
    static constexpr float gives=.30f;                  // of its way a lever goes with a finger that has not brought it over
    struct Finger {
        int lever=-1;           // side*Count+k
        float low{},gone{},lean{};      // the lowest, or for the one that stands the highest, that the tip has been; its own way up from there; how far the lever has come along
        float close{};                  // the nearest that it has been to the end of the lever
        Vec last{};
        float index{},grip{};   // the shape of the hand in the last picture
        bool seen{};
    } fingers[4]{};
    float done[2]{};
    int asked[2]{-1,-1};
    bool seen[2]{};
    std::optional<Vec> thumbOf(const GlovePose& g,int hand) const {
        if(!g.visible || !g.basis.usable() || g.actuator[3]!=0 || !(g.grip>=0 && g.grip<=1)) return {};
        return minus(AuxSwitches::thumbtip(g,hand),held[hand]);
    }
    // -1, or the lever that has come up: side*Count+k.
    int step(Finger& f,const GlovePose& g,int hand,bool thumb,Vec p,float dt) const {
        const CabinSway sway=thumb?g.sway.bare():g.sway;
        // Its own way: as if the hand had kept its shape, and without what the cabin has gone past it.
        GlovePose was=g;
        was.index=f.index;was.grip=f.grip;
        const Vec kept=thumb?minus(AuxSwitches::thumbtip(was,hand),held[hand]):Ignition::fingertip(was,hand);
        const Vec own=minus(minus(kept,f.last),sway.without(p));
        const bool way=f.seen && dot(own,own)<PushFinger::jump*PushFinger::jump;
        f.index=g.index;f.grip=g.grip;f.last=p;
        const bool knew=std::exchange(f.seen,true);
        if(!way){if(knew){f.lever=-1;f.lean=0;}return -1;}
        const int side=p.x<0?0:1;
        const auto beside=[&](int k){return std::abs(p.x-hinge(side,k).x);};
        int k=0;
        for(int n=1;n<Count;++n) if(beside(n)<beside(k)) k=n;
        if(f.lever>=0 && f.lever/Count==side && beside(f.lever%Count)<stays) k=f.lever%Count;
        const bool stands=k==stage[side];
        const Vec tip=end(side,k,stands?1.f:0.f),d=minus(p,tip),along=minus(hinge(side,k),tip);
        const float t=std::clamp((d.y*along.y+d.z*along.z)/(length*length),0.f,.6f),y=d.y-t*along.y,z=d.z-t*along.z,off=std::sqrt(y*y+z*z);
        if(beside(k)>wide || off>away || (f.lever>=0 && f.lever!=side*Count+k)){f.lever=-1;f.lean=0;}
        if(beside(k)>wide || off>away) return -1;
        const float above=p.y-tip.y;
        if(f.lever<0){
            if(!(off<near_) || dot(own,own)>slow*slow*dt*dt || (!stands && above>high)) return -1;
            f.lever=side*Count+k;f.low=above;f.gone=f.lean=0;f.close=near_+wide;
            return -1;
        }
        if(f.gone<.001f) f.close=std::min(f.close,std::hypot(off,beside(k)));       // on its way up it may pass another
        if(stands){
            // Down with it, and a little more than it has room for: nothing comes of it.
            if(above>f.low) f.low=above;
            f.lean=gives*std::clamp((f.low-above)/length,0.f,1.f);
            return -1;
        }
        f.gone=std::max(0.f,f.gone+own.y);
        if(above<=f.low){f.low=above;f.gone=0;}
        const float up=above-std::max(f.low,0.f);
        f.lean=gives*std::clamp(up/std::max(past,f.low+lifts),0.f,1.f);
        return f.low<=high && f.gone>=lifts && above>=std::max(past,f.low+lifts)?f.lever:-1;
    }
};

// SENS on the plates before the sticks: a lamp behind each lever, its number behind that, and the name, in the hand of the other names of the cabin. The coloured lamps of the
// bought picture go under the paint of the plate. Paint never glows; only the lamp does. Shader text only, after startLabelsShader (allyGlyph) and before the cabin's own.
inline constexpr char senseShader[]=R"hlsl(
static const float2 senseHinge=float2(.514915,.056780);         // SenseSwitches::axisY, axisZ
static const uint senseText[4]={0,8,3,0};                       // SENS
// The numbers as the letters are: in a field of 112 by 100, y down, a quarter of a circle where x is below 0 (panelDistance).
static const int4 sensePaths[16]={
    int4(30,24,58,8),int4(58,8,58,92),                                                                          // 1
    int4(10,8,78,8),int4(-78,34,26,-26),int4(104,34,96,46),int4(96,46,10,92),int4(10,92,104,92),                // 2
    int4(8,8,82,8),int4(-82,29,21,-21),int4(-82,29,21,21),int4(36,50,82,50),int4(-82,71,21,-21),int4(-82,71,21,21),int4(82,92,8,92),   // 3
    int4(80,92,80,8),int4(80,8,8,68)};                                                                          // 4, and its bar below
static const uint senseFrom[5]={0,2,7,14,16};
// How far the lever over x stands up, 0..1. x: metres in the stock cabin.
float senseUp(float x,float2 state){
    const float s=x<0?state.x:state.y;
    const uint all=(uint)(s<0?-1-s:s),k=min((uint)max(0,floor((abs(x)-.338575)/.018)),3u);
    return ((all>>(6u*(x<0?3u-k:k)))&63u)/63.;
}
float senseNumber(float2 q,uint k,float2 size,float aa){
    const float2 scale=float2(112,100)/size;
    const float2 p=float2(q.x,size.y-q.y)*scale;
    if(any(p<-20) || p.x>132 || p.y>120) return 0;
    float dist=k==3u?panelDistance(p,float4(8,68,104,68)):200;
    [loop] for(uint i=senseFrom[k];i<senseFrom[k+1u];++i) dist=min(dist,panelDistance(p,(float4)sensePaths[i]));
    const float w=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.5-dist)/w)*min(1,17/w);
}
float senseWord(float2 q,float2 size,float aa){
    const float2 scale=float2(112,100)/size;
    float2 p=float2(q.x,size.y-q.y)*scale;
    if(any(p<-20) || p.y>120) return 0;
    float dist=200;
    [loop] for(uint i=0;i<4u;++i){
        if(p.x>-20 && p.x<132) dist=min(dist,allyGlyph(p,senseText[i]));
        p.x-=132;
    }
    const float w=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.5-dist)/w)*min(1,17/w);
}
// mm: from the middle of the four levers to the right, and ahead, in millimetres. x ink, y the ring of a lamp, z its lens.
float3 senseInk(float2 mm,float aa){
    const uint k=(uint)clamp(floor(mm.x/18)+2,0.,3.);
    const float2 q=float2(mm.x-18*(float(k)-1.5),mm.y);
    const float r=length(q-float2(0,71.6));
    float ink=senseNumber(q-float2(-2.6,76.4),k,float2(5.2,6.6),aa);
    ink=max(ink,senseWord(mm-float2(-50.5,84.6),float2(4.7,7.2),aa));
    return float3(ink,saturate(.5+(float2(3.1,2.2)-r)/aa));
}
)hlsl";
}  // namespace ac6
