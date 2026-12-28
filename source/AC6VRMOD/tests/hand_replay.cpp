// What the hands of a headset session did is kept (hand_line.hpp), and gives the same sticks when it is played again (hand_replay.hpp).
// With a path: a real hands.tsv, and how far the sticks of today are from what they said then.
#include "lean_hand.hpp"
#include "hand_replay.hpp"
#include <cmath>
#include <iostream>
using namespace ac6;
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";return 1;}}while(false)

namespace {
XrPosef pose(float yaw,Vec at){return {{0,std::sin(yaw/2),0,std::cos(yaw/2)},{at.x,at.y,at.z}};}
// Where the runtime sees a hand that is at `p` of the seat: HandInput::inSeat the other way round.
Vec seen(Vec p,const XrPosef& anchor){
    const Vec d=minus(p,eyePoint);
    return plus(anchor.position,rotate(anchor.orientation,{d.x,d.y,2-d.z}));
}
int real(const char* path){
    const auto frames=handreplay::read(path);
    CHECK(!frames.empty());
    Levers levers{};
    unsigned held[2]{},other[2]{};
    double worst=0;
    auto before=frames.front().time;
    for(const auto& f:frames){
        levers.toggle=f.toggle;
        levers.update(f.hands,f.pair());
        levers.ease(float(double(f.time-before)*1e-9));
        before=f.time;
        for(int i=0;i<2;++i){
            const auto& s=levers.side[i];
            held[i]+=f.held[i];other[i]+=s.latched!=f.held[i];
            if(s.latched && f.held[i]) worst=std::max(worst,double(std::hypot(s.axis.x-f.axis[i].x,s.axis.y-f.axis[i].y)));
        }
    }
    std::cout<<"frames "<<frames.size()<<" of "<<(frames.back().time-frames.front().time)/1'000'000'000<<" s, held "<<held[0]<<" "<<held[1]
             <<", held otherwise today "<<other[0]<<" "<<other[1]<<", farthest stick "<<worst<<"\n";
    return 0;
}
}
int main(int argc,char** argv){
    if(argc>1 && std::string_view(argv[1])!="-") return real(argv[1]);
    // Two hands of a person who moves in the seat, in a room that is turned and off the middle.
    std::string text=std::string("ms\t")+handline::columns+"\n";
    std::vector<handline::Seen> kept;
    Levers levers{};
    unsigned taken[2]{},let[2]{};
    float most=0;
    for(int n=0;n<1600;++n){
        handline::Seen s;
        s.time=5'000'000'000+n*11'111'111ll;
        s.anchor=pose(.7f,{.31f,-.22f,-1.4f});
        s.head=pose(.6f+.1f*std::sin(n*.01f),{.3f,1.1f,.2f});
        s.deck=n>40;s.toggle=n>=1200;
        Vec at_[2]{};
        for(int i=0;i<2;++i){
            const float t=n*.021f+i;
            // To the grip, a drive, a hand the cameras lose, and a grip that opens and closes.
            const float reach=std::min(1.f,n/60.f),drive=n>90?1.f:0.f;
            const Vec at=plus(grips[i],{.2f*(1-reach)+drive*.05f*std::sin(t),.15f*(1-reach)+.002f*std::sin(n*.7f),drive*.06f*std::sin(t*.6f)});
            at_[i]=at;
            auto& h=s.hands[i];
            const bool lost=n%400>=300 && n%400<312;
            h.force=true;
            h.tracked=h.oriented=!lost;
            h.unseen=lost?(n%400-299)*.0111f:0;
            h.pressure=n>70 && n%500<470?.6f:0;
            h.fingers=h.pressure>0?1.f:.2f;
            h.trigger=.5f+.5f*std::sin(t);h.stick={std::sin(t),std::cos(t)};
            h.click=n%50==0;h.primary=n%31==0;h.secondary=n%37==0;
            if(!lost){
                const Vec p=seen(at,s.anchor);
                h.position=p;
                const auto q=Handle::times(pose(.7f+.2f*std::sin(t),{}).orientation,leansWith({drive*.05f*std::sin(t),0,drive*.06f*std::sin(t*.6f)}));
                h.rotation={q.x,q.y,q.z,q.w};
            }
        }
        // In the second half the seat has been pulled, and the cabin leans under PITCH LOCK (BACKLOG 177).
        if(n>=800){s.home={0,.07f,-.05f};const float a=.35f*std::sin(n*.021f);s.tilt=after(pose(.3f*std::sin(n*.013f),{}).orientation,Rot{std::sin(a),0,0,std::cos(a)});}
        Pair pair{};pair.panel=Pair::shifted(s.anchor,scale(s.home,-1));pair.home=s.home;pair.tilt=s.tilt;pair.time=s.time;
        levers.toggle=s.toggle;
        levers.update(s.hands,pair);
        for(int i=0;i<2;++i){
            const bool was=n && kept.back().held[i];
            s.tip[i]=plus(at_[i],{.01f,.02f,.1f});s.presses[i]=unsigned(n/90+i);s.pressed[i]={.1f*i,.7f,.4f+n*1e-4f};s.feel=n%3;
            s.held[i]=levers.side[i].latched;s.axis[i]=levers.side[i].axis;
            taken[i]+=s.held[i] && !was;let[i]+=!s.held[i] && was;
            most=std::max(most,std::hypot(s.axis[i].x,s.axis[i].y));
        }
        CHECK(s.any()==(s.hands[0].tracked || s.hands[1].tracked || s.held[0] || s.held[1] || s.hands[0].unseen>0));
        kept.push_back(s);
        text+=std::to_string(1000+n*11)+'\t'+handline::line(s)+'\n';
    }
    CHECK(taken[0]>=2 && taken[1]>=2 && let[0]>=1 && let[1]>=1 && most>.4f);   // else this says nothing
    std::istringstream file(text);
    const auto got=handreplay::read(file,"/interaction_profiles/valve/index_controller");
    CHECK(got.size()==kept.size());
    // Every number comes back, and the sticks do the same with them.
    Levers again{};
    const auto same=[](auto a,auto b,float by){return std::abs(a.x-b.x)<by && std::abs(a.y-b.y)<by && std::abs(a.z-b.z)<by;};
    for(size_t n=0;n<got.size();++n){
        const auto& a=kept[n];const auto& b=got[n];
        CHECK(b.ms==1000+n*11 && a.time==b.time && a.deck==b.deck && a.toggle==b.toggle);
        CHECK(same(a.home,b.home,1e-5f) && same(a.tilt,b.tilt,1e-5f) && std::abs(a.tilt.w-b.tilt.w)<1e-5f);
        CHECK(same(b.pair().anchor().position,a.anchor.position,2e-5f) && b.pair().tilted()==Pair::leans(b.tilt));
        CHECK(same(a.anchor.position,b.anchor.position,1e-5f) && same(a.anchor.orientation,b.anchor.orientation,1e-5f) &&
              same(a.head.position,b.head.position,1e-5f) && same(a.head.orientation,b.head.orientation,1e-5f));
        again.toggle=b.toggle;
        again.update(b.hands,b.pair());
        for(int i=0;i<2;++i){
            const auto& x=a.hands[i];const auto& y=b.hands[i];
            CHECK(x.tracked==y.tracked && x.oriented==y.oriented && x.force==y.force && x.click==y.click && x.primary==y.primary &&
                  x.secondary==y.secondary && a.held[i]==b.held[i]);
            CHECK(same(x.position,y.position,1e-5f) && same(x.rotation,y.rotation,1e-5f) && std::abs(x.rotation.w-y.rotation.w)<1e-5f);
            CHECK(std::abs(x.pressure-y.pressure)<1e-4f && std::abs(x.fingers-y.fingers)<1e-4f && std::abs(x.trigger-y.trigger)<1e-4f &&
                  std::abs(x.unseen-y.unseen)<1e-4f && std::abs(x.stick.x-y.stick.x)<1e-4f && std::abs(x.stick.y-y.stick.y)<1e-4f);
            CHECK(y.hold.forward.x==handhold::of("/interaction_profiles/valve/index_controller",i).forward.x);
            CHECK(same(a.tip[i],b.tip[i],1e-5f) && a.presses[i]==b.presses[i] && same(a.pressed[i],b.pressed[i],1e-5f) && a.feel==b.feel);
            CHECK(again.side[i].latched==a.held[i]);
            CHECK(std::hypot(again.side[i].axis.x-a.axis[i].x,again.side[i].axis.y-a.axis[i].y)<.004f);
        }
    }
    // A run that was cut off in the middle of a line, a file of another version, and nothing.
    {   // One of a version until 42p, without the seat and the lean.
        std::string before=text,out_;
        std::istringstream rows(before);
        for(std::string row;std::getline(rows,row);){
            for(int k=0;k<7;++k) row.erase(row.rfind('\t'));
            out_+=row+'\n';
        }
        std::istringstream was(out_);
        const auto had=handreplay::read(was);
        CHECK(had.size()==kept.size() && !had.back().pair().tilted() && same(had.back().anchor.position,kept.back().anchor.position,1e-5f) && had.back().feel==kept.back().feel);
    }
    std::istringstream cut(text.substr(0,text.size()-200)),old("ms\ttime\n1\t2\n"),none("");
    CHECK(handreplay::read(cut).size()==kept.size()-1 && handreplay::read(old).empty() && handreplay::read(none).empty());
    const std::string names=handline::columns,one=handline::line(kept[500]);
    CHECK(std::count(names.begin(),names.end(),'\t')==std::count(one.begin(),one.end(),'\t') && one.size()<640);
    std::cout<<"PASS hand replay: "<<got.size()<<" frames, taken "<<taken[0]<<" "<<taken[1]<<", let go "<<let[0]<<" "<<let[1]<<", a line of "<<one.size()<<" bytes\n";
    return 0;
}
