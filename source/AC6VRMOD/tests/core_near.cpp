#define AC6_MEM_NO_WINDOWS
#include "../src/core_near.hpp"
#include <cstdio>
#include <cstring>
#include <limits>
using namespace ac6::nearplane;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); return 1; } }while(0)
struct Views final : ac6::mem::Memory {
    uintptr_t manager=0x20000,mainView=0x30000;
    Lens lens{1.8518f,.234f,500000.f,32.f/9};
    bool ready=true;
    uintptr_t base() const noexcept override {return 0x140000000ull;}
    bool write(uintptr_t,const void*,size_t) const noexcept override {return false;}
    bool read(uintptr_t at,void* dst,size_t size) const noexcept override {
        if(at==base()+0x4e23028 && size==8) std::memcpy(dst,&manager,8);
        else if(at==0x20010 && size==8) std::memcpy(dst,&mainView,8);
        else if(at==0x301c0 && size==16 && ready) std::memcpy(dst,&lens,16);
        else return false;
        return true;
    }
};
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
    // Both reported headset fields of view. The seat camera can keep
    // 16:9 even with a 5120x1440 swap chain. Exercise a live resize too.
    constexpr float standard=3840.f/2160,wideScreen=5120.f/1440;
    for(float view:{1.8518f,1.9202f}){
        const float before=safe(kSeat,view,standard,far);
        const float after=safe(kSeat,view,standard,far,wideScreen);
        CHECK(corner(before,view,wideScreen,far)<.626);
        CHECK(corner(after,view,wideScreen,far)>1.249);
        CHECK(after<.55f && after==safe(kSeat,view,wideScreen,far,standard));
        CHECK(before==safe(kSeat,view,standard,far,standard));
        CHECK(before==safe(kSeat,view,standard,far,nan));
        CHECK(before==safe(kSeat,view,standard,far,5.f));
        CHECK(!safe(0,view,standard,far,wideScreen) && !safe(kSeat,view,nan,far,wideScreen));
        std::printf("view %.4f, 32:9: near %.4f -> %.4f, corner margin %.3f -> %.3f\n",
                    view,before,after,corner(before,view,wideScreen,far),corner(after,view,wideScreen,far));
        Width width;
        width.begin(standard);
        Lens l{view,before,far,wideScreen};
        CHECK(l.margin()<1 && l.margin()>.624f);
        width.sample(l,view,before,far);
        CHECK(width.aspect()==standard);
        for(auto bad:{Lens{},Lens{view,1,far,wideScreen},Lens{view,before,10000,wideScreen},
                      Lens{.785f,before,far,wideScreen},Lens{view,before,far,nan},Lens{view,before,far,10}}){
            width.sample(bad,view,before,far);
            width.sample(l,view,before,far);
            CHECK(width.aspect()==standard);
        }
        width.sample(l,view,before,far);
        CHECK(width.aspect()==wideScreen);
        l.nearest=after;
        CHECK(l.margin()>1.249f);
        width.sample(l,view,after,far);
        width.begin(standard);
        CHECK(width.aspect()==wideScreen);
        width.begin(wideScreen);
        width.begin(standard);
        CHECK(width.aspect()==standard && width.extra==0 && width.candidate==0);
    }
    CHECK(safe(kSeat,1.0472f,standard,far,wideScreen)==kSeat);
    CHECK(safe(kSeat,1.9202f,standard,10000.f,wideScreen)==kSeat);
    unsigned cases=0;
    for(int i=0;i<=200;++i) for(float camera:{1.6f,standard,3440.f/1440,wideScreen})
    for(float window:{1.6f,standard,3440.f/1440,wideScreen}) for(float end:{10000.f,500000.f}){
        const float view=.4f+i*.01f;
        const float n=safe(kSeat,view,camera,end,window);
        if(window<=camera) CHECK(n==safe(kSeat,view,camera,end));
        CHECK(corner(n,view,camera,end)>1.249 && corner(n,view,window,end)>1.249);
        Field original{1,{},1.f};
        const auto replaced=pull(original,n);
        CHECK(n>=1 ? !replaced && original.value==1 : replaced && original.value==n);
        ++cases;
    }
    std::printf("camera/window sweep: %u cases\n",cases);
    Views m;
    CHECK(culling(m).aspect==wideScreen);
    m.ready=false; CHECK(culling(m).margin()==0);
    m.ready=true; m.mainView=0; CHECK(culling(m).margin()==0);
    m.mainView=0x30000; m.manager=1; CHECK(culling(m).margin()==0);
    std::puts("core_near ok");
}
