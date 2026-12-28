// The HUD's own marker lists (waypoints, enemy gauges, multi-lock sights):
// walked as the std::map they are, all or nothing, and never written.
#include "marker_fake_lists.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace {
int failures=0;
void check(bool ok,const char* what){
    if(!ok){ std::printf("FAIL %s\n",what); ++failures; }
}
using namespace ac6;
using hudlist::Kind;
using hudlist::Marker;
using markertest::Item;
using markertest::Shape;
using markertest::Tree;
using markertest::code;

bool at(const mem::Vec3& v,float x,float y,float z){ return v.x==x && v.y==y && v.z==z; }
std::vector<Marker> all(const markertest::Fake& f,Kind kind,size_t room=hudlist::kMost){
    std::vector<Marker> out(room);
    out.resize(hudlist::read(f,kind,out));
    return out;
}
}

int main(){
    const float nan=std::numeric_limits<float>::quiet_NaN();
    {   // recognised only with the code this header was read from
        markertest::Fake f; f.game(); f.hud();
        check(!hudlist::supported(f),"without the list code: unsupported");
        code(f);
        check(hudlist::supported(f),"the 1.09 code is recognised");
        f.bytes[f.image+hudlist::rva::GaugeEntry+3]=0x28;
        check(!hudlist::supported(f),"another entry layout: unsupported");
    }
    {   // nothing to read
        markertest::Fake f; f.game(); code(f);
        check(all(f,Kind::gauge).empty(),"no HUD data");
        f.hud();
        check(all(f,Kind::gauge).empty(),"HUD data without the lists");
        Tree t{f,Kind::gauge,0x7FF401000000};
        t.set({});
        check(all(f,Kind::gauge).empty(),"an empty list");
    }
    {   // each kind at its own place, in key order, with what the game marks invalid left out
        markertest::Fake f; f.game(); f.hud(); code(f);
        Tree way{f,Kind::waypoint,0x7FF401000000},gauge{f,Kind::gauge,0x7FF402000000},multi{f,Kind::multiLock,0x7FF403000000};
        way.set({{5,{10,1,100}},{7,{20,2,200},1,0.f},{9,{30,3,300}}});
        gauge.set({{0x10001E00,{1,1,50}},{0x10001E01,{2,1,60},0},{0x10001E02,{nan,1,70}},{0x10001E03,{4,1,80}},{0x10001E04,{0,0,0}}});
        multi.set({{0x10001E07,{-6,2,70}}});
        const auto w=all(f,Kind::waypoint);
        check(w.size()==3 && w[0].key==5 && w[1].key==7 && w[2].key==9 && at(w[1].world,20,2,200) &&
              w[2].entry==way.entry(2),"waypoints: world at +0x70, entry behind node +0x30");
        const auto g=all(f,Kind::gauge);
        check(g.size()==2 && g[0].key==0x10001E00 && at(g[0].world,1,1,50) && g[1].key==0x10001E03 &&
              g[1].entry==gauge.entry(3),"gauges: invalid, non-finite and unset entries are left out");
        const auto x=all(f,Kind::multiLock);
        check(x.size()==1 && x[0].key==0x10001E07 && at(x[0].world,-6,2,70),"multi-lock");
        f.poke<float>(gauge.entry(0)+0x20+12,0.f);
        check(all(f,Kind::gauge).size()==1,"a gauge position that is not xyz1 is left out");
        check(all(f,Kind::gauge,1).size()==1 && all(f,Kind::waypoint,2).empty(),"more markers than the caller has room for: none");
        check(f.writes==0,"read only");
    }
    {   // a gauge carries its bar; a value outside 0..1 is "unknown", the other kinds have none
        markertest::Fake f; f.game(); f.hud(); code(f);
        Tree gauge{f,Kind::gauge,0x7FF402000000},multi{f,Kind::multiLock,0x7FF403000000};
        gauge.set({{1,{1,1,50},1,1.f,.25f},{2,{2,1,60},1,1.f,1.f},{3,{3,1,70},1,1.f,1.5f},{4,{4,1,80},1,1.f,nan}});
        multi.set({{5,{-6,2,70},1,1.f,.5f}});
        const auto g=all(f,Kind::gauge);
        check(g.size()==4 && g[0].ratio==.25f && g[1].ratio==1.f && g[2].ratio==-1.f && g[3].ratio==-1.f,"the gauge's value");
        const auto x=all(f,Kind::multiLock);
        check(x.size()==1 && x[0].ratio==-1.f,"no value for a multi-lock");
    }
    {   // the arcs above the sight: stagger and pulse armour
        markertest::Fake f; f.game(); f.hud(); code(f);
        Tree gauge{f,Kind::gauge,0x7FF402000000};
        gauge.set({{1,{1,1,50}},{2,{2,1,60}},{3,{3,1,70}},{4,{4,1,80}},{5,{5,1,90}},{6,{6,1,90}},{7,{7,1,90}},{8,{8,1,90}},{9,{9,1,90}},{10,{10,1,90}}});
        gauge.stagger(0,.4f);gauge.pulse(0,.75f);          // both there
        gauge.stagger(1,1.f,true);gauge.pulse(1,.5f,0);    // staggered; pulse armour gone, its last value still there
        gauge.stagger(2,0.f);gauge.pulse(2,nan);           // as recorded from an undamaged trainer
        gauge.stagger(3,.3f,false,0);                      // the game does not show the arc
        gauge.stagger(4,.3f);f.poke<uint64_t>(gauge.entry(4)+0x40+0x90,gauge.entry(4)+0xF9); // not as built
        gauge.stagger(5,nan);gauge.stagger(6,1.2f);         // the game never writes more than 1
        gauge.stagger(7,.8f,false,1,true);                 // the arc is stopped for another reason: not staggered
        gauge.stagger(8,1.f,false,1,true);                 // the first part of a stagger: full, and stopped
        gauge.stagger(9,1.f);                              // full, the stagger has not begun
        const auto g=all(f,Kind::gauge);
        check(g.size()==10,"the arcs never drop a gauge");
        check(g[0].stagger==.4f && !g[0].down && g[0].pulse==.75f,"stagger and pulse armour");
        check(g[1].stagger==1.f && g[1].down && g[1].pulse==-1.f,"staggered, and pulse armour that is over");
        check(g[2].stagger==0.f && !g[2].down && g[2].pulse==-1.f,"undamaged");
        check(g[3].stagger==-1.f && g[4].stagger==-1.f && !g[4].down && g[5].stagger==-1.f,"hidden, foreign or no number: unknown");
        check(g[6].stagger==-1.f,"outside 0..1: unknown");
        check(g[7].stagger==.8f && !g[7].down,"stopped but not full: not staggered");
        check(g[8].stagger==1.f && g[8].down && g[9].stagger==1.f && !g[9].down,"staggered from the moment the full arc stops");
        check(f.writes==0,"read only");
    }
    {   // any shape of tree
        for(const Shape shape:{Shape::balanced,Shape::rightChain,Shape::leftChain}){
            markertest::Fake f; f.game(); f.hud(); code(f);
            Tree t{f,Kind::multiLock,0x7FF401000000};
            std::vector<Item> items;
            for(uint64_t k=0;k<11;++k) items.push_back({100+k,{float(k)+1,2,3}});
            t.set(items,shape);
            const auto got=all(f,Kind::multiLock);
            bool ordered=got.size()==items.size();
            for(size_t i=0;ordered && i<got.size();++i) ordered=got[i].key==100+i && got[i].world.x==float(i)+1;
            check(ordered,"every node once, in key order");
        }
    }
    {   // a list that does not hold together gives nothing
        auto fresh=[](markertest::Fake& f){
            f.game(); f.hud(); code(f);
            Tree t{f,Kind::gauge,0x7FF401000000};
            t.set({{1,{1,1,1}},{2,{2,2,2}},{3,{3,3,3}},{4,{4,4,4}},{5,{5,5,5}}});
            return t;
        };
        {
            markertest::Fake f; auto t=fresh(f);
            check(all(f,Kind::gauge).size()==5,"whole");
            f.poke<uint64_t>(t.part()+hudlist::off::Part_Count,uint64_t(4));
            check(all(f,Kind::gauge).empty(),"count below the nodes");
            f.poke<uint64_t>(t.part()+hudlist::off::Part_Count,uint64_t(6));
            check(all(f,Kind::gauge).empty(),"count above the nodes");
            f.poke<uint64_t>(t.part()+hudlist::off::Part_Count,uint64_t(hudlist::kMost+1));
            check(all(f,Kind::gauge).empty(),"an absurd count");
        }
        {
            markertest::Fake f; auto t=fresh(f);
            f.poke<uint64_t>(t.node(3)+0x10,t.node(3));
            check(all(f,Kind::gauge).empty(),"a node that is its own right child");
        }
        {
            markertest::Fake f; auto t=fresh(f);
            f.poke<uint64_t>(t.node(1)+8,t.node(1));
            check(all(f,Kind::gauge).empty(),"a node that is its own parent");
        }
        {
            markertest::Fake f; auto t=fresh(f);
            f.poke<uint64_t>(t.node(4),uint64_t(0x1234));
            check(all(f,Kind::gauge).empty(),"a link that is no pointer");
            f.poke<uint64_t>(t.node(4),uint64_t(0x7FF409000000));
            check(all(f,Kind::gauge).empty(),"a link to nowhere");
        }
        {
            markertest::Fake f; auto t=fresh(f);
            f.poke<uint64_t>(t.node(2)+0x28,uint64_t(0));
            check(all(f,Kind::gauge).empty(),"a node without an entry");
        }
        {
            markertest::Fake f; auto t=fresh(f);
            f.poke<uint8_t>(t.head()+hudlist::off::Node_Nil,0);
            check(all(f,Kind::gauge).empty(),"a head that is no sentinel");
        }
        {   // the game changes the list while it is read
            markertest::Fake f; auto t=fresh(f);
            unsigned reads=0;
            const uintptr_t count=t.part()+hudlist::off::Part_Count;
            f.onRead=[&](uintptr_t a){ if(a==count && ++reads==2) f.poke<uint64_t>(count,uint64_t(4)); };
            check(all(f,Kind::gauge).empty(),"count changed during the walk");
            f.onRead=nullptr;
            check(f.writes==0,"read only");
        }
    }
    using markertest::Way;
    const auto ways=[](const markertest::Fake& f,waypoints::Placer placer,std::optional<mem::Vec3> from=std::nullopt){
        std::vector<waypoints::Waypoint> out(waypoints::kMost);
        out.resize(waypoints::read(f,placer,from,std::span<waypoints::Waypoint,waypoints::kMost>(out)));
        return out;
    };
    {   // waypoints: a place of their own, or that of what they follow
        markertest::Fake f; f.game(); f.hud(); code(f);
        check(!waypoints::supported(f),"without the waypoint code: unsupported");
        markertest::wayCode(f);
        check(waypoints::supported(f),"the 1.09 code is recognised");
        Tree t{f,Kind::waypoint,0x7FF401000000};
        t.set({{5,{10,1,100}},{6,{nan,nan,nan}},{7,{nan,nan,nan}},{8,{30,3,300}},{9,{0,0,0}}});
        Way own{f,t.entry(0),101,1,1,0},follows{f,t.entry(1),50,0,0,0},object{f,t.entry(2),1,1,1,0,1},quiet{f,t.entry(3),104,1,1,1},unset{f,t.entry(4),101,1,1,0};
        own.arrow(true);
        markertest::followed={1,2,3};
        auto w=ways(f,markertest::fakePlace);
        check(w.size()==3 && at(w[0].point,10,1,100) && w[0].icon==101 && w[0].range && w[0].arrow && !w[0].strike() && w[0].kind==255,"a place of its own");
        check(at(w[1].point,1,2,3) && w[1].strike() && !w[1].range && !w[1].arrow && w[1].kind==0 && w[1].entry==t.entry(1),"one that follows an enemy; one whose object is not there is left out");
        check(at(w[2].point,30,3,300) && !w[2].range,"the range can be switched off");
        check(ways(f,nullptr).size()==2,"nobody to ask: only those with a place of their own");
        for(const int icon:{0,2,49,51,100,105,-1,1000}){
            f.poke<int>(own.at+waypoints::off::Icon,icon);
            check(!waypoints::pictured(icon) && ways(f,markertest::fakePlace).size()==2,"a number without a picture is left to the game");
        }
        for(const int icon:{1,50,101,102,103,104}){
            f.poke<int>(own.at+waypoints::off::Icon,icon);
            check(waypoints::pictured(icon) && ways(f,markertest::fakePlace).size()==3,"each number with a picture is read");
        }
        f.poke<uint64_t>(t.entry(0),1);
        check(ways(f,markertest::fakePlace).size()==2,"an entry that is not as built is left to the game");
        check(f.writes==0,"read only");
        f.bytes[f.image+waypoints::rva::Nowhere+4]^=1;
        check(!waypoints::supported(f),"another place for lost markers: unsupported");
    }
    {   // off the flat HUD and back
        markertest::Fake f; f.game(); f.hud(); code(f); markertest::wayCode(f);
        f.writable=true;
        Tree t{f,Kind::waypoint,0x7FF401000000};
        t.set({{5,{10,1,100}},{6,{20,1,100}},{7,{30,1,100}}});
        Way a{f,t.entry(0),101,1,1,0},b{f,t.entry(1),101,1,1,0},c{f,t.entry(2),101,1,1,0};
        a.arrow(true);
        f.poke<uint64_t>(c.at+waypoints::off::ToScreen,c.at+0x20);          // someone else's
        const uintptr_t two[]{a.at,c.at};
        check(waypoints::hide(f,two,0)==1 && std::isnan(a.shownX()) && !a.shownArrow() && b.shownX()==900.f,"only the asked one, and only as built");
        check(f.writes==4,"the padding, three words, then the pointer");
        check(waypoints::hide(f,two,1)==1 && f.writes==4,"off already: no write");
        uint32_t near1{};(void)f.read(a.at+0xA0,&near1,4);
        check(near1==0xCDCDCDCDu,"its neighbour is not touched");
        const uintptr_t other[]{b.at};
        check(waypoints::hide(f,other,1)==1 && a.shownX()==900.f && a.shownArrow() && std::isnan(b.shownX()),"another set: the first is given back");
        const uint64_t count=3;
        f.poke<uint64_t>(t.part()+hudlist::off::Part_Count,count+1);
        check(waypoints::hide(f,{},1)==1,"a list in the middle of a change: asked again later");
        f.poke<uint64_t>(t.part()+hudlist::off::Part_Count,count);
        check(waypoints::hide(f,{},1)==0 && b.shownX()==900.f && ways(f,nullptr).size()==3,"all back");
        check(waypoints::hide(f,two,0)==1 && waypoints::hide(f,{},1)==0 && a.shownX()==900.f,"off and back once more");
        f.poke<uint32_t>(a.at+waypoints::off::Spare+4,0xCDCDCDCDu);          // the padding is dirty again
        f.refuse=[&](uintptr_t x){ return x==a.at+waypoints::off::Spare+4; };
        check(waypoints::hide(f,two,0)==0 && a.shownX()==900.f,"padding refused: the pointer is not moved");
        f.poke<uint64_t>(f.feMan+lockhud::off::Fe_Data,uint64_t(0));
        check(waypoints::hide(f,{},2)==0,"the HUD is gone, and they with it");
    }
    {   // an arrow at the lower edge: higher, under the circle, with the game's own angle
        markertest::Fake f; f.game(); f.hud(); code(f); markertest::wayCode(f);
        f.writable=true;
        Tree t{f,Kind::waypoint,0x7FF401000000};
        t.set({{5,{10,1,100}},{6,{20,1,100}},{7,{30,1,100}}});
        Way a{f,t.entry(0),101,1,1,0},b{f,t.entry(1),1,1,1,0},c{f,t.entry(2),101,1,1,0};
        const auto put=[&](const Way& w,float x,float y,float degrees,float size){
            const float all[]{x,y,degrees*.017453293f,size};
            for(int i=0;i<4;++i) f.poke<float>(w.at+waypoints::off::Screen+4*i,all[i]);
        };
        const auto shown=[&](const Way& w){                                  // what the display reads
            uint64_t to{}; std::array<float,3> v{};
            (void)f.read(w.at+waypoints::off::ToScreen,&to,8);(void)f.read(uintptr_t(to),v.data(),12);
            return v;
        };
        const auto one=[&](const Way& w,float end=waypoints::kArrowEnd){     // as the add-on does it: read, then lead
            const auto all=ways(f,markertest::fakePlace);
            const auto i=std::find_if(all.begin(),all.end(),[&](const auto& x){ return x.entry==w.at; });
            if(i==all.end() || !waypoints::low(*i)) return waypoints::hide(f,{},1);
            return waypoints::hide(f,{},0,{&*i,1},end);
        };
        put(a,906,931,-172,.67f);                                             // recorded: 2030, behind and a little to the left
        check(one(a)==1 && shown(a)[0]==906.f && std::abs(shown(a)[1]+78*.67f-770)<1.5f && shown(a)[2]==-172*.017453293f,"its point ends with the circle's part");
        uint32_t near1{};(void)f.read(a.at+0xA0,&near1,4);
        std::array<float,2> own{};(void)f.read(a.at+waypoints::off::Screen,own.data(),8);
        check(near1==0xCDCDCDCDu && own[0]==906.f && own[1]==931.f,"neither its neighbour nor what the game wrote is touched");
        const unsigned so=f.writes;
        check(one(a)==1 && f.writes==so,"the same once more: no write");
        put(a,880,930,-168,1.f);
        check(one(a)==1 && shown(a)[0]==880.f && std::abs(shown(a)[1]+78-770)<1.5f && shown(a)[2]==-168*.017453293f,"it follows, also when it is large");
        check(one(a,700)==1 && std::abs(shown(a)[1]+78-700)<1.5f,"over instruments that are higher");
        check(one(a,-1000)==1 && shown(a)[1]==540.f,"never above the middle");
        const uintptr_t gone[]{a.at};
        check(waypoints::hide(f,gone,1)==1 && std::isnan(shown(a)[0]) && !a.shownArrow(),"from there off the flat HUD");
        check(one(a)==1 && shown(a)[0]==880.f,"and back to the higher place");
        check(waypoints::hide(f,{},1)==0 && shown(a)[1]==930.f,"given back");
        for(const float y:{151.f,400.f,540.f}){
            put(a,1086,y,18,1.f);
            check(one(a)==0 && shown(a)[1]==y,"the upper half is the game's");
        }
        for(const float bad:{nan,1e9f}){
            put(a,bad,931,-172,1.f); check(one(a)==0,"no place, x"); put(a,906,bad,-172,1.f); check(one(a)==0,"no place, y"); put(a,906,931,-172,bad); check(one(a)==0,"no size");
        }
        // All round the lower half, there and back: whole inside of the circle's part or whole beside it, one change on each side, and no jump elsewhere.
        for(const float size:{.67f,1.f}){
            int jumps=0;
            std::array<float,3> before{};
            for(int i=0;i<=3600;++i){
                const float down=(i<1800?i:3600-i)*.1f*.017453293f;           // 0 to the right, 90 straight down, 180 to the left
                put(b,960+847*std::cos(down),540.5f+391.5f*std::sin(down),90+down/.017453293f,size);
                check(one(b)==1,"raised all the way");
                const auto now=shown(b);
                const float out=std::abs(now[0]-960),half=waypoints::kHalf*size;
                check(out<=waypoints::kPartSide-half+.01f || out>=waypoints::kPartSide+half-.01f,"never on the edge of the circle's part");
                check(now[1]>=540 && now[1]+78*size<=771,"and over its lower end");
                if(i && std::abs(now[0]-before[0])>5) ++jumps;
                check(!i || std::abs(now[1]-before[1])<5,"no jump down or up");
                before=now;
            }
            check(jumps==4,"one change on each side, each way");
            check(waypoints::hide(f,{},1)==0,"given back");
        }
        put(b,960+381,896,130,1.f);
        check(one(b)==1,"beside the edge");
        const float side=shown(b)[0];
        for(const float x:{378.f,384.f,373.f,388.f,372.f}){ put(b,960+x,896,130,1.f); check(one(b)==1 && (shown(b)[0]>1340)==(side>1340),"it does not go to and fro there"); }
        f.poke<uint64_t>(c.at+waypoints::off::ToScreen,c.at+0x20);          // someone else's
        put(c,906,931,-172,1.f);
        const unsigned writes=f.writes;
        waypoints::Waypoint other{c.at};
        other.arrow=true;other.x=906;other.y=931;other.angle=-3;
        check(waypoints::hide(f,{},0,{&other,1})==0 && f.writes==writes+1,"only as built: b is given back, and c left alone");
    }
    {   // multi-locks: how many of all weapons, and how far the next one is
        using markertest::Multi;
        markertest::Fake f;f.game();(void)f.hud();markertest::code(f);
        check(!multilock::supported(f),"without the multi-lock code: unsupported");
        markertest::multiCode(f);
        check(multilock::supported(f),"the 1.09 multi-lock code is recognised");
        f.writable=true;
        Tree t{f,Kind::multiLock,0x7FF403000000};
        t.set({{0x7FF411000100,{1,2,100}},{0x7FF411000200,{3,2,200}},{0x7FF411000300,{5,2,300}},{0x7FF411000400,{7,2,400},0}});
        Multi a{f,t.entry(0)},b{f,t.entry(1)},idle{f,t.entry(2)},off{f,t.entry(3)};
        a.weapon(0,2,0);a.weapon(3,3,.4f);b.weapon(1,0,.75f);off.weapon(0,4,0);
        std::array<multilock::Lock,multilock::kMost> out{};
        const auto n=multilock::read(f,out);
        check(n==2 && out[0].key==0x7FF411000100 && out[0].locks==5 && out[0].next==.4f && out[0].point.z==100 && out[0].entry==a.at &&
              out[1].locks==0 && out[1].next==.75f,"the sum of the weapons; none without a lock, none that is not valid");
        a.weapon(2,-7,0);
        check(multilock::read(f,out)==1 && out[0].entry==b.at,"a count that makes no sense: left to the game");
        a.weapon(2,0,std::numeric_limits<float>::quiet_NaN());
        check(multilock::read(f,out)==1,"not a number: left to the game");
        a.weapon(2,0,1.5f);
        check(multilock::read(f,out)==2 && out[0].next==1.f,"never more than full");
        f.poke<uint64_t>(b.at+multilock::off::Weapon[2]+multilock::off::Weapon_ToHas,b.at);
        check(multilock::read(f,out)==1,"a part that is not as built: left to the game");
        f.poke<uint64_t>(b.at+multilock::off::Weapon[2]+multilock::off::Weapon_ToHas,b.at+multilock::off::Weapon[2]+multilock::off::Weapon_Has);
        const std::array<uintptr_t,2> one{a.at,0x1234};
        f.writes=0;
        check(multilock::hide(f,one,0)==1 && !a.shown() && b.shown() && f.writes==2,"only the asked one: the padding, then the pointer");
        check(multilock::hide(f,one,1)==1 && f.writes==2,"off already: no write");
        const std::array<uintptr_t,1> other{b.at};
        check(multilock::hide(f,other,1)==1 && a.shown() && !b.shown(),"another one: the first is given back");
        const uint64_t many=9;
        f.poke(t.part()+hudlist::off::Part_Count,many);
        check(multilock::hide(f,{},1)==1 && multilock::read(f,out)==0,"a list in the middle of a change: asked again later");
        f.poke(t.part()+hudlist::off::Part_Count,uint64_t{4});
        check(multilock::hide(f,{},1)==0 && a.shown() && b.shown(),"all back");
        f.refuse=[&](uintptr_t x){ return x==idle.at+multilock::off::Spare; };
        const std::array<uintptr_t,1> dirty{idle.at};
        check(multilock::hide(f,dirty,0)==0 && idle.shown(),"padding refused: the pointer is not moved");
        f.bytes[f.image+multilock::rva::ReadShown+3]^=1;
        check(!multilock::supported(f),"another display code: unsupported");
    }
    {   // more waypoints than there is room for: the nearest
        markertest::Fake f; f.game(); f.hud(); code(f); markertest::wayCode(f);
        Tree t{f,Kind::waypoint,0x7FF401000000};
        std::vector<Item> items;
        for(uint64_t k=0;k<12;++k) items.push_back({k,{0,1,float(100+((k*5)%12)*50)}});
        t.set(items);
        for(size_t i=0;i<items.size();++i) Way{f,t.entry(i),101,1,1,0};
        const auto w=ways(f,nullptr,mem::Vec3{0,1,0});
        check(w.size()==waypoints::kMost && std::all_of(w.begin(),w.end(),[](const auto& x){ return x.point.z<=450.f; }),"the nearest ones");
    }
    {   // the enemies the fire control has in sight
        markertest::Fake f; f.game(); f.hud(); code(f);
        check(!targets::candidatesSupported(f),"without the code: unsupported");
        markertest::Candidates c{f};
        check(targets::candidatesSupported(f),"the 1.09 code is recognised");
        std::array<targets::Candidate,3> out{};
        check(targets::candidates(f,mem::kNoHandle,out)==0,"none");
        const uint64_t a=0x10000001,b=0x10000002,d=0x10000003,e=0x10000004;
        c.set({{a,{0,0,300},300},{b,{0,0,200},200},{b,{1,0,190},190},{b,{2,0,210},210},{0x60000001,{0,0,10},10},{d,{0,0,650},650},{e,{0,0,60},60,0},{e,{0,0,400},400}});
        size_t n=targets::candidates(f,mem::kNoHandle,out);
        check(n==3 && out[0].owner==b && out[0].range==190 && out[1].owner==a && out[2].owner==e && out[2].range==400,"nearest first, one point each, too far, switched off and map objects left out");
        n=targets::candidates(f,b,out);
        check(n==2 && out[0].owner==a,"without the locked one");
        {   // two ends of one machine, and the last place in the list: what was chosen stays until another is clearly nearer
            c.set({{a,{-68,0,100},100},{a,{68,0,101},101}});
            check(targets::candidates(f,mem::kNoHandle,out)==1 && out[0].range==100,"the nearer end");
            std::array<uintptr_t,1> kept{out[0].object};
            c.set({{a,{-68,0,101},101},{a,{68,0,100},100}});
            check(targets::candidates(f,mem::kNoHandle,out,kept)==1 && out[0].object==kept[0] && out[0].range==101,"it does not jump to the other end");
            check(targets::candidates(f,mem::kNoHandle,out)==1 && out[0].range==100,"it would without");
            c.set({{a,{-68,0,100},100},{a,{68,0,70},70}});
            check(targets::candidates(f,mem::kNoHandle,out,kept)==1 && out[0].range==70,"clearly nearer: it goes there");
            std::array<targets::Candidate,1> one{};
            c.set({{a,{0,0,101},101},{b,{0,0,100},100}});
            check(targets::candidates(f,mem::kNoHandle,one,kept)==1 && one[0].owner==a,"the last place does not change hands for a metre");
        }
        std::vector<markertest::Point> many;
        for(uint64_t k=0;k<20;++k) many.push_back({0x10000100+k,{0,0,1},float(100+(k*7)%20)});
        c.set(many);
        n=targets::candidates(f,mem::kNoHandle,out);
        check(n==3 && out[0].range==100 && out[1].range==101 && out[2].range==102,"the nearest that fit");
        f.poke<uint64_t>(c.entry(19)+targets::off::Entry_Next,c.entry(0));
        check(targets::candidates(f,mem::kNoHandle,out)==0,"a ring: nothing");
        f.poke<uint64_t>(c.entry(19)+targets::off::Entry_Next,uint64_t(0x123));
        check(targets::candidates(f,mem::kNoHandle,out)==0,"a link that is no pointer: nothing");
        check(f.writes==0,"read only");
    }
    if(!failures) std::puts("hud_marker_lists ok");
    return failures?1:0;
}
