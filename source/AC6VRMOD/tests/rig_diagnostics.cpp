// Synthetic FLVER and BND4 headers only. No game, hook installation, files or DLL loading.
#include "rig_observer.hpp"
#include "bind_rig_cases.hpp"
#include <algorithm>
#include <cstdarg>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
using namespace ac6::rig;
namespace {
std::string last;
bool logged(const char* reason){return last.find(reason)!=std::string::npos;}
using Data=std::vector<unsigned char>;
void put(Data& d,size_t offset,auto value){std::memcpy(d.data()+offset,&value,sizeof(value));}
}
namespace ervr {
void Log(LogLevel,const char* format,...){
    va_list args;
    va_start(args,format);
    char buffer[1024]{};
    std::vsnprintf(buffer,sizeof(buffer),format,args);
    va_end(args);
    last=buffer;
}
}
#define CHECK(x) do{if(!(x)){std::cerr<<"rig diagnostic line "<<__LINE__<<" "<<#x<<" "<<last<<"\n";return 1;}}while(false)
// Seats on skeletons of our own: round numbers, none of a real core. Every stock core is seated on every one of them.
struct Made { const char* name; Joints j; };
constexpr Joints made(float spine,ac6::Vec neck,ac6::Vec head,ac6::Vec arm){
    return {{0,0,0},{0,spine,0},neck,head,{-arm.x,arm.y,arm.z},arm};
}
constexpr Made shapes[]{
    {"ordinary",        made( .60f,{0,2.20f, .00f},{0,2.50f, .05f},{1.70f,2.00f,-.20f})},
    {"low, far ahead",  made( .80f,{0,1.75f, .65f},{0,1.95f, .75f},{1.55f,1.90f,-.30f})},
    {"tall",            made( .90f,{0,3.00f, .50f},{0,3.60f, .65f},{1.60f,2.30f, .00f})},
    {"wide",            made(1.25f,{0,2.70f, .85f},{0,2.85f, .95f},{2.10f,1.95f, .00f})},
    {"narrow, set back",made( .35f,{0,2.05f,-.35f},{0,2.25f,-.30f},{1.50f,1.80f,-.50f})},
    {"level head",      made( .50f,{0,2.15f,-.05f},{0,2.40f, .02f},{1.80f,2.05f, .10f})},
};
// Where the eye is to be over the root, and how far ahead, when neck and collar leave room: decided by us, docs/core_seats.md.
struct Wanted { unsigned id; float up,ahead; };
constexpr Wanted seats[]{
    {1010,1.23f,.05f},{1011,1.23f,.05f},{1080,1.14f,-.17f},{1400,1.29f,-.01f},{2010,1.20f,-.21f},{3010,.96f,-.25f},
    {4010,1.05f,-.10f},{5010,1.14f,.04f},{6010,1.16f,-.19f},{7010,1.43f,-.22f},{8010,1.30f,0.f},{8020,1.46f,-.12f},
    {8030,1.36f,-.21f},{8031,1.32f,-.26f},{8040,2.05f,.25f},{8060,1.06f,-.27f},{8070,1.42f,0.f}, // 8070: 4 cm ahead of the neck
};
// The joints of the game's own seventeen, if this PC has them: build/game-samples/ac6_core_seats.txt beside or above this
// source, a line for each: the number, six joints relative to BD_Root, the eye. Never in a package.
struct Measured { unsigned id{}; Joints j{}; ac6::Vec eye{}; };
bool gameSample(std::vector<Measured>& cores){
    namespace fs=std::filesystem;
    std::error_code error;
    std::ifstream file;
    for(const fs::path& start:{fs::absolute(fs::path(reinterpret_cast<const char8_t*>(__FILE__)),error),fs::current_path(error)/"here"})
        for(auto d=start.parent_path();!file.is_open();d=d.parent_path()){
            const auto name=d/"build/game-samples/ac6_core_seats.txt";
            if(fs::is_regular_file(name,error)) file.open(name);
            if(d==d.parent_path()) break;
        }
    if(!file.is_open()) return false;
    for(std::string line;std::getline(file,line);){
        if(line.empty() || line[0]=='#') continue;
        std::istringstream in(line);
        Measured m;
        in>>m.id;
        for(auto* p:{&m.j.root,&m.j.spine,&m.j.neck,&m.j.head,&m.j.left,&m.j.right,&m.eye}) in>>p->x>>p->y>>p->z;
        if(!in) m.id=0; // seen by seatCases
        cores.push_back(m);
    }
    return true;
}
#define SEAT(x) do{if(!(x)){std::cerr<<"seat line "<<__LINE__<<" core "<<core<<", "<<where<<" "<<#x<<"\n";return false;}}while(false)
constexpr float rim=1.24f*ac6::CoreCover::collarRadius;
// The head cover's lower rim stays above the front view: the same line as for BD3010 in main(), for all of them. How far.
float overView(const Joints& j,ac6::Vec eye){return j.neck.y-eye.y-.50026f*(j.neck.z-eye.z+rim);}
// The chin of LOADER 4's head part, 28 cm under and 99 cm ahead of the Head joint (both eyes of a mission, 2026-12-23, as
// drawn with ChrCtrl+0x3B0), is above 30 degrees.
bool chinUp(const Joints& j,ac6::Vec eye){
    const auto chin=ac6::plus(ac6::minus(j.head,eye),{0,-.28f,.99f});
    return chin.y>.577f*chin.z;
}
// What holds for a stock core on any skeleton: `eye` is where it was seated.
bool seatOn(unsigned core,const Joints& j,ac6::Vec eye,const char* where){
    auto close=[](ac6::Vec a,ac6::Vec b){auto d=ac6::minus(a,b);return ac6::dot(d,d)<1.e-8f;};
    const auto fit=place(core,j),live=seat(core,j);
    SEAT(fit && live && close(fit->eye,eye) && close(live->eye,eye));
    // The file axes are shared by every joint: the seat moves with them.
    auto moved=j;
    for(auto p:{&moved.root,&moved.spine,&moved.neck,&moved.head,&moved.left,&moved.right}) *p=ac6::plus(*p,{0,5.84f,.016f});
    SEAT(place(core,moved) && close(place(core,moved)->eye,ac6::plus(eye,{0,5.84f,.016f})));
    // The arms stay beside the front view.
    SEAT(overView(j,eye)>0);
    for(auto p:{j.left,j.right}) SEAT(p.z-eye.z<.32f*std::abs(p.x));
    // Every number without a measured seat gets a usable one on this skeleton.
    for(unsigned other:{1410u,1510u,3011u,3310u,4110u,4210u,6110u,8350u,9400u,1u,9999u}){
        const auto s=seat(other,j);
        SEAT(!place(other,j) && s && s->id==other && s->valid() && s->cover().valid());
        SEAT(std::abs(s->eye.z+.20f)<1.e-5f && s->eye.y>=.95f && s->eye.y<=1.201f && overView(j,s->eye)>0);
    }
    SEAT(!seat(0,j) && !seat(10000,j));
    // A stock core whose bones were changed keeps its seat under the neck.
    for(float drop:{.2f,.6f}){
        auto low=j;
        low.neck.y-=drop;low.head.y-=drop;
        const auto s=seat(core,low);
        SEAT(s && s->neck.y-s->eye.y>.55f);
    }
    // Nonsense is still refused.
    auto bad=j;bad.neck.y=.5f;SEAT(!seat(core,bad));
    bad=j;bad.left.x=std::numeric_limits<float>::quiet_NaN();SEAT(!seat(core,bad));
    bad=j;std::swap(bad.left,bad.right);SEAT(!seat(core,bad));
    bad=j;bad.head.z+=2;SEAT(!seat(core,bad));
    return true;
}
bool seatCases(const Joints& compact,bool& real){
    const char* where="";
    unsigned core=0,n=0;
    for(const auto& w:seats){
        core=w.id;++n;
        unsigned full=0;
        for(const auto& s:shapes){
            where=s.name;
            const auto fit=place(w.id,s.j);
            SEAT(fit && std::abs(fit->eye.x)<1.e-6f);
            const auto eye=fit->eye;
            SEAT(std::abs(eye.z-(core==8070?std::max(s.j.neck.z+.04f,-.25f):w.ahead))<1.e-5f);
            // As high as was decided, or as neck (56.5 cm; 8070: 56) and rim allow, and not lower.
            const bool top=std::abs(eye.y-w.up)<1.e-5f;
            const float under=s.j.neck.y-eye.y;
            SEAT(eye.y<w.up+1.e-5f && under>(core==8070?.5599f:.5649f));
            SEAT(top || under<(core==8070?.5601f:.5651f) || overView(s.j,eye)<.0015f);
            full+=top;
            SEAT(seatOn(w.id,s.j,eye,s.name));
            if(&s==&shapes[0] || &s==&shapes[2]) SEAT(chinUp(s.j,eye));
        }
        SEAT(full>=(core==8040?2u:5u)); // 8040 sits so high that only a tall and a wide one have the room
    }
    where="all";core=0;
    SEAT(n==17 && seat(1400,compact) && !place(1400,compact));
    std::vector<Measured> cores;
    real=gameSample(cores);
    where="the skeleton of the game";
    for(const auto& m:cores){
        core=m.id;
        SEAT(core && std::any_of(std::begin(seats),std::end(seats),[&](const Wanted& w){return w.id==m.id;}));
        SEAT(seatOn(m.id,m.j,m.eye,where));
        // But for the three cores whose heads sit low and far ahead.
        SEAT(chinUp(m.j,m.eye) || m.id==3010 || m.id==8020 || m.id==8070);
    }
    SEAT(!real || cores.size()==17);
    return true;
}
#undef SEAT
int main(){
    CHECK(bindRigCases());
    // Rounded root-relative fixture. The short-neck exception must not
    // change the other sixteen models or the standard placement threshold.
    const Joints compact{{0,8,-.07f},{0,8.7965f,-.0707f},{0,9.6055f,.6629f},
                         {0,9.7983f,.7377f},{-1.5316f,9.9147f,-.3626f},{1.5316f,9.9147f,-.3626f}};
    const auto cabin=place(3010,compact);
    CHECK(cabin && cabin->valid() && cabin->cover().valid());
    CHECK(std::abs(cabin->eye.y-8.96f)<1.e-5f && std::abs(cabin->eye.z+.32f)<1.e-5f);
    CHECK(cabin->cover().leftScan && cabin->cover().rightScan);
    CHECK(cabin->neck.y==compact.neck.y && cabin->head.z==compact.head.z &&
          cabin->left.x==compact.left.x && cabin->right.x==compact.right.x);
    CHECK(std::abs(cabin->cover().neck.y-ac6::eyePoint.y-.6455f)<1.e-5f);
    // Include every phase of the monitor shader's collar (abs(uv.y)<=1.24)
    // above the first protected forward row, y=32 of the 512px mount view.
    constexpr float top=.98f*(256-32)/256;
    constexpr float slope=(top-.25f)/(1.f+.25f*top);
    auto offset=ac6::minus(cabin->neck,cabin->eye);
    CHECK(offset.y>slope*(offset.z+1.24f*cabin->cover().radius));
    CHECK(std::abs(cabin->cover().port.z-ac6::eyePoint.z+.0426f)<1.e-5f);
#define AC6_LAYOUT(id,vb,next,indices) if(id!=3010) CHECK(!place(id,compact));
#include "stock_layouts.inc"
#undef AC6_LAYOUT
    for(float h:{1.6044f,1.6066f,1.6099f}){
        auto bad=compact;
        bad.neck.y=bad.root.y+h;
        CHECK(!place(3010,bad));
    }
    auto standard=compact;
    standard.neck.y=standard.root.y+1.61f;
    CHECK(place(1400,standard));
    auto rounded=compact;
    rounded.neck.y+=.0009f;
    CHECK(place(3010,rounded) && !place(1400,rounded));
    for(auto member:{&Joints::spine,&Joints::neck,&Joints::head,&Joints::left,&Joints::right}){
        auto bad=compact;
        (bad.*member).z+=.0011f;
        CHECK(!place(3010,bad));
    }
    // The seat the game skeleton gets is never lost to an unknown core.
    bool real=false;
    CHECK(seatCases(compact,real));
    std::puts(real?"PASS seats on six made-up skeletons and on the seventeen of the game":
              "PASS seats on six made-up skeletons; SKIPPED those of the game, build/game-samples/ac6_core_seats.txt is not here");
    std::puts("PASS BD3010 seat and socket alignment, short rig identity and threshold rejection");
    Issue issue;
    constexpr unsigned nodes=128,mesh=nodes+6*128,faces=mesh+2*48,vb=faces+2*32;
    constexpr unsigned sk=vb+2*32,ext=sk+32,strings=ext+6*16,end=strings+6*32+20;
    Data raw(end);
    std::memcpy(raw.data(),"FLVER\0L\0\x1b\0\x02\0",12);
    put(raw,12,end);put(raw,16,1819904u);put(raw,28,6u);
    for(unsigned i:{32,36,80}) put(raw,i,2u);
    put(raw,faces+8,58290u);put(raw,faces+44,1217504u);
    put(raw,vb+8,44u);put(raw,vb+12,22448u);put(raw,vb+28,229792u);put(raw,vb+40,36u);
    put(raw,sk+2,uint16_t(6));put(raw,sk+8,ext);
    const char16_t* names[]={u"BD_Root",u"Spine1",u"Neck",u"Head",u"L_ArmJoint",u"R_ArmJoint"};
    const ac6::Vec pos[]={{0,7,0},{0,8,0},{0,9.6f,.1f},{0,9.9f,.2f},{1.7f,8,.25f},{-1.7f,8,.25f}};
    for(unsigned i=0;i<6;++i){
        unsigned at=nodes+i*128,name=strings+i*32,row=ext+16*i;
        put(raw,at,pos[i]);put(raw,at+12,name);put(raw,at+28,int16_t(-1));
        put(raw,at+32,ac6::Vec{1,1,1});put(raw,row,int16_t(-1));put(raw,row+8,i);
        std::memcpy(raw.data()+name,names[i],std::char_traits<char16_t>::length(names[i])*2);
    }
    CHECK(geometryNumber(raw,&issue)==1400 && std::string_view(issue.reason)=="ok");
    CHECK(!read(raw,false,nullptr,&issue) && std::string_view(issue.reason)=="payload");
    for(size_t n=0;n<raw.size();++n){
        auto f=detail::Bytes(raw.data(),n);
        CHECK(!geometryNumber(f,&issue) && !read(f,true,nullptr,&issue));
    }
    inspectModel(detail::Bytes(raw).first(end-1),0);
    CHECK(!used && logged("hint=1400") && logged("layout=short-header") && logged("reason=no-identity"));
    inspectModel(raw,1010);
    CHECK(!used && logged("reason=identity-conflict"));
    for(auto pair:{std::pair{sk+2,"row-count"}, {sk+8,"row-bounds"}, {strings+32,"missing-joint"},
                   {nodes+12,"name-bounds"}, {nodes+28,"parent-cycle"}, {ext+16+8,"row-index"}}){
        auto bad=raw;
        put(bad,pair.first,0u);
        inspectModel(bad,0);
        CHECK(!used && logged(pair.second));
    }
    auto invalid=raw;
    invalid[mesh]=1;
    put(invalid,mesh+20,2u);put(invalid,mesh+28,end-20);
    put(invalid,mesh+32,1u);put(invalid,mesh+36,end-12);
    put(invalid,mesh+40,1u);put(invalid,mesh+44,end-8);
    inspectModel(invalid,0);
    CHECK(!used && logged("reason=palette-duplicate") && logged("jointsOnly=1"));
    put(invalid,mesh,0u);put(invalid,vb+40,44u);
    inspectModel(invalid,0);
    CHECK(!used && logged("layout=stream-strides"));
    Data binder(160+end);
    std::memcpy(binder.data(),"BND4",4);
    put(binder,12,1u);put(binder,32,uint64_t(36));put(binder,72,uint64_t(end));
    put(binder,80,uint64_t(end));put(binder,88,160u);put(binder,92,200u);
    put(binder,96,104u);std::memcpy(binder.data()+104,u"bd_m_1400.flver",32);
    std::memcpy(binder.data()+160,raw.data(),end);
    CHECK(modelNumber(binder,&issue)==1400);
    observe(detail::Bytes(binder).first(168));
    CHECK(!used && logged("reason=no-header"));
    observe(binder);
    CHECK(used==1 && logged("reason=ok") && fitted(1400));
    inspectModel(raw,0);
    CHECK(used==1);
    put(raw,nodes+128+4,8.1f);
    inspectModel(raw,0);
    CHECK(used==2 && logged("duplicate-rig") && !fitted(1400));
    reportActivity();
    CHECK(logged("BD activity") && logged("accepted=2"));
    // Simulate completed outputs. The stream may have an unrelated prefix
    // or a different asset before the stock header. No access outside it.
    original=[](const void*,int64_t,void*,int64_t capacity,int,int,int,void*,int64_t,
                void*,void*,void*,int64_t,int){return capacity;};
    auto feed=[&](const Data& bytes,int phase=3){
        Data copy=bytes;
        auto size=static_cast<int64_t>(copy.size());
        auto result=completed(nullptr,0,copy.data(),size,0,0,0,nullptr,0,nullptr,nullptr,nullptr,0,phase);
        return result==size && copy==bytes;
    };
    for(unsigned off:{1760u,45664u,65536u,88016u,167929u,262144u-end}){
        Data block(262144);
        used=0;
        std::memcpy(block.data()+off,raw.data(),end);
        inspectStreams=false;
        CHECK(feed(block) && used==(off<65536?1u:0u));
        used=0;
        inspectStreams=true;
        CHECK(feed(block,1) && !used);
        CHECK(feed(block) && used==1 && fitted(1400));
    }
    used=0;
    Data block(262144);
    std::memcpy(block.data()+1760,raw.data(),12);
    std::memcpy(block.data()+65536,raw.data(),end);
    CHECK(feed(block) && used==1 && fitted(1400));
    used=0;
    std::fill(block.begin(),block.end(),uint8_t{});
    std::memcpy(block.data()+block.size()-end+1,raw.data(),end-1);
    CHECK(feed(block) && !used);
    Data oversize(262144+end);
    std::memcpy(oversize.data()+262144,raw.data(),end);
    CHECK(feed(oversize) && !used);
    std::memcpy(oversize.data()+262144-end+1,raw.data(),end);
    CHECK(feed(oversize) && !used);
    Data crowded(262144);
    for(size_t i=0;i<9;++i) std::memcpy(crowded.data()+i*4096,raw.data(),end);
    CHECK(feed(crowded) && !used);
    for(size_t size=0;size<=160;++size){
        Data small(size,'F');
        observeStream(small);
        CHECK(!used);
    }
    std::puts("PASS bounded flat stream, misaligned and long prefixes, unrelated lead header and partial model");
    std::puts("PASS rig diagnostics: header bounds, identity, geometry, joints, palette, duplicate rejection");
}
