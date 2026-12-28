// CPU-only. Optional measured fixture from 35620, no owner or XR assumed.
#include "native_stop.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <vector>
using namespace ac6;
using namespace ac6::actest;
using namespace ac6::trainingview;
#define CHECK(x) do {if(!(x)){std::cerr<<"failed "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
using A=NativeStop::Action;
constexpr float vf=.7853982f;
struct Row {
    unsigned frame{};
    uint64_t ms{};
    int64_t q{};
    turn::Evidence pair{};
    Camera camera{},seat{};
};
static std::vector<Row> read(const char* path){
    std::ifstream in(path);
    Row r;
    std::vector<Row> result;
    while(in>>r.frame>>r.ms>>r.q>>r.pair.sample){
        r.pair.frame=r.frame;
        for(auto p:{&r.pair.player,&r.pair.trainer})
            in>>p->generation>>p->ticket>>p->serial>>p->first>>p->submit;
        for(auto c:{&r.camera,&r.seat})
            for(auto v:{&c->right,&c->up,&c->forward,&c->position})in>>v->x>>v->y>>v->z;
        CHECK(in);
        result.push_back(r);
    }
    CHECK(in.eof() && !result.empty());
    return result;
}
static std::vector<Row> synthetic(){
    std::vector<Row> rows;
    for(unsigned i=1;i<=123;++i){
        const int64_t q=i*100;
        Row r{i,3000+25*i,q,{i,i,{1,2,i,q-99,q-10},{3,4,i,q-50,q-2}},
            {{-1,0,0},{0,.9998477f,-.017452406f},{0,-.017452406f,-.9998477f},{0,12.8f,27.173f}},
            {{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.323f}}};
        if(r.ms>=5200){
            r.seat.forward={1,0,0};r.seat.right={0,0,-1};
            r.camera.position.x=r.seat.position.x=.75f;
        }
        rows.push_back(r);
    }
    return rows;
}
static void run(const std::vector<Row>& rows,int fault=0){
    Trial trial;
    NativeStop watcher;
    Row previous{};
    std::optional<Command> command;
    unsigned begins=0,finishes=0,stop=0;
    for(auto r:rows){
        bool deny=r.ms>=5900;
        if(!trial.finished()){
            NativeReceipt receipt;
            if(command){
                auto taken=command->take(r.ms,r.camera,vf);
                CHECK(command->observeOnly && taken);
                receipt={previous.frame,r.camera,*taken,vf};
            }
            bool turn=r.ms==5200 || r.frame==9971;
            if(turn && fault==2)r.seat.position.x=2.01f,r.camera.position.x=2;
            if(turn && fault==3)receipt={};
            command=trial.update(r.frame,r.ms,r.ms,8070,r.camera,vf,r.seat,
                !(turn && fault==1),false,true,&receipt);
            if(trial.finished()){
                CHECK(turn && !command);
                stop=r.frame;
                if(fault==4)r.pair.trainer.ticket++;
                bool ok=watcher.begin(r.frame,r.ms,r.q,fault==5?3:1,fault==6?0:-1,
                                      trial,previous.pair,previous.q,r.pair);
                if(fault>=1 && fault<=6){CHECK(!ok);return;}
                CHECK(ok);
            }
        }
        if(watcher.observing()){
            if(deny && fault==7)r.pair.player.serial=previous.pair.player.serial;
            if(deny && fault==8)++r.frame;
            if(deny && fault==9)r.camera=r.seat;
            if(deny && fault==10)r.ms=6010;
            if(deny && fault==11)r.pair.trainer.first=previous.q;
            if(deny && fault==12)r.seat.forward={0,0,-1},r.seat.right={-1,0,0};
            auto action=watcher.step(r.frame,r.ms,r.q,r.pair,!(deny && fault==13),r.camera,vf,r.seat);
            if(deny && fault>=7){CHECK(action==A::abort && !watcher.observing());return;}
            CHECK(action!=A::abort);
            if(action==A::begin){++begins;CHECK(r.ms>=5900);}
            if(action==A::finish){
                ++finishes;CHECK(previous.ms>=5900 && previous.frame+1==r.frame);
                std::cout<<"reject "<<stop<<" -> passes "<<previous.frame<<" "<<r.frame<<" "<<r.ms<<"ms\n";
            }
        }
        previous=r;
    }
    CHECK(!fault && trial.finished() && begins==1 && finishes==1 && !watcher.observing());
}
int main(int argc,char** argv){
    const std::string lines="[16840] | INFO  | Garage strafe qpc phase=1 direction=-1 begin=333290245546 end=333291057364 neutral=333291394861 hz=10000000\r\n"
                            "[16840] | INFO  | Garage strafe denied reason=motion-gate check=trial\r\n";
    CHECK(stoppedBoot(lines,16840,333291872159,10000000));
    CHECK(!stoppedBoot(lines,16841,333291872159,10000000));
    CHECK(!stoppedBoot(lines,16840,333291872159,1000000));
    CHECK(!stoppedBoot(lines,16840,333301872159,10000000));
    CHECK(!stoppedBoot(lines+lines,16840,333291872159,10000000));
    CHECK(!stoppedBoot(lines.substr(0,lines.size()-7)+"poll\r\n",16840,333291872159,10000000));
    for(int i=0;i<=13;++i)run(synthetic(),i);
    if(argc==2)run(read(argv[1]));
}
