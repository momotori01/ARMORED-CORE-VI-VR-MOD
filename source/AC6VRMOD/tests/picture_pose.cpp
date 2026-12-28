// src/picture_pose.hpp: the pair a picture was drawn with, by the picture's own camera.
#include "picture_pose.hpp"
#include <cstring>
#include <vector>
using namespace ac6;
namespace pic=ac6::picture;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;std::printf("FAIL %s\n",what);}}

// A game that draws `late` cameras behind, as addon.cpp sees it: wrote() and find() once per present.
struct Game {
    pic::Line line;
    unsigned late=1;
    XrTime time{1'000'000'000};
    std::vector<std::optional<Pair>> made; // what each present was told
    std::vector<Camera> drawn;             // the camera the game had when it drew for that present
    pic::Found found;
    static Camera eye(float yaw,float x){
        const float s=std::sin(yaw),c=std::cos(yaw);
        return {{c,0,-s},{0,1,0},{s,0,c},{x,20,-300}};
    }
    // One present. `ours` false: the write was missed, the game's own camera stays.
    void step(float yaw,float x,bool ours=true,bool match=true,int others=2,bool readable=true){
        time+=13'333'333;
        std::optional<Pair> p;
        const auto own=eye(yaw+.2f,x+12);
        if(ours){
            p=Pair{time};
            for(int i=0;i<2;++i){
                p->eye[i].camera=eye(yaw,x+.064f*i);
                p->eye[i].sampledAt=time;
            }
        }
        made.push_back(p);
        drawn.push_back(ours?p->eye[0].camera:own);
        line.wrote(p,ours);
        const auto n=drawn.size();
        const Camera shown=n>late?drawn[n-1-late]:own;
        found=line.find([&](auto&& take){
            if(!readable) return;
            for(int i=0;i<others;++i) if(!take(eye(yaw+1.f+i,x))) return; // mirrors, lamps
            for(int i=0;i<300;++i) if(!take(shown)) return;
        },match);
    }
    XrTime at(unsigned behind) const {return made[made.size()-1-behind]->time;}
};

int main(){
    // The head turns at 200 degrees a second while the AC goes sideways at 100 m/s.
    const float turn=200.f/57.29578f/75.f,go=100.f/75.f;
    {
        Game g;
        g.step(0,0);
        check(!g.found.pair && !g.found.eye,"the first picture is the game's own");
        for(int i=1;i<40;++i){
            g.step(i*turn,i*go);
            check(g.found.pair && g.found.behind==1 && g.found.eye && g.found.pair->time==g.at(1),"one behind");
        }
        const auto t=g.line.take();
        check(t.presents==40 && t.behind[1]==39 && t.foreign==1 && !t.unread,"counts");
        check(t.turn<1e-6f && t.shift<1e-6f,"nothing between the picture and its pair");
        check(std::abs(t.lateTurn*57.29578f-2.667f)<.01f && std::abs(t.lateShift-go)<.001f,"what the newest pair would be off");
        char line[400];
        pic::text(t,g.line.ahead(),true,line,sizeof line);
        check(std::strstr(line,"presents=40 drawn 0/1/2/3+ cameras before=0/39/0/0 foreign=1 unread=0 ahead=1") && std::strstr(line,"newest pair max 2.66") && std::strstr(line," m | mixed=0, none of ours: nearest max "),line);
        check(!g.line.take().presents,"counted once");
    }
    {   // Another number of frames, from the start and in between: the right pair at once, the prediction after a few.
        for(unsigned late:{0u,2u,3u}){
            Game g;
            for(int i=0;i<20;++i) g.step(i*turn,i*go);
            g.late=late;
            for(int i=20;i<40;++i){
                g.step(i*turn,i*go);
                check(g.found.pair && g.found.behind==int(late) && g.found.pair->time==g.at(late),"changed distance");
                if(i==22) check(g.line.ahead()==1,"not after three");
            }
            check(g.line.ahead()==late,"learned");
        }
        Game g; // now and then one frame more is no new habit
        for(int i=0;i<60;++i){g.late=i%5==4?2:1;g.step(i*turn,i*go);check(i<3 || g.found.behind==int(g.late),"alternating");}
        check(g.line.ahead()==1,"the habit stays");
    }
    {   // A write that was missed: that picture is the game's own, and no older pair stands in for it.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go);
        g.step(10*turn,10*go,false);
        check(g.found.pair && g.found.behind==1 && g.found.pair->time==g.at(1),"the picture before it is still ours");
        g.step(11*turn,11*go);
        check(!g.found.pair && g.found.behind==-1 && !g.found.eye,"the game's own picture");
        g.step(12*turn,12*go);
        check(g.found.pair && g.found.behind==1,"and ours again");
    }
    {   // Nothing moves: every pair is the same, the usual one is taken.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go);
        for(int i=0;i<12;++i) g.step(1,5);
        check(g.found.behind==1 && g.line.ahead()==1,"at rest");
        for(int i=0;i<30;++i) g.step(1+i*1e-6f,5);
        check(g.found.behind==1 && g.line.ahead()==1,"almost at rest");
    }
    {   // No constants to read: the usual distance, and a missed write is still no pair.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go,true,true,2,false);
        check(g.found.pair && g.found.behind==-1 && g.found.pair->time==g.at(1),"unread");
        g.step(0,0,false,true,2,false);
        g.step(0,0,true,true,2,false);
        check(!g.found.pair && !g.found.eye,"unread and not written");
        const auto t=g.line.take();
        check(t.unread==t.presents && t.presents==12,"counted as unread");
    }
    {   // As before 42c: the newest pair, but the counts tell the truth.
        Game g;
        for(int i=0;i<20;++i) g.step(i*turn,i*go,true,false);
        check(g.found.pair && g.found.behind==0 && g.found.pair->time==g.at(0),"newest");
        const auto t=g.line.take();
        check(t.behind[1]==19 && std::abs(t.turn*57.29578f-2.667f)<.01f,"its error is counted");
        g.step(0,0,false,false);
        check(!g.found.pair,"newest: none written, none shown");
    }
    {   // Many other cameras first, and none of ours at all. The search ends.
        Game g;
        for(int i=0;i<5;++i) g.step(i*turn,i*go,true,true,80);
        check(g.found.behind==1,"behind 80 others");
        int asked=0;
        pic::Line line;
        Pair p{5};
        p.eye[0].camera=Game::eye(0,0);
        check(!line.find([&](auto&&){++asked;}).pair && !asked && !line.any(),"nothing was ever written: nothing is read");
        line.wrote(p,true);
        line.find([&](auto&& take){while(take(Game::eye(1,40))) ++asked;});
        check(asked<200,"an end");
        const float nan=std::sqrt(-1.f);
        const auto f=line.find([&](auto&& take){for(int i=0;i<10;++i) take(Camera{{nan,0,0},{0,1,0},{0,0,1},{0,0,0}});});
        check(!f.pair,"not a number");
        for(int i=0;i<8;++i) line.wrote({},false);
        check(!line.any(),"forgotten");
    }
    {   // The game puts something on top of our camera after it was read back. Close, but not ours: the usual pair, not a black frame.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go);
        g.line.take();
        g.line.wrote(g.made.back(),true);
        const auto shaken=Game::eye(9*turn+.02f,9*go+.3f);
        const auto f=g.line.find([&](auto&& take){take(Game::eye(2,9*go));for(int i=0;i<300;++i) if(!take(shaken)) return;});
        check(f.pair && f.eye && f.behind==-1 && f.pair->time==g.at(0),"a shake keeps the usual pair");
        const auto t=g.line.take();
        check(t.foreign==1 && std::abs(t.oddTurn-.02f)<1e-4f && std::abs(t.oddShift-.3f)<1e-3f,"and says how far off it was");
    }
    {   // The game moves the origin of its world by whole steps of 256 m, before our camera is written: the picture in between still
        // has the old places, and so has its pair.
        Game g;
        const auto at=[&](int i){return i<20?3990+i*go:3990+i*go-4096;};
        for(int i=0;i<40;++i){
            g.step(i*turn,at(i));
            check(i<1 || (g.found.pair && g.found.behind==1 && g.found.pair->time==g.at(1)),"the pair on both sides of the move");
        }
        const auto t=g.line.take();
        check(t.behind[1]==39 && t.foreign==1 && t.turn<1e-6f && t.shift<1e-6f && g.line.ahead()==1,"no picture without its own pair");
    }
    {   // The same after our camera was written: one picture has none of ours. The usual pair, and nothing is learned.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go);
        g.line.take();
        g.line.wrote(g.made.back(),true);
        const auto f=g.line.find([&](auto&& take){for(int i=0;i<300;++i) if(!take(Game::eye(9*turn,9*go-4096))) return;});
        check(f.pair && f.eye && f.pair->time==g.at(0),"the usual pair for that one");
        const auto t=g.line.take();
        check(t.foreign==1 && t.oddTurn<1e-6f && std::abs(t.oddShift-4096)<.01f,"the log has the size of the move");
        for(int i=10;i<20;++i){
            g.step(i*turn,i*go-4096);
            check(i<11 || (g.found.behind==1 && g.found.pair->time==g.at(1)),"and ours again");
        }
        check(g.line.ahead()==1,"the habit stays after the move");
    }
    {   // Two of our cameras in one picture: most of the blocks decide, not the first few.
        Game g;
        for(int i=0;i<10;++i) g.step(i*turn,i*go);
        g.line.take();
        g.line.wrote(g.made.back(),true);  // 0 and 1 are the camera of 9, 2 that of 8
        const auto f=g.line.find([&](auto&& take){
            for(int i=0;i<5;++i) if(!take(Game::eye(8*turn,8*go))) return;
            for(int i=0;i<300;++i) if(!take(Game::eye(9*turn,9*go))) return;
        });
        check(f.pair && f.behind==1 && f.pair->time==g.at(0),"the old ones first");
        const auto t=g.line.take();
        check(t.mixed==1 && t.behind[1]==1 && t.turn<1e-6f,"counted as mixed");
        check(g.line.ahead()==1,"and nothing is learned from it");
    }
    {   // Our eye, but no pair was ever read back: nothing to compare with, nothing is read.
        int asked=0;
        pic::Line line;
        for(int i=0;i<4;++i) line.wrote({},true);
        const auto f=line.find([&](auto&&){++asked;});
        check(!asked && !f.pair && f.eye,"no pair, no search");
    }
    {   // The pair for a later present.
        Pair p{100};
        p.eye[0].sampledAt=p.eye[1].sampledAt=100;
        p.home={1,2,3};
        check(p.ticket()==100,"its own time");
        const auto q=p.shownAt(113),r=q.shownAt(126);
        check(q.sampledTogether(113) && !q.sampledTogether(100) && q.ticket()==100 && q.home.y==2,"shown later");
        check(r.sampledTogether(126) && r.ticket()==100,"and later again");
        check(p.sampledTogether(100),"the first one stays");
    }
    check(pic::matching(-1,0) && pic::matching(1,5000) && !pic::matching(0,5000),"switch");
    check(!pic::matching(20,19'999) && pic::matching(20,20'000) && !pic::matching(20,40'000) && pic::matching(61,61'000) && pic::matching(99,0),"in turns");
    std::printf(bad?"%d failed\n":"picture_pose ok\n",bad);
    return bad!=0;
}
