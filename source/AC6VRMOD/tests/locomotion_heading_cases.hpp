inline bool headingCases(){
    namespace ai=ac6::actor_identity;
    using namespace ac6::locomotion;
    constexpr ai::Revision stamp{3,35,39678};
    constexpr Step key{stamp.generation,stamp.update,101};
    ai::Actor actors[]={{stamp,101,18,700},{stamp,108,19,700,101,ai::Relation::hostile}};
    ai::Snapshot roster{{stamp,18,101},actors,{}};
    constexpr float rad=std::numbers::pi_v<float>/180;
    auto axis=[](float deg){return Plane{std::sin(deg*rad),std::cos(deg*rad)};};
    auto world=[](Plane local,Plane f){
        return Plane{local.x*f.z+local.z*f.x,local.z*f.z-local.x*f.x};
    };
    auto close=[](Plane a,Plane b){return std::hypot(a.x-b.x,a.z-b.z)<2.e-5f;};
    unsigned total=0;
    for(float yaw:{-179.f,-90.f,0.f,45.f,179.f})
    for(float a:{-179.f,-90.f,0.f,90.f,179.f})
    for(float lx:{-1.f,-.6f,0.f,.6f,1.f}) for(float ly:{-.5f,0.f,.5f})
    for(auto state:{ai::State::released,ai::State::locked,ai::State::unknown}){
        roster.fcs={stamp,101,state==ai::State::locked?108u:0u,state};
        const auto actual=axis(yaw),goal=axis(a);
        const float norm=std::max(1.f,std::hypot(lx,ly));
        const Plane expected=world({lx/norm,ly/norm},goal);
        for(auto basis:{TranslationBasis::world,TranslationBasis::machine}){
            auto plan=planHeading(resolve,stamp,roster,Mode::walking,true,true,{key,lx,ly},
                                  {key,goal.x,goal.z},{key,actual,basis});
            if(!plan || plan->translation!=basis || !close(plan->worldFront,goal))return false;
            const auto travel=basis==TranslationBasis::world?plan->move:world(plan->move,actual);
            if(!close(travel,expected))return false;
            const float difference=std::remainder(a-yaw,360.f);
            if(std::abs(difference)==180.f){
                if(plan->yawError)return false;
            }else if(!plan->yawError || std::abs(*plan->yawError-difference*rad)>1.e-5f)return false;
            ++total;
        }
    }
    for(unsigned i=0;i<12;++i){
        auto current=stamp;
        RootBasis actual{key,{0,1},TranslationBasis::machine};
        Movement move{key,-1,0};
        Aim sight{key,1,0};
        actors[1].controller=19;
        switch(i){
            case 0: actual.translation=TranslationBasis::unknown;break;
            case 1: ++actual.stamp.update;break;
            case 2: ++actual.stamp.actor;break;
            case 3: ++actual.stamp.generation;break;
            case 4: actual.front={};break;
            case 5: actual.front.x=NAN;break;
            case 6: sight.x=NAN;break;
            case 7: actors[1].controller=18;break;
            case 8: ++current.ticket;break;
            case 9: ++sight.stamp.update;break;
        }
        if(planHeading(resolve,current,roster,Mode::walking,i!=10,i!=11,move,sight,actual))return false;
    }
    std::printf("PASS %u world/machine conversions, independent headings, signed wrap, opposite yaw, 12 denials\n",total);
    return total==2250;
}
