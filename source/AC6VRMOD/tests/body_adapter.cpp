#include "body_adapter.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
using namespace ac6;
using namespace ac6::body_adapter;
#define CHECK(e) do{if(!(e))throw std::runtime_error(std::to_string(__LINE__)+" " #e);}while(false)
namespace {
constexpr auto yes=Evidence::verified;
constexpr XrTime time0=234567890;
// All owner, palette and transform metadata below are test doubles only.
Input fixture(unsigned model,rig::Joints j,Camera world){
    TorsoStamp k{17,42,time0,83001,model};
    rig::Palette table{};
    table.size=64;
    table.slot={3,23,8,7,19,12};
    return {k,Identity::uniqueLocalMissionActor,{k,j,table,yes},
            {k,23,yes,yes,world},{k,19,yes,yes,world},{k,12,yes,yes,world}};
}
bool near(Vec a,Vec b){
    return dot(minus(a,b),minus(a,b))<1e-9f;
}
BodySample sample(const Input& input){
    BodyFeed feed;
    feed.open(time0);
    CHECK(submit(feed,input));
    auto s=feed.seal();
    CHECK(s && !feed.ticket() && !submit(feed,input));
    CHECK(feed.source(input.local.model).generation==input.local.generation);
    CHECK(feed.source(input.local.model).actor==input.local.actor);
    CHECK(!s->locate(time0+1,1));
    return *s;
}
void test(unsigned model,rig::Joints j){
    auto start=fixture(model,j,Camera{});
    auto rest=rig::place(model,j);
    CHECK(rest);
    auto base=sample(start).locate(time0,1);
    CHECK(base && near(base->position,rest->eye));
    // +90 degrees about Y plus translation, independent analytic reference.
    Camera world{{0,0,-1},{0,1,0},{1,0,0},{16,-2,8}};
    auto point=[](Vec a)->Vec{return {16+a.z,a.y-2,8-a.x};};
    auto rotated=fixture(model,j,world);
    auto packet=prepare(rotated,time0);
    CHECK(packet && near(packet->frame.spine.position,point(j.spine)) &&
          near(packet->frame.neck,point(j.neck)) && near(packet->frame.head,point(j.head)));
    auto seat=sample(rotated).locate(time0,1);
    CHECK(seat && near(seat->position,point(rest->eye)) && near(seat->forward,world.forward));
    Camera tilted{{1,0,0},{0,.8f,.6f},{0,-.6f,.8f},{3,5,-6}};
    auto tiltedSeat=sample(fixture(model,j,tilted)).locate(time0,1);
    const auto e=rest->eye;
    CHECK(tiltedSeat && near(tiltedSeat->position,{3+e.x,5+.8f*e.y-.6f*e.z,-6+.6f*e.y+.8f*e.z}) &&
          near(tiltedSeat->up,tilted.up) && near(tiltedSeat->forward,tilted.forward));
    auto moved=rotated;
    // Different orthonormal orientations about the two shoulder sockets.
    // Each skin transform maps its bind point to a separately displaced socket.
    Camera l{}, r{{0,1,0},{-1,0,0},{0,0,1},{}};
    l.position=minus(plus(point(j.left),{0,0,.025f}),j.left);
    r.position=minus(plus(point(j.right),{0,-.031f,0}),{-j.right.y,j.right.x,j.right.z});
    moved.left.world=l;
    moved.right.world=r;
    auto body=sample(moved);
    auto after=body.locate(time0,1);
    CHECK(after && near(after->position,seat->position) && near(after->right,seat->right) &&
          near(after->up,seat->up) && near(after->forward,seat->forward));
    CHECK(near(body.profile.left,plus(j.left,{-.025f,0,0})));
    CHECK(near(body.profile.right,plus(j.right,{0,-.031f,0})));
    BodyFeed duplicate;
    duplicate.open(time0);
    CHECK(submit(duplicate,moved) && !submit(duplicate,moved) && !duplicate.seal());
    CHECK(!prepare(start,0) && !prepare(start,time0+1));
    for(int i=0;i<20;i++){
        auto bad=rotated;
        switch(i){
        case 0: bad.owner=Identity::synthetic;break;
        case 1: bad.local.actor=0;break;
        case 2: bad.spine.stamp.actor++;break;
        case 3: bad.left.stamp.generation++;break;
        case 4: bad.right.stamp.update++;break;
        case 5: bad.left.stamp.tick++;break;
        case 6: bad.bind.stamp.model++;break;
        case 7: bad.bind.measured=Evidence::hypothesis;break;
        case 8: bad.spine.slotProof=Evidence::hypothesis;break;
        case 9: bad.right.worldProof=Evidence::unknown;break;
        case 10:bad.left.world.reset();break;
        case 11:std::swap(bad.left,bad.right);break;
        case 12:bad.bind.palette.depth[4]=1;break;
        case 13:bad.bind.palette.size=23;break;
        case 14:bad.right.world->position.x=std::numeric_limits<float>::quiet_NaN();break;
        case 15:bad.right.world->right.z=1;break;
        case 16:bad.spine.world->up.y=2;break;
        case 17:bad.left.world->position.y+=2;break;
        case 18:bad.bind.palette.slot[5]=bad.right.flverSlot=bad.left.flverSlot;break;
        case 19:bad.bind.stamp.generation++;break;
        }
        BodyFeed feed;
        feed.open(time0);
        CHECK(!submit(feed,bad) && !feed.seal());
    }
}
void rejectUnresolvedShoulders(rig::Joints j){
    // Recorded FLVER slot numbers only. Actor, bind points and transforms
    // remain synthetic. No live capture, file or external producer required.
    auto ac=fixture(8070,j,{});
    ac.bind.palette.size=242;
    ac.bind.palette.slot={3,8,67,68,71,104};
    ac.spine.flverSlot=8;
    ac.left.flverSlot=71;
    ac.right.flverSlot=104;
    CHECK(sample(ac).model==8070);
    auto reject=[](const Input& bad){
        BodyFeed feed;
        feed.open(time0);
        CHECK(!prepare(bad,time0) && !submit(feed,bad) && !feed.seal());
    };
    // Even a rigid, plausible pair of world transforms cannot identify joints.
    for(bool unresolved:{true,false}){
        auto bad=ac;
        bad.left.flverSlot=11;
        bad.right.flverSlot=13;
        if(unresolved){
            bad.left.slotProof=bad.right.slotProof=Evidence::hypothesis;
            bad.left.worldProof=bad.right.worldProof=Evidence::hypothesis;
        }
        reject(bad);
    }
    // Relabelling the candidates with valid FLVER slots supplies no proof.
    auto bad=ac;
    bad.left.slotProof=bad.right.slotProof=Evidence::hypothesis;
    reject(bad);
    bad=ac;
    bad.left.worldProof=bad.right.worldProof=Evidence::hypothesis;
    reject(bad);
}
}
int main()try{
    rig::Joints j{{0,7,0},{0,8,0},{0,9.6f,-.1f},{0,9.9f,-.2f},
                  {-1.7f,9,-.25f},{1.7f,9,-.25f}};
    test(1010,j);
    rejectUnresolvedShoulders(j);
    std::cout<<"PASS synthetic torso, independent shoulders, ticket checks and FLVER/b5 rejection\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
