// The seat keeps to the lock sight while the own AC swings itself (seat_steady.hpp): how much is left of the torso's turn, no jump where it
// begins and ends, back to the torso when the foe strikes, the eye and the covers stay with the core.
#include "seat_steady.hpp"
#include "view_choice.hpp"
#include "pause_settings.hpp"
#include <cstdio>
#include <initializer_list>
using namespace ac6;
using steady::Amount;
using steady::Doer;
#define CHECK(c) do{if(!(c)){std::printf("seat_steady line %d: %s\n",__LINE__,#c);return 1;}}while(0)
namespace {
constexpr float degree=.01745329f,units=Limits{}.unitsPerMetre;
constexpr XrTime frame=1000000000/90;
float apart(Vec a,Vec b){auto d=minus(a,b);return std::sqrt(dot(d,d));}
Camera look(float yaw,float pitch,Vec at={3,4,5}){
    yaw*=degree;pitch*=degree;
    const Vec f{std::sin(yaw)*std::cos(pitch),std::sin(pitch),std::cos(yaw)*std::cos(pitch)},r{std::cos(yaw),0,-std::sin(yaw)};
    return {r,cross(f,r),f,at};
}
float from(const Camera& a,const Camera& b){return steady::angleOf(steady::between(a,b))/degree;}
Camera swung(const Camera& c,Vec axis,float angle){
    return steady::turned(c,steady::turnBy(scale(axis,angle*degree/std::sqrt(dot(axis,axis)))));
}
// One AC, frame by frame.
struct Run {
    steady::Seat seat;XrTime now=1000;
    Camera ground=look(20,0),aim=look(20,0);
    Rot last{};
    float step{};                      // of the seat, against the sight, in the last frame
    float turn{};                      // and in the world
    std::optional<Camera> level{},stands{},was{};
    bool first=true,plain=true;
    Camera go(const Camera& torso,Amount amount,Doer doer,bool may=true,XrTime dt=frame){
        now+=dt;
        const auto held=seat.apply(now,aim,ground,torso,7,amount,doer,may,0,level,steady::kSwift,stands);
        plain=!held;
        const Camera is=held?*held:torso;
        const Rot here=steady::between(steady::sight(aim,ground).value_or(ground),is);
        step=first?0:steady::angleOf(body::mul(inverse(last),here))/degree;
        first=false;
        last=here;
        turn=was?from(*was,is):0;
        was=is;
        return is;
    }
};
}
int main(int argc,char**){
    const bool told=argc>1;
    // The first value is "medium" (the user's words of 2026-12-24 and -25), also for a setting that is broken; "off" is only there when it was chosen. What an earlier version
    // kept means the same: 1 was "small", 20 degrees, and 2 "large", locked.
    {
        using namespace viewchoice;
        static_assert(kSteadyMade && kAll[Steady].first==int(Amount::medium) && kAll[Steady].most==3 && int(Amount::off)==0 && int(Amount::medium)==1 && int(Amount::high)==2 && int(Amount::low)==3);
        for(int v=0;v<=3;++v){const wchar_t kept[]{wchar_t(L'0'+v),0};CHECK(parse(HeadBob,kept,1)==v);}        // what was chosen with an earlier version stays, also what was the first value then (186)
        CHECK(parse(HeadBob,L"",0)==3 && parse(HeadBob,L"4",1)==3 && get(HeadBob)==3);
        for(const wchar_t* broken:{L"",L"4",L"9",L"-",L"x"}) CHECK(Amount(parse(Steady,broken,broken[0]?1u:0u))==Amount::medium);
        CHECK(Amount(parse(Steady,L"0",1))==Amount::off && Amount(parse(Steady,L"1",1))==Amount::medium && Amount(parse(Steady,L"2",1))==Amount::high && Amount(parse(Steady,L"3",1))==Amount::low && Amount(get(Steady))==Amount::medium);
    }
    // The sight: heading of the camera, level, its pitch like the seat's own.
    {
        const auto ground=look(0,0);
        for(float yaw:{0.f,70.f,-175.f}) for(float pitch:{0.f,-20.f,34.f}){
            const auto to=steady::sight(look(yaw,pitch),ground);
            CHECK(to && from(*to,look(yaw,pitch))<.05f);
        }
        const auto top=steady::sight(look(30,80),ground),down=steady::sight(look(30,-81),ground);
        CHECK(top && down && from(*top,look(30,45))<1.f && from(*down,look(30,-45))<1.f);
        CHECK(std::abs(top->right.y)<1e-5f && std::abs(down->right.y)<1e-5f);
        CHECK(!steady::sight({{1,0,0},{0,0,0},{0,0,1},{}},ground));
    }
    // What is left, for a turn about any axis, a whole one included.
    const Vec axes[]={{0,1,0},{1,0,0},{0,0,1},{1,1,0},{-.3f,1,.6f}};
    float most=0;
    for(const Vec axis:axes){
        float before=0;
        for(float a=0;a<=360;a+=2){
            const auto turn=steady::turnBy(scale(axis,a*degree/std::sqrt(dot(axis,axis))));
            const float little=apart(steady::left(turn,Amount::medium),{})/degree,none=apart(steady::left(turn,Amount::high),{}),more=apart(steady::left(turn,Amount::low),{})/degree;
            CHECK(more<=30.001f && std::abs(more-1.5f*little)<.01f);
            CHECK(little<=20.001f && none==0 && std::abs(little-20*std::abs(std::sin(a*degree)))<.01f);
            CHECK(std::abs(little-before)<.8f);
            most=std::max(most,before=little);
        }
    }
    CHECK(most>19.99f);
    // Nothing to do: nothing is touched, to the last bit; the same for "off" in the middle of a blade, and while the pilot has no AC.
    {
        Run r;
        for(int i=0;i<30;++i) {r.go(swung(r.aim,{0,1,0},float(i)),Amount::medium,i%2?Doer::none:Doer::unknown);CHECK(r.plain);}
        for(int i=0;i<30;++i) {r.go(swung(r.aim,{0,1,0},4.f*i),Amount::off,Doer::own);CHECK(r.plain);}
        for(int i=0;i<30;++i) {r.go(swung(r.aim,{0,1,0},4.f*i),Amount::high,Doer::own,false);CHECK(r.plain);}
        for(int i=0;i<30;++i) {r.go(swung(r.aim,{0,1,0},4.f*i),Amount::high,Doer::foe);CHECK(r.plain);}
    }
    // A blade, 110 degrees within the first frames, a spin after it, and back. The aim turns all the while.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const Vec axis:axes) for(const bool atOnce:{false,true}){
        Run r;
        for(int i=0;i<10;++i) r.go(swung(r.aim,axis,4),amount,Doer::none);
        CHECK(r.plain);
        float worst=0,furthest=0,torso=0;
        auto on=[&](int frames,float to,Doer doer,int hush=0){      // turns the torso evenly to `to`
            const float begin=torso;
            for(int i=1;i<=frames;++i){
                torso=begin+(to-begin)*i/frames;
                r.aim=look(20+.3f*float(r.now/frame%200),5);
                const Camera sight=*steady::sight(r.aim,r.ground);
                const auto is=r.go(swung(sight,axis,torso),amount,doer);
                if(i<=hush) continue;
                worst=std::max(worst,r.step);
                furthest=std::max(furthest,from(sight,is));
            }
        };
        torso=4;
        on(atOnce?1:6,110,Doer::own);
        CHECK(worst<4.f);                                          // the torso went 18 degrees a frame, or all of it in one
        on(30,470,Doer::own);                                      // a whole spin more
        CHECK(!r.plain && worst<(amount==Amount::low?5.5f:4.f) && furthest<(amount==Amount::low?34.5f:amount==Amount::medium?24.5f:4.6f));
        on(9,470,Doer::none);                                      // less than kHold between two swings
        CHECK(!r.plain && r.seat.active());
        on(20,400,Doer::own);
        const auto early=r.seat.take();
        CHECK(!early);
        worst=0;
        on(30,364,Doer::none);
        on(90,364,Doer::none);
        CHECK(r.plain && worst<4.f);
        const auto seen=r.seat.take();
        CHECK(seen && !seen->struck && seen->torso>170 && seen->by==Doer::own && seen->seat<(amount==Amount::low?34.5f:amount==Amount::medium?24.5f:4.6f) && seen->seconds>.6f);
        CHECK(!r.seat.take());
    }
    // The sight leaps: an assault boost passes the target of the assist (tug-5: 24.6 degrees in one frame, 170 in .4 s, and the AC comes round after it as fast). The seat goes at 200
    // degrees a second at most, all in all, is there within .8 s but for 22 degrees (small: but for what it may leave, 32) and, softly, within 1.3 s but for 3, and gives itself back to the torso without a jump: also when the motion is over on the way, `ends` seconds into the leap,
    // where the AC runs past the seat. The same up and down. What a stick does goes through to the last bit.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const int hertz:{72,90,144}) for(const float leap:{-168.f,-60.f,108.f}) for(const bool up:{false,true}) for(const float ends:{.05f,.12f,.16f,.2f,.24f,.3f,.9f}){
        if(up && std::abs(leap)>70) continue;
        Run r;const float dt=1.f/float(hertz);float held=0,given=0,late=0,there=-1,wholly=-1;
        for(int i=0;i<4*hertz;++i){
            const float t=float(i)*dt-1,x=t<0?0:1-std::exp(-t/.11f),follows=t<.1f?0:std::min(1.f,(t-.1f)/.35f);
            const auto at=[&](float part){return up?look(20,-leap/2+leap*part):look(20+leap*part,5);};
            r.aim=at(x);
            const Doer doer=t<-.7f || t>ends?Doer::none:Doer::own;
            const auto is=r.go(swung(*steady::sight(at(follows),r.ground),{1,0,.3f},t<-.7f?2.f:t<ends?25.f:std::max(2.f,25-(t-ends)*90)),amount,doer,true,XrTime(1e9f*dt));
            if(t<-.1f) continue;
            (r.seat.fixed()?held:given)=std::max(r.seat.fixed()?held:given,r.turn*float(hertz));
            const float off=from(*steady::sight(r.aim,r.ground),is);
            late=std::max(late,off);
            if(off>(amount==Amount::low?32.f:22.f)) there=t;
            if(amount==Amount::high && off>3) wholly=t;
        }
        if(told) std::printf("amount %d %3d Hz leap %4.0f up %d ends %.2f: held %3.0f deg/s, given back %3.0f, behind %3.0f, there %.2f s, wholly %.2f, plain %d\n",int(amount),hertz,leap,up,ends,held,given,late,there,wholly,r.plain);
        CHECK(r.plain && held<202 && given<150 && there<.8f && wholly<1.3f);
        CHECK(std::abs(leap)<150 || late>70);              // it does lag: the whole leap in one go is what it must not do
    }
    for(const float pace:{0.f,115.f,190.f}){                    // degrees a second, to the side; and 29 up and down
        Run r;steady::Seat free;XrTime now=1000;
        for(int i=0;i<400;++i){
            const Doer doer=i%200<20?Doer::none:i%200<110?Doer::own:i%200<150?Doer::struck:Doer::none;
            r.aim=look(20+pace*float(i)/90,10*std::sin(float(i)*.05f));
            const Camera torso=swung(*steady::sight(r.aim,r.ground),{1,1,0},30);
            const auto is=r.go(torso,Amount::medium,doer),same=free.apply(now+=frame,r.aim,r.ground,torso,7,Amount::medium,doer,true,0,{},0).value_or(torso);
            CHECK(apart(is.forward,same.forward)==0 && apart(is.up,same.up)==0 && apart(is.right,same.right)==0);
        }
    }
    {   // On a monitor the picture is the sight, and the seat stays with it however fast the mouse is.
        steady::Seat seat;XrTime now=1000;const auto ground=look(20,0);
        for(int i=0;i<60;++i){
            const auto aim=look(i<30?20.f:20.f+25*float(i-29),0);
            const auto is=seat.apply(now+=frame,aim,ground,aim,7,Amount::high,Doer::own,true,0,{},0);
            CHECK(is && from(*is,*steady::sight(aim,ground))<.05f);
        }
    }
    // STB in what the foe does (143). The torso is thrown over as in a stagger, 40 to 105 degrees within .1 to .3 s, and comes back within two seconds; the sight trembles with
    // the blow, and the pilot turns it. What is left of it is a part of 30 or of 20 degrees, or nothing, the trembling does not come through, and nothing jumps.
    const auto part=[](Amount a){return a==Amount::low?30.f:a==Amount::medium?20.f:0.f;};
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const Vec axis:axes) for(const float to:{40.f,64.f,105.f}) for(const int rises:{9,27}) for(const float stick:{0.f,90.f}){
        Run r;float yaw=20,worst=0,furthest=0,shakes=0;
        for(int i=0;i<240;++i){
            const bool struck=i>=10 && i<190;const float t=float(i-10)/90;
            const float a=i<10?2:2+to*(i<10+rises?float(i-10)/rises:std::max(0.f,1-(float(i-10-rises)/90)/1.6f));
            if(struck && t>.5f) yaw+=stick/90;
            const float tremble=struck?.4f*std::sin(float(i)*2.1f):0;
            r.aim=look(yaw+tremble,5+tremble);
            const Camera sight=*steady::sight(r.aim,r.ground);
            const auto is=r.go(swung(look(yaw,5),axis,a),amount,struck?Doer::struck:Doer::none);
            if(i<10){CHECK(r.plain);continue;}
            worst=std::max(worst,r.turn);
            if(struck){CHECK(r.seat.fixed());if(t>.15f) furthest=std::max(furthest,from(sight,is));}
            if(struck && amount==Amount::high && stick==0 && t>.3f) shakes=std::max(shakes,r.turn);
        }
        CHECK(furthest<part(amount)+.9f && worst<2.6f && shakes<.01f);     // locked, .6 degrees for the trembling to either side in both axes
        CHECK(r.plain);
        const auto seen=r.seat.take();
        CHECK(seen && seen->by==Doer::struck && !seen->struck && seen->torso>to-12 && seen->seat<part(amount)+3.5f);
    }
    // Off, nothing of it, to the last bit, whatever comes.
    {
        Run r;r.level=look(50,0);
        const Doer all[]={Doer::struck,Doer::flinch,Doer::down,Doer::foe,Doer::own,Doer::none,Doer::leap};
        for(int i=0;i<210;++i){r.stands=r.ground;r.go(swung(r.aim,{1,1,0},3.f*i),Amount::off,all[i/7%7]);CHECK(r.plain && r.seat.calm()==0 && !r.seat.fixed());}
    }
    // A jump (171), as recorded: the crouch, 22 degrees down within .1 s, the push, 14 up, 15 down on the way up, 2 in the flight, a hard landing, 30 down, and the walk after it, into which
    // the game blends. The AC turns, the pilot aims to the side and up and down, and the AC may fly any way under the sight. The seat turns with the AC to the last tenth of a degree, its
    // pitch is that of the aim and a part of the lean, 30 or 20 degrees * sin, or nothing, and it goes over at both ends without a jump.
    const auto heading=[](const Camera& c){return std::atan2(c.forward.x,c.forward.z)/degree;};
    const auto down=[](float t){
        const float at[][2]={{0,0},{.1f,22},{.27f,-13.6f},{.6f,15},{1.f,2},{1.8f,2},{2.1f,30},{2.5f,28},{3.3f,0},{9,0}};
        for(int i=1;i<10;++i) if(t<at[i][0]){const float x=(t-at[i-1][0])/(at[i][0]-at[i-1][0]);return at[i-1][1]+(at[i][1]-at[i-1][1])*x*x*(3-2*x);}
        return 0.f;};
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const float aside:{0.f,90.f,175.f}) for(const float turns:{0.f,100.f}) for(const bool aims:{false,true}) for(const int hertz:{72,90,144}){
        Run r;const float dt=1.f/float(hertz);float worst=0,beside=0,lean=0,own=0,calm=0;
        for(int i=0;i<5*hertz;++i){
            const float t=float(i)*dt-.3f,yaw=20+turns*t,pitch=aims?20*std::sin(t*2):0,d=t<0?0:down(t);
            r.aim=look(yaw+aside,pitch);r.ground=look(yaw,0);r.stands=steady::upright(look(yaw,pitch),r.ground,pitch*degree);
            const Camera torso=look(yaw,pitch-d);const bool leaps=t>=0 && t<2.6f;
            const Camera is=r.go(torso,amount,leaps?Doer::leap:Doer::none,true,XrTime(1e9f*dt));
            if(t<0){CHECK(r.plain && !r.seat.leaps());continue;}
            if(leaps) CHECK(r.seat.leaps() && !r.plain);
            beside=std::max(beside,std::abs(std::remainder(heading(is)-heading(torso),360.f)));
            const float off=std::asin(is.forward.y)/degree-pitch;
            if(leaps) lean=std::max(lean,std::abs(off));
            own=std::max(own,d);calm=std::max(calm,r.seat.calm());
            worst=std::max(worst,r.turn*float(hertz)-turns-(aims?40.f:0.f));
        }
        if(told) std::printf("jump: amount %d aside %3.0f turns %3.0f aims %d %3d Hz: the torso leans %4.1f, the seat %4.1f, beside it %.2f, turns %3.0f deg/s\n",int(amount),aside,turns,aims,hertz,own,lean,beside,worst);
        CHECK(own>29.9f && beside<.1f && lean<part(amount)*.5f+.2f && calm>.99f);
        if(amount==Amount::high) CHECK(lean<.05f);
        CHECK(worst<(amount==Amount::low?130.f:amount==Amount::medium?95.f:50.f));      // the crouch itself goes at 330
        CHECK(r.plain && r.seat.calm()==0);
        const auto seen=r.seat.take();
        CHECK(seen && seen->by==Doer::leap && !seen->struck && seen->torso>29 && seen->seat<part(amount)*.5f+.3f);
    }
    // The crouch as the game draws it (jump-2, 2026-12-26, 75 frames a second): 8.7 degrees in the first frame, 36 in the third one of the push. The seat takes no part in the first, and
    // never goes faster than in the jump above.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const int hertz:{72,90,144}) for(const float pitch:{0.f,-30.f}){
        const float at[]={8.7f,8.7f,8.8f,8.8f,8.9f,8.9f,9.f,9.1f,9.2f,9.4f,9.5f,9.6f,9.9f,10.2f,10.5f,16.2f,31.1f,36.2f,34.9f,33.6f,30.6f,27.5f,24.f,20.1f,16.2f,12.8f,9.4f,6.7f,4.6f,2.6f,1.9f,1.2f,.5f,.1f};
        Run r;r.ground=look(20,0);r.aim=look(20,pitch);r.stands=steady::upright(look(20,pitch),r.ground,pitch*degree);float first_=-1,worst=0,lean=0;
        for(int i=-20;i<hertz;++i){
            const int k=i*75/hertz;const float d=i<0 || k>=int(std::size(at))?0:at[k];
            const Camera is=r.go(look(20,pitch-d),amount,i<0?Doer::none:Doer::leap,true,XrTime(1e9f/float(hertz)));
            if(i<0) continue;
            if(i==0) first_=r.turn;
            worst=std::max(worst,r.turn*float(hertz));lean=std::max(lean,std::abs(std::asin(is.forward.y)/degree-pitch));
        }
        if(told) std::printf("crouch: amount %d %3d Hz aim %3.0f: the first frame turns the seat by %.2f, at most %3.0f deg/s, it leans %4.1f\n",int(amount),hertz,pitch,first_,worst,lean);
        CHECK(first_>=0 && first_<.6f && lean<part(amount)*.6f+.2f && worst<(amount==Amount::low?130.f:amount==Amount::medium?95.f:50.f));
    }
    // Nobody knows where the AC stands: the torso itself.
    {
        Run r;
        for(int i=0;i<60;++i){r.go(swung(r.aim,{1,0,0},float(i%20)),Amount::high,Doer::leap);CHECK(r.plain && !r.seat.leaps());}
        CHECK(!steady::upright(look(20,89),look(20,0),0) && !steady::upright(look(20,0),look(20,0),std::nanf("")));
        const auto to=steady::upright(swung(look(70,0),{0,0,1},12),look(20,0),.3f);
        CHECK(to && from(*to,look(70,.3f/degree))<.05f);
    }
    // A blade that ends in the air: the torso is still turned aside by 45 degrees and comes back within half a second, and that is a jump by its number. The seat does not swing out to it.
    // Then a blade out of the flight, 110 degrees within the first frame. And a light hit, a stagger and a quick boost in it. No jump at any of the seams.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const Doer next:{Doer::own,Doer::flinch,Doer::struck}) for(const float turns:{0.f,60.f}){
        Run r;float worst=0,out=0;
        for(int i=0;i<600;++i){
            const float t=float(i)/90,yaw=20+turns*t;r.ground=look(yaw,0);r.aim=look(yaw,5);
            const bool hits=t>=3 && t<3.6f;
            const float aside=t<.2f?0:t<.3f?45*(t-.2f)/.1f:t<.6f?45:t<1.1f?90*(1.1f-t):!hits?0:next==Doer::flinch?12*(3.6f-t)/.6f:110*std::min(1.f,(3.6f-t)/.3f);
            const Camera body=look(yaw+aside,5-(t<.6f || t>6?0.f:12.f));r.stands=steady::upright(body,r.ground,5*degree);
            const Doer doer=t<.2f || t>6?Doer::none:t<.6f?Doer::own:hits?next:Doer::leap;
            const Camera is=r.go(body,amount,doer);
            worst=std::max(worst,r.turn-turns/90);
            if(t>.6f && t<2.9f) out=std::max(out,std::abs(std::remainder(heading(is)-yaw,360.f)));
            if(t>2.f && t<2.9f) CHECK(r.seat.leaps() && std::abs(std::asin(is.forward.y)/degree-5+part(amount)*.208f)<.2f);      // sin 12
        }
        if(told) std::printf("seams: amount %d with %d, turning %2.0f: in one frame %.2f, to the side after the blade %.1f\n",int(amount),int(next),turns,worst,out);
        CHECK(worst<2.f && out<part(amount)*.7072f+3.5f && r.plain);
    }
    // Coming back from the blade the torso swings through to the other side, 4 degrees a frame, as recorded. In that moment it is as good as on the sight: the seat does not go along.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}){
        Run r;float worst=0;
        for(int i=0;i<200;++i){
            const float t=float(i)/90,aside=t<.1f?0:t<.2f?450*(t-.1f):t<.5f?45:t<.6667f?45-360*(t-.5f):std::min(0.f,-15+50*(t-.6667f));
            const Camera body=look(20+aside,t<.5f?0.f:-10.f);r.stands=steady::upright(body,r.ground,0);
            r.go(body,amount,t<.1f?Doer::none:t<.5f?Doer::own:Doer::leap);
            if(t>.5f) worst=std::max(worst,r.turn);
            if(t>1.2f) CHECK(r.seat.leaps());          // it stands since .97 s
        }
        if(told) std::printf("through: amount %d: in one frame %.2f\n",int(amount),worst);
        CHECK(r.seat.leaps() && worst<(amount==Amount::high?.6f:2.5f));
    }
    // The AC goes on another way than the sight, 90 degrees aside, after a quick boost in the air: a second is waited for it, and then the seat turns with the AC again, evenly.
    for(const float spins:{0.f,200.f}){
        Run r;float worst=0;bool had=false;
        for(int i=0;i<300;++i){
            const float t=float(i)/90;const Camera body=look(110+spins*t,t<.1f?0.f:-10.f);r.stands=steady::upright(body,r.ground,0);
            const Camera is=r.go(body,Amount::high,t<.1f?Doer::none:t<.4f?Doer::own:Doer::leap);
            if(t>.45f && t<1.3f) CHECK(!r.seat.leaps());
            if(t>1.45f) CHECK(r.seat.leaps());
            if(t>.4f && r.seat.leaps()!=std::exchange(had,r.seat.leaps())) CHECK(r.turn<.3f);      // it starts from where it was, however fast the AC turns
            if(t>2.2f) CHECK(from(is,look(110+spins*t,0))<.05f);
            if(t>.4f) worst=std::max(worst,r.turn-spins/90);
        }
        CHECK(worst<3.f);                              // 90 degrees in .57 s
    }
    // The way after the sight, slower than its limit, is the sight to the last bit.
    {
        steady::Chase chase;const auto ground=look(20,0);
        for(int i=0;i<200;++i){const auto to=*steady::sight(look(20+1.7f*float(i),9*std::sin(float(i)*.05f)),ground),is=chase.apply(to,ground,1.f/90,1.f/90,steady::kSwift,true);CHECK(apart(is.forward,to.forward)==0 && apart(is.up,to.up)==0 && apart(is.right,to.right)==0);}
    }
    // A light hit: 12 degrees at .1 s and gone after .6 s, while the AC leans 9 degrees into its boost. The seat keeps the lean, not the jerk, and is not pulled upright.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const Vec axis:axes){
        Run r;const Vec into{1,0,0};float worst=0,jerk=0;
        const auto jerked=[](float t){return t<0 || t>.6f?0.f:t<.1f?12*t/.1f:12*(.6f-t)/.5f;};
        for(int i=0;i<200;++i){
            const float t=float(i-20)/90;const bool on=t>=0 && t<.8f;
            const Camera leaned=swung(*steady::sight(r.aim,r.ground),into,9);
            const auto is=r.go(swung(leaned,axis,jerked(t)),amount,on?Doer::flinch:Doer::none);
            jerk=std::max(jerk,from(leaned,is));worst=std::max(worst,r.turn);
        }
        CHECK(r.plain && worst<1.2f && jerk<part(amount)*.2080f+.06f);     // sin 12
        const auto seen=r.seat.take();
        CHECK(seen && seen->by==Doer::flinch && std::abs(seen->torso-12)<1.1f && seen->seat<part(amount)*.2080f+.06f);
    }
    // One upon the other for four seconds, and the boost is long over: the lean of the first is not kept for ever, and nothing leaps when they end.
    {
        Run r;float worst=0;
        for(int i=0;i<10;++i) r.go(swung(*steady::sight(r.aim,r.ground),{1,0,0},9),Amount::high,Doer::none);
        for(int i=0;i<360;++i){r.go(swung(*steady::sight(r.aim,r.ground),{1,0,0},std::max(0.f,9-float(i)*.2f)),Amount::high,Doer::flinch);worst=std::max(worst,r.turn);}
        CHECK(from(*r.was,*steady::sight(r.aim,r.ground))<.6f && worst<.2f);
        for(int i=0;i<60;++i){r.go(*steady::sight(r.aim,r.ground),Amount::high,Doer::none);worst=std::max(worst,r.turn);}
        CHECK(r.plain && worst<.2f);
    }
    // A light hit in a boost, a stagger right in it, and a light hit as that one ends: from the lean over to upright and on, softly.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}){
        Run r;float worst=0;
        for(int i=0;i<400;++i){
            const float t=float(i)/90,a=t<.5f?9:t<.6f?9+61*(t-.5f)/.1f:t<2?70:std::max(0.f,70-(t-2)*90);
            r.go(swung(*steady::sight(r.aim,r.ground),{1,0,.3f},a),amount,t<.1f?Doer::none:t<.5f?Doer::flinch:t<2.4f?Doer::struck:t<3.2f?Doer::flinch:Doer::none);
            worst=std::max(worst,r.turn);
        }
        CHECK(worst<2.4f && r.plain);
    }
    // A stagger, shot down in it, lying there at 43 and at 120 degrees while the camera goes where it likes, getting up, where the bones jump by 62 degrees in one frame, and on: against
    // the horizon a part of 30 or 20 degrees or nothing, and no jump at any of the seams. Then the seat is the torso's again.
    for(const Amount amount:{Amount::low,Amount::medium,Amount::high}) for(const float lies:{43.f,120.f}) for(const bool blade:{false,true}){
        Run r;float worst=0,leans=0,calm=0,lets=0,was=0;
        const auto level=look(-30,0);r.level=level;
        for(int i=0;i<900;++i){
            const float t=float(i)/90;
            const Doer doer=t<.3f?(blade?Doer::own:Doer::none):t<1?Doer::struck:t<6?Doer::down:Doer::none;    // 5 s on the ground, the last of it getting up
            const float a=t<.3f?(blade?90*t/.3f:2):t<1?60*std::min(1.f,(t-.3f)/.1f):t<5?60+(lies-60)*std::min(1.f,(t-1)/.4f):std::max(1.f,(lies>62?lies-62:62-lies)*(1-(t-5)/.9f));
            r.aim=t<1?look(20,5):t<6?look(20+60*(t-1),-20):look(-12,3);                                         // up again the camera is somewhere else than it was
            const Camera torso=swung(t<1 || t>=6?*steady::sight(r.aim,r.ground):level,{1,0,.4f},a);
            const auto is=r.go(torso,amount,doer,t<1 || t>=6 || doer==Doer::down);
            if(i>1) worst=std::max(worst,r.turn);
            if(t>=1.8f && t<6) leans=std::max(leans,from(level,is));
            if(t>.5f && t<6) CHECK(r.seat.calm()>.99f && r.seat.fixed());
            if(t>8) calm=std::max(calm,r.seat.calm());
            if(!r.plain) lets=t;
            CHECK(std::abs(r.seat.calm()-was)<.2f);was=r.seat.calm();                 // the own head is held in a tenth of a second, and let go of in three
        }
        CHECK(leans<part(amount)+.1f && worst<2.6f && calm==0 && r.plain && lets>6.2f && lets<6.9f);      // it stands along the sight: no waiting for the way it lay
        const auto seen=r.seat.take();
        CHECK(seen && seen->by==Doer::down);
    }
    // Nobody knows where level is, or nobody aims: struck then, and level alone.
    {
        Run r;const auto torso=swung(*steady::sight(r.aim,r.ground),{1,0,0},50);
        for(int i=0;i<90;++i){r.aim=look(20+(i?.4f*std::sin(float(i)*2.1f):0),0);r.go(torso,Amount::high,Doer::down);if(i>30) CHECK(r.turn<.01f);}
        CHECK(!r.plain && from(*r.was,look(20,0))<.6f);
        r.level=look(-60,0);
        for(int i=0;i<90;++i) r.go(torso,Amount::high,Doer::down);
        CHECK(from(*r.was,*r.level)<.01f);
        r.aim={};r.aim.right={0,0,0};
        for(int i=0;i<90;++i){r.go(torso,Amount::high,Doer::down);CHECK(!r.plain && from(*r.was,*r.level)<.01f);}
    }
    // Hit in the middle of an own blade that goes on: the blade's own way of holding, as ever. A pause in a stagger: nothing swings over.
    {
        Run r;const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},70);
        for(int i=0;i<60;++i) r.go(torso,Amount::high,Doer::own);
        CHECK(r.seat.calm()==0);
        const auto is=r.go(torso,Amount::high,Doer::struck,true,600000000);
        CHECK(from(is,*steady::sight(r.aim,r.ground))<.05f && r.seat.calm()==1 && r.step<.05f);
        CHECK(from(r.go(torso,Amount::high,Doer::none,true,600000000),torso)==0 && r.seat.calm()==0);
    }
    // The lamps of the nine buttons: STB and DMP are lit in every step but off, the others while they are changed (options::lamps, asked in every frame, whoever has changed it).
    {
        using namespace options;
        Set s;
        const auto bit=[](int row){for(size_t k=0;k<kPad.size();++k) if(kPad[k]==row) return 1u<<k;return 0u;};
        for(const int row:kPad) s.on[size_t(row)]=uint8_t(first(row));
        const unsigned both=bit(Steady)|bit(HeadBob),begins=lamps(s);
        CHECK(both && begins==both);                                   // as it comes: 20 degrees, 40 cm
        for(int v=0;v<=viewchoice::kAll[viewchoice::Steady].most;++v){s.on[Steady]=uint8_t(v);CHECK(((lamps(s)&bit(Steady))!=0)==(v!=0));}
        for(int v=0;v<=viewchoice::kAll[viewchoice::HeadBob].most;++v){s.on[HeadBob]=uint8_t(v);CHECK(((lamps(s)&bit(HeadBob))!=0)==(v!=0));}
        for(const int row:kPad) if(row!=Steady && row!=HeadBob){
            const int is=first(row);
            CHECK(!(lamps(s)&bit(row)));
            s.on[size_t(row)]=uint8_t(is?0:1);CHECK((lamps(s)&bit(row))!=0 && changed(s,row));
            s.on[size_t(row)]=uint8_t(is);
        }
        s.on[Steady]=s.on[HeadBob]=0;CHECK(lamps(s)==0);
        for(const int row:kPad) if(changed(s,row)) s.on[size_t(row)]=uint8_t(first(row));      // RST (addon.cpp, pressPad)
        CHECK(lamps(s)==both && s.on[Steady]==1 && s.on[HeadBob]==3);
    }
    // Struck in the middle, the torso 100 degrees off: back to it without a jump, within a second, also while the torso goes on.
    for(const float rate:{0.f,3.f}){
        Run r;
        float torso=0;
        for(int i=0;i<40;++i) r.go(swung(*steady::sight(r.aim,r.ground),{0,1,0},torso=std::min(100.f,torso+10)),Amount::high,Doer::own);
        float worst=0;int frames=0;
        while(!r.plain && frames<200){
            r.go(swung(*steady::sight(r.aim,r.ground),{0,1,0},torso+=rate),Amount::high,Doer::foe);
            worst=std::max(worst,r.step);
            ++frames;
        }
        CHECK(frames>30 && frames<90 && worst<2.6f+rate);
        const auto seen=r.seat.take();
        CHECK(seen && seen->struck);
        for(int i=0;i<20;++i) r.go(swung(r.aim,{0,1,0},torso),Amount::high,Doer::foe);
        CHECK(r.plain);
    }
    // The torso passes the sight between two swings: a gap below kHold does not end it, a longer one does.
    for(const int gap:{8,12}){
        Run r;
        const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},2);
        for(int i=0;i<30;++i) r.go(torso,Amount::high,Doer::own);
        for(int i=0;i<gap;++i) r.go(torso,Amount::high,Doer::none);
        CHECK(r.seat.take().has_value()==(gap>9));
    }
    // Changed over in the middle of a blade by the button: no jump either.
    {
        Run r;float worst=0;
        const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},90);
        for(int i=0;i<30;++i) r.go(torso,Amount::high,Doer::own);
        for(const Amount a:{Amount::low,Amount::medium,Amount::off,Amount::high,Amount::low,Amount::high}) for(int i=0;i<80;++i){r.go(torso,a,Doer::own);worst=std::max(worst,r.step);}
        CHECK(worst<3.f);
    }
    // A pause, another AC, the first frame: nothing swings over.
    {
        Run r;
        const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},90);
        auto is=r.go(torso,Amount::high,Doer::own);
        CHECK(from(is,*steady::sight(r.aim,r.ground))<.05f);
        is=r.go(torso,Amount::high,Doer::none,true,600000000);
        CHECK(r.plain && from(is,torso)==0 && !r.seat.active() && !r.seat.fixed());
        is=r.go(torso,Amount::medium,Doer::own,true,600000000);
        CHECK(std::abs(from(is,*steady::sight(r.aim,r.ground))-20)<.05f && r.seat.fixed());
    }
    // A hitch in the middle, of the way in and of the wait after the blade: it goes on where it was, a little further at most.
    for(const XrTime hitch:{XrTime(120000000),XrTime(450000000)}) for(const int at:{3,80}){
        Run r;
        const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},120);
        for(int i=0;i<5;++i) r.go(torso,Amount::high,Doer::none);   // the torso stands far off already: a long way in
        for(int i=0;i<at;++i) r.go(torso,Amount::high,Doer::own);
        r.go(torso,Amount::high,at==80?Doer::none:Doer::own,true,hitch);
        CHECK(!r.plain && (at==80?r.step<.1f:r.step>2 && r.step<10));   // no more than a tenth of a second of the way
    }
    // The game's camera cannot be used for a moment: the last sight holds. Longer than that: the torso, and no way back from it later.
    {
        Run r;
        const auto torso=swung(*steady::sight(r.aim,r.ground),{0,1,0},90);
        for(int i=0;i<30;++i) r.go(torso,Amount::high,Doer::own);
        const auto good=r.aim;
        r.aim={};r.aim.right={0,0,0};
        int kept=0;
        for(int i=0;i<30;++i){
            const auto is=r.go(torso,Amount::high,Doer::own);
            if(r.plain) break;
            CHECK(from(is,*steady::sight(good,r.ground))<.05f);
            ++kept;
        }
        CHECK(kept>=7 && kept<=10 && !r.seat.active());
        r.go(torso,Amount::high,Doer::own);
        CHECK(r.plain);
        r.aim=good;
        for(int i=0;i<3;++i){r.go(torso,Amount::high,Doer::own);CHECK(!r.plain);}
        r.aim={};r.aim.right={0,0,0};
        r.go(torso,Amount::high,Doer::own);
        CHECK(!r.plain);                                // the count begins anew
        // Never on the sight of before a pause.
        r.go(torso,Amount::high,Doer::own,true,600000000);
        CHECK(r.plain);
    }
    // The eye stays where the core has it, the covers of the arms where the AC has its arms. As the shader does it (monitorRotated).
    CoreFit fit;fit.id=8070;fit.eye={0,1.4f,.6f};fit.spine={0,.2f,.1f};fit.neck={0,1.97f,.56f};fit.head={0,2.05f,.57f};fit.left={-1.74f,1.78f,.25f};fit.right={1.74f,1.78f,.25f};
    CHECK(fit.valid());
    float off=0,without=0;
    for(const Vec axis:axes) for(const float a:{25.f,110.f,179.f}) for(const float pitch:{0.f,30.f}){
        const auto torso=look(40,-10,{120,-8,33});
        const BodySample still{1,8070,torso,fit,units};
        const auto leaned=body::pitched(still,pitch*degree,units);
        CHECK(leaned);
        const auto seat=steady::seated(*leaned,swung(leaned->torso,axis,a),units);
        CHECK(seat && seat->turn);
        const auto at=seat->locate(1,units),before=still.locate(1,units);
        CHECK(at && before && apart(at->position,before->position)<.01f*units && std::abs(from(*at,leaned->torso)-a)<.1f);
        for(Vec moved:{Vec{},Vec{.05f,-.11f,.08f}}){
            const Vec eye=plus(at->position,scale(moved,units));
            const auto cover=seat->lining(scale(moved,units),units);
            CHECK(cover.turn);
            const Vec joint[3]={fit.neck,fit.left,fit.right},kept[3]={cover.neck,cover.port,cover.starboard};
            for(int j=0;j<3;++j){
                const Vec d=scale(minus(joint[j],fit.spine),units);
                const Vec world=plus(torso.position,plus(scale(torso.right,d.x),plus(scale(torso.up,d.y),scale(torso.forward,d.z))));
                const Vec q=scale(minus(world,eye),1/units),seen{dot(q,at->right),dot(q,at->up),dot(q,at->forward)};
                const Rot t=cover.turn->w<0?Rot{-cover.turn->x,-cover.turn->y,-cover.turn->z,-cover.turn->w}:*cover.turn;
                const Vec v{t.x,t.y,t.z},c=scale(cross(v,seen),2);
                const Vec want=plus(eyePoint,plus(seen,plus(scale(c,std::sqrt(std::max(0.f,1-dot(v,v)))),cross(v,c))));
                off=std::max(off,apart(want,kept[j]));
                without=std::max(without,apart(plus(eyePoint,seen),kept[j]));
            }
        }
        // Turned twice is as good as once.
        const auto twice=steady::seated(*seat,swung(seat->torso,{0,1,0},20),units);
        CHECK(twice && std::abs(steady::angleOf(body::mul(inverse(*seat->turn),*twice->turn))/degree-20)<.1f);
    }
    CHECK(off<.003f && without>2.f);
    // The own head goes with the seat, however far: head_follow.hpp takes the limit from the caller.
    {
        const auto torso=look(0,0);body::Bone spine;spine.x=torso.right;spine.y=torso.up;spine.z=torso.forward;
        const auto far_=swung(torso,{0,1,0},150);
        CHECK(!headfollow::correction(spine,torso.position,torso,far_,units));
        const auto turn=headfollow::correction(spine,torso.position,torso,far_,units,3.2f);
        CHECK(turn && std::abs(steady::angleOf(turn->q)/degree-150)<.1f);
    }
    // The place where a motion begins: the torso as the live run of 12-24 had it, 0.47 m away in one frame with 31 degrees of the whole AC.
    for(const bool held:{true,false}){
        steady::Place place;XrTime t=1000;const Vec up{-.3f*units,.23f*units,.28f*units};const float far_=apart(up,{});Vec foot{10,20,30},eye=plus(foot,{0,9.4f*units,0}),shown=eye;
        float worst=0,later=0;int frames=0;
        for(int i=0;i<90;++i){
            foot=plus(foot,{.02f*units,0,0});eye=plus(eye,{.02f*units,0,0});
            if(i==30) eye=plus(eye,up);
            const Vec add=place.apply(t+=frame,eye,foot,i<30?.03f:-.55f,7,held && i>=30,units);
            const Vec is=plus(eye,add);
            if(i){worst=std::max(worst,apart(is,plus(shown,{.02f*units,0,0}))/units);}
            if(i==30 && held) CHECK(apart(is,plus(shown,{.02f*units,0,0}))<1e-3f*units);
            if(dot(add,add)>0) ++frames;
            if(i>30+int(.3f*90)+1) later=std::max(later,apart(add,{}));
            shown=is;
        }
        CHECK(later==0 && (held?worst<.027f && frames>=26 && frames<=28:std::abs(worst-far_/units)<1e-3f && frames==0));
    }
    // Nothing else is kept: a step without a tilt, a tilt that hardly moves the eye, a place far away, another AC, a pause. A second one adds to the first.
    {
        const auto once=[](Vec jump,float tilt,uint64_t source,XrTime dt){steady::Place p;(void)p.apply(1000,{0,9,0},{},0,7,true,units);return apart(p.apply(1000+dt,plus({0,9,0},jump),{},tilt,source,true,units),{});};
        CHECK(std::abs(once({.4f*units,0,0},.5f,7,frame)-.4f*units)<1e-4f*units);
        CHECK(once({.4f*units,0,0},.05f,7,frame)==0 && once({.1f*units,0,0},.5f,7,frame)==0 && once({1.2f*units,0,0},.5f,7,frame)==0);
        CHECK(once({.4f*units,0,0},.5f,8,frame)==0 && once({.4f*units,0,0},.5f,7,200000000)==0 && once({std::nanf(""),0,0},.5f,7,frame)==0);
        steady::Place p;(void)p.apply(1000,{},{},0,7,true,units);
        const Vec first=p.apply(1000+frame,{.4f*units,0,0},{},.5f,7,true,units),second=p.apply(1000+2*frame,{.4f*units,.3f*units,0},{},0,7,true,units);
        CHECK(first.x<0 && std::abs(second.y+.3f*units)<1e-4f*units && second.x<-.39f*units);
        p.reset();CHECK(apart(p.apply(1000+3*frame,{},{},0,7,true,units),{})==0);
    }
    // The own head goes along with a seat that is kept away: not beyond kFar by itself.
    {
        const auto torso=look(0,0);body::Bone spine;spine.x=torso.right;spine.y=torso.up;spine.z=torso.forward;auto kept=torso;kept.position=plus(kept.position,{.47f*units,0,0});
        CHECK(!headfollow::correction(spine,torso.position,torso,kept,units));
        const auto turn=headfollow::correction(spine,torso.position,torso,kept,units,3.2f,headfollow::kFar+.47f);
        CHECK(turn && std::abs(turn->t.x-.47f*units)<1e-4f*units);
    }
    // A stance shot: the torso stays turned for 0.75 s after the motion, then comes back within 0.3 s. The seat does not go out to it.
    for(const Amount amount:{Amount::medium,Amount::high}){
        Run r;const auto at=[&](float a){return swung(r.aim,{0,1,0},a);};float most_=0;
        for(int i=0;i<90;++i) (void)r.go(at(31),amount,Doer::own);
        for(int i=0;i<int(.80f*90);++i){const float a=31*std::clamp((.75f-float(i)/90)/.30f,0.f,1.f);most_=std::max(most_,from(r.go(at(a),amount,Doer::none),*steady::sight(r.aim,r.ground)));}
        CHECK(most_<(amount==Amount::medium?10.4f:3.f));   // 20 sin 31; and full lets go once the torso is within 3 degrees (kNear)
    }
    // HEAD BOB: off = the eye is where the torso has it.
    CHECK(body::leash(0)==0 && body::leash(1)==.10f && body::leash(2)==.20f && body::leash(3)==.40f && body::leash(-3)==0);
    // 40 cm (175): the head goes along that far and a hand's breadth more; up to 20 nothing is other than it was, nor what is taken off the bob.
    CHECK(headfollow::reachOf(0)==headfollow::kFar && headfollow::reachOf(.10f)==headfollow::kFar && headfollow::reachOf(.20f)==headfollow::kFar && headfollow::reachOf(.40f)>.5f);
    for(int v=0;v<3;++v){const auto c=body::soften(v);CHECK(c.keep==.5f && c.tau==.35f && c.limit==.12f);}
    CHECK(body::Leash::fault(.40f)>.8f && std::abs(body::Leash::fault(.20f)-.35f)<1e-6f);
    // A jump: down by .6 m, up by 1.5, down again, a landing with .9 m of give, in 2 s. What of it reaches the eye, and never in a jerk of its own.
    {
        const auto height=[](float s){return s<.25f?-.6f*std::sin(s/.25f*1.5708f):s<.6f?-.6f+1.5f*(s-.25f)/.35f:s<1.1f?.9f-.9f*(s-.6f)/.5f:s<1.3f?-.9f*std::sin((s-1.1f)/.2f*1.5708f):s<1.9f?-.9f+.9f*(s-1.3f)/.6f:0.f;};
        float whole[4]{},step[4]{},off[4]{};
        for(int v=0;v<4;++v){
            body::BobSoftener bob;body::Leash rope;const Camera root;float low=9,high=-9,was=0;
            for(int i=0;i<360;++i){
                const XrTime at=1'000'000'000+i*11'111'111ll;const float y=height(std::max(0.f,(i-90)/90.f));
                const Vec torso{0,y*units,0},eye=rope.apply(at,torso,bob.apply(at,root,torso,1,units,body::soften(v)),body::leash(v),false,units);
                const float e=eye.y/units;
                if(i) step[v]=std::max(step[v],std::abs(e-was));
                was=e;low=std::min(low,e);high=std::max(high,e);off[v]=std::max(off[v],std::abs(e-y));
            }
            whole[v]=high-low;
        }
        std::printf("a jump of %.2f m: with 10 cm %.2f, 20 cm %.2f, 40 cm %.2f; off the torso by up to %.2f %.2f %.2f; most in one frame %.3f, with 40 cm %.3f\n",whole[0],whole[1],whole[2],whole[3],off[1],off[2],off[3],step[0],step[3]);
        CHECK(off[0]<1e-5f && whole[3]<whole[2]-.25f && whole[3]>.3f && off[3]<=.4001f && off[3]>.25f && off[2]<=.2001f && step[3]<step[0]*1.25f);
    }
    {
        body::Leash leash;const Vec at{1,2,3},eye{1.05f*1,2.2f,3};XrTime t=1000;
        CHECK(apart(leash.apply(t,at,eye,body::leash(0),false,units),at)<1e-6f);
        for(int i=0;i<30;++i) (void)leash.apply(t+=frame,at,plus(at,{0,.5f*units,0}),body::leash(2),false,units);
        CHECK(std::abs(apart(leash.apply(t+=frame,at,plus(at,{0,.5f*units,0}),body::leash(2),false,units),at)-.20f*units)<.001f*units);
        for(int i=0;i<60;++i) (void)leash.apply(t+=frame,at,plus(at,{0,.5f*units,0}),body::leash(0),false,units);
        CHECK(apart(leash.apply(t+=frame,at,plus(at,{0,.5f*units,0}),body::leash(0),false,units),at)<1e-6f);
    }
    std::printf("seat_steady ok: 20 degrees leave %.2f at most, covers off by %.4f m (%.1f m without the turn)\n",most,off,without);
}
