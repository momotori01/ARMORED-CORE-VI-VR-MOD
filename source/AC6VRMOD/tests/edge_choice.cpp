// The smoothing of edges that is chosen by hand: the row of the step in use holds it, the game is told once, and "none" is the game's own table again.
//   edge_choice_test          starts itself once for each way the program can be started
#include "game_quality.hpp"
#include <cstdio>
#include <memory>
using namespace ac6::quality;
static int bad=0;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++bad; } }while(0)
struct Game {
    std::unique_ptr<std::array<unsigned char,0x13d00>> memory=std::make_unique<std::array<unsigned char,0x13d00>>();
    Tables own{},live{};
    Steps asked{};
    uint64_t now=1000;
    int told=0;
    Game(){
        for(size_t i=0;i<kSize;++i) own[i]=uint8_t(i*7+i/256);
        for(size_t s=0;s<kRows;++s){own[kItem[1].at+s*2]=s>0;own[kItem[1].at+s*2+1]=0;}      // AA: step 0 is off
        live=own;asked.fill(3);asked[1]=0;                                                   // DISABLE, as the launcher writes it
        auto* p=&live;
        std::memcpy(memory->data()+kTables,&p,8);std::memcpy(memory->data()+kAsked,&asked,sizeof(asked));std::memcpy(memory->data()+kInUse,&asked,sizeof(asked));
    }
    void frame(){
        now+=11;cockpit=now;step(memory->data(),now);
        int32_t v;std::memcpy(&v,memory->data()+kInUse+4,4);
        told+=v==kForgotten;
        std::memcpy(memory->data()+kInUse,memory->data()+kAsked,4*kItems);
    }
    int row(size_t s,size_t field) const { return live[kItem[1].at+s*2+field]; }
};
static int child(const char* how){
    const std::string_view way=how;
    if(way=="nothing"){ CHECK(!edge::byHand() && !asked() && sets().empty()); return bad; }
    if(way=="measured"){ CHECK(!edge::byHand() && asked() && takesTurns() && sets().size()==2 && sets()[0].name=="Shadow@3"); return bad; }
    CHECK(edge::byHand() && asked() && !takesTurns() && sets().size()==1);
    for(const auto& s:sets()) CHECK(!s.edits.empty());
    Game g;
    const int first=way=="ours"?(edge::kinds.size()>2?2:0):way=="first"?edge::kFirst:way=="one"?1:0;
    CHECK(edge::chosen()==first && edge::kinds[edge::kFirst].name==std::string_view("TempAA"));
    for(int i=0;i<1000;++i) g.frame();                                  // ten seconds: it takes no turns
    CHECK(current==first%2 && g.told==first%2);       // our own leaves the game's table alone
    for(int k=0,kind=first;k<9;++k){
        const int was=kind%2;
        CHECK(g.row(0,0)==was && g.row(0,1)==0);
        for(size_t s=1;s<kRows;++s) CHECK(g.row(s,0)==1 && g.row(s,1)==0);       // the other steps stay the game's
        CHECK(changed(g.own,g.live)==(was?1u<<1:0u) && (was || g.live==g.own));
        const int before=g.told;
        kind=edge::next();
        for(int i=0;i<500;++i) g.frame();
        CHECK(kind<int(edge::kinds.size()) && current==kind%2 && g.told==before+(kind%2!=was));
    }
    return bad;
}
int main(int argc,char** argv){
    if(argc>1){ const int n=child(argv[1]); std::printf("%s: %d wrong\n",argv[1],n); return n; }
    char self[MAX_PATH]{};
    GetModuleFileNameA(nullptr,self,MAX_PATH);
    struct Way { const char* name; const char* aa; const char* desk; const char* quality; };
    for(const Way w:{Way{"nothing",nullptr,"1",nullptr},{"nothing","x","1",nullptr},{"measured","1",nullptr,"Shadow@3|SSAO@1"},{"measured",nullptr,nullptr,"Shadow@3|SSAO@1"},
                     {"none","0",nullptr,nullptr},{"none","0","1",nullptr},{"none","9",nullptr,nullptr},{"one","1",nullptr,nullptr},{"one","1","1",nullptr},{"ours","2",nullptr,nullptr},
                     {"first",nullptr,nullptr,nullptr},{"first","x",nullptr,nullptr},{"first",nullptr,"0",nullptr}}){
        SetEnvironmentVariableA("AC6VR_AA",w.aa);SetEnvironmentVariableA("AC6VR_DISPLAY",w.desk);SetEnvironmentVariableA("AC6VR_QUALITY",w.quality);
        std::string line="\""+std::string(self)+"\" "+w.name;
        STARTUPINFOA start{sizeof(start)};PROCESS_INFORMATION p{};
        CHECK(CreateProcessA(nullptr,line.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&start,&p));
        if(!p.hProcess) continue;
        DWORD code=99;
        WaitForSingleObject(p.hProcess,20000);GetExitCodeProcess(p.hProcess,&code);
        CloseHandle(p.hProcess);CloseHandle(p.hThread);
        CHECK(code==0);
    }
    std::printf(bad?"%d wrong\n":"ok\n",bad);
    return bad!=0;
}
