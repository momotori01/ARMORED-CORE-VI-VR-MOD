// The division of the monitor, core by core (monitor_seams.hpp). No device.
#include "monitor_glitch.hpp"
#include "cockpit_spark_fx.hpp"
#include "core_cover.hpp"
#include <iostream>
#include <set>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::cerr<<"line "<<__LINE__<<": "<<#c<<" core "<<core<<"\n";return 1;}}while(0)
using Seams=MonitorSeams;
using Dir=Seams::Dir;
namespace {
constexpr float deg=.01745329f;
// Height over the canopy trim, where a direction meets the display.
float above(const Seams::Row& r,Dir d){
    const auto p=Seams::on(r,d);
    return p.y-(.4894f+(.7371f-p.z)*((.6747f-.4894f)/(.7371f+.1263f)));
}
// Directions 2 degrees apart, all round, with who is next to whom.
constexpr int high=90,round_=180;
struct Cell { Dir d; bool seen; };
std::vector<Cell> sphere(const Seams::Row& r){
    std::vector<Cell> out;
    for(int e=0;e<high;++e) for(int a=0;a<round_;++a){
        const Dir d=Seams::toward(a*2-179.f,e*2-89.f);
        out.push_back({d,above(r,d)>0});
    }
    return out;
}
// Where the root of the arm stands beside each core, and how wide its patch
// is: degrees (build/tmp/ws-corehide/tools/socket_table.py, own arms).
struct Arm { unsigned core; float az,el,r; };
constexpr Arm arms[]={{1010,105,26,17},{1011,105,26,17},{1080,94,40,20},{1400,95,35,13},{2010,84,21,15},{3010,92,32,16},{4010,95,21,19},{5010,95,18,12},
    {6010,82,26,18},{7010,102,20,13},{8010,99,18,14},{8020,86,13,13},{8030,77,20,15},{8031,75,21,15},{8040,99,5,15},{8060,89,30,14},{8070,101,12,13}};
}
int main(){
    unsigned core=0;
    constexpr unsigned stock[]={
#define AC6_CORE(number,name) number,
#define AC6_VARIANT(number)
#include "stock_cores.inc"
#undef AC6_CORE
#undef AC6_VARIANT
    };
    CHECK(std::size(stock)==17 && MonitorSeams::count==18 && MonitorSeams::rows[0].core==0);
    std::set<unsigned> used;
    for(unsigned c:stock){core=c;const auto i=MonitorSeams::index(c);CHECK(i && MonitorSeams::rows[i].core==c && used.insert(i).second);}
    for(auto [variant,own]:{std::pair{1410u,1400u},{1510u,1400u},{3011u,3010u},{3310u,3010u},{4110u,4010u},{4210u,4010u},{6110u,6010u}}){
        core=variant;CHECK(MonitorSeams::index(variant)==MonitorSeams::index(own));}
    for(unsigned c:{0u,8350u,9400u,1u,9999u}){core=c;CHECK(MonitorSeams::index(c)==0);}

    // Settings: by the core, unless one form for all is asked for.
    core=0;
    const auto style=[](const wchar_t* l,unsigned c){return MonitorSettings::parse(L"2",l).style(c);};
    for(const wchar_t* own:{L"",L"9",L"cc",L"c"}) CHECK(style(own,8070)==MonitorSeams::index(8070) && style(own,0)==0);
    CHECK(style(L"0",8070)==0 && MonitorSettings{}.style(2010)==MonitorSeams::index(2010));
    CHECK(style(L"1",8070)==32 && style(L"2",8070)==64 && style(L"3",8070)==96);
    CHECK(MonitorSettings::parse(L"2",L"c",L"200").style(2010)==MonitorSeams::index(2010)+256*200);
    CHECK(MonitorSettings::parse(L"2",L"c",L"100").style(2010)==MonitorSeams::index(2010));
    for(const wchar_t* wide:{L"49",L"201",L"1x",L"-60"}) CHECK(MonitorSettings::parse(L"2",L"",wide).width==100);

    const auto cells=sphere(Seams::rows[0]);
    std::vector<std::vector<Seams::Nearest>> forms;
    for(const auto& r:Seams::rows){
        core=r.core;
        const unsigned row=unsigned(&r-Seams::rows);
        const auto& p=Seams::parts();
        const unsigned first=p.first[row],last=p.first[row+1];
        // Near one width; no display larger than the shared one, and the same
        // width at the canopy rail on every core.
        const auto &s=r.shape,&most=Seams::rows[0].shape;
        CHECK(r.wide>=.8f && r.wide<=1.25f && r.round>=0 && r.round<=1);
        CHECK(s.side==most.side && s.ahead<=most.ahead && s.behind<=most.behind && s.high<=most.high && s.lean>=most.lean && s.lean<=1);
        // Room for the head: 44 cm to the display all round, 58 ahead, and it
        // may move 20 cm any way. `on` lies on the surface.
        for(const auto& c:cells) if(above(r,c.d)>0){
            const auto o=Seams::on(r,c.d);
            CHECK(std::abs(Seams::fill(r,o)-1)<2e-3f);
            CHECK(std::hypot(o.x,o.y-Seams::eyeY,o.z-Seams::eyeZ)>(c.d.z>.94f?.58f:.44f));
        }
        for(float x:{-.2f,0.f,.2f}) for(float y:{-.2f,0.f,.2f}) for(float z:{-.2f,0.f,.2f})
            CHECK(Seams::fill(r,{x,Seams::eyeY+y,Seams::eyeZ+z})<.9f);
        // Its foot: behind the screens of the console and on the hood, never short of them and never far beyond. What of the
        // cabin lies further out is not drawn (cockpit.cpp, The display stands on the cabin).
        for(float x:{-.308f,0.f,.308f}) CHECK(Seams::fill(r,{x,.515f,.518f})<.99f && Seams::fill(r,{x,.742f,.562f})<.99f);
        CHECK(Seams::fill(r,{0,.80f,.565f})<1 && Seams::fill(r,{0,.80f,.68f})>1);
        // The outer edge of the desk on each side, where it stands widest (corners of the cabin's mesh): inside, or it looks bitten off.
        for(const Seams::Point e:{Seams::Point{.4933f,.5307f,.3736f},{.4949f,.5394f,.3830f},{.4950f,.5190f,.3905f},{.4949f,.5238f,.4079f},{.4945f,.5697f,.4102f}}) CHECK(Seams::fill(r,e)<1 && Seams::fill(r,{-e.x,e.y,e.z})<1);
        // Few lines, each less than half way round.
        CHECK(last-first>=9 && last-first<=20);
        for(unsigned i=first;i<last;++i){
            const auto& q=p.all[i];
            CHECK(q.left!=q.right && q.left<16 && q.right<16 && q.portLeft<16 && q.portRight<16 && std::abs(q.c)<.95f);
            if(!q.one) CHECK(q.portLeft!=q.portRight);
            CHECK(std::abs(Seams::dot(q.n,q.n)-1)<1e-4f && std::abs(Seams::dot(q.n,q.a)-q.c)<1e-4f && std::abs(Seams::dot(q.n,q.b)-q.c)<1e-4f);
            const Dir mid=q.n*q.c,u=q.a-mid,w=q.b-mid;
            CHECK(std::atan2(Seams::dot(Seams::cross(q.n,u),w),Seams::dot(u,w))>.05f);
            // Both ends: under the trim, on the middle, or on another line.
            for(const Dir& e:{q.a,q.b}){
                bool held=above(r,e)<-.06f || std::abs(e.x)<1e-3f;
                for(unsigned k=first;k<last && !held;++k){
                    if(k==i || (p.all[k].one && !q.one)) continue;
                    for(int f=0;f<=200 && !held;++f){const Dir o=Seams::along(p.all[k],f/200.f)-e;held=Seams::dot(o,o)<.004f*.004f;}
                }
                CHECK(held);
            }
        }
        // Flat plates: its lines lie on the edges between them, and there is
        // none where the display is flat.
        const auto span=Seams::span(r.core);
        CHECK(span.last-span.first<=12);
        if(span.last) for(unsigned i=first;i<last;++i) for(int f=0;f<=20;++f){
            const Dir d=Seams::along(p.all[i],f/20.f);
            if(above(r,d)<0) continue;
            float one=0,two=0;
            for(unsigned k=span.first;k<span.last;++k) for(float side:{1.f,-1.f}){
                const auto& q=Seams::plates[k];
                CHECK(q.core==r.core && q.x>=0);
                if(side<0 && q.x==0) continue;
                const float near=side*q.x*d.x+q.y*d.y+q.z*d.z;
                if(near>one){two=one;one=near;}else two=std::max(two,near);
            }
            CHECK(one-two<.006f*one);
        }
        // Nothing within 26 degrees of straight ahead.
        for(float off=0;off<=26;off+=2) for(float round=0;round<360;round+=2.5f){
            const Dir d{std::cos(round*deg)*std::sin(off*deg),std::sin(round*deg)*std::sin(off*deg),std::cos(off*deg)};
            const auto n=Seams::nearest(row,d);
            CHECK(n.panel==0 && n.angle>1*deg);
        }
        // A line may pass the root of an arm at the edge, not across it.
        for(const auto& a:arms) if(a.core==r.core) for(float side:{-1.f,1.f}){
            Dir d=Seams::toward(a.az,a.el);d.x*=side;
            CHECK(Seams::nearest(row,d).angle>.6f*a.r*deg);
        }
        // Panels: each number is one piece, none is small, and no part of one
        // is a sliver or a sharp tip: a disc of 16 degrees reaches nearly all.
        std::vector<Seams::Nearest> found;
        for(const auto& c:cells) found.push_back(Seams::nearest(row,c.d));
        std::vector<int> piece(cells.size(),-1);
        unsigned numbers=0,pieces=0;
        for(size_t i=0;i<cells.size();++i){
            if(!cells[i].seen || found[i].angle<1.1f*deg || piece[i]>=0) continue;
            std::vector<size_t> all{i};
            piece[i]=int(i);
            float area=0;
            for(size_t k=0;k<all.size();++k){
                const int e=int(all[k])/round_,a=int(all[k])%round_;
                area+=std::sqrt(std::max(0.f,1-cells[all[k]].d.y*cells[all[k]].d.y))*4*deg*deg;
                const int to[4][2]{{e+1,a},{e-1,a},{e,(a+1)%round_},{e,(a+round_-1)%round_}};
                for(const auto& t:to){
                    if(t[0]<0 || t[0]>=high) continue;
                    const size_t j=size_t(t[0]*round_+t[1]);
                    if(!cells[j].seen || found[j].angle<1.1f*deg) continue;
                    CHECK(found[j].panel==found[all[k]].panel); // a line on every change
                    if(piece[j]<0){piece[j]=int(i);all.push_back(j);}
                }
            }
            if(all.size()<6) continue; // beside a node or the trim
            ++pieces;
            CHECK(!(numbers&1u<<found[i].panel));
            numbers|=1u<<found[i].panel;
            CHECK(area>.12f);
            std::vector<Dir> wide;
            for(size_t j:all) if(found[j].angle>8*deg) wide.push_back(cells[j].d);
            float reached=0;
            for(size_t j:all) for(const Dir& d:wide) if(Seams::dot(d,cells[j].d)>std::cos(13*deg)){reached+=std::sqrt(std::max(0.f,1-cells[j].d.y*cells[j].d.y))*4*deg*deg;break;}
            CHECK(reached>.95f*area);
        }
        CHECK(pieces>=7 && pieces<=12 && (numbers&1) && (numbers&12)==12);
        forms.push_back(found);
        // Overhead sparks start on a seam and run along it, inside the display.
        const auto p0=Seams::overhead(r,.24f),q0=Seams::overhead(r,-.24f),to=Seams::overhead(r,0);
        const auto beside=[&](Seams::Point o){return Seams::nearest(row,Seams::unit({o.x,o.y-Seams::eyeY,o.z-Seams::eyeZ})).angle;};
        CHECK(p0.x>0 && p0.y>1.2f && p0.y<1.63f && p0.y==q0.y && p0.z==q0.z && p0.x==-q0.x);
        CHECK(beside(p0)<.002f && beside(to)<.002f);
        CHECK(std::hypot(p0.x-to.x,p0.y-to.y,p0.z-to.z)>.10f && beside({(p0.x+to.x)/2,(p0.y+to.y)/2,(p0.z+to.z)/2})<.06f);
        SparkFx fx;fx.ready=true;fx.follow(r);
        for(const auto& mount:CockpitSparkMounts::sites){
            SparkFx one=fx;
            CHECK(one.trigger({1'000'000'000,1,1,SparkFx::Mode::Surge,mount}));
            const auto lamp=one.lamp(1'050'000'000);
            const bool seam=mount.site==CockpitSparkMounts::Site::UpperSeam;
            using Site=CockpitSparkMounts::Site;
            if(mount.site>=Site::Wall && mount.site<=Site::Behind){
                // Beside, over and behind the head: on a line of this core, on the same side, clear of the head.
                const auto at=one.latest().from;
                CHECK(lamp.power>0 && (at.x<0)==(mount.pos.x<0) && beside({at.x,at.y,at.z})<.012f);
                CHECK(std::hypot(at.x,at.y-1.05f,at.z+.28f)>.44f);
                CHECK(std::hypot(at.x-mount.pos.x,at.y-mount.pos.y,at.z-mount.pos.z)<.45f);
                continue;
            }
            const SparkFx::Point from=seam?SparkFx::Point{mount.pos.x<0?-p0.x:p0.x,p0.y,p0.z}:SparkFx::Point{mount.pos.x,mount.pos.y,mount.pos.z};
            const auto away=lamp.pos-from;
            CHECK(lamp.power>0 && std::sqrt(away.x*away.x+away.y*away.y+away.z*away.z)<SparkFx::lane(mount).length+.06f);
        }
    }
    // Every core has a form of its own: a line of one is 5 degrees or more
    // away from every line of the other.
    for(size_t a=0;a<forms.size();++a) for(size_t b=0;b<forms.size();++b){
        core=Seams::rows[a].core*10000+Seams::rows[b].core;
        bool other=a==b;
        for(size_t i=0;i<cells.size() && !other;++i) other=cells[i].seen && std::min(forms[a][i].angle,forms[b][i].angle)<1.5f*deg && std::abs(forms[a][i].angle-forms[b][i].angle)>5*deg;
        CHECK(other);
    }
    // The patches over the arm roots.
    core=0;
    CHECK(CoreCover::arms==0 && CoreCover::root(0).radius==.335f && CoreCover::root(9999).arm==0);
    for(const auto& r:CoreCover::roots){
        core=r.arm;
        CHECK(&CoreCover::root(r.arm)==&r && r.radius>=.22f && r.radius<=.55f && r.depth>=-.07f && r.depth<=(r.arm?.03f:.07f));
    }
    // All 19 arms of the game have an entry of their own.
    unsigned shared=0;
    for(unsigned arm:{1010u,1011u,1080u,1400u,2010u,2210u,3010u,4010u,4210u,5010u,6010u,7010u,8010u,8020u,8030u,8031u,8040u,8060u,8070u}) shared+=!CoreCover::root(arm).arm;
    CHECK(!shared && CoreCover::root(8030).radius==CoreCover::root(8031).radius);
    CHECK(CoreCover::root(5010).radius>CoreCover::root(1080).radius && CoreCover::root(1080).radius>CoreCover::root(4210).radius);
    // The patch under the head and the one on the legs: the first entry until they are read, and for one that was not measured.
    const Vec neck{0,1.05f+.65f,.70f},top{0,1.9f,.75f},left{-1.2f,1.4f,0},right{1.2f,1.4f,0};
    for(const auto& c:CoreCover::collars) CHECK(&CoreCover::collar(c.head)==&c);
    // The round lid under every head, square to the neck of the core it is on (measured on the heads' own shapes): its radius, how far along the neck and how far ahead in its own
    // plane. From every place of the eyes, on every core, all of it is behind the patch, and the patch is little larger. 8010: the four corners and the ends of its long plate.
    struct HeadFace {unsigned head; float radius,level,ahead;};
    static constexpr HeadFace under[]={
        {1010,.160f,-.074f,0},{1011,.160f,-.074f,0},{1080,.205f,0,0},{1110,.156f,-.021f,0},{1400,.183f,-.002f,.005f},
        {1510,.183f,-.003f,.015f},{2010,.220f,-.022f,0},{3010,.223f,0,.005f},{3110,.223f,0,.005f},{3310,.219f,-.018f,.005f},
        {4010,.272f,-.021f,.005f},{4110,.223f,-.021f,.005f},{5010,.248f,0,-.005f},{5110,.251f,-.002f,.005f},{6010,.210f,.002f,.005f},
        {6110,.210f,0,0},{7010,.223f,0,.005f},{8010,0,-.002f,0},{8020,.179f,-.093f,.005f},{8030,.183f,0,-.005f},
        {8031,.183f,0,-.005f},{8040,.165f,0,.005f},{8060,.210f,-.001f,-.005f},{8070,.248f,-.013f,-.005f},{8150,.192f,-.026f,.005f},
        {8350,.183f,-.003f,-.005f},{9400,.183f,-.002f,.005f}};
    static constexpr float plate[][2]={{.39f,.13f},{-.39f,.13f},{.40f,-.25f},{-.40f,-.25f},{.17f,.48f},{-.17f,.48f},{.10f,.56f},{-.10f,.56f},{.30f,-.40f},{-.30f,-.40f}};
    // Neck over and ahead of the eye, the lean of the neck (docs/core_seats.md).
    static constexpr struct{unsigned id;float up,ahead,degrees;} necks[]={{1010,.946f,-.05f,15},{1080,1.82f,.61f,25},{2010,1.55f,1.10f,10},{3010,.646f,.983f,20},{8020,.565f,.289f,10},{8070,.571f,-.04f,10}};
    CHECK(std::size(under)+1==std::size(CoreCover::collars) && CoreCover::lean(0)==10 && CoreCover::lean(8070)==10);
    float nearestRim=9;
    for(const auto& l:under) for(const auto& k:necks){
        core=l.head;
        CoreCover::head=l.head;
        CHECK(CoreCover::lean(k.id)==k.degrees);
        const Vec at=plus(eyePoint,{0,k.up,k.ahead});
        auto cover=CoreCover::fromJoints(at,plus(at,{0,.2f,.05f}),left,right);
        cover.core=k.id;
        const auto& of=CoreCover::collar(l.head);
        // As monitorNeck takes it apart.
        const float packed=cover.patch(),steps=std::floor(packed/128),rest=packed-128*steps,longer=std::floor(rest)*.01f,radius=rest-std::floor(rest);
        CHECK(std::abs(steps*5-k.degrees)<1e-3f && std::abs(longer-of.longer)<1e-4f && std::abs(radius-of.radius)<1e-4f);
        const float s=std::sin(steps*.0872665f),c=std::cos(steps*.0872665f);
        const auto flat=[&](Vec v){return Vec{v.x,c*v.y+s*v.z,c*v.z-s*v.y};};
        for(int i=0;i<(l.head==8010?int(std::size(plate)):32);++i) for(Vec moved:{Vec{},Vec{.16f,0,0},Vec{-.16f,0,0},Vec{0,.08f,0},Vec{0,0,.22f},Vec{0,0,-.1f}}){
            const float a=i*6.2831853f/32,x=l.head==8010?plate[i][0]:l.radius*std::cos(a),z=l.head==8010?plate[i][1]:l.radius*std::sin(a)+l.ahead;
            const Vec point=plus(at,{x,l.level*c-z*s,l.level*s+z*c}),eye=plus(eyePoint,moved);
            const Vec from=flat(minus(eye,cover.neck)),ray=flat(minus(point,eye));
            const float t=-from.y/ray.y,u=std::abs(from.x+ray.x*t),v=std::max(0.f,std::abs(from.z+ray.z*t)-longer);
            // The opaque part: 1.046 units of .16 m where the row is shortest.
            const float rim=radius+.007f-std::max({v,.88f*u,.67f*u+.68f*v});
            if(!(t>0 && rim>0)) std::printf("head %u, core %u: %.3f\n",l.head,k.id,rim);
            CHECK(t>0 && rim>0);
            nearestRim=std::min(nearestRim,rim);
        }
        CHECK(l.head==8010 || (of.radius-l.radius>=.014f && of.radius-l.radius<=.045f && of.longer==0));
    }
    CoreCover::head=0;
    for(const auto& l:CoreCover::lids) CHECK(&CoreCover::lid(l.legs)==&l && l.radius>.25f && l.radius<.76f && std::abs(l.above)<=.12f && std::abs(l.ahead)<=.2f);
    CHECK(CoreCover::lid(9999).legs==0 && CoreCover::lid(8030).radius>CoreCover::lid(1010).radius+.4f);
    for(unsigned model:{0u,1010u,1080u,1400u,3010u,8040u,9999u}){
        core=model;
        CoreCover::head=model;
        const auto c=CoreCover::fromJoints(neck,top,left,right);
        const auto& of=CoreCover::collar(model);
        CHECK(of.head==(model==9999?0:model) && of.radius>=.17f && of.radius<=CoreCover::wideCollar);
        CHECK(c.valid() && c.radius==of.radius && std::abs(c.neck.y-neck.y-of.above)<1e-6f && std::abs(c.neck.z-neck.z-of.ahead)<1e-6f);
    }
    CoreCover::head=0;
    core=0;
    const auto text=MonitorSeams::shader();
    unsigned plates=0;
    for(const auto& q:Seams::plates){
        CHECK(Seams::rows[Seams::index(q.core)].core==q.core);
        plates+=q.x>0?2:1;
    }
    CHECK(std::count(text.begin(),text.end(),'(')==int(2*Seams::count+5*Seams::parts().all.size()+plates) && text.find("nan")==text.npos);
    CHECK(Seams::parts().all.size()*5<=4096 && text.find("inf")==text.npos);
    std::cout<<"monitor seams ok\n";
}
