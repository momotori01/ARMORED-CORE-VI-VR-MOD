#include "coop_garage_row.hpp"
#include <cassert>
#include <iostream>
#include <string_view>
#include "../tools/coop_garage_preview.hpp"

using Row=ac6::CoopGarageRow;
using N=Row::Native;
using K=Row::Key;
using P=Row::Paint;
using R=Row::Route;
using Menu=ac6::CoopMenu;
using Prep=ac6::CoopPrep;
struct Trial {
    Prep prep{1};
    Row row{prep};
    Row::Sample s{1,0,N::Operation,true,true,true,true,true};
    Row::Result send(K key) { ++s.frame; return row.update(s,key); }
    void expect(K k, P paint, R route=R::Consumed) {
        auto result=send(k);
        assert(result.paint==paint && result.route==route);
        assert(prep.ui().page()==(paint==P::Entry ? Menu::Page::Entry : Menu::Page::Main));
        if(paint==P::Entry) {
            assert(prep.origin()==Prep::Origin::Garage);
            assert(prep.enabled(Menu::Action::Create) && !prep.enabled(Menu::Action::Accept));
        }
    }
    void focus() {
        expect(K::Neutral,P::Idle,R::NativeMenu);
        expect(K::Up,P::Selected);
        expect(K::Neutral,P::Selected);
    }
};

void checks() {
    Trial a;
    a.focus();
    a.expect(K::Accept,P::Entry);
    a.expect(K::Accept,P::Entry);
    a.expect(K::Neutral,P::Entry,R::CoopMenu);
    a.expect(K::Down,P::Entry,R::CoopMenu);
    a.expect(K::Neutral,P::Entry,R::CoopMenu);
    a.expect(K::Back,P::Selected);
    a.expect(K::Back,P::Selected);
    a.expect(K::Neutral,P::Selected);
    a.expect(K::Down,P::Idle);
    a.expect(K::Neutral,P::Idle,R::NativeMenu);
    a.expect(K::Accept,P::Idle,R::NativeMenu);
    a.s.row=N::Design;
    a.expect(K::Neutral,P::Idle,R::NativeMenu);
    a.expect(K::Up,P::Idle,R::NativeMenu);
    a.s.row=N::Operation;
    a.expect(K::Up,P::Idle,R::NativeMenu); // wrap held, no second step
    for(N n:{N::Previous,N::Operation}) {
        const K into=n==N::Previous ? K::Down : K::Up;
        const K away=n==N::Previous ? K::Up : K::Down;
        for(K key:{into,away,K::Back}) {
            Trial b;
            b.s.row=n;
            b.expect(into,P::Selected);
            b.expect(into,P::Selected);
            b.expect(K::Neutral,P::Selected);
            b.expect(key,P::Idle,key==into ? R::NativeMenu : R::Consumed);
            b.expect(key,P::Idle);
        }
    }
    for(int fault=0; fault<10; ++fault) for(bool entry:{false,true}) {
        Trial c;
        c.focus();
        if(entry) {c.expect(K::Accept,P::Entry);c.expect(K::Neutral,P::Entry,R::CoopMenu);}
        auto old=c.s;
        switch(fault) {
        case 0:c.s.verifiedRootPair=false;break;
        case 1:c.s.slotClear=false;break;
        case 2:c.s.foreground=false;break;
        case 3:c.s.modEnabled=false;break;
        case 4:c.s.row=N::Unknown;break;
        case 5:c.s.row=N::Design;break;
        case 6:++c.s.session;break;
        case 7:--c.s.frame;break;
        case 8:c.s.session=0;break;
        case 9:c.s.exclusive=false;break;
        }
        c.expect(K::Accept,P::Hidden);
        old.session=3;
        c.s=old;
        c.expect(K::Accept,P::Idle);
        c.expect(K::Neutral,P::Idle,R::NativeMenu);
        c.expect(K::Up,P::Selected);
    }
    Trial d;
    d.s.modEnabled=false;
    d.expect(K::Up,P::Hidden,R::NativeMenu);
    d.s.modEnabled=true;
    d.s.session=5;
    d.expect(K::Neutral,P::Idle,R::NativeMenu);
    d.s.session=4;
    d.expect(K::Up,P::Hidden,R::NativeMenu);
    Prep invalid(0); Row hidden(invalid);
    assert(hidden.update(d.s,K::Up).paint==P::Hidden);
    Trial e;
    e.focus();
    assert(e.prep.open(Prep::Origin::Main,true));
    assert(e.send(K::Back).paint==P::Hidden);
    assert(e.prep.ui().page()==Menu::Page::Entry && e.prep.origin()==Prep::Origin::Main);
}

int main(int argc,char** argv) {
    checks();
    if(argc==1) {std::cout<<"garage row transitions passed\n";return 0;}
    if(argc!=2 || std::string_view(argv[1])!="--preview") return 2;
    if(_setmode(_fileno(stdin),_O_BINARY)<0 || _setmode(_fileno(stdout),_O_BINARY)<0) return 4;
    Gdiplus::GdiplusStartupInput options;
    ULONG_PTR token{};
    if(Gdiplus::GdiplusStartup(&token,&options,nullptr)!=Gdiplus::Ok) return 5;
    Trial t;
    std::uint64_t session,design,operation;
    if(!(std::cin>>session>>design>>operation) || !session || !design || operation<=design) return 3;
    t.s.session=session;
    if(std::cin.get()!='\n') return 6;
    const auto first=garage_preview::read(), second=garage_preview::read();
    auto emit=[&](K key,bool save=false){
        auto state=t.send(key);
        const char* paint=state.paint==P::Idle?"idle":state.paint==P::Selected?"selected":
                          state.paint==P::Entry?"entry":"hidden";
        std::cerr<<paint<<' '<<static_cast<int>(state.route)<<'\n';
        if(save) garage_preview::paint(t.s.row==N::Design ? *first : *second,*first,state.paint);
    };
    t.s.frame=design-1;
    t.s.row=N::Design;
    emit(K::Neutral,true);
    t.s.frame=operation-1;
    t.s.row=N::Operation;
    emit(K::Neutral,true);
    // Offline button levels only. No additional recorded frames are claimed.
    for(K key:{K::Up,K::Neutral,K::Accept,K::Neutral,K::Back,K::Neutral,K::Down})
        emit(key,key!=K::Neutral);
    Gdiplus::GdiplusShutdown(token);
}
