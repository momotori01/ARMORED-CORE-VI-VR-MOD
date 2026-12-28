// Works out the shade of the cabin (src/near_field.hpp) from the installed cockpit.ac6mesh, and compares what the shader
// makes of it with traced rays at the places the pilot sees.
//   near_shade_bake <cockpit.ac6mesh> <cockpit.ac6near> [cells of the distance, cm] [cells of the share, cm]
//   near_shade_bake --check <cockpit.ac6mesh> <cockpit.ac6near>
#include "near_shade_mesh.hpp"
#include "near_field.hpp"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>
using namespace nearbake;
using ac6::NearField;
static Bvh cabin,seat,moving;
static Vec shift{}; static float tilt[4]{}; // the seat and the sticks, as cabin[2].yz and slopes
static Vec turnBack(const Vec& p,bool direction,Vec* pivot=nullptr){ // a place in the drawn cabin to the stick's own upright frame
    const float side=p.x<0?-1.f:1.f; (void)pivot; const Vec c{NearField::stickPivot.x*side,NearField::stickPivot.y,NearField::stickPivot.z};
    const float* s=p.x<0?tilt:tilt+2; const Vec up=unit({s[0],1,s[1]}),right=unit(cross(up,{0,0,1})),fwd=cross(right,up),q=direction?p:minus(p,c);
    const Vec r{dot(right,q),dot(up,q),dot(fwd,q)}; return direction?r:plus(r,c);
}
struct Ground { // the traced truth
    static bool nearest(const Vec& o,const Vec& d,float tmax,Hit& h,const Bvh*& m){
        m=nullptr; h={}; if(cabin.ray(o,d,tmax,h)) m=&cabin; Hit s; s.t=std::min(h.t,tmax); if(seat.ray(minus(o,shift),d,s.t,s)){m=&seat;h=s;} return m;
    }
    static bool blocked(const Vec& o,const Vec& d,float tmax){
        Hit h; if(cabin.ray(o,d,tmax,h,true)) return true; h={}; return seat.ray(minus(o,shift),d,tmax,h,true);
    }
};
static void frame(const Vec& n,Vec& a,Vec& b){a=unit(cross(std::abs(n.y)<.9f?Vec{0,1,0}:Vec{1,0,0},n));b=cross(n,a);}
static float shareRef(const Vec& p,const Vec& n,const Vec& g,int rays){
    Vec a,b; frame(n,a,b); const Vec o=plus(p,scale(g,.0015f)); int open=0;
    for(int k=0;k<rays;++k){ const float r=std::sqrt((k+.5f)/rays),t=k*2.39996323f; open+=!Ground::blocked(o,plus(plus(scale(a,r*std::cos(t)),scale(b,r*std::sin(t))),scale(n,std::sqrt(1-r*r))),2.5f); }
    return float(open)/rays;
}
static float lampRef(const Vec& p,const Vec& g,const Vec& dir,int rays){ // a round light, lampSoft wide
    Vec a,b; frame(dir,a,b); const Vec o=plus(p,scale(g,.0015f)); int open=0; const float w=1/NearField::lampSoft;
    for(int k=0;k<rays;++k){ const float r=w*std::sqrt((k+.5f)/rays),t=k*2.39996323f; const Vec d=unit(plus(plus(scale(a,r*std::cos(t)),scale(b,r*std::sin(t))),dir)); open+=!Ground::blocked(o,d,1.7f); }
    return float(open)/rays;
}
// The shader's three functions again, from the same bytes.
struct Shader {
    const NearField& f; bool onSeat=false;
    template<int C> void read(const std::vector<unsigned char>& v,const uint32_t (&n)[3],Vec c,float* out) const { // c in cells, already clamped
        const float g[3]={c.x,c.y,c.z}; int i[3]; float r[3];
        for(int k=0;k<3;++k){const float x=std::clamp(g[k],0.f,float(n[k]-1)); i[k]=std::min(int(x),int(n[k])-2); r[k]=x-i[k];}
        for(int k=0;k<C;++k) out[k]=0;
        for(int a=0;a<8;++a){ const float w=((a&1)?r[0]:1-r[0])*((a&2)?r[1]:1-r[1])*((a&4)?r[2]:1-r[2]); const auto* s=&v[((size_t(i[2]+(a>>2))*n[1]+i[1]+((a>>1)&1))*n[0]+i[0]+(a&1))*C]; for(int k=0;k<C;++k) out[k]+=w*s[k]/255.f; }
    }
    static float cl(float x,float hi){return std::clamp(x,0.f,hi);}
    float distance(const Vec& p) const {
        const uint32_t n[3]={f.across(0),f.across(1),f.depth()}; const auto &C=f.head.cabin,&S=f.head.seat; const float i=1/C.step; float d,e;
        read<1>(f.distance,n,{cl((p.x-C.origin[0])*i,C.size[0]-1.f),cl((p.y-C.origin[1])*i,C.size[1]-1.f),cl((p.z-C.origin[2])*i,C.size[2]-1.f)},&d); d*=f.head.range;
        const Vec s=scale(minus(minus(p,shift),{S.origin[0],S.origin[1],S.origin[2]}),i);
        if(s.x>0 && s.y>0 && s.z>0 && s.x<S.size[0]-1.f && s.y<S.size[1]-1.f && s.z<S.size[2]-1.f){ read<1>(f.distance,n,{s.x,s.y,s.z+C.size[2]},&e); d=std::min(d,e*f.head.range); }
        const float side=p.x<0?-1.f:1.f; Vec q=turnBack(p,false); q=minus(Vec{q.x*side,q.y,q.z},NearField::stickLow); const Vec bar=minus(NearField::stickHigh,NearField::stickLow);
        const Vec off=minus(q,scale(bar,std::clamp(dot(q,bar)/dot(bar,bar),0.f,1.f))); return std::min(d,std::max(0.f,std::sqrt(dot(off,off))-NearField::stickRadius));
    }
    float outside(const Vec& pos,const Vec& n) const {return outside(pos,n,n);}
    float outside(const Vec& pos,const Vec& out,const Vec& n) const { // read off the surface along out, weighted for the direction n
        const auto& G=f.head.share; Vec p=onSeat?minus(pos,shift):pos; p=plus(p,scale(out,f.head.lift*G.step*(std::abs(out.x)+std::abs(out.y)+std::abs(out.z))));
        const uint32_t dim[3]={G.size[0],G.size[1],2*G.size[2]}; const float i=1/G.step; float a[4],b[4];
        const Vec c{cl((p.x-G.origin[0])*i,G.size[0]-1.f),cl((p.y-G.origin[1])*i,G.size[1]-1.f),cl((p.z-G.origin[2])*i,G.size[2]-1.f)};
        read<4>(f.share,dim,c,a); read<4>(f.share,dim,{c.x,c.y,c.z+G.size[2]},b);
        return n.x*n.x*(n.x>0?a[0]:a[1])+n.y*n.y*(n.y>0?a[2]:a[3])+n.z*n.z*(n.z>0?b[0]:b[1]);
    }
    void taps(const Vec& pos,const Vec& n,float* o) const {for(int k=0;k<4;++k){const float h=NearField::taps[k];o[k]=std::clamp(1-distance(plus(pos,scale(n,h)))/h,0.f,1.f);}}
    float near_(const Vec& pos,const Vec& n) const {float o[4],s=1;taps(pos,n,o);for(int k=0;k<4;++k)s-=o[k]*f.head.weight[k];return std::clamp(s,0.f,1.f);}
    float lamp(const Vec& pos,const Vec& dir) const {
        float t=.018f,open=1; for(int i=0;i<8;++i){const float d=distance(plus(pos,scale(dir,t)));open=std::min(open,NearField::lampSoft*d/t);t+=std::max(d,.012f);if(t>1.6f)break;}
        open=std::clamp(open,0.f,1.f); return open*open*(3-2*open);
    }
};
struct Point {Vec p,n,g,dir; int part; float share,lamp;};
static std::vector<Point> look(int count,unsigned seed,bool above=true){ // what the pilot's eyes meet, evenly over the view, with the truth. above: the light where the cabin's lamp is, else anywhere
    std::mt19937 rng(seed); std::uniform_real_distribution<float> U(0,1); std::vector<Point> pts;
    while(int(pts.size())<count){
        const float yaw=(U(rng)*2-1)*1.9f,sp=-.97f+1.6f*U(rng),cp=std::sqrt(std::max(0.f,1-sp*sp));
        const Vec e=plus(plus(ac6::eyePoint,shift),Vec{(U(rng)-.5f)*.12f,(U(rng)-.5f)*.06f,(U(rng)-.5f)*.1f}),d{std::sin(yaw)*cp,sp,std::cos(yaw)*cp};
        Hit h; const Bvh* m; Ground::nearest(e,d,3,h,m); Hit s; s.t=std::min(h.t,3.f); Vec e2=e,d2=d; if(shift.y==0 && tilt[0]==0 && moving.ray(e2,d2,s.t,s)){m=&moving;h=s;}
        if(!m) continue; const auto& q=m->tris[h.tri];
        Vec n=unit(plus(plus(scale(q.na,1-h.u-h.v),scale(q.nb,h.u)),scale(q.nc,h.v))),g=unit(cross(minus(q.b,q.a),minus(q.c,q.a)));
        if(!std::isfinite(n.x)) continue; if(dot(n,d)>0) n=scale(n,-1); if(dot(g,d)>0) g=scale(g,-1);
        Vec l{}; int tries=0; do { l=unit({U(rng)*2-1,U(rng)*1.5f-.3f,U(rng)*2-1}); if(above) l=unit(plus(Vec{.24f,.80f,.26f},scale(l,.75f*U(rng)))); } while((dot(l,n)<.25f || dot(l,g)<.2f) && ++tries<200); if(tries>=200) continue; // smoothed normals can disagree with the face
        pts.push_back({plus(e,scale(d,h.t)),n,g,l,q.part,0,0}); }
    parallel(count,[&](int i){auto& p=pts[i];p.share=shareRef(p.p,p.n,p.g,384);p.lamp=lampRef(p.p,p.g,p.dir,48);}); return pts;
}
static void report(const char* name,const NearField& f,const std::vector<Point>& pts){
    double a=0,b=0,c=0,l=0,ba=0,bb=0,bl=0,m=0,m2=0,lm=0,lm2=0; size_t far1=0,far2=0;
    for(auto& p:pts){ Shader s{f,p.part==2}; const double o=s.outside(p.p,p.n),n=s.near_(p.p,p.n),L=s.lamp(p.p,p.dir); const double e1=o-p.share,e2=o*n-p.share,e3=L-p.lamp;
        a+=e1*e1;b+=e2*e2;ba+=e1;bb+=e2;l+=e3*e3;bl+=e3;m+=p.share;m2+=p.share*p.share;lm+=p.lamp;lm2+=p.lamp*p.lamp;far1+=std::abs(e1)>.2;far2+=std::abs(e2)>.2;c+=n; }
    const double k=double(pts.size()); const auto r=[&](double v){return std::sqrt(v/k);};
    std::printf("%-26s share: true %.3f +- %.3f | outsideShare off by %.3f (mean %+.3f, over .2: %.1f%%) | x nearShade %.3f (mean %+.3f, over .2: %.1f%%), nearShade mean %.3f | lamp: true %.3f +- %.3f, off by %.3f (mean %+.3f)\n",
        name,m/k,std::sqrt(m2/k-m/k*m/k),r(a),ba/k,100*far1/k,r(b),bb/k,100*far2/k,c/k,lm/k,std::sqrt(lm2/k-lm/k*lm/k),r(l),bl/k); std::fflush(stdout);
}
static void fit(NearField& f,const std::vector<Point>& pts){ // share*(1-w.o) = truth, w>=0
    double A[4][4]{},B[4]{}; for(auto& p:pts){ Shader s{f,p.part==2}; const double o=s.outside(p.p,p.n); float t[4]; s.taps(p.p,p.n,t); for(int i=0;i<4;++i){B[i]+=o*t[i]*(o-p.share);for(int j=0;j<4;++j)A[i][j]+=o*o*t[i]*t[j];} }
    double w[4]{}; for(int it=0;it<20000;++it) for(int i=0;i<4;++i){ double r=B[i]; for(int j=0;j<4;++j) if(j!=i) r-=A[i][j]*w[j]; w[i]=std::max(0.,r/(A[i][i]+1e-9)); }
    for(int i=0;i<4;++i) f.head.weight[i]=float(w[i]); std::printf("weights %.3f %.3f %.3f %.3f\n",w[0],w[1],w[2],w[3]);
}
static void lay(NearField::Grid& g,Vec lo,Vec hi,float step){
    const float a[3]={lo.x,lo.y,lo.z},b[3]={hi.x,hi.y,hi.z}; g.step=step; for(int k=0;k<3;++k){g.size[k]=uint32_t(std::ceil((b[k]-a[k])/step))+1;g.origin[k]=.5f*(a[k]+b[k])-.5f*step*(g.size[k]-1);}
}
static void bounds(const std::vector<Tri>& t,Vec& lo,Vec& hi){ lo={9,9,9};hi={-9,-9,-9}; for(auto& q:t) for(auto& v:{q.a,q.b,q.c}){lo={std::min(lo.x,v.x),std::min(lo.y,v.y),std::min(lo.z,v.z)};hi={std::max(hi.x,v.x),std::max(hi.y,v.y),std::max(hi.z,v.z)};} }
static void distances(NearField& f){
    const auto one=[&](const NearField::Grid& g,const Bvh& b,uint32_t z0){ parallel(int(g.size[2]),[&](int z){ for(uint32_t y=0;y<g.size[1];++y) for(uint32_t x=0;x<g.size[0];++x){
        const Vec p{g.origin[0]+x*g.step,g.origin[1]+y*g.step,g.origin[2]+z*g.step}; f.distance[(size_t(z0+z)*f.across(1)+y)*f.across(0)+x]=uint8_t(std::lround(255*std::min(1.f,b.distance(p,f.head.range)/f.head.range))); } }); };
    f.distance.assign(f.distanceBytes(),255); one(f.head.cabin,cabin,0); one(f.head.seat,seat,f.head.cabin.size[2]);
}
static void shares(NearField& f,int rays){
    const auto& g=f.head.share; const size_t cells=g.cells(); std::vector<float> v(cells*7); std::vector<char> bad(cells); std::vector<Vec> dir;
    for(int k=0;k<rays;++k){const float y=1-2*(k+.5f)/rays,r=std::sqrt(1-y*y),t=k*2.39996323f;dir.push_back({r*std::cos(t),y,r*std::sin(t)});}
    const auto at=[&](int x,int y,int z){return (size_t(z)*g.size[1]+y)*g.size[0]+x;}; const int nx=g.size[0],ny=g.size[1],nz=g.size[2];
    parallel(nz,[&](int z){ for(int y=0;y<ny;++y) for(int x=0;x<nx;++x){ const Vec p{g.origin[0]+x*g.step,g.origin[1]+y*g.step,g.origin[2]+z*g.step}; float s[7]{},w[7]{}; int back=0;
        for(const auto& d:dir){ Hit h; const Bvh* m; Ground::nearest(p,d,2.5f,h,m); if(m){const auto& t=m->tris[h.tri];back+=dot(plus(plus(scale(t.na,1-h.u-h.v),scale(t.nb,h.u)),scale(t.nc,h.v)),d)>0;}
            const float c[7]={d.x,-d.x,d.y,-d.y,d.z,-d.z,1}; for(int k=0;k<7;++k) if(c[k]>0){w[k]+=c[k]; if(!m) s[k]+=c[k];} }
        for(int k=0;k<7;++k) v[at(x,y,z)*7+k]=s[k]/w[k]; bad[at(x,y,z)]=back>rays/4; } });
    size_t behind=0; for(char b:bad) behind+=b; std::fflush(stdout); std::printf("share cells behind a wall: %.1f%%\n",100.*behind/cells);
    for(int pass=0;pass<4;++pass){ const auto was=bad; const auto src=v; for(int z=0;z<nz;++z) for(int y=0;y<ny;++y) for(int x=0;x<nx;++x){ const size_t i=at(x,y,z); if(!was[i]) continue; float sum[7]{},w=0;
        for(int c=-1;c<=1;++c) for(int b=-1;b<=1;++b) for(int a=-1;a<=1;++a){ const int X=x+a,Y=y+b,Z=z+c; if(X<0||Y<0||Z<0||X>=nx||Y>=ny||Z>=nz||was[at(X,Y,Z)]) continue; const float q=1.f/(a*a+b*b+c*c); w+=q; for(int k=0;k<7;++k) sum[k]+=q*src[at(X,Y,Z)*7+k]; }
        if(w>0){for(int k=0;k<7;++k) v[i*7+k]=sum[k]/w; bad[i]=0;} } }
    f.share.assign(f.shareBytes(),0); for(size_t i=0;i<cells;++i) for(int k=0;k<7;++k) f.share[k<4?i*4+k:(cells+i)*4+k-4]=uint8_t(std::lround(255*std::clamp(v[i*7+k],0.f,1.f)));
}
static int checks(const NearField& f){
    shift={};std::fill_n(tilt,4,0.f); report("as built",f,look(16000,11));
    shift={0,.08f,0}; report("seat 8 cm up",f,look(12000,12));
    shift={0,-.036f,.03f}; report("seat down and forward",f,look(12000,13));
    shift={}; return 0;
}
int main(int argc,char** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    const bool check=argc==4 && !std::strcmp(argv[1],"--check"); if(!check && argc<3) return 2;
    std::vector<Vertex> mesh; if(!load(argv[check?2:1],mesh)){std::puts("not the stock cabin");return 1;}
    std::vector<Tri> t[3]; triangles(mesh,t); Vec lo,hi,sl,sh; bounds(t[0],lo,hi); bounds(t[1],sl,sh); cabin.build(t[0]); seat.build(t[1]); moving.build(t[2]);
    NearField f;
    if(check){ std::ifstream in(argv[3],std::ios::binary); if(!f.read(in) || f.head.shape!=NearField::shapeOf(mesh.data(),mesh.size())){std::puts("the file does not fit this cabin");return 1;} return checks(f); }
    const float fine=argc>3?float(std::atof(argv[3]))*.01f:.015f,coarse=argc>4?float(std::atof(argv[4]))*.01f:.03f; const auto start=std::chrono::steady_clock::now();
    f.head.shape=NearField::shapeOf(mesh.data(),mesh.size()); f.head.range=.32f;
    const auto pad=[](Vec v,float a){return plus(v,Vec{a,a,a});};
    lay(f.head.cabin,pad(lo,-.03f),pad(hi,.03f),fine); lay(f.head.seat,pad(sl,-.2f),pad(sh,.2f),fine); lay(f.head.share,pad(lo,-.05f),pad(hi,.05f),coarse);
    distances(f); shares(f,256);
    std::printf("distance %u x %u x (%u + %u) at %.1f cm, %.2f MB; share %u x %u x %u at %.1f cm, %.2f MB; %.0f s\n",f.across(0),f.across(1),f.head.cabin.size[2],f.head.seat.size[2],fine*100,f.distanceBytes()/1048576.,
        f.head.share.size[0],f.head.share.size[1],f.head.share.size[2],coarse*100,f.shareBytes()/1048576.,std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count());
    const auto learn=look(16000,5,false); float best=1e9f,lift=1; for(float x:{.4f,.6f,.8f,1.f,1.2f}){ f.head.lift=x; double e=0,b=0; for(auto& p:learn){Shader s{f,p.part==2};const double d=s.outside(p.p,p.n)-p.share;e+=d*d;b+=d;} e=std::sqrt(e/learn.size()); std::printf("lift %.1f: off by %.3f, mean %+.3f\n",x,e,b/learn.size()); if(e<best){best=float(e);lift=x;} }
    f.head.lift=lift; fit(f,learn);
    std::ofstream out(argv[2],std::ios::binary); if(!f.write(out)){std::puts("write failed");return 1;} out.close();
    return checks(f);
}
