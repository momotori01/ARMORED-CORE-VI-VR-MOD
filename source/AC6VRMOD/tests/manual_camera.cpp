#include "manual_camera.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
using namespace ac6;
#define REQUIRE(x) do{if(!(x)){std::cerr<<__LINE__<<" "<<#x<<"\n";return 1;}}while(false)
int main(){
    namespace fs=std::filesystem;
    auto dir=fs::path(L"test-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    REQUIRE(fs::create_directory(dir));
    auto folder=dir.wstring()+L"\\";
    auto file=dir/L"manual-camera.tsv";
    REQUIRE(manualcamera::flush() && !fs::exists(file));
    Observed good{};
    good.base.position={1.25f,-2.f,3.5f};good.fov=1.2f;good.reads=good.writes=1;
    for(unsigned frame=0;frame<36000;frame++){
        auto obs=good;
        switch(frame%6){
        case 1:obs.reads=0;break;
        case 2:obs.writes=2;break;
        case 3:obs.base.position.y=NAN;break;
        case 4:obs.fov=INFINITY;break;
        case 5:obs.drawn.emplace();break;
        }
        REQUIRE(manualcamera::record(folder,frame,frame*1000ull/120,obs,1000000+frame,frame+400));
        if(frame==1) REQUIRE(!fs::exists(file));
        if(frame==120) REQUIRE(fs::file_size(file)>0);
        if(frame==500) REQUIRE(manualcamera::flush());
    }
    REQUIRE(manualcamera::record(folder,36000,300000,good));
    REQUIRE(manualcamera::flush() && manualcamera::flush());
    std::ifstream stream(file);
    std::string line;
    REQUIRE(std::getline(stream,line) && line+"\n"==manualcamera::Recorder::header);
    unsigned n=0;
    while(std::getline(stream,line)){
        REQUIRE(std::count(line.begin(),line.end(),'\t')==19);
        unsigned i,ms,core,valid,reads,writes;
        int64_t qpc;
        std::istringstream row(line);
        REQUIRE(row>>i>>ms>>qpc>>core>>valid>>reads>>writes);
        REQUIRE(i==n && ms==n*1000ull/120 && core==n+400 && qpc==n+1000000 && valid==(n%6==0));
        if(valid){
            float x;
            for(float expected:{1.25f,-2.f,3.5f,1.f,0.f,0.f,0.f,1.f,0.f,0.f,0.f,1.f,1.2f})
                REQUIRE((row>>x) && x==expected);
        }else REQUIRE(line.ends_with(std::string(13,'\t')));
        ++n;
    }
    REQUIRE(n==36000);
    const auto before=fs::file_size(file);
    manualcamera::trace.endMs=310000+180000;
    REQUIRE(manualcamera::record(folder,40000,489999,good,1040000,40400));
    REQUIRE(manualcamera::flush() && fs::file_size(file)>before);
    const auto after=fs::file_size(file);
    REQUIRE(manualcamera::record(folder,40001,490000,good,1040001,40401));
    REQUIRE(manualcamera::flush() && fs::file_size(file)==after);
    manualcamera::Recorder duplicate;
    REQUIRE(!duplicate.record(folder,0,1000,good));
    REQUIRE(!duplicate.flush());
    std::cout<<n<<" rows, 6000 valid, 30000 invalid, 5 min at 120 Hz, exclusive create OK\n";
}
