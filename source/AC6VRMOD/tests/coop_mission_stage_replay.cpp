// Offline native cross-check for completed OPERATION + trainer recordings.
// Run after coop_mission_stage_trace.py verifies the complete image route.
#include "coop_mission_stage.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {
namespace fs=std::filesystem;
using namespace ac6;
using namespace ac6::inspect;
struct Snapshot {
    Review review;
    Trainer trainer;
    bool operationConfirmed{},acTestStarted{};
};
std::vector<uint8_t> readArea(const fs::path& file,Crop crop){
    std::ifstream ppm(file,std::ios::binary);
    std::string header(17,' ');
    if(!ppm.read(header.data(),17) || header!="P6\n1920 1080\n255\n") return {};
    std::vector<uint8_t> rgb(3*crop.w*crop.h);
    for(unsigned y=0;y<crop.h;++y){
        ppm.seekg(17+3*(1920*(crop.y+y)+crop.x));
        if(!ppm.read(reinterpret_cast<char*>(rgb.data()+y*crop.w*3),crop.w*3)) return {};
    }
    return rgb;
}
bool replay(const fs::path& dir){
    std::ifstream file(dir/"AC6VR.log");
    std::string log((std::istreambuf_iterator<char>(file)),{});
    auto found=[&](const std::string& text){return log.find(text)!=std::string::npos;};
    if(!found("AC TEST OPERATION route,") || !found("AC TEST OPERATION recording stopped,")) return false;
    Snapshot state;
    auto& r=state.review;
    auto& t=state.trainer;
    r.acTest=r.operation=true;
    unsigned previous=0,commits=0;
    for(unsigned i=1;i<=Trainer::limit;++i){
        const auto stem="inspect-"+std::to_string(i+1000).substr(1);
        std::ifstream ticket(dir/(stem+".txt"));
        std::string stage,command;
        unsigned core{};
        uint64_t tick{};
        if(!(ticket>>core>>tick>>stage) || core<=previous ||
           stage!=(t.active()?t.stage():r.allowed())) return false;
        previous=core;
        auto snapshot=[&](){
            return CoopMissionStage::Frame::fromSession(1,core,true,true,false,state);
        };
        if(!snapshot().training) return false;
        auto req=dir/(stem+"-"+std::to_string(tick)+".req.used");
        std::ifstream request(req);
        if(!std::getline(request,command)){
            if(fs::exists(req) || !t.done() || !state.operationConfirmed || !r.locked()) return false;
            std::ifstream start(dir/"ac-test.start.used");
            std::string text;
            if(!std::getline(start,text) || !Review::matchesStart(text,tick)) return false;
            auto accepted="AC TEST recording accepted on image "+std::to_string(i)+" frame "+std::to_string(core)+"\n";
            if(!found(accepted)) return false;
            state.acTestStarted=true;
            if(!snapshot().training) return false;
            std::cout<<"PASS native training veto: "<<i<<" images, "<<commits
                     <<" accepted steps, final frame "<<core<<"\n";
            return true;
        }
        if(command=="CAPTURE") continue;
        if(command.starts_with("TRAINER_")){
            Command parsed{};
            if(!r.locked() || !state.operationConfirmed || !t.parse(command,i,core,parsed)) return false;
            auto ppm=dir/(stem+".ppm");
            auto a=readArea(ppm,parsed.area),b=readArea(ppm,parsed.option);
            if(!t.approved(a,b)) return false;
            t.commit(i,core);
        }else{
            auto parsed=r.parse(command,1920,1080);
            if(parsed.key==Key::None) return false;
            r.commit(parsed.key);
            state.operationConfirmed=parsed.key==Key::TestDialog;
        }
        auto ack="Inspection accepted one step on frame "+std::to_string(core)+" stage="+std::to_string(r.stage)+"\n";
        if(!found(ack)) return false;
        ++commits;
    }
    return false;
}
} // namespace
int main(int argc,char** argv){
    if(argc<2) return 2;
    for(int i=1;i<argc;++i) if(!replay(argv[i])) return 1;
    return 0;
}
