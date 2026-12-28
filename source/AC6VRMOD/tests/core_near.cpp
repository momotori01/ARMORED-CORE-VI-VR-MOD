#include "../src/core_near.hpp"
#include <cstdio>
#include <cstring>
#include <limits>
using namespace ac6::nearplane;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); return 1; } }while(0)
int main(){
    // Bytes as in game memory: kind, then the value 8 bytes on.
    unsigned char raw[12]{1};
    float v=1.f; std::memcpy(raw+8,&v,4);
    Field f; std::memcpy(&f,raw,12);
    CHECK(f.kind==1 && f.value==1.f);
    auto was=pull(f,kSeat);
    CHECK(was && *was==1.f && f.value==kSeat && f.kind==1);
    CHECK(!pull(f,kSeat) && f.value==kSeat);                  // already there
    for(float game:{.05f,0.f,-1.f,11.f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
        Field g{1,{},game};
        const Field before=g;
        CHECK(!pull(g,kSeat) && !std::memcmp(&g,&before,sizeof g)); // nearer already, or not a distance
    }
    for(int kind:{0,2,255}){ Field g{static_cast<unsigned char>(kind),{},1.f}; CHECK(!pull(g,kSeat) && g.value==1.f); }
    for(float wanted:{0.f,.01f,1.5f,std::numeric_limits<float>::quiet_NaN()}){ Field g{1,{},1.f}; CHECK(!pull(g,wanted) && g.value==1.f); }
    // The game's own rule for a far corner, against the runs that were watched.
    auto corner=[](float near,float vertical,float aspect,float far){
        const double t=std::tan(vertical*.5); return near/(double(far)-near)/(aspect*t*t)/kLeast; };
    constexpr float wide=1.866f,mono=.785f,aspect=1.77778f,far=500000.f;
    CHECK(corner(1.f,wide,aspect,far)>5 && corner(.1f,wide,aspect,far)<.6 && corner(.1f,mono,aspect,far)>5); // drawn, gone, drawn
    CHECK(safe(kSeat,mono,aspect,far)==kSeat);                  // one eye: as before
    const float two=safe(kSeat,wide,aspect,far);
    CHECK(two>.23f && two<.25f);
    for(float view=.5f;view<2.3f;view+=.05f) for(float shape:{1.f,1.77778f,2.4f}) for(float end:{5000.f,500000.f}){
        const float n=safe(kSeat,view,shape,end);
        CHECK(n>=kSeat && corner(n,view,shape,end)>=1.249);
        if(n>kSeat) CHECK(corner(n,view,shape,end)<1.251);              // no further out than needed
    }
    CHECK(safe(.3f,wide,aspect,far)==.3f);                      // asked for more than enough
    CHECK(safe(0.f,wide,aspect,far)==0.f);                      // switched off stays off
    const float nan=std::numeric_limits<float>::quiet_NaN();
    CHECK(!safe(kSeat,nan,aspect,far) && !safe(kSeat,wide,nan,far) && !safe(kSeat,wide,aspect,nan) &&
          !safe(kSeat,wide,0.f,far) && !safe(kSeat,wide,aspect,0.f) && !safe(kSeat,3.1f,aspect,far));
    // A view so wide that it needs more than the game's metre keeps the game's.
    Field h{1,{},1.f}; CHECK(!pull(h,safe(kSeat,2.8f,aspect,far)) && h.value==1.f);
    std::puts("core_near ok");
}
