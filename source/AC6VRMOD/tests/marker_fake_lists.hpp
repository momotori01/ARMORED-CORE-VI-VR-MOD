#pragma once
// The HUD's marker lists (hud_marker_lists.hpp) in the test double's memory.
#include "marker_fake_memory.hpp"
#include "ac6_targets_all.hpp"
#include "hud_marker_lists.hpp"
#include "hud_multi_locks.hpp"
#include "hud_waypoints.hpp"
#include <vector>

namespace markertest {
using namespace ac6;
struct Item {
    uint64_t key;
    mem::Vec3 world;
    uint8_t valid=1;
    float w=1.f;
    float ratio=1.f;  // gauges
};
enum class Shape { balanced, rightChain, leftChain };

// Lays the items (sorted by key) out as an MSVC std::map under the part of `kind`.
struct Tree {
    Fake& f;
    hudlist::Kind kind;
    uintptr_t at;       // where this tree's nodes and entries live
    uintptr_t head() const { return at; }
    uintptr_t node(size_t i) const { return at+0x100*(i+1); }
    uintptr_t entry(size_t i) const { return at+0x100000+0x400*i; }
    uintptr_t part() const { return f.hudData+hudlist::layout(kind).part; }

    void link(uintptr_t n,uintptr_t left,uintptr_t parent,uintptr_t right,bool nil){
        f.zero(n,0x48);
        f.poke<uint64_t>(n,left);f.poke<uint64_t>(n+8,parent);f.poke<uint64_t>(n+0x10,right);
        f.poke<uint8_t>(n+hudlist::off::Node_Nil,nil);
    }
    // Returns the subtree's root for items [lo, hi).
    uintptr_t build(size_t lo,size_t hi,uintptr_t parent,Shape shape){
        if(lo>=hi) return head();
        const size_t mid=shape==Shape::balanced?(lo+hi)/2:shape==Shape::rightChain?lo:hi-1;
        const uintptr_t n=node(mid);
        link(n,head(),parent,head(),false);
        f.poke<uint64_t>(n,build(lo,mid,n,shape));
        f.poke<uint64_t>(n+0x10,build(mid+1,hi,n,shape));
        return n;
    }
    // The arcs above the sight, as the game builds them (a gauge entry only). In the second part
    // of a stagger (`down`) the game writes 0 as the value. `held`: the byte that stops the arc, which stands through
    // the whole stagger and for other reasons too.
    // The two floats after the value (the lasting part, and what the flat bar draws) are never what is read.
    void stagger(size_t i,float value,bool down=false,uint8_t on=1,bool held=false){
        namespace o=hudlist::off;
        const uintptr_t s=entry(i)+o::Gauge_Stagger;
        f.poke<uint64_t>(s+o::Stagger_ToBefore,s+o::Stagger_Before);f.poke<uint64_t>(s+o::Stagger_ToArc,s+o::Stagger_Arc);
        f.poke<uint8_t>(s+o::Stagger_On,on);f.poke<float>(s+o::Stagger_Value,down?0.f:value);f.poke<uint8_t>(s+o::Stagger_Down,down);
        f.poke<float>(s+0x10,.11f);f.poke<float>(s+0x14,.22f);f.poke<uint8_t>(s+0x8D,down||held);
    }
    void pulse(size_t i,float value,uint8_t on=1){
        f.poke<uint8_t>(entry(i)+hudlist::off::Gauge_Pulse+hudlist::off::Pulse_On,on);
        f.poke<float>(entry(i)+hudlist::off::Gauge_Pulse+hudlist::off::Pulse_Value,value);
    }
    void set(const std::vector<Item>& items,Shape shape=Shape::balanced){
        const auto l=hudlist::layout(kind);
        link(head(),head(),head(),head(),true);
        if(!items.empty()){
            const uintptr_t root=build(0,items.size(),head(),shape);
            f.poke<uint64_t>(head(),node(0));
            f.poke<uint64_t>(head()+8,root);
            f.poke<uint64_t>(head()+0x10,node(items.size()-1));
        }
        for(size_t i=0;i<items.size();++i){
            f.poke<uint64_t>(node(i)+hudlist::off::Node_Key,items[i].key);
            f.poke<uint64_t>(node(i)+l.entry,entry(i));
            f.zero(entry(i),0x110);
            f.vec(entry(i)+l.world,items[i].world,items[i].w);
            if(l.valid>=0) f.poke<uint8_t>(entry(i)+uint32_t(l.valid),items[i].valid);
            if(kind!=hudlist::Kind::waypoint) f.poke(entry(i)+hudlist::off::Gauge_Value,items[i].ratio);
        }
        f.poke<uint64_t>(part()+hudlist::off::Part_Head,head());
        f.poke<uint64_t>(part()+hudlist::off::Part_Count,uint64_t(items.size()));
    }
};

// An entry of the waypoint list as the game builds it (0x140E5B780), after Tree::set(). `far` = metres shown.
struct Way {
    Fake& f;
    uintptr_t at;
    Way(Fake& fake,uintptr_t entry,int icon,uint8_t range,uint8_t edge,uint8_t noRange,uint8_t kind=0):f(fake),at(entry){
        namespace o=waypoints::off;
        float place[4]{};
        (void)f.read(at+o::Place,place,sizeof place);
        for(size_t i=0;i<0x150;++i) f.bytes[at+i]=0xCD;  // the padding is what the heap had
        f.poke<uint64_t>(at,f.image+waypoints::rva::EntryVtable);
        for(int i=0;i<4;++i) f.poke(at+o::Place+4*i,place[i]);
        f.poke<uint8_t>(at+o::Kind,kind);f.poke<int>(at+o::Icon,icon);
        f.poke<uint8_t>(at+o::WantsRange,range);f.poke<uint8_t>(at+o::OnEdge,edge);f.poke<uint8_t>(at+o::NoRange,noRange);
        f.poke<uint64_t>(at+o::ToScreen,at+o::Screen);f.poke<uint64_t>(at+o::ToScale,at+o::Scale);f.poke<uint64_t>(at+o::ToRange,at+o::Range);
        f.poke<float>(at+o::Screen,900.f);f.poke<float>(at+o::Screen+4,400.f);arrow(false);
        f.poke<float>(at+o::Scale,1.f);f.zero(at+o::Range,8);
    }
    void arrow(bool on){ f.poke<uint32_t>(at+waypoints::off::Arrow,on?0x3F800000u:0x40C90FDBu); }
    // What the display reads: x of the marker, not a number = nowhere; and whether it has an arrow.
    float shownX() const { uint64_t to{};float x{};(void)f.read(at+waypoints::off::ToScreen,&to,8);(void)f.read(uintptr_t(to),&x,4);return x; }
    bool shownArrow() const { uint64_t to{};uint32_t a{};(void)f.read(at+waypoints::off::ToScreen,&to,8);(void)f.read(uintptr_t(to)+8,&a,4);return a!=0x40C90FDBu; }
};
inline void wayCode(Fake& f){
    for(const auto& s:waypoints::kSignatures) for(uint8_t i=0;i<s.size;++i) f.bytes[f.image+s.rva+i]=s.bytes[i];
    for(int i=0;i<2;++i) f.poke<float>(f.image+waypoints::rva::Nowhere+4*i,999999.f);
}
// What the game's own function answers for a reference: the place below, for character references only.
inline mem::Vec3 followed{};
inline bool fakePlace(const mem::Memory& m,uintptr_t reference,float (&out)[4]) noexcept {
    uint8_t kind{};
    if(!mem::get(m,reference+8,kind) || kind!=0) return false;
    out[0]=followed.x;out[1]=followed.y;out[2]=followed.z;out[3]=1;
    return true;
}

// An entry of the multi-lock list as the game builds it (0x140E75510), after Tree::set().
struct Multi {
    Fake& f;
    uintptr_t at;
    Multi(Fake& fake,uintptr_t entry):f(fake),at(entry){
        namespace o=multilock::off;
        float place[4]{};
        uint8_t valid{};
        (void)f.read(at+0x20,place,sizeof place);(void)f.read(at+0x18,&valid,1);
        for(size_t i=0;i<0x1C0;++i) f.bytes[at+i]=0xCD;  // the padding is what the heap had
        f.poke<uint64_t>(at,f.image+multilock::rva::EntryVtable);f.poke<uint8_t>(at+0x18,valid);
        for(int i=0;i<4;++i) f.poke(at+0x20+4*i,place[i]);
        for(const auto w:o::Weapon){ f.zero(at+w,0x48);f.poke<uint64_t>(at+w+o::Weapon_ToHas,at+w+o::Weapon_Has); }
        f.poke<uint64_t>(at+o::ToScreen,at+o::Screen);f.poke<uint64_t>(at+0x160,at+0x1B8);
        f.poke<uint64_t>(at+o::ToShown,at+o::Shown);f.poke<uint64_t>(at+o::ToWeapons,at+o::Weapons);
        f.poke<uint8_t>(at+o::Shown,1);f.poke<uint8_t>(at+o::Weapons,1);
    }
    void weapon(size_t i,int locks,float next){
        const uintptr_t w=at+multilock::off::Weapon[i];
        f.poke<int>(w+multilock::off::Weapon_Locks,locks);f.poke<float>(w+multilock::off::Weapon_Next,next);
        f.poke<uint8_t>(w+multilock::off::Weapon_Has,locks>=1);
    }
    // What the display reads: whether the sight may be shown.
    bool shown() const { uint64_t to{};uint8_t on{};(void)f.read(at+multilock::off::ToShown,&to,8);(void)f.read(uintptr_t(to),&on,1);return on!=0; }
};
inline void multiCode(Fake& f){
    for(const auto& s:multilock::kSignatures) for(uint8_t i=0;i<s.size;++i) f.bytes[f.image+s.rva+i]=s.bytes[i];
}

// The fire control's list of candidates (ac6_targets_all.hpp).
struct Point { uint64_t owner; mem::Vec3 at; float range; uint8_t on=1; };
struct Candidates {
    Fake& f;
    static constexpr uintptr_t base=0x7FF430000000;
    static uintptr_t entry(size_t i){ return base+0x100*i; }
    static uintptr_t object(size_t i){ return base+0x100000+0x100*i; }
    explicit Candidates(Fake& fake):f(fake){
        for(const auto& s:targets::kCandidateSignatures) for(uint8_t i=0;i<s.size;++i) f.bytes[f.image+s.rva+i]=s.bytes[i];
        set({});
    }
    void set(const std::vector<Point>& all){
        namespace o=targets::off;
        f.poke<uint64_t>(Fake::manager+o::Man_First,all.empty()?0:entry(0));
        for(size_t i=0;i<all.size();++i){
            f.zero(entry(i),0xC0);f.zero(object(i),0x88);
            f.poke<uint64_t>(entry(i)+o::Entry_Next,i+1<all.size()?entry(i+1):0);
            f.poke<float>(entry(i)+o::Entry_Range,all[i].range);
            f.poke<uint64_t>(entry(i)+o::Entry_Point,object(i));
            f.vec(object(i)+o::Point_Position,all[i].at);f.poke<uint8_t>(object(i)+o::Point_On,all[i].on);
            f.poke<uint64_t>(object(i)+o::Point_Owner,all[i].owner);
        }
    }
};

// The code bytes the lists are recognised by.
inline void code(Fake& f){
    for(const auto& s:hudlist::kSignatures) for(uint8_t i=0;i<s.size;++i) f.bytes[f.image+s.rva+i]=s.bytes[i];
}
}
