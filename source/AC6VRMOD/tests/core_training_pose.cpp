// Independent CPU fixture. No game, device or graphics queue is invoked.
// Optional stdin: six same-session joint triples, then rows of frame number
// and reconstructed b4 right, up, forward, position (four XYZ triples).
#include "core_draw_log.hpp"
#include "core_test_seat.hpp"
#include "core_look.hpp"
#include <iomanip>
#include <iostream>
#include <stdexcept>
using namespace ac6;
using namespace ac6::corelog;
#define CHECK(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
constexpr unsigned model=8070;
constexpr uint64_t vb=64;
static_assert(!corepose::Candidate::ownerKnown && !corepose::Candidate::articulated);
static_assert(Limits{}.unitsPerMetre==1.f);

// Identity tokens only. The functions under test never dereference q.
int token[2];
auto q=reinterpret_cast<api::command_queue*>(&token[0]);
auto other=reinterpret_cast<api::command_queue*>(&token[1]);
void upload(unsigned id){
    State p;
    p.copyCount=1;
    auto cloud=std::make_shared<corepoints::Cloud>();
    cloud->model=id;
    p.transfers.push_back({{},{vb,1753344,0,1},1753344,0,{},cloud});
    copyReserved+=p.transfers.capacity();
    trainingTransfers(p);
}
void draw(uint64_t frame,const Camera& world,bool primary=true,uint64_t buffer=vb,
          unsigned instances=1,bool follower=true){
    State p;
    p.poseStamp=frame;
    Draw d{};
    d.vb[0]={buffer,303728,44};
    d.ib={buffer,0,2};
    d.instances=instances;
    d.count=82758;
    d.probe.world=world;
    d.probe.skinPass=primary;
    p.draws.push_back(d);
    if(follower){
        d.vb[0]={buffer,1665808,36};
        d.first=832656;d.count=240;d.probe={};
        p.draws.push_back(d);
    }
    reserved+=p.draws.capacity();
    trainingDraws(&p);
}
void verify(const corepose::Candidate& c,uint64_t k){
    CHECK(c.frame==k && c.model==model && c.spine.usable());
    auto fit=rig::place(c.model,c.bind);
    CHECK(fit);
    auto seat=fit->mounted(c.model,c.spine,Limits{}.unitsPerMetre);
    CHECK(seat);
    auto close=[](Vec a,Vec b){auto d=minus(a,b);return dot(d,d)<1.e-6f;};
    CHECK(close(seat->position,c.eye));
    auto relative=[&](Vec v){
        auto a=minus(v,c.spine.position);
        return plus(fit->spine,{dot(a,c.spine.right),dot(a,c.spine.up),dot(a,c.spine.forward)});
    };
    CHECK(close(relative(c.eye),fit->eye) && close(relative(c.neck),c.bind.neck));
    CHECK(close(relative(c.head),c.bind.head) && close(relative(c.left),c.bind.left));
    CHECK(close(relative(c.right),c.bind.right));
}
void test(){
    const rig::Joints bind{{0,6,0},{0,6.2f,0},{0,8,.1f},{0,8.2f,.1f},
                           {-1.5f,7.9f,.2f},{1.5f,7.9f,.2f}};
    rig::seen[0]={model,bind,true,{}};
    rig::used=1;
    Camera m{{0,0,1},{0,1,0},{-1,0,0},{3,12,9}};
    CHECK(!trainingPose(q,1,true));
    draw(2,m);
    CHECK(!trainingPose(q,2,true)); // no upload
    upload(model);
    draw(3,m,false);draw(3,m);draw(3,m,false);
    auto c=trainingPose(q,3,true);
    CHECK(c);
    verify(*c,3);
    CHECK(c->spine.position.y==18.2f && c->spine.forward.x==1);
    CHECK(c->left.z>c->right.z && c->neck.x==3.1f);
    CHECK(!trainingPose(q,4,true)); // no hold
    draw(4,m);
    CHECK(!trainingPose(q,5,true)); // replayed list
    draw(6,m);draw(6,m);
    CHECK(!trainingPose(q,6,true)); // same model, even if coincident
    draw(7,m);draw(7,m,false,vb+1);
    CHECK(!trainingPose(q,7,true));
    draw(8,m);auto second=m;second.position.y+=1;
    draw(8,second,false);
    CHECK(!trainingPose(q,8,true));
    draw(9,m,true,vb,2);
    CHECK(!trainingPose(q,9,true));
    draw(10,m,true,vb,1,false);
    CHECK(!trainingPose(q,10,true));
    draw(11,m,false);
    CHECK(!trainingPose(q,11,true));
    draw(12,m);upload(model);
    CHECK(!trainingPose(q,12,true)); // destination replaced
    upload(1010);draw(13,m);
    CHECK(!trainingPose(q,13,true));
    upload(model);
    rig::seen[1]=rig::seen[0];rig::used=2;
    draw(14,m);
    CHECK(!trainingPose(q,14,true));
    rig::used=1;rig::seen[0].id=1010;draw(15,m);
    CHECK(!trainingPose(q,15,true));
    rig::seen[0].id=model;draw(16,m);
    CHECK(!trainingPose(q,16,false));
    draw(17,m);
    CHECK(!trainingPose(q,17,true));
    draw(18,m);
    CHECK(!trainingPose(other,18,true));
    draw(19,m);
    CHECK(!trainingPose(other,20,true));
    auto wrong=m;wrong.right=wrong.forward;
    draw(21,wrong);
    CHECK(!trainingPose(other,21,true));
    draw(22,m);trainingDraws(nullptr);
    CHECK(!trainingPose(other,22,true));
    enabled=false; // bounded mesh CSV stopped, training remains independent
    draw(23,m);
    CHECK(trainingPose(other,23,true));
    releaseQueue(other);
    CHECK(!trainingPose(other,24,true));
    CHECK(!trainingPose(other,25,false));
    CHECK(!reserved && !copyReserved);
    std::cout<<"Synthetic training gate, rigid seat and rejection cases OK\n";
}
void replay(){
    rig::Joints j{};
    for(auto p:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right})
        CHECK(std::cin>>p->x>>p->y>>p->z);
    CHECK(rig::place(model,j));
    rig::seen[0]={model,j,true,{}};rig::used=1;
    upload(model);
    unsigned n=0;
    uint64_t k=0,previous=0;
    std::cout<<std::setprecision(9);
    while(std::cin>>k){
        CHECK(k>previous && k>=2);
        Camera m{};
        for(auto p:{&m.right,&m.up,&m.forward,&m.position}) CHECK(std::cin>>p->x>>p->y>>p->z);
        if(!previous || k!=previous+1) CHECK(!trainingPose(q,k-1,true));
        // Four material passes, one simulated skin G-buffer pass.
        for(unsigned i=0;i<4;++i) draw(k,m,i==1);
        auto c=trainingPose(q,k,true);
        CHECK(c);
        verify(*c,k);
        std::cout<<k;
        for(Vec v:{c->eye,c->spine.position,c->neck,c->head,c->left,c->right})
            std::cout<<" "<<v.x<<" "<<v.y<<" "<<v.z;
        std::cout<<"\n";
        ++n;previous=k;
    }
    CHECK(std::cin.eof() && n);
}
// AC TEST with the core hidden: its draws are gone, the seat must go on, and
// only on the evidence of the frames before.
void carriesTheSeatWhileTheCoreIsHidden(){
    using coretest::Actor;
    using coretest::SeatPose;
    auto actorAt=[](float yaw,Vec p){
        const float s=std::sin(yaw),c=std::cos(yaw);
        return Actor{0x1000,{{c,0,-s},{0,1,0},{s,0,c},p}};
    };
    // The seat sits at a fixed place on the actor: 7.26 m up, .16 m ahead.
    auto drawnAt=[](const Actor& a,uint64_t frame){
        corepose::Candidate c;
        c.frame=frame;c.model=model;
        c.spine={scale(a.axes.right,-1),a.axes.up,scale(a.axes.forward,-1),plus(a.axes.position,{0,6,0})};
        c.eye=plus(a.axes.position,plus(scale(a.axes.up,7.26f),scale(a.axes.forward,.16f)));
        c.neck=c.head=c.left=c.right=c.eye;
        return c;
    };
    auto close=[](Vec a,Vec b,float e){auto d=minus(a,b);return dot(d,d)<e*e;};
    auto learn=[&](SeatPose& s,unsigned frames,uint64_t& k){
        for(unsigned i=0;i<frames;++i){
            ++k;
            const auto a=actorAt(.01f*float(k),{.3f*float(k),0,1});
            const auto d=drawnAt(a,k);
            const auto r=s.next(d,a,k,false);
            CHECK(r && r->frame==k && close(r->eye,d.eye,1.e-6f));
        }
    };
    uint64_t k=0;
    SeatPose s;
    learn(s,SeatPose::kAgree+1,k); // The first frame has nothing to compare with.
    CHECK(s.agreement()==SeatPose::kAgree);
    // Not hidden: a missing draw stays missing.
    CHECK(!s.next({},actorAt(.01f*float(k),{.3f*float(k),0,1}),k+1,false));
    // Hidden for five seconds of moving and turning: exact, no drift.
    for(unsigned i=0;i<300;++i){
        ++k;
        const auto a=actorAt(.01f*float(k),{.3f*float(k),0,1});
        const auto r=s.next({},a,k,true);
        const auto want=drawnAt(a,k);
        CHECK(r && r->frame==k && r->model==model && r->spine.usable());
        CHECK(close(r->eye,want.eye,.001f) && close(r->spine.position,want.spine.position,.001f));
        CHECK(close(r->spine.forward,want.spine.forward,.001f));
    }
    CHECK(s.carried()==300);
    CHECK(!s.next({},std::nullopt,k+1,true)); // unreadable actor
    auto other_=actorAt(0,{});other_.player=0x2000;
    CHECK(!s.next({},other_,k+1,true));       // another player object

    // Too few agreeing frames, or a drawn pose memory did not predict.
    SeatPose few;k=0;
    learn(few,SeatPose::kAgree,k);
    CHECK(!few.next({},actorAt(.01f*float(k),{.3f*float(k),0,1}),k+1,true));
    SeatPose off;k=0;
    learn(off,SeatPose::kAgree+1,k);
    ++k;
    const auto a=actorAt(.01f*float(k),{.3f*float(k),0,1});
    auto shifted=drawnAt(a,k);shifted.eye.x+=.2f;
    CHECK(off.next(shifted,a,k,false) && off.agreement()==0);
    CHECK(!off.next({},a,k+1,true));
    SeatPose blind;k=0;
    learn(blind,SeatPose::kAgree+1,k);
    CHECK(blind.next(drawnAt(a,k),std::nullopt,k,false) && blind.agreement()==0);

    CHECK(coretest::hidden("hidden") && coretest::hidden("held") && coretest::hidden("reasserted"));
    for(auto n:{"idle","restored","released","yielded","foreign","unresolved","unsupported","refused"})
        CHECK(!coretest::hidden(n));
    CHECK(!coretest::hidden(nullptr));
}
}
// AC6VR_TEST_SEAT_LOOK: yaw is to the right, pitch is up, the headset and the
// training seat turn alike, and each garage direction is photographed once.
bool looksInFixedDirections(){
    using namespace ac6;
    const auto near3=[](Vec a,Vec b){ const Vec d=minus(a,b); return dot(d,d)<1e-8f; };
    const Camera c;
    bool ok=near3(corelook::turned(c,{90,0}).forward,{1,0,0}) && near3(corelook::turned(c,{-90,0}).forward,{-1,0,0}) &&
            near3(corelook::turned(c,{0,90}).forward,{0,1,0}) && near3(corelook::turned(c,{0,-90}).forward,{0,-1,0}) &&
            near3(corelook::turned(c,{90,30}).forward,{.8660254f,.5f,0});
    for(auto l:corelook::kLooks){
        const auto t=corelook::turned(c,l);
        ok=ok && t.usable() && t.up.y>0 && std::abs(t.right.y)<1e-5f && near3(t.position,c.position);
    }
    // Two runs of 6 previews (numbers 4 to 9 before them) show all directions.
    bool shown[12]{};
    for(unsigned m=1;m<=2;++m) for(unsigned n=4;n<10;++n)
        for(unsigned i=0;i<12;++i) if(corelook::after(m,n).yaw==corelook::kLooks[i].yaw &&
                                      corelook::after(m,n).pitch==corelook::kLooks[i].pitch) shown[i]=true;
    for(bool s:shown) ok=ok && s;
    ok=ok && corelook::after(3,7).yaw==0 && corelook::after(3,7).pitch==0;
    // Any four previews in a row show both booster halves, behind and above.
    for(unsigned n=0;n<9;++n) for(auto l:corelook::kRear){
        bool seen=false;
        for(unsigned i=n;i<n+4;++i) seen=seen || (corelook::after(4,i).yaw==l.yaw && corelook::after(4,i).pitch==l.pitch);
        ok=ok && seen && corelook::turned(c,l).usable();
    }
    // AC6VR_TEST_SEAT_STANDS: 12 pictures, no two alike, the first three from the seat.
    for(unsigned n=0;n<12;++n){
        const auto p=corelook::stand(n);
        ok=ok && corelook::turned(c,p.look).usable() && dot(p.eyes,p.eyes)<.05f && (n<3)==(dot(p.eyes,p.eyes)==0);
        for(unsigned i=0;i<n;++i){
            const auto q=corelook::stand(i);
            ok=ok && !(near3(p.eyes,q.eyes) && p.look.yaw==q.look.yaw && p.look.pitch==q.look.pitch);
        }
    }
    // The trial sees its own seat for the written view and nothing else.
    corelook::Substitute sub;
    Camera low;low.position={0,7.26f,27};
    Camera high=corelook::turned(low,{70,10});high.position.y=9.41f;
    ok=ok && near3(sub.seen(high).position,high.position);      // nothing written yet
    ok=ok && near3(sub.put(low,high).forward,high.forward);
    ok=ok && near3(sub.seen(high).position,low.position) && near3(sub.seen(high).forward,low.forward);
    Camera native=high;native.position.z-=.5f;
    ok=ok && near3(sub.seen(native).position,native.position);  // the game's own camera stays as it is
    native=high;native.forward=low.forward;
    ok=ok && near3(sub.seen(native).position,native.position);
    constexpr corelook::Hold hold{240,780};
    unsigned shots=0;
    for(unsigned f=0;f<800;++f) if(hold.photograph(f)){
        // the direction was asked for well before the photograph
        ok=ok && hold.index(f)==shots && hold.index(f-30)==shots;
        ++shots;
    }
    return ok && shots==corelook::kLooks.size();
}
int main(int argc,char** argv){
    try{
        if(argc==2 && std::string_view(argv[1])=="--replay") replay();
        else {
            test();carriesTheSeatWhileTheCoreIsHidden();
            if(!looksInFixedDirections()) throw std::runtime_error("seat look directions");
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
    return 0;
}
