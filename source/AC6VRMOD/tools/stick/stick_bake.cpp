// The pictures of the control stick, from its smooth shape to the one that is drawn (tools/prepare_stick.py).
//   stick_bake <in.bin> <out.bin> <side> <threads>
// in:  u32 low, high triangles; low: f32 pos[9] nor[9] uv[6], i32 piece; high: f32 pos[9] nor[9], i32 piece. Millimetres.
// out: f32 nor[9] of each low triangle (taken from the smooth shape), then side*side times
//      f32 x y z, slope u v, open (0..1, far), crevice (0..1, near), edge (0..1), u8 piece+1 as f32 (0: empty).
#include "near_shade_mesh.hpp"
#include <cstdio>
#include <map>
#include <random>
using namespace nearbake;
struct Low {Vec p[3],n[3]; float uv[6]; int piece;};
static Vec mix(Vec a,Vec b,Vec c,float u,float v){return plus(plus(scale(a,1-u-v),scale(b,u)),scale(c,v));}
int main(int argc,char** argv){
    if(argc!=5) return 2;
    std::ifstream in(argv[1],std::ios::binary); uint32_t nl{},nh{}; in.read((char*)&nl,4); in.read((char*)&nh,4);
    const int side=atoi(argv[3]),threads=std::max(1,atoi(argv[4]));
    std::vector<Low> low(nl); for(auto& t:low){in.read((char*)t.p,36);in.read((char*)t.n,36);in.read((char*)t.uv,24);in.read((char*)&t.piece,4);}
    std::vector<Tri> all(nh); for(auto& t:all){in.read((char*)&t.a,36);in.read((char*)&t.na,36);in.read((char*)&t.part,4);}
    if(!in) return 3;
    static_assert(sizeof(Tri)==76 && sizeof(Low)==100);
    std::map<int,Bvh> own; {std::map<int,std::vector<Tri>> by; for(auto& t:all) by[t.part].push_back(t); for(auto& [k,v]:by) own[k].build(std::move(v));}
    Bvh whole; whole.build(all);
    // The smooth surface of the same piece, straight above or below p.
    const auto find=[&](const Low& t,Vec p,Vec n,Vec& at,Vec& normal,float reach){
        const auto it=own.find(t.piece); if(it==own.end()) return false; const Bvh& b=it->second; float best=reach; bool ok=false;
        for(int s=-1;s<=1;s+=2){Hit h; if(b.ray(minus(p,scale(n,1e-4f*s)),scale(n,float(s)),best,h)){const Tri& q=b.tris[h.tri]; const Vec m=unit(mix(q.na,q.nb,q.nc,h.u,h.v));
            if(dot(m,n)>.35f){best=h.t;normal=m;at=plus(p,scale(n,h.t*s));ok=true;}}}
        return ok;
    };
    // The coarse shape borrows its corners' normals from the smooth one: flat plates stay flat.
    for(auto& t:low) for(int k=0;k<3;++k){Vec at,m; const Vec n=unit(t.n[k]); const Vec inward=minus(scale(plus(plus(t.p[0],t.p[1]),t.p[2]),1/3.f),t.p[k]);
        t.n[k]=find(t,plus(t.p[k],scale(inward,.02f)),n,at,m,1.6f) && dot(m,n)>.72f?m:n;}
    struct Texel {float x,y,z,su,sv,open,near_,edge,piece;};
    std::vector<Texel> out(size_t(side)*side); std::vector<std::pair<int,Vec>> none; std::vector<int> tri(out.size(),-1); std::vector<float> bu(out.size()),bv(out.size());
    for(int i=0;i<int(nl);++i){const float* w=low[i].uv; float x[3],y[3]; for(int k=0;k<3;++k){x[k]=w[2*k]*side-.5f;y[k]=w[2*k+1]*side-.5f;}
        const float area=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]); if(std::abs(area)<1e-9f) continue;
        const int x0=std::max(0,int(std::floor(std::min({x[0],x[1],x[2]})-1))),x1=std::min(side-1,int(std::ceil(std::max({x[0],x[1],x[2]})+1))),y0=std::max(0,int(std::floor(std::min({y[0],y[1],y[2]})-1))),y1=std::min(side-1,int(std::ceil(std::max({y[0],y[1],y[2]})+1)));
        const float eu=.75f*(std::abs(y[2]-y[0])+std::abs(x[2]-x[0]))/std::abs(area),ev=.75f*(std::abs(y[1]-y[0])+std::abs(x[1]-x[0]))/std::abs(area),ew=.75f*(std::abs(y[2]-y[1])+std::abs(x[2]-x[1]))/std::abs(area);
        for(int q=y0;q<=y1;++q) for(int p=x0;p<=x1;++p){float u=((p-x[0])*(y[2]-y[0])-(x[2]-x[0])*(q-y[0]))/area,v=((x[1]-x[0])*(q-y[0])-(p-x[0])*(y[1]-y[0]))/area;
            const bool in_=u>=0 && v>=0 && u+v<=1; if(!in_ && !(u>=-eu && v>=-ev && u+v<=1+ew)) continue; const size_t at=size_t(q)*side+p;
            if(!in_ && tri[at]>=0) continue; if(in_ || tri[at]<0){u=std::max(0.f,u);v=std::max(0.f,v);const float s=u+v;if(s>1){u/=s;v/=s;} if(in_) tri[at]=i; else tri[at]=i; bu[at]=u;bv[at]=v;}}}
    constexpr int far_=96,edge_=40; std::vector<Vec> dirs; {std::mt19937 g(7);std::uniform_real_distribution<float> r(0,1); (void)g;
        for(int i=0;i<far_;++i){const float a=2.39996323f*i,z=std::sqrt(1-(i+.5f)/far_),s=std::sqrt(1-z*z);dirs.push_back({s*std::cos(a),s*std::sin(a),z});}}
    std::atomic<int> next{0}; std::vector<std::thread> pool; const int half=2;
    const auto work=[&]{for(int row;(row=next.fetch_add(half))<side;){for(int q=row;q<std::min(side,row+half);++q) for(int p=0;p<side;++p){const size_t at=size_t(q)*side+p; if(tri[at]<0) continue; const Low& t=low[tri[at]]; Texel& o=out[at];
            const Vec P=mix(t.p[0],t.p[1],t.p[2],bu[at],bv[at]),N=unit(mix(t.n[0],t.n[1],t.n[2],bu[at],bv[at])); Vec H=P,M=N; find(t,P,N,H,M,2.2f);
            o.x=H.x;o.y=H.y;o.z=H.z;o.piece=float(t.piece+1);
            // As bump() of scene_light.hpp turns the picture back into a normal.
            const Vec e1=minus(t.p[1],t.p[0]),e2=minus(t.p[2],t.p[0]); const float u1=t.uv[2]-t.uv[0],v1=t.uv[3]-t.uv[1],u2=t.uv[4]-t.uv[0],v2=t.uv[5]-t.uv[1];
            const Vec g=cross(e1,e2); const float gg=dot(g,g); if(gg>1e-14f){const Vec a=scale(cross(e2,g),1/gg),b=scale(cross(g,e1),1/gg); Vec T=plus(scale(a,u1),scale(b,u2)),S=plus(scale(a,v1),scale(b,v2));
                T=minus(T,scale(N,dot(T,N)));S=minus(S,scale(N,dot(S,N))); const float m=std::max(dot(T,T),dot(S,S)); if(m>1e-20f){const float k=1/std::sqrt(m);T=scale(T,k);S=scale(S,k);
                    const Vec d=minus(scale(M,1/std::max(.2f,dot(M,N))),N); const float tt=dot(T,T),ts=dot(T,S),ss=dot(S,S),dt=dot(d,T),ds=dot(d,S),det=tt*ss-ts*ts; if(det>1e-6f){o.su=std::clamp((dt*ss-ds*ts)/det,-1.f,1.f);o.sv=std::clamp((ds*tt-dt*ts)/det,-1.f,1.f);}}}
            if((q&1) || (p&1)) continue; // the rays at half the size, spread below
            Vec X=unit(cross(std::abs(M.y)<.9f?Vec{0,1,0}:Vec{1,0,0},M)),Y=cross(M,X); const float turn=float((p*73856093u^q*19349663u)&1023u)*.00613592f,cs=std::cos(turn),sn=std::sin(turn);
            float open=0,crev=0; for(auto& w:dirs){const float x=w.x*cs-w.y*sn,y=w.x*sn+w.y*cs; const Vec d=plus(plus(scale(X,x),scale(Y,y)),scale(M,w.z)); Hit h; if(whole.ray(plus(H,scale(M,.03f)),d,45.f,h)){open+=std::min(1.f,h.t/45.f)*.75f;crev+=h.t<2.5f?1-h.t/2.5f:0;}else open+=1;}
            o.open=open/far_;o.near_=crev/far_;
            float edge=0; const Bvh& mine=own[t.piece]; for(int k=0;k<edge_;++k){const Vec& w=dirs[(k*far_)/edge_]; const float x=w.x*cs-w.y*sn,y=w.x*sn+w.y*cs; const Vec d=plus(plus(scale(X,x),scale(Y,y)),scale(M,-w.z)); Hit h; if(mine.ray(minus(H,scale(M,.02f)),d,1.6f,h)) edge+=1-h.t/1.6f;}
            o.edge=edge/edge_;}}};
    for(int i=0;i<threads;++i) pool.emplace_back(work); for(auto& t:pool) t.join();
    for(int q=0;q<side;++q) for(int p=0;p<side;++p){auto& o=out[size_t(q)*side+p]; if(!o.piece || !((q&1)||(p&1))) continue; float s[3]{};int n=0;
        for(int b=q&~1;b<=std::min(side-1,(q&1)?q+1:q);b+=2) for(int a=p&~1;a<=std::min(side-1,(p&1)?p+1:p);a+=2){const auto& h=out[size_t(b)*side+a]; if(h.piece==o.piece){s[0]+=h.open;s[1]+=h.near_;s[2]+=h.edge;++n;}}
        if(!n) for(int b=std::max(0,(q&~1)-2);b<=std::min(side-1,q+2);b+=2) for(int a=std::max(0,(p&~1)-2);a<=std::min(side-1,p+2);a+=2){const auto& h=out[size_t(b&~1)*side+(a&~1)]; if(h.piece==o.piece){s[0]+=h.open;s[1]+=h.near_;s[2]+=h.edge;++n;}}
        if(n){o.open=s[0]/n;o.near_=s[1]/n;o.edge=s[2]/n;}else{o.open=.6f;}}
    std::ofstream f(argv[2],std::ios::binary); for(auto& t:low) f.write((const char*)t.n,36); f.write((const char*)out.data(),std::streamsize(out.size()*sizeof(Texel)));
    size_t filled=0; for(auto& o:out) filled+=o.piece>0; std::printf("%u low, %u high, %zu of %zu texels\n",nl,nh,filled,out.size()); return f?0:4;
}
