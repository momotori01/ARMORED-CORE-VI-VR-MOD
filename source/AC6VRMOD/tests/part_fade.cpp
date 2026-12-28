// The clock of a part that leaves the picture or comes back (part_fade.hpp): both eyes, the pictures around the change, the lids,
// the sound's cue, and every way it can be interrupted.
#include "part_fade.hpp"
#include <cstdio>
#include <vector>
using namespace ac6::partfade;
#define CHECK(c) do{if(!(c)){std::printf("line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr int64_t kFrame=11'111'111;
// A game thread that writes the camera and a Present that draws it `lag` pictures later.
struct Rig {
    Fade f;
    int64_t time=1'000'000'000;
    uint64_t ms=5000;
    unsigned want=0,eyes=3;
    int lag=1;
    bool seat=true,depth=true;
    std::vector<int64_t> written;
    std::vector<unsigned> game;                      // what the game's picture of each write leaves out
    Fade::Step left,right;
    unsigned lids{15},drawnWithout{};
    void frame(){
        time+=kFrame;ms+=11;
        const unsigned out=f.hide(want,seat,ms);
        if(seat) f.at(time);
        written.push_back(time);game.push_back(seat?out:0);
        if(int(written.size())<=lag) return;
        const size_t k=written.size()-1-size_t(lag);
        drawnWithout=game[k];
        left=f.eye(0,written[k],time,eyes);
        lids=left.lids;
        if(left.keep && depth) f.kept(0);
        if(eyes==1) return;
        right=f.eye(1,written[k],time,eyes);
        if(right.keep && depth) f.kept(1);
    }
};
}
int main(){
    // At rest nothing is asked for, and what is wanted when the seat begins is there at once.
    {
        Rig r;
        for(int i=0;i<5;++i){r.frame();CHECK(!r.left.keep && !r.left.draw && r.lids==15 && !r.f.busy());}
        CHECK(r.f.cue().serial==0);
        Rig s;s.seat=false;s.want=Arms;
        s.frame();s.seat=true;s.lag=0;s.frame();
        CHECK(s.drawnWithout==Arms && s.lids==(15u&~Arms) && !s.f.busy() && s.f.cue().serial==0);
    }
    for(int lag:{0,1,2,3}) for(unsigned part:{unsigned(Head),unsigned(Arms),unsigned(Legs),unsigned(Weapons),unsigned(Arms|Weapons),unsigned(Arms|Legs)}) for(unsigned eyes:{3u,1u}){
        Rig r;r.lag=lag;r.eyes=eyes;
        for(int i=0;i<6;++i) r.frame();
        for(bool leaving:{true,false}){
            const unsigned before=r.f.cue().serial;
            r.want=leaving?part:0;
            float last=-1;
            int drawn=0,keeps=0;
            bool begun=false,lidWas=leaving;
            int64_t from=0;
            for(int i=0;i<60;++i){
                r.frame();
                if(eyes==3) CHECK(r.left.draw==r.right.draw && r.left.progress==r.right.progress && r.left.leaving==r.right.leaving && r.left.parts==r.right.parts && r.left.lids==r.right.lids);
                keeps+=r.left.keep;
                CHECK(!(r.left.keep && r.left.draw));
                const bool changed=(r.drawnWithout&part)==(leaving?part:0u);
                // No picture that has changed is shown bare before the band is through, and none is kept that has.
                if(r.left.keep) CHECK(!changed);
                if(changed && !begun){CHECK(r.left.draw && r.left.progress==0);begun=true;from=r.time;}
                if(r.left.draw){
                    ++drawn;
                    CHECK(r.left.parts==part && r.left.leaving==leaving && r.left.progress>=last && r.left.progress<1);
                    last=r.left.progress;
                    CHECK((r.f.cue().serial==before+1)==begun);         // the sound with the first picture of the band
                }else if(begun) CHECK(r.time-from>=int64_t(kSeconds*1e9f)-kFrame && r.lids==(leaving?15u&~part:15u));
                // The lids of the part go once, or come once.
                const bool lid=(r.lids&part)!=0;
                CHECK(((r.lids&part)==part)==lid && (r.lids|part)==15);
                CHECK(leaving?(lidWas || !lid):(lid || !lidWas));
                lidWas=lid;
            }
            CHECK(begun && keeps==1 && drawn>=30 && drawn<=34+lag && last>.95f && !r.f.busy() && lidWas==!leaving);
            const auto c=r.f.cue();
            CHECK(c.serial==before+1 && c.parts==part && c.leaving==leaving && c.seconds==kSeconds && r.f.plain()==0);
        }
    }
    // No depth to be had: the change comes late, without a band, and still with its cue.
    {
        Rig r;r.depth=false;
        for(int i=0;i<4;++i) r.frame();
        r.want=Legs;
        int until=0;
        for(int i=0;i<60;++i){r.frame();CHECK(!r.left.draw);if(!(r.drawnWithout&Legs)) until=i;}
        CHECK(until>=int(kWait/11) && until<=int(kWait/11)+4 && r.f.plain()==1 && r.lids==(15u&~Legs) && r.f.cue().serial==1 && r.f.cue().leaving);
    }
    // Only one eye was kept, then the next pair: both of that one.
    {
        Fade f;
        CHECK(f.hide(Arms,true,0)==0);
        CHECK(f.eye(0,10,10).keep);f.kept(0);
        CHECK(!f.eye(1,20,20).keep);                                    // of another pair
        CHECK(f.eye(0,20,20).keep);f.kept(0);
        CHECK(f.eye(1,20,20).keep);f.kept(1);
        CHECK(!f.eye(0,30,30).keep && f.hide(Arms,true,5)==Arms);
    }
    // While a menu is open or the game stands still nothing begins; it begins when it goes on.
    {
        Rig r;r.f.pause(true);
        for(int i=0;i<4;++i) r.frame();
        r.want=Head|Weapons;
        for(int i=0;i<200;++i){r.frame();CHECK(!r.left.draw && !r.left.keep && r.drawnWithout==0 && r.lids==15);}
        r.f.pause(false);
        int drawn=0;
        const uint64_t on=r.ms;
        for(int i=0;i<60;++i){
            r.frame();drawn+=r.left.draw;
            CHECK(!(r.left.keep || r.left.draw) || r.ms-on>=kClear);              // the blur of the paused picture is not kept
            CHECK(r.ms-on<kClear+4*11 || r.f.busy() || r.f.cue().serial==1);      // and no longer than that
        }
        CHECK(drawn>=30 && r.drawnWithout==(Head|Weapons) && r.f.cue().serial==1 && r.f.cue().parts==(Head|Weapons));
        // The camera is not written while the game stands still: counted from the first write after it.
        {
            Rig quiet;
            for(int i=0;i<4;++i) quiet.frame();
            quiet.f.pause(true);quiet.ms+=5000;quiet.time+=5'000'000'000;quiet.want=Arms;quiet.f.pause(false);
            const uint64_t from=quiet.ms;
            for(int i=0;i<60;++i){quiet.frame();CHECK(!(quiet.left.keep || quiet.left.draw) || quiet.ms-from>=kClear);}
            CHECK(quiet.drawnWithout==Arms && quiet.f.cue().serial==1);
        }
        // The arms take the weapons with them: in every picture both are there or neither is, one cue each way.
        {
            Rig both;
            for(int i=0;i<6;++i) both.frame();
            for(bool leaving:{true,false}){
                const unsigned before=both.f.cue().serial;
                both.want=leaving?Arms|Weapons:0;
                for(int i=0;i<90;++i){
                    both.frame();
                    CHECK(both.drawnWithout==0 || both.drawnWithout==(Arms|Weapons));
                    CHECK(!both.left.draw || both.left.parts==(Arms|Weapons));
                    CHECK(both.f.cue().serial==before || both.f.cue().serial==before+1);
                }
                CHECK(both.f.cue().serial==before+1 && both.f.cue().parts==(Arms|Weapons) && both.f.cue().leaving==leaving && both.drawnWithout==(leaving?Arms|Weapons:0));
            }
        }
        // One goes and another comes at once: one after the other, each with its cue. All come back: one cue.
        r.want=Head|Arms;
        for(int i=0;i<120;++i) r.frame();
        CHECK(r.drawnWithout==(Head|Arms) && r.f.cue().serial==3 && !r.f.busy());
        r.want=0;
        for(int i=0;i<60;++i) r.frame();
        CHECK(r.drawnWithout==0 && r.f.cue().serial==4 && r.f.cue().parts==(Head|Arms) && !r.f.cue().leaving);
        // Changed and changed back in the middle: it ends where it was asked to.
        r.want=Legs;for(int i=0;i<12;++i) r.frame();
        r.want=0;for(int i=0;i<120;++i) r.frame();
        CHECK(r.drawnWithout==0 && r.lids==15 && !r.f.busy());
    }
    // Out of the seat in every one of its pictures, and back: what is wanted, without a rest of the band.
    for(int at=0;at<45;++at){
        Rig r;
        for(int i=0;i<4;++i) r.frame();
        r.want=Arms;
        for(int i=0;i<at;++i) r.frame();
        r.seat=false;for(unsigned k=0;k<=kLinger;++k) r.frame();
        CHECK(!r.f.busy());
        r.seat=true;
        for(int i=0;i<4;++i){r.frame();CHECK(!r.left.keep && !r.left.draw);}
        CHECK(r.drawnWithout==Arms && r.lids==(15u&~Arms));
    }
    // A write or three that miss the seat do not end it.
    {
        Rig r;
        for(int i=0;i<4;++i) r.frame();
        r.want=Arms;
        for(int i=0;i<12;++i) r.frame();
        CHECK(r.left.draw);
        r.seat=false;for(unsigned k=0;k<kLinger;++k) r.frame();
        r.seat=true;r.frame();r.frame();
        CHECK(r.left.draw && r.f.busy());
        for(int i=0;i<40;++i) r.frame();
        CHECK(!r.f.busy() && r.drawnWithout==Arms && r.f.cue().serial==1);
    }
    // The seat is lost between the two eyes of a picture: the right one still shows what the left one did.
    {
        Fade f;
        (void)f.hide(Arms,true,0);
        (void)f.eye(0,1,1);f.kept(0);(void)f.eye(1,1,1);f.kept(1);
        (void)f.hide(Arms,true,10);f.at(2);
        (void)f.eye(0,2,1'000'000);
        const auto l=f.eye(0,3,101'000'000);
        CHECK(l.draw && l.progress>.2f && l.progress<.3f);
        for(unsigned k=0;k<=kLinger;++k) (void)f.hide(Arms,false,20);
        CHECK(!f.busy());
        const auto q=f.eye(1,3,101'000'000);
        CHECK(q.draw && q.progress==l.progress && q.lids==l.lids && !f.eye(0,4,112'000'000).draw && !f.eye(1,5,112'000'000).draw);
    }
    // The pictures stop in the middle (a scene): not stuck.
    {
        Fade f;
        (void)f.hide(Arms,true,0);
        (void)f.eye(0,1,1);f.kept(0);(void)f.eye(1,1,1);f.kept(1);
        CHECK(f.hide(Arms,true,10)==Arms && f.busy());
        CHECK(f.hide(Arms,true,10+kStuck+1)==Arms && !f.busy());
        CHECK(f.hide(0,true,3000)==Arms && f.busy());                   // and the next one begins
    }
    std::puts("part_fade ok");
    return 0;
}
