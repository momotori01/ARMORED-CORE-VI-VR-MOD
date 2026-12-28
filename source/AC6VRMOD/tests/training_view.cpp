#include "training_view.hpp"
#include <cassert>
#include <limits>
using namespace ac6;
int main(){
    Camera game{{-1,0,0},{0,.999848f,-.0174524f},{0,-.0174524f,-.999848f},{0,12.8f,27.1725f}};
    Camera seat{{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.323f}};
    constexpr float fov=.7853982f;
    using namespace trainingview;
    auto primed=[&](){
        Trial t;
        for(int i=0;i<32;++i) assert(!t.update(100+i,3000+i*30,3000+i*30,8070,game,fov,seat,true,false));
        return t;
    };
    auto t=primed();
    {
        // A fresh Present (93 ms since the previous clock) does not renew
        // the 80 ms one-shot command. The next native read closes the trial.
        auto check=primed();
        auto cmd=check.update(132,4010,4010,8070,game,fov,seat,true,false);
        assert(cmd && !cmd->movingUntil && cmd->lowNativeZ);
        auto edge=*cmd,late=*cmd;
        assert(edge.take(4090,game,fov) && !edge.take(4090,game,fov));
        assert(!late.take(4091,game,fov) && !cmd->take(4103,game,fov));
        assert(!check.update(133,4103,4103,8070,game,fov,seat,true,false));
        assert(check.finished());
    }
    {
        Trial delayed;
        for(int i=0;i<16;++i)
            assert(!delayed.update(200+i,2600+i*20,2600+i*20,8070,game,fov,seat,true,false,true));
        for(int i=0;i<31;++i)
            assert(!delayed.update(216+i,3100+i*40,3100+i*40,8070,game,fov,seat,true,false,true));
        assert(delayed.update(247,4340,4340,8070,game,fov,seat,true,false,true));
        assert(!delayed.update(248,4500,4500,8070,seat,fov,seat,true,true,true) && delayed.finished());
    }
    auto c=t.update(132,4000,4000,8070,game,fov,seat,true,false);
    assert(c && c->sourceFrame==132);
    auto stale=*c,bad=*c,future=*c;
    assert(!stale.take(4081,game,fov) && !bad.take(4010,seat,fov) && !future.take(3999,game,fov));
    assert(c->take(4010,game,fov) && !c->take(4010,game,fov));
    for(int i=1;i<125;++i) assert(t.update(132+i,4000+i*40,4000+i*40,8070,seat,fov,seat,true,true));
    assert(!t.update(257,9000,9000,8070,seat,fov,seat,true,true) && t.finished());
    for(int i=0;i<7;++i){
        auto r=primed(); auto p=seat;
        if(i==0)p.position.x=.4f;
        if(i==1)p.up.x=std::numeric_limits<float>::quiet_NaN();
        assert(!r.update(i==2?133:132,i==3?4200:4000,4000,i==4?1010:8070,game,
                         i==5?1.f:fov,p,i!=6,false) && r.finished());
    }
    // Movement may start only after static acquisition. Preserve the supplied yaw.
    Camera side{{0,0,-1},{0,1,0},{1,0,0},{.50f,7.260576f,.01f}};
    Camera partial{{-.8f,0,-.6f},{0,1,0},{.6f,0,-.8f},{.05f,7.260576f,.21f}};
    auto early=primed();
    assert(!early.update(132,4000,4000,8070,game,fov,partial,true,false,true));
    auto moving=primed();
    auto first=moving.update(132,4000,4000,8070,game,fov,seat,true,false,true);
    assert(first && first->take(4010,game,fov));
    for(int i=0;i<11;++i){
        auto cut=moving;
        auto view=seat,body=partial;
        if(i==0) body.position.x=4;
        if(i==1) body.position.y+=.2f;
        if(i==2) body.position.z=2;
        if(i==3) body.up.y=std::numeric_limits<float>::quiet_NaN();
        if(i==4) view.position.x+=.01f;
        if(i==5) body=side; // instantaneous 90 degree cut
        assert(!cut.update(i==6?134:133,4030,4030,i==7?1010:8070,view,
            i==8?1.f:fov,body,i!=9,i!=10,true) && cut.finished());
        assert(!cut.update(134,4050,4050,8070,game,fov,seat,true,false,true));
    }
    auto cmd=moving.update(133,4030,4030,8070,seat,fov,partial,true,true,true);
    assert(cmd && cmd->take(4040,game,fov));
    auto end=moving.update(134,4060,4060,8070,partial,fov,side,true,true,true);
    assert(end && end->movingUntil==9000 && end->sourceFrame==134);
    auto original=game;
    original.position.x=.45f;
    auto far=*end,wrong=*end,stalled=*end,late=*end;
    auto mounted=end->take(4070,original,fov);
    assert(mounted && matches(*mounted,side) && !end->take(4071,original,fov));
    original.position.x=5;
    assert(!far.take(4070,original,fov) && !far.take(4071,game,fov));
    assert(!wrong.take(4070,side,fov) && !stalled.take(4141,game,fov));
    late.issued=8990;
    assert(!late.take(9000,game,fov));
    assert(!moving.update(135,9000,9000,8070,side,fov,side,true,true,true));
    assert(moving.finished());
    for(float sideX:{-28.f,28.f}){
        auto boundary=seat;
        boundary.position.x=sideX;
        assert(groundSeat(boundary));
        boundary.position.x*=1.001f;
        assert(!groundSeat(boundary));
    }
}
