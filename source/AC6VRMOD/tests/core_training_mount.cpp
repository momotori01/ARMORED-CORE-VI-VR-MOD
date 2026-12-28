#include "core_training_mount.hpp"
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <string>
using namespace ac6;
using namespace ac6::training_mount;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
static_assert(Review::hypothesisOnly && !Review::ownerKnown);
int main(int argc,char**) try {
    Key k{1,2,3,8070};
    rig::Joints j{{0,5.84f,0},{0,6.06f,0},{0,7.83f,-.2f},{0,7.91f,-.18f},
                  {-1.73f,7.64f,-.50f},{1.73f,7.64f,-.50f}};
    auto fixture=[&](){
        Draw d{}; d.key=k;d.sameReferences=d.paired=true;
        unsigned i=0;
        for(unsigned id:{4,8,11,13})d.skin[i++]={id,id,{}};
        return d;
    };
    auto d=fixture();
    d.b4.position={1,100,3};
    for(auto& s:d.skin)s.matrix={{0,0,-1},{0,1,0},{1,0,0},{2,2.16f,7}};
    auto p=inspect(k,j,d);
    CHECK(p && std::abs(p->eye.position.y-9.42f)<.00001f &&
          std::abs(p->eye.position.x-2.16f)<.00001f && p->eye.position.z==7 &&
          std::abs(p->pan.y-8.6508303f)<.00001f && p->independentGap==0);
    d.skin[2].matrix.position.y+=.31f;
    auto q=inspect(k,j,d);
    CHECK(q && q->eye.position.y==p->eye.position.y && std::abs(q->independentGap-.31f)<.00001f);
    auto bad=[&](auto edit){auto v=d;edit(v);CHECK(!inspect(k,j,v));};
    bad([](Draw& v){v.paired=false;});bad([](Draw& v){v.sameReferences=false;});
    bad([](Draw& v){++v.key.frame;});bad([](Draw& v){++v.key.generation;});
    bad([](Draw& v){++v.key.ticket;});bad([](Draw& v){v.key.model=1010;});
    bad([](Draw& v){v.skin[1].index=11;});bad([](Draw& v){v.skin[2].slot=13;});
    bad([](Draw& v){v.skin[0].matrix.up.y=-1;});
    if(argc==1){std::cout<<"PASS synthetic offset, arm isolation, frame, index and orientation checks\n";return 0;}
    // Optional independent CPU replay. The harness supplies only checked draws.
    auto read=[](Vec& a){std::cin>>a.x>>a.y>>a.z;};
    auto camera=[&](Camera& c){read(c.right);read(c.up);read(c.forward);read(c.position);};
    for(Vec* v:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right})read(*v);
    std::cout<<std::setprecision(10);
    while(std::cin>>k.frame>>k.generation>>k.ticket){
        d=fixture();camera(d.b4);
        for(auto& s:d.skin)camera(s.matrix);
        CHECK(std::cin.good());
        auto review=inspect(k,j,d);CHECK(review);
        std::cout<<k.frame;
        for(auto v:{review->eye.position,review->pan,review->neck,review->head,review->left,review->right})
            std::cout<<" "<<v.x<<" "<<v.y<<" "<<v.z;
        std::cout<<"\n";
    }
    return 0;
} catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}
