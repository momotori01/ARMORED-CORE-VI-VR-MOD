// The arms of the pilot's body stay out of the trunk, the legs, the seat and the side decks while the hands move the sticks (BACKLOG 96).
//   elbow_clear_test <pilot.ac6mesh> <cockpit.ac6mesh>
// The real surface of the suit, moved by Pilot::update as the game moves it, with the head where it was in a headset session (2026-12-25: 9 of 10
// pictures within 8 cm sideways, 2 to 11 cm up, 6 to 15 cm ahead). A head that is 15 cm and more to the side does bring an elbow into a deck.
#include "deck_mesh.hpp"
#include "deck_slide.hpp"
#include "near_shade_mesh.hpp"
#include "pilot.hpp"
#include "seat_home.hpp"
#include <cstdio>
#include <cstdlib>
using namespace ac6;
using nearbake::Bvh; using nearbake::Tri; using nearbake::Hit;
namespace {
struct Sum {Vec c,n; float r;};
struct Solid {                      // a surface with an inside: winding number, far groups of triangles count as one
    Bvh b; std::vector<Sum> sums;
    void gather(int i,Vec& n,Vec& c,float& a){
        const auto& q=b.nodes[i]; n=c={0,0,0};a=0;
        if(!q.count) for(int k=0;k<2;++k){Vec m,d;float e;gather(q.first+k,m,d,e);n=plus(n,m);c=plus(c,scale(d,e));a+=e;}
        else for(int k=q.first;k<q.first+q.count;++k){
            const auto& t=b.tris[k];const Vec m=scale(cross(minus(t.b,t.a),minus(t.c,t.a)),.5f);const float e=std::sqrt(dot(m,m));
            n=plus(n,m);c=plus(c,scale(plus(plus(t.a,t.b),t.c),e/3));a+=e;}
        c=a>0?scale(c,1/a):Vec{(q.lo[0]+q.hi[0])/2,(q.lo[1]+q.hi[1])/2,(q.lo[2]+q.hi[2])/2};
        float r=0;for(int k=0;k<8;++k){const Vec d=minus(Vec{k&1?q.hi[0]:q.lo[0],k&2?q.hi[1]:q.lo[1],k&4?q.hi[2]:q.lo[2]},c);r=std::max(r,std::sqrt(dot(d,d)));}
        sums[i]={c,n,r};
    }
    void build(std::vector<Tri> t){b.build(std::move(t));sums.resize(b.nodes.size());Vec x,y;float a;if(!b.nodes.empty()) gather(0,x,y,a);}
    double winding(Vec p) const {
        double w=0;int stack[128],top=0;if(b.nodes.empty()) return 0;stack[top++]=0;
        while(top){
            const int i=stack[--top];const auto& s=sums[i];const Vec d=minus(s.c,p);const double l=std::sqrt(double(dot(d,d)));
            if(l>2.2*s.r){w+=dot(d,s.n)/(l*l*l);continue;}
            const auto& q=b.nodes[i]; if(!q.count){stack[top++]=q.first;stack[top++]=q.first+1;continue;}
            for(int k=q.first;k<q.first+q.count;++k){
                const auto& t=b.tris[k];const Vec A=minus(t.a,p),B=minus(t.b,p),C=minus(t.c,p);
                const double la=std::sqrt(dot(A,A)),lb=std::sqrt(dot(B,B)),lc=std::sqrt(dot(C,C));
                w+=2*std::atan2(double(dot(A,cross(B,C))),la*lb*lc+dot(A,B)*lc+dot(B,C)*la+dot(C,A)*lb);}
        }
        return w/12.566370614;
    }
};
struct Point {Vec p; int bone[4]; float w[4];};
struct Mesh {std::vector<Point> v;} suit;
float share(const Point& p,int a,int b){float s=0;for(int k=0;k<4;++k) if(p.bone[k]>=a && p.bone[k]<b) s+=p.w[k];return s;}
bool readSuit(const char* path){
    std::ifstream in(path,std::ios::binary);char tag[8]{};unsigned n=0;
    if(!in.read(tag,8) || memcmp(tag,"AC6PLT02",8) || !in.read((char*)&n,4)) return false;
    std::vector<float> f(9*size_t(n)); if(!in.read((char*)f.data(),std::streamsize(36)*n)) return false;
    for(unsigned i=0;i<n;++i){
        const float* v=&f[9*i];Point p{{v[0],v[1],v[2]}};const unsigned w=unsigned(v[7]),b=Pilot::ownBones(unsigned(v[6]),w);   // as cockpit.cpp loads it
        for(int k=0;k<4;++k) p.bone[k]=int(b>>(6*k)&63u);
        for(int k=0;k<3;++k) p.w[k]=float(w>>(8*k)&255u)/255;
        p.w[3]=1-p.w[0]-p.w[1]-p.w[2];suit.v.push_back(p);
    }
    return true;
}
struct Rows {
    float r[Pilot::jointCount*12];
    Vec at(const Point& p) const {
        Vec o{};
        for(int i=0;i<4;++i){const float* m=r+12*p.bone[i];
            o=plus(o,scale({m[0]*p.p.x+m[1]*p.p.y+m[2]*p.p.z+m[3],m[4]*p.p.x+m[5]*p.p.y+m[6]*p.p.z+m[7],m[8]*p.p.x+m[9]*p.p.y+m[10]*p.p.z+m[11]},p.w[i]));}
        return o;
    }
};
constexpr Vec shoulderAt(int i){return {i?.202785f:-.202785f,.476719f,-.049944f};}
constexpr Vec elbowAt(int i){return {i?.378035f:-.378035f,.283092f,-.084452f};}
constexpr Vec wristAt(int i){return {i?.586532f:-.586532f,.065954f,-.074236f};}
// What is looked at: the sleeve from the middle of the upper arm to the wrist. Zones: upper arm, elbow (7 cm round it), forearm.
struct Probe {int v; int zone;};
std::vector<Probe> probes[2];
void choose(){
    for(int i=0;i<2;++i){
        const int up=2+5*i,low=3+5*i;std::vector<Vec> seen;
        for(int k=0;k<int(suit.v.size());++k){
            const auto& p=suit.v[k];const float a=share(p,up,up+1),b=share(p,low,low+1);
            if(a+b<.5f) continue;
            const Vec axis=minus(elbowAt(i),shoulderAt(i));const float t=dot(minus(p.p,shoulderAt(i)),axis)/dot(axis,axis);
            if(a>b && t<.45f) continue;
            if(std::any_of(seen.begin(),seen.end(),[&](Vec q){const Vec d=minus(q,p.p);return dot(d,d)<1e-10f;})) continue;
            seen.push_back(p.p);const Vec e=minus(p.p,elbowAt(i));
            probes[i].push_back({k,dot(e,e)<.07f*.07f?1:a>b?0:2});
        }
    }
}
// A corner of a hand hangs on the bones of that hand and its forearm alone (BACKLOG 189): the least share of any other bone, 1/255, moves it by
// some millimetres, and its neighbours not.
int strangers(){
    int found=0;
    for(const auto& p:suit.v){
        const int main=p.bone[0];
        if(main<12 || main>=44) continue;
        const int side=(main-12)/16;const float own=share(p,12+16*side,28+16*side)+share(p,2+5*side,4+5*side);
        if(own<.9999f && ++found<4) std::printf("hand corner on bones %d %d %d %d, %.4f its own\n",p.bone[0],p.bone[1],p.bone[2],p.bone[3],own);
    }
    return found;
}
struct Part {const char* name;float room[3];};      // mm that have to be left: upper arm, elbow, forearm
}
int main(int argc,char** argv){
    if(argc<3) return 2;
    if(!readSuit(argv[1])){std::puts("no pilot.ac6mesh here: nothing looked at");return 0;}
    if(const int n=strangers()){std::printf("FAIL %d corners of the hands hang on bones that are not theirs\n",n);return 1;}
    choose();
    std::vector<nearbake::Vertex> cab;std::vector<Tri> group[3];
    if(!nearbake::load(argv[2],cab)) return 4;
    unsigned shell=unsigned(cab.size());
    if(!DeckMesh::split(cab,shell)) return 5;
    // What goes with a deck, by a part of its own: 100. The sticks stay sticks, they are not looked at.
    for(size_t t=0;t+2<cab.size();t+=3)
        if(cab[t].u>=DeckMesh::mark-1 && !(cab[t].part==1 || cab[t].part==3)) for(int k=0;k<3;++k) cab[t+k].part=100;
    nearbake::triangles(cab,group);
    std::vector<Tri> fixed,slab[2],chair=group[nearbake::Seat];
    for(const auto& t:group[nearbake::Cabin]) (t.part>=100?slab[t.a.x>0]:fixed).push_back(t);
    for(const auto& t:group[nearbake::Moving]) if(!(t.part==1 || t.part==3 || (t.part>=12 && t.part<16) || t.part==20)) fixed.push_back(t);
    for(const auto& t:group[nearbake::Moving]) if(t.part==20) chair.push_back(t);
    Bvh cabin,seat,table[2];cabin.build(fixed);seat.build(chair);for(int i=0;i<2;++i) table[i].build(slab[i]);
    // Measured in that session, the least of 150, 170 and 190 cm: trunk 13, 90, 85; legs 121, 132, 133; seat 100; decks and cabin -25, 9, -17.
    constexpr Part parts[4]={{"trunk",{0,50,50}},{"legs",{60,80,80}},{"seat",{50,50,50}},{"cabin",{-40,0,-25}}};
    float least[4][3];for(auto& a:least) for(float& f:a) f=1e3f;
    const Vec heads[]={{-.03f,.08f,.10f},{-.08f,.02f,.06f},{.03f,.11f,.15f}};
    const Vec home{0,-.0779f,.0109f};
    int poses=0;
    for(int which:{0,3,6}) for(const Vec& at:heads) for(int i=0;i<2;++i) for(float y:{-1.f,0.f,1.f}) for(float x:{-1.f,0.f,1.f}){
        bodysize::step.store(which);
        const float size=bodysize::scale();
        const Vec chairAt=Pilot::seated(home,size).seat;
        Pair pair{1};pair.home=home;
        for(int e=0;e<2;++e){auto& c=pair.eye[e].cabin;c.position=plus(plus(at,home),scale(c.right,e?.032f:-.032f));}
        GlovePose g[2]{};
        for(int k=0;k<2;++k){g[k].visible=true;g[k].onHandle(k,k==i?XrVector2f{x,y}:XrVector2f{},false,0);}
        Pilot p;p.nativeHands=p.newStick=true;
        p.update(pair,g);
        Rows m;p.fullPalette(m.r);
        std::vector<Tri> trunk,legs;        // a triangle belongs to them if its corners are mostly theirs
        for(size_t t=0;t+2<suit.v.size();t+=3){
            float a=0,l=0;for(int c=0;c<3;++c){const auto& v=suit.v[t+c];a+=share(v,0,2);l+=share(v,4,7)+share(v,9,12);}
            if(a+l<1.5f) continue;
            Tri q{};q.a=m.at(suit.v[t]);q.b=m.at(suit.v[t+1]);q.c=m.at(suit.v[t+2]);
            (a>=l?trunk:legs).push_back(q);
        }
        Solid body[2];body[0].build(std::move(trunk));body[1].build(std::move(legs));
        const auto& up=p.bone[2+5*i];const auto& low=p.bone[3+5*i];
        const Vec S=up.at(shoulderAt(i)),E=up.at(elbowAt(i)),W=low.at(wristAt(i));
        const auto test=[&](const Bvh& b,Vec v,Vec a,Vec shift){          // open surfaces: is there one between the bone and the cloth?
            v=minus(v,shift);a=minus(a,shift);Hit hit;const float d=b.distance(v,.10f);
            return b.ray(a,minus(v,a),1.f,hit,true)?-d:d;
        };
        for(size_t n=0;n<probes[i].size();n+=2){
            const auto& q=probes[i][n];
            const Vec v=m.at(suit.v[q.v]);
            const auto take=[&](int part,float d){float& f=least[part][q.zone];f=std::min(f,1e3f*d);};
            for(int k=0;k<2;++k){const float d=body[k].b.distance(v,.16f);take(k,d<.155f && std::abs(body[k].winding(v))>.5?-d:d);}
            const Vec A=q.zone==0?S:E,B=q.zone==0?E:W;const Vec ab=minus(B,A);
            const Vec a=plus(A,scale(ab,std::clamp(dot(minus(v,A),ab)/dot(ab,ab),0.f,1.f)));
            take(2,test(seat,v,a,chairAt));take(3,test(cabin,v,a,{}));for(const auto& t:table) take(3,test(t,v,a,{}));
        }
        ++poses;
    }
    bool good=poses==162;
    for(int k=0;k<4;++k){
        std::printf("%-6s upper arm %6.1f, elbow %6.1f, forearm %6.1f mm\n",parts[k].name,least[k][0],least[k][1],least[k][2]);
        for(int z=0;z<3;++z) if(!(least[k][z]>=parts[k].room[z])){std::printf("elbow_clear: less than %.0f mm\n",parts[k].room[z]);good=false;}
    }
    std::printf("%s arm clear: %d poses\n",good?"PASS":"FAIL",poses);
    return good?0:1;
}
