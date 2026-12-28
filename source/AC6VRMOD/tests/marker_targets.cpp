// CPU only. A fake address space stands in for the game: no process, no hook.
#include "ac6_targets.hpp"
#include "marker_fake_memory.hpp"
#include <iostream>

using namespace ac6;
#define CHECK(x) do{if(!(x)){std::cerr<<"marker_targets line "<<__LINE__<<": "<<#x<<"\n";return 1;}}while(false)

int main(){
    using markertest::Fake;
    // A different build: nothing is recognised and nothing is read as a target.
    {
        Fake other;
        CHECK(!targets::supported(other));
        other.game();
        CHECK(targets::supported(other));
        other.poke<uint8_t>(other.image+targets::rva::FeLockCopy+3,0x38); // +0x3038 instead of +0x3030
        CHECK(!targets::supported(other));
    }
    Fake m;
    m.game();
    CHECK(targets::supported(m));
    // Garage: the manager exists, nothing is locked.
    CHECK(!targets::lock(m));
    CHECK(!targets::snapshot(m).lock && !targets::snapshot(m).distance());

    const uint64_t enemy=0x0A0A000010500003ull;
    m.lockOn(enemy,{120.5f,8.25f,-340.f});
    auto lock=targets::lock(m);
    CHECK(lock && lock->owner==enemy && lock->point.x==120.5f && lock->point.y==8.25f && lock->point.z==-340.f);
    CHECK(lock->entry==Fake::entry && lock->object==Fake::object);

    // All ones is "none".
    CHECK(targets::characterHandle(enemy) && !targets::characterHandle(mem::kNoHandle));
    CHECK(!targets::characterHandle(0x0A0A000020500003ull) && !targets::characterHandle(0));
    m.poke<uint64_t>(Fake::object+targets::off::Point_Owner,mem::kNoHandle);
    CHECK(!targets::lock(m));
    m.poke<uint64_t>(Fake::object+targets::off::Point_Owner,0x0A0A000020500003ull);
    CHECK(!targets::lock(m));
    // The fire control also locks a projectile that can be shot down, and an object of the map.
    for(const uint64_t owner:{0x0A0A000030500003ull,0x0A0A000060500003ull}){
        CHECK(targets::lockable(owner) && !targets::characterHandle(owner));
        m.poke<uint64_t>(Fake::object+targets::off::Point_Owner,owner);
        CHECK(targets::lock(m) && targets::lock(m)->owner==owner);
    }
    CHECK(targets::lockable(enemy) && !targets::lockable(0) && !targets::lockable(mem::kNoHandle));
    m.poke<uint64_t>(Fake::object+targets::off::Point_Owner,enemy);
    CHECK(targets::lock(m));

    // Garbage positions and a released lock.
    m.poke<float>(Fake::object+4,std::numeric_limits<float>::quiet_NaN());
    CHECK(!targets::lock(m));
    m.poke<float>(Fake::object+4,3.0e7f);
    CHECK(!targets::lock(m));
    m.poke<float>(Fake::object+4,8.25f);
    CHECK(targets::lock(m));
    m.poke<uint64_t>(Fake::manager+targets::off::Man_Target,0x1234); // not a pointer
    CHECK(!targets::lock(m));
    m.poke<uint64_t>(Fake::manager+targets::off::Man_Target,0);
    CHECK(!targets::lock(m));
    m.poke<uint64_t>(Fake::manager+targets::off::Man_Target,Fake::entry);

    // The lock moves to a different object between the two reads: drop it.
    {
        const uintptr_t second=Fake::object+0x1000;
        m.poke<float>(second,1.f);m.poke<float>(second+4,2.f);m.poke<float>(second+8,3.f);m.poke<float>(second+12,1.f);
        m.poke<uint64_t>(second+targets::off::Point_Owner,enemy+1);
        unsigned entryReads=0;
        m.onRead=[&](uintptr_t address){
            if(address==Fake::entry+targets::off::Entry_Point && ++entryReads==2) // after the first chain
                m.poke<uint64_t>(Fake::entry+targets::off::Entry_Point,second);
        };
        CHECK(!targets::lock(m));
        m.onRead=nullptr;
        auto moved=targets::lock(m);
        CHECK(moved && moved->owner==enemy+1 && moved->point.x==1.f && moved->object==second);
        m.poke<uint64_t>(Fake::entry+targets::off::Entry_Point,Fake::object);
    }

    // Camera: orthonormal rows and a sane field of view, or nothing.
    CHECK(!targets::view(m));
    m.camera({-.4897f,0,-.8719f},{-.094f,.9942f,.0528f},{.8668f,.1078f,-.4869f},{-17.4755f,3.3075f,12.5248f},.4887f);
    auto view=targets::view(m);
    CHECK(view && view->fovY==.4887f && view->position.x==-17.4755f && view->forward.z==-.4869f);
    m.poke<float>(Fake::cameraObject+targets::off::Cam_Up+4,2.f);
    CHECK(!targets::view(m));
    m.poke<float>(Fake::cameraObject+targets::off::Cam_Up+4,.9942f);
    m.poke<float>(Fake::cameraObject+targets::off::Cam_Fov,0.f);
    CHECK(!targets::view(m));

    // AP through the character's data module.
    const uintptr_t chr=m.character(enemy,9080,9080);
    auto armor=targets::armor(m,chr);
    CHECK(armor && armor->now==9080 && armor->full==9080 && armor->ratio()==1.f);
    m.poke<int>(Fake::dataModule+targets::off::Data_Hp,2270);
    CHECK(targets::armor(m,chr)->ratio()==.25f);
    m.poke<int>(Fake::dataModule+targets::off::Data_Hp,-5);
    CHECK(targets::armor(m,chr)->ratio()==0.f);
    m.poke<int>(Fake::dataModule+targets::off::Data_MaxHp,0);
    CHECK(!targets::armor(m,chr));
    CHECK(!targets::armor(m,0) && !targets::armor(m,0x1238));
    // A looked-up character is used only when it carries the handle.
    CHECK(targets::confirmed(m,chr,enemy)==chr && !targets::confirmed(m,chr,enemy+1) &&
          !targets::confirmed(m,0,enemy) && !targets::confirmed(m,chr+1,enemy));

    // Distance is from the controlled AC to the lock point.
    m.player({120.5f,8.25f,-175.f});
    auto shot=targets::snapshot(m);
    CHECK(shot.lock && shot.player && shot.distance() && std::abs(*shot.distance()-165.f)<1e-4f);
    // The lock entry's own range (what the HUD prints) wins when it is sane.
    m.poke<float>(Fake::entry+targets::off::Entry_Range,165.21f);
    CHECK(targets::lock(m)->range==165.21f && *targets::snapshot(m).distance()==165.21f);
    m.poke<float>(Fake::entry+targets::off::Entry_Range,std::numeric_limits<float>::quiet_NaN());
    CHECK(targets::lock(m) && targets::lock(m)->range==0 && std::abs(*targets::snapshot(m).distance()-165.f)<1e-4f);
    m.poke<float>(Fake::entry+targets::off::Entry_Range,-3.f);
    CHECK(targets::lock(m)->range==0);
    // After the target is gone the entry can stay set with a stale point: owner "none" ends it.
    m.poke<uint64_t>(Fake::object+targets::off::Point_Owner,mem::kNoHandle);
    CHECK(!targets::lock(m) && !targets::snapshot(m).distance());

    // Reading a target never writes to the game.
    CHECK(m.writes==0);
    std::cout<<"marker_targets ok\n";
    return 0;
}
