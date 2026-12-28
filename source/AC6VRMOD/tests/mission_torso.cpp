// Private test TU. Call only the camera's in-memory handlers on local storage.
// Never call attachCamera(), install hooks, or send fixtures to a running game.
#ifndef AC6VR_SIMULATED_XR
#error Build only for the standalone simulated XR test.
#endif
#include "../src/camera.cpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace ervr {
void* MidHookInstall(void*,MidHookFn,void*){std::abort();}
void MidHookRemove(void*){std::abort();}
void Log(LogLevel,const char*,...){std::abort();}
}
using namespace ac6;
namespace ai=ac6::actor_identity;
#define REQUIRE(c) do{if(!(c))throw std::runtime_error(std::to_string(__LINE__)+" " #c);}while(false)
namespace {
float dist(Vec a,Vec b){auto d=minus(a,b);return std::sqrt(dot(d,d));}
Vec point(Camera m,Vec p){return plus(m.position,m.fromXR({p.x,p.y,-p.z}));}
void read(std::istream& in,Vec& v){ REQUIRE(in>>v.x>>v.y>>v.z); }
void read(std::istream& in,Camera& c){
    for(auto p:{&c.position,&c.right,&c.up,&c.forward}) read(in,*p);
    REQUIRE(c.usable());
}
rig::Joints joints{};
RenderCamera mock{};
XrTime seq=1000000000;
float maxCentre=0,maxIpd=0,maxRef=0,maxAxes=0,maxSeat=0;
int accepted=0,rejected=0,continuous=0,stale=0;
struct Fixture {
    ai::Revision now;
    ai::Actor actors[2];
    ai::Pose pose;
    ai::Snapshot snapshot;
    Fixture(XrTime time,Camera world,uint64_t actor=800,uint64_t generation=17):now{generation,41,time},
        actors{{now,actor,100,8070,actor,ai::Relation::friendly},
               {now,900,200,8070,actor,ai::Relation::hostile}},
        snapshot{{now,100,actor},actors,{},&pose}{
        // Fictional owners, generation, update, ticket, slot proof and rigid
        // shoulders. Only the matrix supplied as world and bind are measured.
        constexpr auto yes=body_adapter::Evidence::verified;
        TorsoStamp k{generation,41,uint64_t(time),actor,8070};
        rig::Palette table{};table.size=128;table.slot={3,8,67,68,71,104};
        pose={{k,joints,table,yes},{k,8,yes,yes,world},
            {k,71,yes,yes,world},{k,104,yes,yes,world}};
    }
};
void setupCamera(Camera game){
    mock.world.rows[0].xyz=game.right;
    mock.world.rows[1].xyz=game.up;
    mock.world.rows[2].xyz=game.forward;
    mock.world.rows[3].xyz=game.position;
    mock.vertical=.82f;
}
Observed simulate(Camera game,bool expectPair=true,bool retainedFov=false){
    setupCamera(game);
    if(retainedFov){REQUIRE(overridden);mock.vertical=lastFov;}
    ervr::MidHookRegs regs{};
    regs.rdi=regs.rax=reinterpret_cast<uint64_t>(&mock);
    auto& pos=regs.xmm[1].f;
    pos[0]=game.position.x;pos[1]=game.position.y;pos[2]=game.position.z;
    ac6::write(&regs,nullptr);
    mock.world.rows[3].xyz={pos[0],pos[1],pos[2]};
    REQUIRE(!AC6VRViewTicketV1());
    ac6::inspect(&regs,nullptr);
    auto obs=consume();
    REQUIRE(obs.writes==1 && obs.reads==1 && bool(obs.drawn)==expectPair && !obs.calibrationSource);
    if(!expectPair){
        REQUIRE(mock.vertical==.82f && obs.fov==.82f && !overridden);
        REQUIRE(dist(obs.base.position,game.position)==0 && dist(obs.base.forward,game.forward)==0);
        REQUIRE(dist(obs.base.right,game.right)==0 && dist(obs.base.up,game.up)==0);
        return obs;
    }
    REQUIRE(dist(obs.drawn->eye[0].camera.position,obs.base.position)<1e-6f);
    return obs;
}
Tracking head(bool lean){
    Tracking tr{};
    tr.time=(seq+=11111111);tr.recenter=!lean;tr.aspect=16.f/9;
    Rot q{0,0,0,1}; Vec shift{};
    if(lean){
        float yaw=.26f,pitch=-.19f;
        q={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
           -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        shift={.061f,.047f,-.035f};
    }
    for(int i=0;i<2;++i){
        tr.eyes[i].pose={q,plus(shift,rotate(q,{i?.032f:-.032f,0,0}))};
        tr.eyes[i].fov=i?XrFovf{-.7418557f,.9502754f,.7591124f,-.9331962f}:
            XrFovf{-.9585233f,.7353254f,.7693077f,-.9250515f};
    }
    return tr;
}
void negative(Camera game,Camera body){
    for(int kind=0;kind<14;++kind){
        missionTorso=kind!=0;
        auto tr=head(false);
        Fixture x(tr.time,body);
        if(kind==1) tr.cinema=true;
        if(kind==2) tr.body=BodySample{};
        if(kind==3) x.snapshot.local.actor=0;
        if(kind==4) x.actors[1].controller=100;
        if(kind==5) x.pose.right.stamp.actor=900;
        if(kind==6) x.pose.left.stamp.update++;
        if(kind==7) x.pose.spine.worldProof=body_adapter::Evidence::hypothesis;
        if(kind==8) x.pose.bind.stamp.generation++;
        if(kind==9) x.snapshot.pose=nullptr;
        if(kind==10) x.pose.spine.stamp.tick--;
        if(kind==11) x.pose.right.flverSlot=11;
        request(tr);
        if(kind==12 || kind==13){
            REQUIRE(submitMissionTorso(x.now,x.snapshot));
            if(kind==12) x.snapshot.local.actor=0;
        }
        REQUIRE(!submitMissionTorso(x.now,x.snapshot));
        auto obs=simulate(game,!missionTorso || tr.cinema);
        if(obs.drawn){
            REQUIRE(!obs.drawn->lining && dist(obs.drawn->eye[0].optical.forward,game.forward)<.0001f);
            REQUIRE(dist(plus(game.position,scale(game.right,-.032f)),obs.drawn->eye[0].camera.position)<.0001f);
        }
        REQUIRE(!submitMissionTorso(x.now,x.snapshot));
        ++rejected;
    }
    auto tr=head(false);Fixture x(tr.time,body);
    request(tr);
    setupCamera(game);mock.vertical=0;
    ervr::MidHookRegs regs{};regs.rdi=reinterpret_cast<uint64_t>(&mock);
    ac6::write(&regs,nullptr);
    REQUIRE(!AC6VRViewTicketV1() && !submitMissionTorso(x.now,x.snapshot));
    consume();++rejected;
}
void test(Camera world,Camera game,Camera expected,const Vec* neutral,bool reset){
    for(bool lean:{false,true}){
        auto tr=head(lean);
        tr.recenter=reset && !lean;
        if(!tr.recenter) ++continuous;
        Fixture x(tr.time,world);
        request(tr);
        REQUIRE(AC6VRViewTicketV1()==uint64_t(tr.time));
        auto old=x.now;--old.ticket;
        REQUIRE(!submitMissionTorso(old,x.snapshot));
        auto resolved=ai::resolve(x.now,x.snapshot);REQUIRE(resolved && resolved->torso);
        REQUIRE(!AC6VRConfirmTorsoV1(&resolved->torso->confirmation));
        REQUIRE(!AC6VRSubmitTorsoV1(&resolved->torso->frame,&joints));
        REQUIRE(submitMissionTorso(x.now,x.snapshot));
        auto obs=simulate(game);
        const auto& p=*obs.drawn;
        REQUIRE(p.sampledTogether(tr.time) && p.lining && mock.vertical==p.verticalFov());
        REQUIRE(dist(p.gameBase.position,game.position)<.00001f);
        REQUIRE(dist(p.gameBase.forward,game.forward)<.00001f);
        auto l=p.eye[0].optical.position,r=p.eye[1].optical.position;
        maxIpd=std::max(maxIpd,std::abs(dist(l,r)-.064f));
        Vec shift=lean?Vec{.061f,.047f,-.035f}:Vec{};
        auto ctr=plus(expected.position,expected.fromXR(shift));
        maxCentre=std::max(maxCentre,dist(scale(plus(l,r),.5f),ctr));
        for(int i=0;i<2;++i){
            auto& e=p.eye[i];
            auto q=tr.eyes[i].pose.orientation;
            auto forward=expected.fromXR(rotate(q,{0,0,-1}));
            auto up=expected.fromXR(rotate(q,{0,1,0}));
            auto pos=plus(expected.position,expected.fromXR(tr.eyes[i].pose.position));
            maxAxes=std::max({maxAxes,dist(forward,e.optical.forward),dist(up,e.optical.up)});
            maxSeat=std::max(maxSeat,dist(e.optical.position,pos));
            if(!lean && neutral)maxRef=std::max(maxRef,dist(e.optical.position,neutral[i]));
            REQUIRE(dist(e.optical.position,e.camera.position)<1e-6f);
        }
        REQUIRE(!submitMissionTorso(x.now,x.snapshot));
        ++accepted;
    }
    // Stop supplying any pose after a valid mount. The previous body must
    // not reappear on a later XR ticket, even for an identical game camera.
    auto gap=head(false);gap.recenter=false;
    request(gap);
    simulate(game,false,true);
    ++stale;
}
#include "torso_continuity_cases.hpp"
}
int main()try{
    unsigned model=0;
    std::ifstream bind("joints.txt");
    REQUIRE(bind>>model && model==8070);
    for(auto p:{&joints.root,&joints.spine,&joints.neck,&joints.head,&joints.left,&joints.right})read(bind,*p);
    auto fit=rig::place(model,joints);REQUIRE(fit);
    setupCamera({});
    ervr::MidHookRegs regs{};regs.rax=reinterpret_cast<uint64_t>(&mock);
    ac6::inspect(&regs,nullptr);consume();
    for(int pid:{59236,57800}){
        int rows=0,upperRows=0;
        std::ifstream in(std::to_string(pid)+".dat");
        unsigned frame,ms,previous=0;
        while(in>>frame>>ms){
            Camera base,game,reference;
            Vec neutral[2];
            read(in,base);read(in,game);read(in,reference);read(in,neutral[0]);read(in,neutral[1]);
            if(!rows) negative(game,base);
            REQUIRE(dist(point(base,fit->eye),reference.position)<.0001f);
            fitProjection=rows%2!=0;
            test(base,game,reference,neutral,previous+1!=frame);
            previous=frame;
            bool upper;REQUIRE(in>>upper);
            if(upper){
                Camera skin;read(in,skin);
                auto expected=skin;expected.position=point(skin,fit->eye);
                test(skin,game,expected,nullptr,false);
                ++upperRows;
            }
            ++rows;
        }
        REQUIRE(rows>0 && upperRows>0 && in.eof());
        std::cout<<pid<<" static/turn/jump b4="<<rows<<" b5_candidate="<<upperRows<<"\n";
    }
    continuityCases(*fit);
    std::cout<<"matched mock pairs="<<accepted<<" negative="<<rejected
             <<" max_ipd_m="<<maxIpd<<" max_centre_m="<<maxCentre<<" max_axis="<<maxAxes
             <<" max_eye_m="<<maxSeat<<" max_logged_eye_m="<<maxRef<<"\n";
    REQUIRE(maxAxes<.0001f && maxCentre<.0001f && maxIpd<.0001f && maxSeat<.0001f && maxRef<.0001f);
    std::cout<<"PASS synthetic owner tokens only, no runtime; without recenter="<<continuous
             <<" missing owner after a mount="<<stale<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
