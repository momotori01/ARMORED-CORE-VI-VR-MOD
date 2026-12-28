// Run with an unused, writable scratch directory as argument. No game or graphics.
#include "ac_test_present_cost.hpp"
#include "ac_test_draw_cadence.hpp"
#include "ac_test_draw_cost.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace ac6::actest::cost;
int wmain(int argc,wchar_t** argv){
    {
        using namespace std::chrono;
        using ac6::actest::deferLateSurvey;
        auto due=steady_clock::time_point{}+500ms;
        auto original=due;
        if(deferLateSurvey(false,true,due+3s,due) || deferLateSurvey(true,false,due+3s,due) ||
           deferLateSurvey(true,true,due-1ms,due) || due!=original)return 10;
        if(!deferLateSurvey(true,true,due,due) || due!=original+500ms)return 11;
        auto stalled=due+3232ms;
        if(!deferLateSurvey(true,true,stalled,due) || due!=stalled+500ms)return 12;
        // The final menu confirmation must leave ordinary pre-combat
        // sampling live, including the unpaired draw before the trainer.
        due=original;
        unsigned surveys{};
        for(auto t=original;t<=original+1200ms;t+=20ms){
            if(deferLateSurvey(false,true,t,due))return 40;
            if(t>=due){++surveys;due=t+ac6::actest::surveyPeriod;}
        }
        if(surveys!=3 || due!=original+1500ms)return 41;
    }
    if(argc!=2 || !std::filesystem::create_directories(argv[1]))return 1;
    auto folder=std::wstring(argv[1])+L"\\";
    auto path=folder+L"present-cost.tsv";
    {
        namespace dc=ac6::actest::drawcost;
        dc::Recorder recorder;
        unsigned writes{},closes{};
        auto save=[&](bool open,bool write,bool close){
            return dc::save(12,[=]{return open;},[&](bool){++writes;return write;},[&](bool){++closes;return close;});
        };
        if(!save(true,true,true) || recorder.used || dc::active)return 13;
        auto output=folder+L"draw-cost.tsv";
        {
            dc::Scope cost(recorder.begin(10512,264),dc::Clock::now());
            if(!cost.row || !save(true,true,true) || save(false,true,true) ||
               save(true,false,true) || save(true,true,false))return 14;
            cost.row->deferred=1;
            if(writes!=4 || closes!=4 || recorder.finish(folder))return 15;
        }
        const auto& row=recorder.rows[0];
        if(dc::active || row.calls!=4 || row.failures!=3 || row.requested!=48 ||
           row.total<row.open+row.write+row.close || std::filesystem::exists(output))return 16;
        if(!recorder.finish(folder) || !recorder.finish(folder) || recorder.begin(10513,265))return 17;
        std::ifstream saved{std::filesystem::path(output)};
        std::string line;
        if(!getline(saved,line) || !getline(saved,line) ||
           !line.starts_with("10512\t264\t4\t3\t1\t48\t") || getline(saved,line))return 18;
        dc::Recorder capped;
        for(unsigned i=1;i<=66;++i)capped.begin(i,i);
        if(capped.used!=64 || capped.dropped!=2 || capped.finish(folder))return 19;
    }
    trace.mark(Clock);
    trace.begin(0,1);
    if(trace.active || trace.used)return 2;
    trace.begin(5,5000);
    trace.bind(9861,5063);
    trace.mark(PreviewBegin);trace.mark(Preview);
    trace.active->published=5;
    trace.begin(7,5266);
    trace.bind(9862,5266);
    trace.mark(Seat);
    trace.begin(8,10001);
    if(trace.active || trace.used!=2 || std::filesystem::exists(path))return 3;
    if(!trace.finish(folder) || !trace.finish(folder))return 4;
    std::ifstream f{std::filesystem::path(path)};
    std::string h,a,b,extra;
    if(!getline(f,h) || !getline(f,a) || !getline(f,b) || getline(f,extra) ||
       !a.starts_with("9861\t5063\t5\t0\t") || !b.starts_with("9862\t5266\t0\t0\t"))return 5;
    for(const auto* row:{&h,&a,&b})if(std::count(row->begin(),row->end(),'\t')!=18)return 6;
    if(!trace.rows[0].ticks[Clock] || trace.rows[0].ticks[Pulse] || !trace.rows[1].ticks[Seat])return 7;
    trace.begin(9,6000);
    if(trace.active || trace.used!=2)return 8;
    Recorder bounded;
    for(unsigned i=0;i<2000;++i)bounded.begin(i+1,100);
    if(bounded.active || bounded.used!=bounded.rows.size())return 9;
    std::cout<<"PASS bounded Present QPC capture, one-time deferred write, unvisited stages zero\n";
}
