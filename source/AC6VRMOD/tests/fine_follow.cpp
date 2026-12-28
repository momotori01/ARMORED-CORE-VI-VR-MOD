// The fineness that follows the graphics card: never outside its bounds, down at once, up slowly, and it comes to rest.
#include "fine_follow.hpp"
#include "narrow_view.hpp"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>
using namespace ac6;
static int bad=0;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++bad; } }while(0)
static constexpr int64_t k75=13'333'333,k90=11'111'111;
// A game whose second eye takes a+b*(share of all points) ms, at so many pictures a second.
struct Game {
    fine::Follow follow; fine::Replays replays; uint64_t ms=1000; int64_t period=k75; int least=80,choice=0,value=0,changes=0,lowest=100,highest=0;
    void run(double seconds,float a,float b){
        const auto until=ms+uint64_t(seconds*1000);
        while(ms<until){
            ms+=uint64_t(period/1'000'000);
            const int v=follow.now(ms,replays,period,least,choice);
            changes+=value && v!=value;value=v;lowest=std::min(lowest,v);highest=std::max(highest,v);
            CHECK(v>=least && v<=100);
            const float f=v/100.f;
            if(a+b>0) replays.add(uint32_t((a+b*f*f)*1000));
        }
    }
    void count(){changes=0;lowest=100;highest=0;}
};
struct Way { const wchar_t* follow; const wchar_t* record; int want; };
int main(int argc,char** argv){
    if(argc>1){       // started by itself: what the environment asks for
        const int want=std::atoi(argv[1]);
        CHECK(fine::asked()==want && fine::follows()==(want>=0) && fine::choice==std::max(0,want));
        return bad;
    }
    SetEnvironmentVariableW(L"AC6VR_FINE_FOLLOW",nullptr);SetEnvironmentVariableW(L"AC6VR_HMD_RECORD",nullptr);
    wchar_t self[MAX_PATH]{};GetModuleFileNameW(nullptr,self,MAX_PATH);
    CHECK(fine::floor(0)==100 && fine::floor(1920)==100 && fine::floor(2560)==100 && fine::floor(3200)==80 && fine::floor(3840)==67);
    // Every value it can give is one the picture's part can hold, and the fewest points are not fewer than 2560 x 1440 has.
    for(uint32_t w:{3200u,3840u}) for(int f=fine::floor(w);f<=100;++f){
        const auto v=narrow::view(1,70/80.f,f);
        const int columns=v.columns?v.columns:80,rows=v.rows?v.rows:45;
        CHECK(rows*w/16*9/45>=1440 && columns*w/80>=2240 && columns<=80 && rows<=45);
        if(v.columns){const auto s=narrow::scale(narrow::sign(v));CHECK(s.x==float(v.columns)/80 && s.y==float(v.rows)/45);}
    }
    {   // the mean of what came, and nothing twice
        fine::Replays r;CHECK(r.take()==0);
        r.add(4000);r.add(5000);CHECK(std::abs(r.take()-4.5f)<1e-4f && r.take()==0);
        std::vector<std::thread> t;
        for(int i=0;i<4;++i) t.emplace_back([&]{for(int k=0;k<20000;++k) r.add(3000);});
        for(auto& x:t) x.join();
        CHECK(std::abs(r.take()-3)<1e-4f);
    }
    {   // light: all points after a while, and then rest
        Game g;g.run(1,1,1.5f);CHECK(g.value==80);
        g.run(30,1,1.5f);CHECK(g.value==100);
        g.count();g.run(300,1,1.5f);CHECK(!g.changes);
        // a fight begins: fewest within two seconds, and it stays there
        g.run(2.2,2.5f,4);CHECK(g.value==80);
        g.count();g.run(120,2.5f,4);CHECK(!g.changes);
        g.run(30,1,1.5f);CHECK(g.value==100);
    }
    {   // in between: it finds a place under the limit and comes to rest
        for(float b:{2.6f,2.9f,3.2f,3.5f}){
            Game g;g.run(60,1.5f,b);
            const float f=g.value/100.f;
            CHECK(1.5f+b*f*f<=fine::kHeavy*13.34f || g.value==80);
            g.count();g.run(300,1.5f,b);CHECK(g.changes<=2);
        }
    }
    {   // a load that jumps every four seconds: not up and down with it all the time
        Game g;for(int i=0;i<60;++i){g.run(4,1,1.5f);g.run(4,2.5f,4);}
        g.count();for(int i=0;i<30;++i){g.run(4,1,1.5f);g.run(4,2.5f,4);}
        CHECK(g.changes<=12);
        std::printf("jumping load: %d changes in 240 s\n",g.changes);
    }
    {   // 90 Hz has less time
        Game a,b;b.period=k90;a.run(60,1.5f,2.6f);b.run(60,1.5f,2.6f);CHECK(b.value<=a.value && b.value<100);
    }
    {   // chosen by hand, and back
        Game g;g.choice=2;g.run(5,2.5f,4);CHECK(g.value==100);g.choice=1;g.run(5,1,1);CHECK(g.value==80);
        g.choice=0;g.run(1,1,1.5f);CHECK(g.value==80);g.run(30,1,1.5f);CHECK(g.value==100);
    }
    {   // no second eye (a film, a menu): nothing changes
        Game g;g.run(30,1,1.5f);CHECK(g.value==100);g.count();g.run(30,0,0);CHECK(!g.changes);
        g.least=100;g.count();g.run(10,2.5f,4);CHECK(!g.changes && g.value==100);      // a picture of 2560: there is only one value
    }
    {   // the shortest period counts
        CHECK(!fine::period.load());fine::display(0);fine::display(1'000);CHECK(!fine::period.load());
        fine::display(2*k75);CHECK(fine::period.load()==2*k75);fine::display(k75);fine::display(2*k75);CHECK(fine::period.load()==k75);
    }
    {   // the try: every second another one, all within the bounds
        Game g;g.choice=fine::kTry;g.run(20,1,1.5f);CHECK(g.lowest==80 && g.highest==100 && g.changes>=18);
    }
    for(const Way w:{Way{nullptr,nullptr,-1},{nullptr,L"0",-1},{nullptr,L"1",2},{L"1",nullptr,0},{L"1",L"1",0},{L"t",nullptr,fine::kTry},{L"x",nullptr,-1},{L"10",nullptr,-1}}){
        SetEnvironmentVariableW(L"AC6VR_FINE_FOLLOW",w.follow);SetEnvironmentVariableW(L"AC6VR_HMD_RECORD",w.record);
        std::wstring line=L"\""+std::wstring(self)+L"\" "+std::to_wstring(w.want);
        STARTUPINFOW start{sizeof(start)};PROCESS_INFORMATION p{};
        CHECK(CreateProcessW(nullptr,line.data(),nullptr,nullptr,TRUE,0,nullptr,nullptr,&start,&p));
        if(!p.hProcess) continue;
        DWORD code=99;WaitForSingleObject(p.hProcess,20000);GetExitCodeProcess(p.hProcess,&code);CloseHandle(p.hProcess);CloseHandle(p.hThread);
        CHECK(code==0);
    }
    std::printf(bad?"%d wrong\n":"ok\n",bad);
    return bad!=0;
}
