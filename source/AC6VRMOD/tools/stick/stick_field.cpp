// Signed distance to a set of triangles on a grid (millimetres). For fitting the glove to the stick.
//   stick_field <in.bin: float32 n*9> <out.bin> x0 y0 z0 nx ny nz step
// The sign is that of the winding number; far groups of triangles count as one (fast winding number).
#include "near_shade_mesh.hpp"
#include <cstdio>
#include <cstdlib>
using namespace nearbake;
struct Sum {Vec c,n; float r;};
static std::vector<Sum> sums;
static void gather(const Bvh& b,int i,Vec& n,Vec& c,float& a){
    const auto& q=b.nodes[i]; n=c={0,0,0};a=0;
    if(!q.count){for(int k=0;k<2;++k){Vec m,d;float e;gather(b,q.first+k,m,d,e);n=plus(n,m);c=plus(c,scale(d,e));a+=e;}}
    else for(int k=q.first;k<q.first+q.count;++k){const auto& t=b.tris[k];const Vec m=scale(cross(minus(t.b,t.a),minus(t.c,t.a)),.5f);const float e=std::sqrt(dot(m,m));n=plus(n,m);c=plus(c,scale(plus(plus(t.a,t.b),t.c),e/3));a+=e;}
    c=a>0?scale(c,1/a):Vec{(q.lo[0]+q.hi[0])/2,(q.lo[1]+q.hi[1])/2,(q.lo[2]+q.hi[2])/2};
    float r=0;for(int k=0;k<8;++k){const Vec p{k&1?q.hi[0]:q.lo[0],k&2?q.hi[1]:q.lo[1],k&4?q.hi[2]:q.lo[2]};const Vec d=minus(p,c);r=std::max(r,std::sqrt(dot(d,d)));}
    sums[i]={c,n,r};
}
static double winding(const Bvh& b,Vec p){
    double w=0;int stack[128],top=0;stack[top++]=0;
    while(top){const int i=stack[--top];const auto& s=sums[i];const Vec d=minus(s.c,p);const double l=std::sqrt(double(dot(d,d)));
        if(l>2.2*s.r){w+=dot(d,s.n)/(l*l*l);continue;}
        const auto& q=b.nodes[i]; if(!q.count){stack[top++]=q.first;stack[top++]=q.first+1;continue;}
        for(int k=q.first;k<q.first+q.count;++k){const auto& t=b.tris[k];const Vec A=minus(t.a,p),B=minus(t.b,p),C=minus(t.c,p);const double la=std::sqrt(dot(A,A)),lb=std::sqrt(dot(B,B)),lc=std::sqrt(dot(C,C));
            w+=2*std::atan2(double(dot(A,cross(B,C))),la*lb*lc+dot(A,B)*lc+dot(B,C)*la+dot(C,A)*lb);}}
    return w/12.566370614;
}
int main(int argc,char** argv){
    if(argc!=10) return 2;
    std::ifstream in(argv[1],std::ios::binary|std::ios::ate); const size_t n=size_t(in.tellg())/36; in.seekg(0);
    std::vector<float> v(n*9); in.read((char*)v.data(),std::streamsize(n*36));
    std::vector<Tri> t; for(size_t i=0;i<n;++i){const float* f=&v[i*9];Tri q{};q.a={f[0],f[1],f[2]};q.b={f[3],f[4],f[5]};q.c={f[6],f[7],f[8]};
        const Vec c=cross(minus(q.b,q.a),minus(q.c,q.a)); if(dot(c,c)>1e-12f) t.push_back(q);}
    Bvh b; b.build(t); sums.resize(b.nodes.size()); {Vec x,y;float a;gather(b,0,x,y,a);}
    const Vec o{(float)atof(argv[3]),(float)atof(argv[4]),(float)atof(argv[5])}; const int nx=atoi(argv[6]),ny=atoi(argv[7]),nz=atoi(argv[8]); const float s=(float)atof(argv[9]);
    std::vector<float> d(size_t(nx)*ny*nz); std::atomic<size_t> inside{0};
    parallel(nz,[&](int z){for(int y=0;y<ny;++y)for(int x=0;x<nx;++x){const Vec p{o.x+x*s,o.y+y*s,o.z+z*s};float& e=d[(size_t(z)*ny+y)*nx+x];e=b.distance(p,60.f);
        if(e<26.f && std::abs(winding(b,p))>.5){e=-e;++inside;}}});
    std::ofstream(argv[2],std::ios::binary).write((char*)d.data(),std::streamsize(d.size()*4)); std::printf("%zu triangles, %zu cells, %zu inside\n",t.size(),d.size(),inside.load()); return 0;
}
