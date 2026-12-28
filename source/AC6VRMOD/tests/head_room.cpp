// How far the head goes in the cabin (BACKLOG 113): on all 17 cores and for every place of the seat it is where it really
// is, up to 12 cm before the display and 10 cm before the other faces. CPU only.
#include "stereo.hpp"
#include <cstdio>
#include <cstdlib>

#define CHECK(what) do{if(!(what)){std::fprintf(stderr,"head_room line %d: %s (core %u, home %.2f %.2f, lean %.2f %.2f %.2f)\n",__LINE__,#what,core,home.y,home.z,lean.x,lean.y,lean.z);std::exit(1);}}while(0)
using namespace ac6;

namespace {
unsigned core;
Vec home,lean;
constexpr Vec eyes{0,1.05f,-.28f};
float length(Vec v){return std::sqrt(dot(v,v));}
struct Head {
    Seat seat;
    XrTime time=1;
    unsigned row=0;
    bool open=false;
    // The middle of the eyes in the cabin, `at` from where the view was centred: x right, y up, z ahead.
    Vec go(Vec at){
        XrView v[2]{{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
        for(int i=0;i<2;++i){
            v[i].pose.orientation={0,0,0,1};
            v[i].pose.position={at.x+(i?.032f:-.032f),at.y,-at.z};
            v[i].fov={-.8f,.8f,.8f,-.8f};
        }
        Limits l;
        l.home=home;l.display=row;l.open=open;
        const auto p=seat.locate(time++,{},v,1,l);
        CHECK(p);
        const Vec a=p->eye[0].cabin.position,b=p->eye[1].cabin.position;
        CHECK(std::abs(length(minus(b,a))-.064f)<1e-5f);
        return scale(plus(a,b),.5f);
    }
};
headroom::At at(Vec p){return {p.x+eyes.x,p.y+eyes.y,p.z+eyes.z};}
// The ellipsoid of 42l, for the measure of what changed.
Vec before(Vec v){
    const Vec n{v.x/.28f,v.y/.24f,v.z/(v.z>0?.32f:.15f)};
    return scale(v,1/std::max(1.f,length(n)));
}
}

int main(){
    // The usual place of the seat and its ends (SeatTravel).
    const Vec homes[]={{0,0,.10f},{0,.15f,.30f},{0,.15f,-.10f},{0,-.15f,.30f},{0,-.15f,-.10f},{0,0,.30f},{0,0,-.10f},{0,.15f,.10f},{0,-.15f,.10f}};
    float nearest=9,step=0;
    unsigned places=0,stopped=0;
    for(unsigned row=0;row<MonitorSeams::count;++row){
        core=MonitorSeams::rows[row].core;
        lean={};
        CHECK(headroom::clear(row,headroom::middle));
        for(const Vec h:homes){
            home=h;
            Head head;
            head.row=row;
            CHECK(length(minus(head.go({}),home))<1e-6f);        // nobody is pushed out of his own seat
            // Every way, out to 1.2 m and back.
            for(int i=0;i<200;++i){
                const float t=float(i),up=std::asin(1-2*(t+.5f)/200),round=2.3999632f*t;
                const Vec d{std::sin(round)*std::cos(up),std::sin(up),std::cos(round)*std::cos(up)};
                Vec last=home;
                for(int k=1;k<=60;++k){
                    lean=scale(d,.02f*k);
                    const Vec want=plus(home,lean),is=head.go(lean);
                    ++places;
                    const auto p=at(is);
                    const Vec from{p.x-headroom::middle.x,p.y-headroom::middle.y,p.z-headroom::middle.z};
                    const float far_=length(from);
                    // Never nearer to the display than 12 cm. (A hair towards the middle: it stands on the very edge.)
                    const auto& c=headroom::middle;
                    CHECK(far_<.05f || headroom::clear(row,{c.x+from.x*.9999f,c.y+from.y*.9999f,c.z+from.z*.9999f}));
                    CHECK(far_<.05f || far_<=headroom::walls({from.x/far_,from.y/far_,from.z/far_})+1e-4f);
                    CHECK(is.z>=home.z-headroom::headrest-1e-5f);
                    if(length(minus(is,want))>1e-5f) ++stopped;
                    // It glides along a face: 2 cm of the head are never more than 6 of the view.
                    const float moved=length(minus(is,last));
                    step=std::max(step,moved);
                    CHECK(moved<.06f);
                    last=is;
                }
            }
        }
        // What the pilot did with 42l and was pushed back: to lean out of the seat, ahead, to the sides, up and down. All of it is
        // free. (The flat front of 1010, 1011, 8030, 8031 and 8040 is 51 to 55 cm ahead of the eyes: 12 cm before it is 39 to 43.)
        home=homes[0];
        Head head;
        head.row=row;
        head.go({});
        int held=0;
        std::fflush(stdout);
        for(const Vec v:{Vec{0,0,.38f},Vec{0,-.10f,.38f},Vec{.30f,0,.10f},Vec{-.30f,0,.10f},Vec{.25f,-.05f,.30f},Vec{-.25f,-.05f,.30f},
                         Vec{0,.30f,0},Vec{0,-.30f,.10f},Vec{0,0,-.20f},Vec{.20f,.15f,.25f},Vec{-.33f,-.15f,.15f}}){
            lean=v;
            CHECK(length(minus(head.go(v),plus(home,v)))<1e-5f);
            held+=length(minus(before(v),v))>.01f;
        }
        CHECK(held>=10);                                          // 42l stopped them
        // The way ahead ends at a face, and not before.
        lean={0,0,1.2f};
        const float ahead=head.go(lean).z-home.z;
        nearest=std::min(nearest,ahead);
        CHECK(ahead>.38f && ahead<.75f);
        const auto end=at(plus(home,{0,0,ahead+.02f}));
        const Vec from{0,end.y-headroom::middle.y,end.z-headroom::middle.z};
        const float far_=length(from);
        CHECK(!headroom::clear(row,end) || far_>headroom::walls({0,from.y/far_,from.z/far_})-.03f);
        lean={0,1.2f,0};const float up=head.go(lean).y;
        lean={1.2f,0,0};const float side=head.go(lean).x;
        lean={0,0,-1.2f};const float behind=home.z-head.go(lean).z;
        lean={0,-1.2f,0};const float down=-head.go(lean).y;
        std::printf("core %4u: %3.0f cm ahead, %3.0f up, %3.0f to a side, %3.0f back, %3.0f down\n",core,ahead*100,up*100,side*100,behind*100,down*100);
    }
    // Without a cabin round it, in the normal view of the game: three metres.
    home={};
    Head free;
    free.open=true;
    free.go({});
    lean={1,.5f,2};CHECK(length(minus(free.go(lean),lean))<1e-5f);
    lean={0,0,9};CHECK(std::abs(length(free.go(lean))-3)<1e-4f);
    // A number that is none does not stop the picture for good.
    CHECK(length(minus(free.go({0,0,.1f}),{0,0,.1f}))<1e-5f);
    std::printf("Head room OK: %u places on %u displays, %u at a face, %.0f cm ahead at least, %.1f mm per 20 mm at most\n",
                places,MonitorSeams::count,stopped,nearest*100,step*1000);
    return 0;
}
