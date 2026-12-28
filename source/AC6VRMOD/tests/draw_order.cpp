// The order of the cabin's triangles (draw_order.hpp): the same triangles as before, near ones first.
#include "draw_order.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <limits>
#include <random>
#include <array>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
using Triangle=std::array<float,27>;
Vec at(const float* v){return {v[0],v[1],v[2]};}
float reach(const float* t){
    float r=0;
    for(int k=0;k<3;++k){const Vec d=minus(at(t+9*k),draworder::eye);r=(std::max)(r,dot(d,d));}
    return r;
}
std::multiset<Triangle> all(const std::vector<float>& v){
    std::multiset<Triangle> s;
    for(size_t i=0;i<v.size();i+=27){Triangle t;std::copy_n(v.begin()+ptrdiff_t(i),27,t.begin());s.insert(t);}
    return s;
}
// How often the colour of a point is worked out in a coarse picture straight ahead, over how many points are covered.
double painted(const std::vector<float>& v){
    constexpr int side=192;
    std::vector<float> depth(side*side,1e9f);
    size_t work=0;
    for(size_t i=0;i<v.size();i+=27){
        float x[3],y[3],w[3];
        bool ahead=true;
        for(int k=0;k<3;++k){
            const Vec p=minus(at(&v[i+9*size_t(k)]),draworder::eye);
            if(!(p.z>.026f)){ahead=false;break;}
            x[k]=(p.x/p.z/1.3f+1)*.5f*side;y[k]=(1-p.y/p.z/1.3f)*.5f*side;w[k]=1/p.z;
        }
        if(!ahead) continue;
        const float area=(x[1]-x[0])*(y[2]-y[0])-(x[2]-x[0])*(y[1]-y[0]);
        if(std::abs(area)<1e-9f) continue;
        const auto low=[](const float* a){return std::max(0,int((std::min)({a[0],a[1],a[2]})));};
        const auto high=[](const float* a){return std::min(side-1,int((std::max)({a[0],a[1],a[2]})));};
        for(int r=low(y);r<=high(y);++r) for(int c=low(x);c<=high(x);++c){
            const float px=float(c)+.5f,py=float(r)+.5f;
            const float b=((px-x[0])*(y[2]-y[0])-(x[2]-x[0])*(py-y[0]))/area,e=((x[1]-x[0])*(py-y[0])-(px-x[0])*(y[1]-y[0]))/area;
            if(b<0 || e<0 || b+e>1) continue;
            const float z=1/((1-b-e)*w[0]+b*w[1]+e*w[2]);
            float& d=depth[size_t(r*side+c)];
            if(z<d){d=z;++work;}
        }
    }
    return double(work)/double((std::max)(std::ptrdiff_t(1),std::count_if(depth.begin(),depth.end(),[](float d){return d<1e9f;})));
}
}
int main(){
    std::mt19937 any(29);
    std::uniform_real_distribution<float> place(-1.5f,1.5f);
    std::vector<float> v(27*4000);
    for(float& f:v) f=place(any);
    for(int k=0;k<27;++k) v[27*7+size_t(k)]=v[27*3000+size_t(k)]=v[size_t(k)]; // three alike but for a mark
    v[8]=1;v[27*7+8]=2;v[27*3000+8]=3;
    v[27*50]=std::numeric_limits<float>::quiet_NaN();
    auto before=v;
    draworder::nearFirst(v.data(),v.size()/9,9,at);
    CHECK(std::isnan(v[v.size()-27]) || std::isnan(v[v.size()-18]) || std::isnan(v[v.size()-9])); // what has no place comes last
    before[27*50]=0;
    for(float& f:v) if(std::isnan(f)) f=0;
    CHECK(all(before)==all(v));
    for(size_t i=27;i+27<v.size();i+=27) CHECK(reach(&v[i-27])<=reach(&v[i]));
    float mark=0;
    for(size_t i=0;i<v.size();i+=27) if(v[i+8]==1 || v[i+8]==2 || v[i+8]==3){CHECK(v[i+8]==mark+1);mark=v[i+8];}
    CHECK(mark==3);
    std::vector<float> none;
    draworder::nearFirst(none.data(),0,9,at);
    const std::filesystem::path name="offline/addons/cockpit.ac6mesh";
    std::ifstream in(name,std::ios::binary);
    if(!in) in.open(std::filesystem::path(__FILE__).parent_path().parent_path()/name,std::ios::binary);
    char tag[8]{};
    unsigned count=0;
    if(in.read(tag,8) && in.read(reinterpret_cast<char*>(&count),4) && count && count<600000 && count%3==0){
        std::vector<float> cabin(9*size_t(count));
        CHECK(in.read(reinterpret_cast<char*>(cabin.data()),std::streamsize(cabin.size()*4)));
        const double was=painted(cabin);
        const auto parts=all(cabin);
        draworder::nearFirst(cabin.data(),count,9,at);
        CHECK(parts==all(cabin));
        const double now=painted(cabin);
        std::printf("cabin: every point worked out %.2f times, now %.2f times\n",was,now);
        CHECK(now<was*.75 && now<1.9);
    } else std::puts("no cabin here: made-up triangles only");
    std::puts("draw order ok");
    return 0;
}
