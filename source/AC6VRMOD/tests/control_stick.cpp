// The model of the control sticks (stick.hpp) and the hand of the pilot's body around it. CPU only.
// With a path it writes the joints of the right hand of 190 cm, which tools/check_stick.py --joints compares with its own sums.
#include "pilot.hpp"
#include "stick.hpp"
#include <cstdio>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"control_stick:%d %s\n",__LINE__,#x);return false;} }while(0)

float distance(Vec a,Vec b){return Pilot::norm(minus(a,b));}
struct Pose {float x{},y{},trigger{},a{},b{}; bool click{};};
// The list of tools/check_stick.py, in its order.
std::vector<Pose> poses(){
    std::vector<Pose> out;
    for(int n=0;n<18;++n){
        const float a=6.2831853f*float(n%9)/8,t=float(n%9)/8;
        const bool rest=n%9==8;
        out.push_back({rest?0:std::cos(a),rest?0:std::sin(a),t,0,0,n>=9});
    }
    for(int k=0;k<2;++k){
        constexpr float at[5][3]={{0,0,0},{1,0,1},{-1,0,0},{0,1,.5f},{0,-1,0}};
        const auto add=[&](float x,float y,float t,float press){out.push_back({x,y,t,k?0:press,k?press:0,false});};
        for(auto& v:at) add(v[0],v[1],v[2],1);
        for(float v:{.25f,.5f,.75f}) add(0,0,0,v);
    }
    return out;
}

bool hands(const char* file){
    std::ofstream out;
    if(file){out.open(file);REQUIRE(out);out.precision(9);}
    constexpr Vec probe[]={{.586532f,.065954f,-.074236f},{.62f,.03f,-.05f},{.69f,-.03f,-.1f}};
    const float size=bodysize::scale();
    int n=0;
    for(const Pose& v:poses()){
        GlovePose g[2]{};
        for(int i=0;i<2;++i){
            const float s=i?1.f:-1.f;
            g[i].visible=true;
            g[i].grip=1;
            g[i].index=.7f;
            g[i].basis.position={s*.385f,.661f,.121f}; // upright, as the stick is stored
            g[i].actuator={s*v.x,v.y,v.trigger,v.click?2.f:1.f};
            g[i].press={v.a,v.b};
        }
        Pilot now,before;
        now.nativeHands=before.nativeHands=true;
        now.newStick=true;
        now.update(Pair{},g);
        before.update(Pair{},g);
        float moved=0;
        for(int k=0;k<16;++k){
            const auto &left=now.fingers[k],&right=now.fingers[16+k];
            REQUIRE(std::abs(dot(cross(right.x,right.y),right.z)/(size*size*size)-1)<1e-4f); // as large as the pilot is, and no other way out of shape
            for(Vec p:probe){
                const Vec r=right.at(p),l=left.at({-p.x,p.y,p.z});
                REQUIRE(finite(r) && distance(l,{-r.x,r.y,r.z})<.00002f);
                moved=std::max(moved,distance(r,before.fingers[16+k].at(p)));
            }
            if(out.is_open()){
                out<<n<<' '<<k;
                for(Vec c:{right.x,right.y,right.z,right.p}) out<<' '<<c.x<<' '<<c.y<<' '<<c.z;
                out<<'\n';
            }
        }
        REQUIRE(moved>.005f*size); // it is another grip
        // Off the stick nothing is different.
        for(auto& x:g) x.actuator[3]=0;
        now.update(Pair{},g);
        before.update(Pair{},g);
        for(int k=0;k<32;++k) for(Vec p:probe) REQUIRE(distance(now.fingers[k].at(p),before.fingers[k].at(p))<1e-6f);
        ++n;
    }
    return true;
}

// The ends of the four fingers around the stick, from the column of its grip. Shorter fingers end further round it, so they come
// a little nearer, by the size of the pilot; those of a hand that is only smaller come twice as near, up to 9 mm inside the stick.
bool around(){
    float full[4]{};
    for(int k=int(bodysize::kCm.size())-1;k>=0;--k){
        bodysize::step=k;
        GlovePose g[2]{};
        for(int i=0;i<2;++i){g[i].visible=true;g[i].grip=1;g[i].index=.7f;g[i].basis.position={i?.385f:-.385f,.661f,.121f};g[i].actuator={0,0,0,1};}
        Pilot now;
        now.nativeHands=now.newStick=true;
        now.update(Pair{},g);
        constexpr Vec ends[4]={{.70637f,-.05481f,-.02075f},{.71688f,-.06928f,-.05938f},{.70973f,-.05628f,-.10118f},{.68927f,-.0412f,-.12172f}}; // two thirds of a phalanx past the last joint
        const float size=bodysize::scale();
        std::printf("%d cm, from where those of 190 cm are:",bodysize::kCm[size_t(k)]);
        for(int d=0;d<4;++d){
            const Vec from=minus(now.fingers[16+3+3*d].at(ends[d]),twistFoot(1));
            const float along=dot(from,twistColumn),wide=std::sqrt(std::max(0.f,dot(from,from)-along*along));
            if(k==int(bodysize::kCm.size())-1) full[d]=wide;
            std::printf(" %.1f",(wide-full[d])*1000);
            REQUIRE(wide-full[d]>-.040f*(1-size)-1e-5f && wide-full[d]<.002f);
        }
        std::puts(" mm");
    }
    return true;
}

bool buttons(){
    GlovePose g;
    float last=0;
    for(int i=0;i<30;++i){
        g.reach(true,true,true,1.f/90); // both: one thumb, on the first
        REQUIRE(g.press[0]>=last && g.press[0]<=1 && g.press[1]==0);
        REQUIRE(g.press[0]-last<.4f);
        last=g.press[0];
    }
    REQUIRE(last==1);
    for(int i=0;i<30;++i){
        g.reach(true,false,true,1.f/90); // over to the second: never the sum of two whole ways
        REQUIRE(g.press[0]+g.press[1]<1.001f);
    }
    REQUIRE(g.press[0]==0 && g.press[1]==1);
    g.reach(true,true,false,5.f); // a long pause is one step, not a jump past the goal
    REQUIRE(g.press[0]<=1 && g.press[1]>=0);
    g.reach(false,true,true,1.f/90);
    REQUIRE(g.press[0]==0 && g.press[1]==0);
    return true;
}

// A damaged file is refused before anything of the graphics device is asked for.
bool files(){
    const auto path=std::filesystem::temp_directory_path()/("ac6-control-stick-"+std::to_string(GetCurrentProcessId())+".ac6mesh");
    const auto refused=[&](std::vector<char> data){
        {std::ofstream f(path,std::ios::binary);f.write(data.data(),std::streamsize(data.size()));}
        StickMount m;
        // Nothing of it stays: half a file must not leave the old stick in the grip of the new one.
        return !m.open(nullptr,path) && !m.ready() && m.held.empty() && m.shader().empty();
    };
    const auto make=[](const char* tag,UINT corners,UINT held,float part,float x,float grip,size_t cut=0){
        std::vector<float> v;
        for(UINT i=0;i<corners;++i) v.insert(v.end(),{x,.6f,.1f,0,1,0,0,0,part});
        for(UINT i=0;i<held;++i) v.insert(v.end(),{0,0,0,0,1,0,0,0,8});
        if(held) v.insert(v.end(),StickMount::moves,grip);
        std::vector<char> d(16+v.size()*4);
        memcpy(d.data(),tag,8);memcpy(d.data()+8,&corners,4);memcpy(d.data()+12,&held,4);
        if(!v.empty()) memcpy(d.data()+16,v.data(),v.size()*4);
        d.resize(d.size()-std::min(cut,d.size()));
        return d;
    };
    StickMount none;
    REQUIRE(!none.open(nullptr,path.parent_path()/"no-such-stick.ac6mesh") && !none.ready() && none.shader().empty());
    bool ok=refused({}) && refused(make("AC6STK02",3,0,3,.3f,0)) && refused(make("AC6STK01",0,0,3,.3f,0)) &&
        refused(make("AC6STK01",4,0,3,.3f,0)) && refused(make("AC6STK01",3,0,5,.3f,0)) && refused(make("AC6STK01",3,0,3,2.f,0)) &&
        refused(make("AC6STK01",3,0,3,std::nanf(""),0)) && refused(make("AC6STK01",3,3,3,.3f,std::nanf(""))) &&
        refused(make("AC6STK01",3,3,3,.3f,9)) && refused(make("AC6STK01",3,3,3,.3f,.1f,40)) &&
        refused(make("AC6STK01",3,3,3,.3f,.1f)); // whole, but without its pictures
    std::error_code gone;
    std::filesystem::remove(path,gone);
    REQUIRE(ok);
    return true;
}
}

int main(int argc,char** argv){
    const int usual=bodysize::step,tallest=int(bodysize::kCm.size())-1;
    for(int k=0;k<=tallest;++k){
        bodysize::step=k;
        if(!hands(argc>1 && k==tallest?argv[1]:nullptr)){std::fprintf(stderr,"a pilot of %d cm\n",bodysize::kCm[size_t(k)]);return 1;}
    }
    const bool lie=around();
    bodysize::step=usual;
    return lie && buttons() && files()?0:1;
}
