#include "coop_mission_progress_cases.hpp"
#include "coop_mission_restart_cases.hpp"
#include <cstdio>

int main(){
    bool passed=coopMissionCases([](const char* name,bool ok){
        std::printf("%s  %s\n",ok?"PASS":"FAIL",name);
    });
    for(unsigned n=2;n<=4;++n){
        bool ok=mission_cases::confirmedSupply(n);
        std::printf("%s  verified supply %u\n",ok?"PASS":"FAIL",n);
        passed&=ok;
        ok=mission_cases::checkpointRestart(n);
        std::printf("%s  checkpoint restart %u\n",ok?"PASS":"FAIL",n);
        passed&=ok;
    }
    const bool batch=mission_cases::restartBatch(),lost=mission_cases::restartLostContext();
    std::printf("%s  restart permutations\n%s  restart invalidation\n",batch?"PASS":"FAIL",lost?"PASS":"FAIL");
    const bool capacity=mission_cases::restartCapacity();
    std::printf("%s  three simultaneous guests\n",capacity?"PASS":"FAIL");
    passed&=batch && lost && capacity;
    for(unsigned n=2;n<=4;++n){
        const bool ok=mission_cases::progress::permutations(n);
        std::printf("%s  guest Ice Worm 5040 orders, %u pilots\n",ok?"PASS":"FAIL",n);
        passed&=ok;
    }
    const bool lifecycle=mission_cases::progress::lifecycle(),gap=mission_cases::progress::missing();
    std::printf("%s  progress lifecycle\n%s  missing worm final\n",lifecycle?"PASS":"FAIL",gap?"PASS":"FAIL");
    return passed && lifecycle && gap?0:1;
}
