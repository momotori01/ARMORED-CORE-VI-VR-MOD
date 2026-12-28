// The world shown larger (world_scale.hpp): what the two eyes see has to be what they would see if the world itself were so much larger
// about the resting eye of the seat, and the covers over the roots of the AC's parts have to grow with it.
#include "world_scale.hpp"
#include "cinema.hpp"
#include "core_fit.hpp"
#include "cabin_rim.hpp"
#include <cstdio>
#include <random>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("world_scale line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float W=worldscale::kShown;
std::mt19937 dice(119);
float any(float a,float b){return std::uniform_real_distribution<float>(a,b)(dice);}
Rot about(Vec axis,float a){const float s=std::sin(a*.5f);return {axis.x*s,axis.y*s,axis.z*s,std::cos(a*.5f)};}
Rot times(Rot a,Rot b){
    const Vec v=plus(plus(scale({b.x,b.y,b.z},a.w),scale({a.x,a.y,a.z},b.w)),cross({a.x,a.y,a.z},{b.x,b.y,b.z}));
    return {v.x,v.y,v.z,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};
}
// A headset with its eyes turned outwards, the head somewhere in the cabin.
void look(XrView (&v)[2],Vec at,Rot head){
    for(int i=0;i<2;++i){
        v[i]={XR_TYPE_VIEW};
        v[i].pose.orientation=times(head,about({0,1,0},i?-.09f:.09f));
        v[i].pose.position=plus(at,rotate(head,{i?.0315f:-.0315f,0,0}));
        v[i].fov=i?XrFovf{-.78f,.93f,.86f,-.88f}:XrFovf{-.93f,.78f,.86f,-.88f};
    }
}
float apart(Vec a,Vec b){const Vec d=minus(a,b);return std::sqrt(dot(d,d));}
// What monitorSockets (monitor.hpp) leaves opaque of a patch `wide` in the plane through `at` with the way `out` from the eye: the shortest row.
bool opaque(float x,float y,float wide,float unit,float tall,float longer){
    const float u=std::abs(x)/unit,v=std::max(0.f,std::abs(y)-longer)/unit;
    return std::max({v*tall,u*.88f,u*.67f+v*.68f})-(wide/unit-1)<1.046f;
}
struct Neck { float radius,longer,lean; };
template<class C> Neck neckOf(const C& c){
    if constexpr(requires{c.patch();}){
        const float packed=c.patch(),steps=std::floor(packed/128),rest=packed-128*steps;
        return {rest-std::floor(rest),std::floor(rest)*.01f,steps*.0872665f};
    }else return {c.seen(c.radius),0,0};
}
// Which covers hide the way `ray` from `eye` (seat space), as the shader finds them. Bits: neck, legs, left arm, right arm.
unsigned hidden(const CoreCover& c,unsigned arm,unsigned legs,Vec eye,Vec ray){
    unsigned bits=0;
    const auto neck=neckOf(c);
    const float s=std::sin(neck.lean),k=std::cos(neck.lean);
    const Vec to=minus(eye,c.seen(c.neck));
    const Vec from{to.x,k*to.y+s*to.z,k*to.z-s*to.y},way{ray.x,k*ray.y+s*ray.z,k*ray.z-s*ray.y};
    if(way.y>.0001f && from.y<0){
        const float t=-from.y/way.y;
        bits|=unsigned(opaque(from.x+way.x*t,from.z+way.z*t,neck.radius,.16f,1,neck.longer));
    }
    if(const Vec w=c.seen(c.waist);ray.y<-.0001f && w.y<eye.y){
        const float t=(w.y-eye.y)/ray.y;
        bits|=unsigned(opaque(eye.x+ray.x*t-w.x,eye.z+ray.z*t-w.z,c.seen(CoreCover::lid(legs).radius),.16f,1,0))<<1;
    }
    const auto& root=CoreCover::root(arm);
    for(bool right:{false,true}) if((ray.x>0)==right && std::abs(ray.x)>.0001f){
        const Vec hub=plus(c.hub(right,root.depth),{right?.07f:-.07f,-.02f,0});    // armDepth, armDrop
        const float t=std::abs(hub.x-eye.x)/std::abs(ray.x);
        bits|=unsigned(opaque(eye.z+ray.z*t-hub.z,eye.y+ray.y*t-hub.y,c.seen(root.radius),.19f,1.1f,0))<<(right?3:2);
    }
    return bits;
}
}
int main(){
    CHECK(W==1.15f && worldscale::shown()==W);                 // nobody sets AC6VR_WORLD_SCALE in the tests
    CHECK(Limits{}.world==1 && Eye{}.units==1);
    const float aspect=16.f/9;
    float most=0,nearest=1e9f,narrowest=9,widest=0;
    for(int round=0;round<400;++round){
        const float yaw=any(-3.1f,3.1f),pitch=any(-.5f,.5f);
        Camera base;
        base.forward={std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        base.right={std::cos(yaw),0,-std::sin(yaw)};
        base.up=cross(base.forward,base.right);
        base.position={any(-40,40),any(-10,30),any(-40,40)};
        Limits limits,larger;
        limits.home=round&1?Vec{0,any(-.08f,.1f),any(-.05f,.12f)}:Vec{};
        limits.fitProjection=round&2;
        limits.open=round%7==0;
        larger=limits;
        larger.world=W;
        Seat a,b;
        XrView v[2];
        look(v,{},{0,0,0,1});
        CHECK(a.locate(1,base,v,aspect,limits) && b.locate(1,base,v,aspect,larger));
        look(v,{any(-.3f,.3f),any(-.2f,.2f),any(-.3f,.2f)},times(about({0,1,0},any(-1.2f,1.2f)),about({1,0,0},any(-.7f,.7f))));
        const auto plain=a.locate(2,base,v,aspect,limits),shown=b.locate(2,base,v,aspect,larger);
        CHECK(plain && shown);
        const Vec gap=minus(shown->eye[1].camera.position,shown->eye[0].camera.position);
        CHECK(std::abs(std::sqrt(dot(gap,gap))*W-.063f)<3e-5f);
        CHECK(plain->tanX==shown->tanX && plain->tanY==shown->tanY);   // as much to draw as before
        for(int i=0;i<2;++i){
            const Eye &p=plain->eye[i],&s=shown->eye[i];
            CHECK(p.units==1 && s.units==1/W);
            CHECK(!std::memcmp(&p.cabin,&s.cabin,sizeof(Camera)) && p.warp==s.warp && p.l==s.l && p.r==s.r && p.u==s.u && p.d==s.d);  // the cabin stays
            CHECK(apart(s.optical.position,plus(base.position,scale(minus(p.optical.position,base.position),1/W)))<2e-5f);
            CHECK(!std::memcmp(&s.optical.position,&s.camera.position,sizeof(Vec)));
            for(int k=0;k<40;++k){
                const Vec way{any(-1,1),any(-.8f,.8f),any(-1,1)};
                const Vec point=plus(base.position,scale(way,std::pow(10.f,any(.5f,2.6f))));
                const Vec far_=plus(base.position,scale(minus(point,base.position),W));
                const auto uv=s.project(point),as=p.project(far_);
                CHECK(uv.has_value()==as.has_value());
                if(!uv || !(uv->x>-.5f && uv->x<1.5f && uv->y>-.5f && uv->y<1.5f)) continue;
                most=std::max({most,std::abs(uv->x-as->x),std::abs(uv->y-as->y)});
                nearest=std::min(nearest,apart(point,base.position));
                CHECK(cabinrim::hides(s,point)==cabinrim::hides(p,far_) || cabinrim::hides(s,point,1e-3f)!=cabinrim::hides(s,point,-1e-3f));
            }
        }
        // How far away the pilot takes a thing to be: from the two ways to it.
        const auto depth=[&](const Pair& pair,float metres){
            const Vec mid=scale(plus(pair.eye[0].optical.position,pair.eye[1].optical.position),.5f),ahead=base.forward,point=plus(mid,scale(ahead,metres));
            Vec d[2];
            for(int i=0;i<2;++i){d[i]=minus(point,pair.eye[i].optical.position);d[i]=scale(d[i],1/std::sqrt(dot(d[i],d[i])));}
            const Vec c=cross(d[0],d[1]);
            return std::sqrt(dot(c,c));
        };
        const float ratio=depth(*plain,20)/depth(*shown,20);
        narrowest=std::min(narrowest,ratio);widest=std::max(widest,ratio);
        // The frame of a cutscene hangs where it hung.
        const auto was=projectCinema(*plain,base,.8f,aspect,plain->eye[0].units),is=projectCinema(*shown,base,.8f,aspect,shown->eye[0].units);
        CHECK(was && is);
        for(int i=0;i<2;++i) for(int k=0;k<12;++k) CHECK(std::abs(was->eye[i].warp[size_t(k)]-is->eye[i].warp[size_t(k)])<2e-5f);
    }
    CHECK(most<3e-4f);
    CHECK(narrowest>1.14f && widest<1.16f);
    Limits wrong;
    wrong.world=0;
    XrView v[2];
    look(v,{},{0,0,0,1});
    CHECK(!Seat{}.locate(1,{},v,aspect,wrong));

    // The covers: all 17 cores and all heads, with arms and legs drawn by lot. What a cover hides of the AC as it is, from an eye that has moved by 1/W of the way, it has to hide of
    // the larger one, from the eye where it is. And hardly more: the grid of its pattern does not grow, so the edge is a few millimetres off.
    // Neck over and ahead of the eye, then an arm beside, over and ahead of it (docs/core_seats.md, rounded).
    const struct{unsigned id;float up,ahead,side,armUp,armAhead;} cores[]={
        {1010,.95f,-.05f,1.67f,.83f,-.46f}, {1011,.95f,-.05f,1.67f,.83f,-.46f}, {1080,1.82f,.61f,1.67f,1.38f,-.13f}, {1400,1.05f,.22f,1.64f,1.15f,-.14f},
        {2010,1.55f,1.10f,2.03f,.77f,.21f}, {3010,.65f,.98f,1.54f,.95f,-.04f}, {4010,.84f,.14f,1.62f,.61f,-.13f}, {5010,1.19f,.33f,2.13f,.72f,-.18f},
        {6010,.93f,.09f,1.68f,.83f,.24f}, {7010,.86f,-.13f,1.70f,.62f,-.35f}, {8010,.77f,-.11f,1.58f,.53f,-.26f}, {8020,.57f,.29f,1.54f,.35f,.12f},
        {8030,.96f,.17f,1.79f,.66f,.42f}, {8031,1.00f,.22f,1.79f,.70f,.47f}, {8040,.83f,.28f,1.56f,.15f,-.25f}, {8060,.88f,.17f,1.73f,1.01f,.02f},
        {8070,.57f,-.04f,1.73f,.38f,-.35f}};
    size_t seen[4]{},over=0,rays=0;
    for(const auto& core:cores) for(const auto& collar:CoreCover::collars) for(int k=0;k<4;++k){
        CoreCover::head=collar.head;
        const auto& root=CoreCover::roots[size_t(any(0,float(std::size(CoreCover::roots))-.01f))];
        const auto& lid=CoreCover::lids[size_t(any(0,float(std::size(CoreCover::lids))-.01f))];
        const Vec neck=plus(eyePoint,{0,core.up,core.ahead}),left{-core.side,core.armUp,core.armAhead},right{core.side,core.armUp,core.armAhead};
        auto as=CoreCover::fromJoints(neck,plus(neck,{0,.2f,.05f}),plus(eyePoint,left),plus(eyePoint,right));
        as.core=core.id;
        as.waist=plus(eyePoint,{0,-1.3f+lid.above,-.2f+lid.ahead});
        CHECK(as.valid() && as.shown==1);
        auto large=as;
        large.shown=W;
        CHECK(large.valid());
        CHECK(apart(as.hub(true,root.depth),{as.starboard.x+root.depth-.07f,as.starboard.y,as.starboard.z})<1e-6f);      // as it was at 1
        CHECK(apart(as.hub(false,root.depth),{as.port.x-root.depth+.07f,as.port.y,as.port.z})<1e-6f);
        CHECK(large.neckHeight(false)==CoreCover::nowhere && large.neckHeight(true)==large.seen(large.neck).y);
        const Vec moved{any(-.4f,.4f),any(-.3f,.25f),any(-.2f,.6f)},eye=plus(eyePoint,moved),within=plus(eyePoint,scale(moved,1/W));
        for(int i=0;i<600;++i){
            // Towards one of the four, near its edge as often as not.
            const int which=i&3;
            const Vec at=which==0?as.neck:which==1?as.waist:plus(which==2?as.port:as.starboard,{which==2?-root.depth:root.depth,-.02f,0});
            const float wide=(which==0?as.radius+.12f:which==1?lid.radius:root.radius)*1.25f,x=any(-wide,wide),y=any(-wide,wide);
            const Vec ray=minus(plus(at,which<2?Vec{x,0,y}:Vec{0,x,y}),within);
            const unsigned before=hidden(as,root.arm,lid.legs,within,ray),now=hidden(large,root.arm,lid.legs,eye,ray);
            CHECK((before&~now)==0);
            for(int bit=0;bit<4;++bit) seen[bit]+=before>>bit&1;
            ++rays;
            over+=now!=before;
        }
    }
    CoreCover::head=0;
    for(size_t n:seen) CHECK(n>rays/20);
    CHECK(double(over)<.02*double(rays));
    std::printf("world_scale ok: %.6f of the picture off at the most from %.1f m on, a thing 20 m away looks %.3f to %.3f times as far; covers: %zu rays, %.2f %% more hidden\n",
                most,nearest,narrowest,widest,rays,100.*double(over)/double(rays));
}
