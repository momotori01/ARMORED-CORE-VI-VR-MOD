// Synthetic b4 poses only. Optional second argument replays measured
// PID35064 draw topology with synthetic transforms, never live addresses.
#include "core_draw_log.hpp"
#include <iostream>
#include <sstream>
#include <set>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
using corelog::Draw;
Draw draw(unsigned level,bool other,unsigned frame=42){
    auto& l=coreactors::levels[level];
    Draw d{};
    unsigned buffer=level?83:61;
    d.vb[0]={buffer,other?l.otherOffset:l.mainOffset,other?36u:44u};
    d.ib={buffer,0,2};d.instances=1;
    d.first=other?l.otherFirst:l.first;d.count=other?l.otherCount:l.count;
    auto& p=d.actor;p=std::make_shared<coreactors::Pass>();
    p->model=l.model;p->frame=frame;p->ticket=buffer+1;
    if(!other){p->world.emplace();p->world->position={float(buffer),2,3};}
    return d;
}
auto current=[](uint64_t generation,uint64_t ticket,unsigned model){
    return ticket==generation+1 && (model==1010?generation==83:generation==61);
};
int main(int argc,char** argv){
    try{
        CHECK(argc==2 || argc==3);
        auto dir=std::filesystem::path(argv[1]);
        std::filesystem::create_directories(dir);
        CHECK(!std::filesystem::exists(dir/"core-actors.tsv"));
        for(unsigned level:{1,2,3}) for(unsigned bad=0;bad<9;++bad){
            coreactors::Frame f;
            auto main=draw(level,false),other=draw(level,true);
            if(bad==1) main.actor->frame=41;
            if(bad==2) ++main.actor->ticket;
            if(bad==3) other.instances=2;
            if(bad==4) ++other.first;
            if(bad==5) main.actor->world.reset();
            if(bad==6) main.actor->model=8070;
            if(bad==7) ++main.ib.buffer;
            if(bad==8) f.observe(draw(level,false),42),main.actor->world->position.y=99;
            f.observe(draw(0,false),42);f.observe(draw(0,true),42);
            f.observe(other,42);f.observe(main,42);
            CHECK(f.finish(current)==(bad==0));
            CHECK(!main.probe.world && !main.probe.skinPass);
        }
        coreactors::Frame conflict;
        for(unsigned i:{0,2,3}){
            auto d=draw(i,false);if(i==3)d.actor->world->position.x=123;
            conflict.observe(d,42);conflict.observe(draw(i,true),42);
        }
        CHECK(!conflict.finish(current));
        using namespace corelog;
        auto q=reinterpret_cast<api::command_queue*>(uintptr_t(1));
        actorFolder=dir.wstring()+L"/";
        ids[61]=61;ids[83]=83;
        trainingPose(q,41,true);
        weightRecords[0]={61,{8070,62,{}},1753344,30945,2};
        weightRecords[1]={83,{1010,84,{}},990464,12958,3};
        trainingUploads.observe(61,8070);trainingUploads.observe(83,1010);
        auto write=[&](unsigned n){
            State state;state.poseStamp=n;
            for(unsigned i:{0,2,3}) for(bool other:{false,true}) state.draws.push_back(draw(i,other,n));
            trainingDraws(&state);
            CHECK(!trainingPose(q,n,true));
        };
        write(42);weightRecords[1].source.ticket++;write(43);trainingPose(q,44,false);
        std::ifstream file(dir/"core-actors.tsv");std::string line;
        for(unsigned i=0;i<7;++i){
            CHECK(std::getline(file,line) && std::count(line.begin(),line.end(),'\t')==23);
            if(!i) CHECK(line.find("coreFrame")!=line.npos && line.ends_with("valid"));
            else if(i<4) CHECK(line.ends_with("\t1") && line.find(i==1?"61.000000":"83.000000")!=line.npos);
            else CHECK(line.ends_with("\t0") && line.find(".000000")==line.npos);
        }
        CHECK(!std::getline(file,line));
        {
            std::vector<unsigned char> bytes(990464);
            for(unsigned n=0;n<2;++n){
                auto& l=coreactors::levels[2+n];
                for(unsigned j=0;j<l.count;++j) bytes[2*(l.first+j)]=static_cast<unsigned char>(n);
                bytes[l.mainOffset+44*n+20]=static_cast<unsigned char>(8+n);
                bytes[l.mainOffset+44*n+24]=255;
            }
            auto lanes=coreactors::lodLanes(bytes.data(),bytes.size(),{100880,671040,26646});
            CHECK(lanes[0][0]==256 && lanes[1][0]==512);
            weightRecords[1].lod=lanes;
            CHECK(weightSource(83,2).lanes[0]==256 && weightSource(83,3).lanes[0]==512);
            CHECK(weightSource(83).lanes[0]==0);
            rig::Palette observed{224,true,{8,13,111,112,118,153},{}};
            auto trainer=weightSource(83,2);
            CHECK(!coreactors::trainerSpine(observed,corecompare::trainerMask,trainer));
            trainer.lanes={1ull<<13,1ull<<9,0,0};
            CHECK(coreactors::trainerSpine(observed,corecompare::trainerMask,trainer));
            CHECK(!coreactors::trainerSpine(observed,corecompare::trainerMask|1,trainer));
            observed.slot[1]=8;
            CHECK(!coreactors::trainerSpine(observed,corecompare::trainerMask,trainer));
            --weightRecords[1].source.ticket;
            for(unsigned bad=0;bad<6;++bad){
                coreactors::Frame f;
                for(unsigned level:{0,2}){
                    if(level && bad==5) continue;
                    auto d=draw(level,false);
                    d.actor->gbuffer=true;
                    auto result=std::make_shared<corecompare::Result>();
                    result->tested=4;result->state="other-unresolved";
                    result->pose.ticket=d.actor->ticket;
                    result->pose.matches=level?8:15;
                    result->pose.world=d.actor->world;
                    for(auto& t:result->pose.slots){t.state="rigid";t.pose=*d.actor->world;}
                    if(level && bad==1) ++result->pose.ticket;
                    if(level && bad==2) result->pose.world->position.z+=1;
                    if(level && bad==3) ++d.actor->frame;
                    d.actor->hypothesis=result;
                    f.observe(d,42);f.observe(draw(level,true),42);
                    if(level && bad==4) f.observe(d,42);
                }
                auto copy=f;
                CHECK(copy.finish(current)==(bad<3));
                CHECK(copy.rows[0].checked());
                CHECK(bool(copy.rows[2].checked())==(bad==0));
                if(!bad) recordActors(actorFolder,42,f);
            }
            std::ifstream branch(dir/"core-actors-b5.tsv");
            for(unsigned i=0;i<6;++i){
                CHECK(std::getline(branch,line) && std::count(line.begin(),line.end(),'\t')==36);
                if(i) CHECK(line.find(i<=4?"8070\tfull\t61\t62":"1010\tmedium\t83\t84")!=line.npos &&
                            line.find("\t1\t0\t1\tother-unresolved\t")!=line.npos);
                if(i==5) CHECK(line.find("other-unresolved\t13\t")!=line.npos);
            }
            CHECK(!std::getline(branch,line));
            std::cout<<"Per-LOD lanes, generation and b4 match, solo, stale, paired B5 TSV OK\n";
        }
        std::cout<<"Synthetic b4 full/medium/low, stale, conflicts, isolation and TSV OK\n";
        if(argc==3){
            std::ifstream camera(std::filesystem::path(argv[2]).parent_path()/"manual-camera.tsv");
            CHECK(camera && std::getline(camera,line));
            std::set<unsigned> recorded;
            while(std::getline(camera,line)){
                std::istringstream stream(line);uint64_t number,ms,qpc;unsigned absolute;
                CHECK(stream>>number>>ms>>qpc>>absolute);
                recorded.insert(absolute);
            }
            std::ifstream csv(argv[2]);CHECK(csv && std::getline(csv,line));
            unsigned frame=0,good=0;
            coreactors::Frame f;
            auto close=[&](){if(frame && f.finish(current) && f.rows[2].world && f.rows[3].world)++good;f={};};
            while(std::getline(csv,line)){
                std::replace(line.begin(),line.end(),',',' ');std::istringstream stream(line);
                unsigned v[20]{};for(auto& a:v) stream>>a;
                if(!recorded.contains(v[1]) || (v[5]!=61 && v[5]!=83)) continue;
                if(v[1]!=frame){close();frame=v[1];}
                int i=coreactors::match(v[6],v[7],v[11],v[12]);if(i<0)continue;
                auto d=draw(i,v[7]==36,frame);
                d.vb[0]={v[5],v[6],v[7]};d.ib={v[8],v[9],v[10]};
                d.instances=v[14];d.start=v[15];d.base=int(v[13]);f.rejected|=v[19]!=0;
                f.observe(d,frame);
            }
            close();std::cout<<"PID35064 measured draw pairs + synthetic transforms: "<<good<<"\n";
            CHECK(good==59);
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
