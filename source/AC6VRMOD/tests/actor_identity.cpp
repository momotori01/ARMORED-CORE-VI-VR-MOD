#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "actor_identity.hpp"
#include "marker_sources.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace ac6;
using namespace ac6::actor_identity;

#define CHECK(e) do{if(!(e))throw std::runtime_error(std::to_string(__LINE__)+" " #e);}while(false)
namespace {
// Synthetic records only. All three machines have the same core.
constexpr Revision now{5,20,12345};
constexpr Id local=87111,decoyActor=87112,enemy=87113,controller=55001;
struct Fixture {
    Actor rows[3]{{now,decoyActor,0,8070,local,Relation::hostile},
                  {now,local,controller,8070},
                  {now,enemy,0,8070,local,Relation::hostile}};
    Pose pose{};
    Snapshot view{{now,controller,local},rows,{now,local,enemy,State::locked},&pose};
    Fixture(){
        TorsoStamp stamp{now.generation,now.update,Id(now.ticket),local,8070};
        rig::Joints j{{0,7,0},{0,8,0},{0,9.6f,-.1f},{0,9.9f,-.2f},
                      {-1.7f,9,-.25f},{1.7f,9,-.25f}};
        rig::Palette table{};
        table.size=110;
        table.slot={3,8,67,68,71,104};
        constexpr auto yes=body_adapter::Evidence::verified;
        Camera world{{0,0,-1},{0,1,0},{1,0,0},{16,-2,8}};
        pose={{stamp,j,table,yes},{stamp,8,yes,yes,world},
              {stamp,71,yes,yes,world},{stamp,104,yes,yes,world}};
    }
    Fixture(const Fixture&)=delete;
};
constexpr MarkerKey original{{now.ticket,now.generation,now.update},27,enemy,MarkerKind::enemyLock};
void run(){
    Fixture x;
    auto get=[&]{return resolve(now,x.view);};
    auto r=get();
    CHECK(r && r->local.actor==local && r->enemy==enemy && r->torso);
    auto p=r->torso->frame.spine.position;
    CHECK(p.x==16 && p.y==6 && p.z==8);
    MarkerKey key=original;
    CHECK(r->acceptsLock(key));
    key.target=decoyActor;CHECK(!r->acceptsLock(key));
    key=original;key.kind=MarkerKind::sight;CHECK(!r->acceptsLock(key));
    key=original;++key.stamp.update;CHECK(!r->acceptsLock(key));
    key=original;++key.stamp.generation;CHECK(!r->acceptsLock(key));
    key=original;++key.stamp.time;CHECK(!r->acceptsLock(key));
    key=original;key.element=0;CHECK(!r->acceptsLock(key));
    std::swap(x.rows[0],x.rows[2]);
    CHECK(get()->enemy==enemy);
    x.view.fcs.target=decoyActor;
    CHECK(get()->enemy==decoyActor && !get()->acceptsLock(original));
    x.view.fcs={now,local,0,State::released};
    CHECK(get()->lock==State::released && !get()->enemy && get()->torso);
    x.view.fcs={};
    CHECK(get()->lock==State::unknown && !get()->enemy && get()->torso);
    x.view.pose=nullptr;
    CHECK(get() && !get()->torso);
    CHECK(!resolve({6,20,12345},x.view) && !resolve({5,21,12345},x.view) &&
          !resolve({5,20,12346},x.view) && !resolve({},x.view));
    auto reject=[](auto edit){
        Fixture a;edit(a);CHECK(!resolve(now,a.view));
    };
    reject([](Fixture& a){a.rows[0].controller=controller;});
    reject([](Fixture& a){a.rows[1].controller=0;});
    reject([](Fixture& a){a.rows[2]=a.rows[1];});
    reject([](Fixture& a){a.view.local.actor=decoyActor;});
    reject([](Fixture& a){a.view.local.controller=UINT64_MAX;});
    reject([](Fixture& a){a.view.actors={};});
    reject([](Fixture& a){++a.rows[2].revision.generation;});
    auto noLock=[](auto edit){
        Fixture a;edit(a);auto v=resolve(now,a.view);
        CHECK(v && !v->enemy && v->lock==State::unknown && v->torso);
    };
    noLock([](Fixture& a){a.view.fcs.target=local;});
    noLock([](Fixture& a){a.view.fcs.target=0;});
    noLock([](Fixture& a){a.view.fcs.target=123;});
    noLock([](Fixture& a){a.view.fcs.source=decoyActor;});
    noLock([](Fixture& a){a.rows[2].relation=Relation::friendly;});
    noLock([](Fixture& a){a.rows[2].relation=Relation::unknown;});
    noLock([](Fixture& a){a.rows[2].relativeTo=decoyActor;});
    noLock([](Fixture& a){a.rows[0]=a.rows[2];});
    noLock([](Fixture& a){--a.view.fcs.revision.update;});
    noLock([](Fixture& a){a.view.fcs.state=State::released;});
    auto noBody=[](auto edit){
        Fixture a;edit(a);auto v=resolve(now,a.view);
        CHECK(v && v->enemy==enemy && !v->torso);
    };
    noBody([](Fixture& a){a.view.pose=nullptr;});
    noBody([](Fixture& a){a.pose.spine.stamp.actor=enemy;});
    noBody([](Fixture& a){--a.pose.left.stamp.update;});
    noBody([](Fixture& a){++a.pose.right.stamp.generation;});
    noBody([](Fixture& a){a.pose.left.flverSlot=11;});
    noBody([](Fixture& a){a.pose.right.world->position.x+=3;});
    noBody([](Fixture& a){a.pose.spine.worldProof=body_adapter::Evidence::hypothesis;});
}
}
int main()try{
    run();
    std::cout<<"PASS synthetic ownership, lock selection, marker keys and torso isolation\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
