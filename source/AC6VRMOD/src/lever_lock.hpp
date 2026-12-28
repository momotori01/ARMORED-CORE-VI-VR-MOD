#pragma once
// The lock on each side deck that holds a stick (BACKLOG 160): a cone that leads the plug of the stick home, five pins in its ground, a key
// for its notch, and three clasps on the rim that lie over the collar of the stick. They swing up when it comes off. Between them and on
// their inner side it has lamps: green, locked; amber, open.
// It is put together from pieces of the bought cabin that are drawn a second time, and from turned parts of our own in the steel of a
// screw. Here are the numbers of those triangles and where each piece goes, nothing of the model itself. Only in the copy that is drawn.
// It stands on the ring of the stick, leans with it and goes with its deck: parts 102 and 103 like that ring, 104 and 105 the clasps.
#include "lever_detach.hpp"
#include "purge_mount.hpp"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ac6 {
struct LeverLock {
    using Vertex=PurgeMount::Vertex;
    enum : int {Fixed=102,Clasp=104};           // the left one; the right one is the next
    static constexpr float lampMark=5;          // v of all that shines. The stock mesh has 0..1 there
    // Millimetres: x to the right, h along the column of the right stick from `foot`, z ahead. The left one is this in a mirror.
    static constexpr Vec foot{.361f,.515f,.129f},column{0,.99520647f,.0977963f},ahead{0,-.0977963f,.99520647f};
    static constexpr float pinOut=34.9f,pinUp=31.2f;                        // the pin of a clasp, from the column and along it
    static constexpr float turn=1.8849556f;                                  // 108 degrees, how far a clasp opens
    static constexpr int clasps=3;                                             // at 90, 210 and 330 degrees; 0 looks ahead, 90 to the right. So the
                                                                               // fingers of a hand at REPAIR KIT keep the most room
    static constexpr unsigned pieces=1680,room=2*3*pieces;                     // triangles of one lock, vertices that are added

    // What the lamps of one lock show: above 0 green, below 0 amber, as bright as that. Not more than two flashes in a second, and softly,
    // so that both eyes have the same.
    static float shine(LeverDetach::Lamp lamp,unsigned long long ms){
        const auto wave=[&](unsigned period){
            const float t=float(ms%period)/float(period);
            return std::clamp(.5f+4*(.25f-std::abs(t-.5f)),0.f,1.f);
        };
        switch(lamp){
        case LeverDetach::Lamp::Locked: return 1;
        case LeverDetach::Lamp::Ready: return .15f+.85f*wave(1000);           // it still holds, and will let go
        case LeverDetach::Lamp::Away: return -.8f;
        case LeverDetach::Lamp::Waits: return -.05f-.95f*wave(500);
        default: return 0;
        }
    }
    // From LeverDetach::Side::jaws to how far they are drawn: off with a start and home with a stop.
    static float eased(float jaws){const float t=std::clamp(jaws,0.f,1.f);return t*t*(3-2*t);}
    // Where a corner of a clasp is when the lock is that far open: the same as lockClasp() below. Upright, before the lean of the stick.
    static Vec swung(Vec p,bool left,float open){
        const float mirror=left?-1.f:1.f;
        const Vec d=minus({p.x*mirror,p.y,p.z},foot);
        const float x=d.x,h=dot(d,column),z=dot(d,ahead);
        const float a=1.5707963f+std::round((std::atan2(x,z)-1.5707963f)/2.0943951f)*2.0943951f,s=std::sin(a),c=std::cos(a);
        const float r=x*s+z*c-.001f*pinOut,up=h-.001f*pinUp,side=x*c-z*s,ss=std::sin(turn*open),cc=std::cos(turn*open);
        const float out=.001f*pinOut+up*ss+r*cc,high=.001f*pinUp+up*cc-r*ss;
        const Vec q=plus(plus(plus(foot,scale(column,high)),scale(ahead,out*c-side*s)),{side*c+out*s,0,0});
        return {q.x*mirror,q.y,q.z};
    }
    // Puts both locks behind the stock cabin in `shown` and moves `shell`, its end. `stock`: the cabin as it was read. False, and nothing is
    // changed: not this cabin.
    static bool append(const std::vector<Vertex>& stock,std::vector<Vertex>& shown,unsigned& shell){
        if(stock.size()<PurgeMount::stockVertices || shown.size()<shell || shell<PurgeMount::stockVertices) return false;
        const float steel[2]{stock[30616*3].u,stock[30616*3].v},dark[2]{stock[32072*3+2].u,stock[32072*3+2].v};
        std::vector<Vertex> out;
        out.reserve(room);
        // Turned parts: (r,h) along the section with the metal on the right hand.
        constexpr float under[][2]{{32,28.4f},{33,28.4f}},
            rim[][2]{{33,28.4f},{33.6f,28.7f},{33.6f,29.0f},{32.6f,29.9f},{30,29.9f},{27,28.2f},{25.2f,25.6f}},
            cone[][2]{{25.2f,25.6f},{25.2f,24.6f},{21,14.2f},{21,13}},ground[][2]{{21,13},{0,13}},
            pin[][2]{{1.3f,12.5f},{1.3f,19.6f},{.7f,21.4f},{0,21.5f}},arc[][2]{{32.4f,30.05f},{29.8f,30.05f}};
        lathe(out,under,24,steel);
        lathe(out,rim,36,steel);
        lathe(out,cone,28,steel);
        lathe(out,ground,28,dark);
        for(int k=0;k<5;++k) lathe(out,pin,8,steel,0,360,5.2f*std::sin(rad*72*float(k)),5.2f*std::cos(rad*72*float(k)));
        for(int k=0;k<clasps;++k) lathe(out,arc,10,nullptr,124+120*float(k),176+120*float(k));
        for(const auto& p:standing) if(!piece(stock,out,p,0,Fixed)) return false;
        for(int k=0;k<clasps;++k){
            for(const auto& p:hinge) if(!piece(stock,out,p,90+120*float(k),Fixed)) return false;
            for(const auto& p:clasp) if(!piece(stock,out,p,90+120*float(k),Clasp)) return false;
        }
        if(out.size()!=3*pieces) return false;
        // To their places.
        std::vector<Vertex> both;
        both.reserve(room);
        for(const bool left:{true,false}) for(size_t t=0;t<out.size();t+=3) for(const int k:{0,left?2:1,left?1:2}){
            Vertex v=out[t+size_t(k)];
            const Vec p=scale(v.pos,.001f),n=v.normal;
            const float s=left?-1.f:1.f;
            v.pos=plus(plus(plus(foot,scale(column,p.y)),scale(ahead,p.z)),{p.x,0,0});
            v.normal=plus(plus(scale(column,n.y),scale(ahead,n.z)),{n.x,0,0});
            v.pos.x*=s;v.normal.x*=s;
            v.part+=left?0.f:1.f;
            both.push_back(v);
        }
        shown.insert(shown.begin()+shell,both.begin(),both.end());
        shell+=unsigned(both.size());
        return true;
    }
private:
    static constexpr float rad=.01745329252f;
    // `count` triangles of AC6CAB03 from `first`, every `step`th one; the move from the cabin (metres) to a clasp that looks ahead, and the
    // box in which it has to end there.
    struct Piece {unsigned first,count,step;float move[3][4],low[3],high[3];bool lamp;};
    static constexpr Piece standing[]{
        {55454,18,1,{{0,19.7242f,-229.5728f,117.3457f},{-125.9039f,-478.4710f,-41.1089f,401.9586f},{316.4612f,-190.3594f,-16.3551f,207.3450f}},{-2,14.65f,20.1f},{2,26.36f,27.9f},false},
        {55011,144,1,{{0,-264.7771f,-1333.2726f,1920.8966f},{-492.2471f,0,0,42.2058f},{0,-1333.3354f,264.7896f,330.9012f}},{-12.5f,12,-12.5f},{12.5f,18,12.5f},false}};
    static constexpr Piece hinge[]{
        {26669,36,2,{{-208.0819f,0,0,77.9607f},{0,210.2114f,-68.3384f,-73.1610f},{0,64.9929f,199.9207f,-9.9173f}},{-7.5f,30.1f,33.8f},{7.5f,32.3f,36},false},
        {56596,22,1,{{-.2670f,-25.6158f,202.3574f,-105.9105f},{-3.6146f,-350.3202f,-44.3507f,326.2277f},{257.9991f,-2.6625f,.0034f,24.6003f}},{-10.1f,29.7f,33},{-7.1f,32.3f,36.4f},false},
        {56596,22,1,{{-.2670f,-25.6158f,202.3574f,-88.7105f},{-3.6146f,-350.3202f,-44.3507f,326.2277f},{257.9991f,-2.6625f,.0034f,24.6003f}},{7.1f,29.7f,33},{10.1f,32.3f,36.4f},false}};
    static constexpr Piece clasp[]{
        {49273,58,1,{{517.0110f,-94.1583f,47.3387f,414.5903f},{7.5700f,123.3609f,162.6930f,19.7346f},{-33.4891f,-132.5656f,102.0752f,214.4630f}},{-6.3f,30.25f,26.4f},{6.3f,33.55f,36.8f},false},
        {55454,18,1,{{0,39.4485f,-459.1455f,234.6914f},{-255.2106f,0,0,9.6112f},{0,215.1483f,18.4849f,-146.6037f}},{-4,30.1f,27.5f},{4,33.1f,32.1f},false},
        {62450,38,1,{{0,596.7467f,425.7773f,-394.3141f},{0,-170.3603f,238.7679f,.6020f},{115.2074f,0,0,43.3176f}},{-4.3f,29.95f,32.7f},{4.3f,30.65f,34.5f},true}};
    static Vec unit(Vec v){const float l=std::sqrt(dot(v,v));return l>1e-9f?scale(v,1/l):Vec{0,1,0};}
    static Vec round(Vec p,float s,float c){return {p.x*c+p.z*s,p.y,p.z*c-p.x*s};}
    static bool piece(const std::vector<Vertex>& stock,std::vector<Vertex>& out,const Piece& p,float degrees,int part){
        const auto row=[&](int k){return Vec{p.move[k][0],p.move[k][1],p.move[k][2]};};
        const Vec r[3]{row(0),row(1),row(2)},across[3]{cross(r[1],r[2]),cross(r[2],r[0]),cross(r[0],r[1])};
        const bool mirror=dot(r[0],across[0])<0;
        const float s=std::sin(rad*degrees),c=std::cos(rad*degrees);
        float low[3]{1e9f,1e9f,1e9f},high[3]{-1e9f,-1e9f,-1e9f};
        for(unsigned t=0;t<p.count;++t) for(const unsigned k:{0u,mirror?2u:1u,mirror?1u:2u}){
            Vertex v=stock[size_t(p.first+t*p.step)*3+k];
            const float at[3]{dot(r[0],v.pos)+p.move[0][3],dot(r[1],v.pos)+p.move[1][3],dot(r[2],v.pos)+p.move[2][3]};
            for(int i=0;i<3;++i){
                if(!(std::abs(at[i])<1e3f)) return false;                   // min and max step over what is no number
                low[i]=std::min(low[i],at[i]);high[i]=std::max(high[i],at[i]);
            }
            const Vec n=unit(scale({dot(across[0],v.normal),dot(across[1],v.normal),dot(across[2],v.normal)},mirror?-1.f:1.f));
            v.pos=round({at[0],at[1],at[2]},s,c);
            v.normal=round(n,s,c);
            v.part=float(part);
            if(p.lamp){v.u=.5f;v.v=lampMark;}
            out.push_back(v);
        }
        for(int i=0;i<3;++i) if(!(std::abs(low[i]-p.low[i])<.06f) || !(std::abs(high[i]-p.high[i])<.06f)) return false;
        return true;
    }
    template<size_t N> static void lathe(std::vector<Vertex>& out,const float (&line)[N][2],int seg,const float* uv,float from=0,float to=360,float x=0,float z=0){
        for(size_t i=0;i+1<N;++i){
            const float r0=line[i][0],h0=line[i][1],r1=line[i+1][0],h1=line[i+1][1],l=std::hypot(h1-h0,r0-r1),nr=(h1-h0)/l,nh=(r0-r1)/l;
            for(int k=0;k<seg;++k){
                const auto at=[&](float r,float h,int j){
                    const float a=rad*(from+(to-from)*float(j)/float(seg)),s=std::sin(a),c=std::cos(a);
                    return Vertex{{x+r*s,h,z+r*c},{nr*s,nh,nr*c},uv?uv[0]+.004f*std::sin(3*a):.5f,uv?uv[1]+.0012f*std::fmod(h,7.f)/7:lampMark,float(Fixed)};
                };
                const Vertex q[4]{at(r0,h0,k),at(r0,h0,k+1),at(r1,h1,k+1),at(r1,h1,k)};
                for(const int first:{1,2}){
                    if((first==1?r0:r1)<=0) continue;                          // the point in the middle
                    const Vec face=cross(minus(q[first].pos,q[0].pos),minus(q[first+1].pos,q[0].pos));
                    const bool turned=dot(face,q[0].normal)<0;
                    out.push_back(q[0]);out.push_back(q[turned?first+1:first]);out.push_back(q[turned?first:first+1]);
                }
            }
        }
    }
};

// Before vs(). p and n of a clasp as they are stored, upright and shut.
inline constexpr char leverLockShader[]=R"hlsl(
void lockClasp(inout float3 p,inout float3 n,bool left,float open){
    const float3 foot=float3(.361,.515,.129),column=float3(0,.99520647,.0977963),ahead=float3(0,-.0977963,.99520647);
    if(left){p.x=-p.x;n.x=-n.x;}
    float3 d=p-foot,q=float3(d.x,dot(d,column),dot(d,ahead)),m=float3(n.x,dot(n,column),dot(n,ahead));
    float s,c,ss,cc;
    sincos(1.5707963+round((atan2(q.x,q.z)-1.5707963)/2.0943951)*2.0943951,s,c);
    sincos(1.8849556*open,ss,cc);
    // Across, up from the pin, out from the pin.
    q=float3(q.x*c-q.z*s,q.y-.0312,q.x*s+q.z*c-.0349);
    m=float3(m.x*c-m.z*s,m.y,m.x*s+m.z*c);
    q=float3(q.x,.0312+q.y*cc-q.z*ss,.0349+q.y*ss+q.z*cc);
    m=float3(m.x,m.y*cc-m.z*ss,m.y*ss+m.z*cc);
    p=foot+float3(q.x*c+q.z*s,0,0)+column*q.y+ahead*(q.z*c-q.x*s);
    n=float3(m.x*c+m.z*s,0,0)+column*m.y+ahead*(m.z*c-m.x*s);
    if(left){p.x=-p.x;n.x=-n.x;}
}
)hlsl";
} // namespace ac6
