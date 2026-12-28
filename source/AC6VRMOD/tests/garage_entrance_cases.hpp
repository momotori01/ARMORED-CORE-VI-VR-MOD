#pragma once
#include "coop_garage_entrance.hpp"
#include <limits>

// Test-only adapter for a single archived P6 image. Focus, ownership, epoch,
// observation sequence and XR time are local fixtures, never reconstructed.
int main(int argc,char** argv){
    REQUIRE(argc==3 && std::string_view(argv[1])=="--focus-proof");
    using Filter=ac6::GarageEntrance;
    using Row=Filter::Row;
    std::uint64_t session{},other{},previous{},frame{},tick{};
    unsigned before{},current{},root{},pair{},space{},agreement{},geometry{};
    REQUIRE(std::cin>>session>>other>>previous>>frame>>tick>>before>>current
                    >>root>>pair>>space>>agreement>>geometry);
    REQUIRE(frame && tick && before<=2 && current<=2 && root<=1 && pair<=1 &&
            space<=1 && agreement<=1 && geometry<=1);
    Render gpu(false,argv[2]);
    Trial t(false);
    auto row=[](unsigned n){return n==1?Row::Design:n==2?Row::Operation:Row::Unknown;};
    const bool valid=session && other && session!=other && agreement;
    t.sample={session,frame,row(current),bool(pair && valid),bool(space),true,true,true,200};
    Filter::Frame b{t.sample,1,2,gpu.src.Get(),row(current),bool(root),valid,false};
    auto a=b;
    a.sequence=1;a.sample.frame=previous;a.sample.xrTime=100;
    a.rail=a.sample.row=row(before);a.sample.verifiedRootPair=false;
    Filter::Draws d{session,frame,b.epoch,gpu.src.Get(),{},bool(geometry)};
    if(geometry)for(auto& p:d.points)REQUIRE(std::cin>>p.x>>p.y>>p.sx>>p.sy>>p.indices);
    // Only the existing local neutral fixture. No navigation, invitations or input API.
    t.ui.input(t.sample,K::Neutral);
    gpu.draw("control",t,-1,false);
    auto check=[&](bool visible,const char* name,const std::optional<GaragePass>& pass){
        REQUIRE(bool(pass)==visible);
        auto out=gpu.draw(name,t,visible?1:-1,false,false,pass?&*pass:nullptr);
        if(!visible) REQUIRE(out==gpu.baseline);
        return out;
    };
    Filter gate;
    REQUIRE(!gate.begin(a));
    auto pass=gate.begin(b)?gate.finish(b,d,t.ui):std::optional<GaragePass>{};
    const bool show=valid && previous && previous<frame && before==current && current &&
                    root && pair && space && geometry;
    auto proof=check(show,show?"entry":"hidden",pass);
    REQUIRE(!gate.finish(b,d,t.ui));
    if(show){
        REQUIRE(Filter::detect(d)==b.rail);
        // Changing after begin() must suppress even with a valid owner sample.
        auto changed=[&](auto mutate){
            Filter f;
            REQUIRE(!f.begin(a) && f.begin(b));
            auto final=b;auto evidence=d;
            mutate(final,evidence);
            REQUIRE(!f.finish(final,evidence,t.ui) && !f.finish(b,d,t.ui));
        };
        changed([](auto& f,auto&){f.sample.foreground=false;});
        changed([](auto& f,auto&){f.sample.exclusive=false;});
        changed([](auto& f,auto&){++f.epoch;});
        changed([](auto& f,auto&){f.root=false;});
        changed([](auto& f,auto&){f.transition=true;});
        changed([](auto& f,auto&){f.rail=Row::Unknown;});
        changed([](auto& f,auto&){f.sample.slotClear=false;});
        changed([](auto& f,auto&){f.sample.verifiedRootPair=false;});
        changed([](auto& f,auto&){f.sample.modEnabled=false;});
        changed([](auto& f,auto&){f.source=nullptr;});
        changed([](auto& f,auto&){++f.sequence;});
        changed([](auto& f,auto&){++f.sample.session;});
        changed([](auto& f,auto&){++f.sample.frame;});
        changed([](auto& f,auto&){++f.sample.xrTime;});
        changed([](auto&,auto& e){++e.frame;});
        changed([](auto&,auto& e){++e.session;});
        changed([](auto&,auto& e){++e.epoch;});
        changed([](auto&,auto& e){e.source=nullptr;});
        changed([](auto&,auto& e){e.unique=false;});
        changed([](auto&,auto& e){e.points[2].y+=.3;});
        changed([](auto&,auto& e){e.points[0].x=std::numeric_limits<double>::quiet_NaN();});
        for(unsigned i=0;i<6;++i){
            changed([&](auto&,auto& e){e.points[i].y+=3;});
            changed([&](auto&,auto& e){e.points[i].sx*=1.02;});
            changed([&](auto&,auto& e){++e.points[i].indices;});
        }
        auto interrupted=[&](auto mutate){
            Filter f;
            auto first=a;mutate(first);
            REQUIRE(!f.begin(first) && !f.begin(b));
        };
        interrupted([](auto& x){x.transition=true;});
        interrupted([](auto& x){x.layout=false;});
        interrupted([](auto& x){x.root=false;});
        interrupted([](auto& x){x.sample.modEnabled=false;});
        interrupted([](auto& x){x.sample.frame=0;});
        interrupted([](auto& x){x.sample.exclusive=false;});
        interrupted([](auto& x){x.sample.foreground=false;});
        interrupted([](auto& x){x.sample.slotClear=false;});
        interrupted([](auto& x){x.sample.xrTime=200;});
        interrupted([](auto& x){++x.sample.session;});
        interrupted([](auto& x){++x.epoch;});
        interrupted([](auto& x){x.rail=x.sample.row=Row::Previous;});
        interrupted([](auto& x){x.rail=x.sample.row=x.rail==Row::Design?Row::Operation:Row::Design;});
        Filter unverified;
        Trial noOwner(false);
        REQUIRE(!unverified.begin(a) && unverified.begin(b));
        REQUIRE(!unverified.finish(b,d,noOwner.ui));
        Filter lost;
        REQUIRE(!lost.begin(a) && lost.begin(b));
        auto unfocused=b;unfocused.sample.foreground=false;
        check(false,"hidden",lost.finish(unfocused,d,t.ui));
        Filter ownership;
        REQUIRE(!ownership.begin(a) && ownership.begin(b));
        auto unowned=b;unowned.sample.exclusive=false;
        check(false,"hidden",ownership.finish(unowned,d,t.ui));
        // A focus change between successive frames must also start a new pair.
        Filter skipped;
        REQUIRE(!skipped.begin(a));
        auto after=b;++after.epoch;
        REQUIRE(!skipped.begin(after));
        Filter gap;
        REQUIRE(!gap.begin(a));after=b;++after.sequence;
        REQUIRE(!gap.begin(after));
        // Recovery on the same renderer: lose focus, regain, then two fresh observations.
        auto advance=[&](Filter::Frame& x){
            ++x.sequence;++x.sample.frame;++x.sample.xrTime;
            t.sample=x.sample;
            t.ui.input(t.sample,K::Neutral);
        };
        ++unfocused.epoch;advance(unfocused);
        REQUIRE(!lost.begin(unfocused));
        auto resume=unfocused;++resume.epoch;resume.sample.foreground=true;advance(resume);
        REQUIRE(!lost.begin(resume));
        check(false,"regain-first",{});
        advance(resume);
        d.frame=resume.sample.frame;d.epoch=resume.epoch;
        REQUIRE(lost.begin(resume));
        REQUIRE(check(true,"regain-pair",lost.finish(resume,d,t.ui))==proof);
        REQUIRE(!lost.begin(resume));
        std::ofstream control("control.rgba",std::ios::binary),entry("entry.rgba",std::ios::binary);
        REQUIRE(control.write(reinterpret_cast<const char*>(gpu.baseline.data()),bytes));
        REQUIRE(entry.write(reinterpret_cast<const char*>(proof.data()),bytes));
    }
    REQUIRE(t.toHost.q.empty() && t.toGuest.q.empty());
    std::cout<<"WARP proof "<<(show?"idle":"hidden")<<'\n';
}
