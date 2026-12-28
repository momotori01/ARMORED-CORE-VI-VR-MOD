#pragma once
// Test double for ac6::mem::Memory: a sparse byte map laid out like the parts
// of AC6 1.09 that ac6_targets.hpp reads. Nothing here touches a process.
#include "ac6_targets.hpp"
#include "hud_lock_hide.hpp"
#include <functional>
#include <map>

namespace markertest {
struct Fake final : ac6::mem::Memory {
    static constexpr uintptr_t manager=0x7FF400100000,entry=0x7FF400200000,object=0x7FF400300000,
        cameraHolder=0x7FF400400000,cameraObject=0x7FF400410000,world=0x7FF400500000,
        playerChr=0x7FF400600000,playerModules=0x7FF400610000,playerPhysics=0x7FF400620000,
        enemyChr=0x7FF400700000,enemyModules=0x7FF400710000,dataModule=0x7FF400720000,
        feMan=0x7FF400800000,hudData=0x7FF400900000;
    uintptr_t image=0x140000000;
    mutable std::map<uintptr_t,uint8_t> bytes;
    mutable unsigned writes=0;
    bool writable=false;                 // heap pages take writes, the image never does
    mutable std::function<bool(uintptr_t)> refuse;  // a write that fails although the page is writable
    std::function<void(uintptr_t)> onRead;

    bool read(uintptr_t address,void* out,size_t size) const noexcept override {
        if(onRead) onRead(address);
        auto* to=static_cast<uint8_t*>(out);
        for(size_t i=0;i<size;++i){
            auto it=bytes.find(address+i);
            if(it==bytes.end()) return false;
            to[i]=it->second;
        }
        return true;
    }
    bool write(uintptr_t address,const void* in,size_t size) const noexcept override {
        ++writes;
        if(!writable || (address>=image && address<image+0x8000000) || (refuse && refuse(address))) return false;
        auto* from=static_cast<const uint8_t*>(in);
        for(size_t i=0;i<size;++i) if(bytes.find(address+i)==bytes.end()) return false;
        for(size_t i=0;i<size;++i) bytes[address+i]=from[i];
        return true;
    }
    uintptr_t base() const noexcept override { return image; }

    template<class T> void poke(uintptr_t address,const T& value){
        auto* from=reinterpret_cast<const uint8_t*>(&value);
        for(size_t i=0;i<sizeof(T);++i) bytes[address+i]=from[i];
    }
    void zero(uintptr_t address,size_t size){ for(size_t i=0;i<size;++i) bytes[address+i]=0; }
    void vec(uintptr_t address,ac6::mem::Vec3 v,float w=1.f){
        poke(address,v.x);poke(address+4,v.y);poke(address+8,v.z);poke(address+12,w);
    }
    // A recognised 1.09 image with its singletons, nothing locked.
    void game(){
        using namespace ac6;
        for(const auto& s:mem::kSignatures) for(uint8_t i=0;i<s.size;++i) bytes[image+s.rva+i]=s.bytes[i];
        for(const auto& s:targets::kSignatures) for(uint8_t i=0;i<s.size;++i) bytes[image+s.rva+i]=s.bytes[i];
        poke<uint64_t>(image+mem::rva::ChrCtrlVtable+mem::off::Ctrl_VtPostModules,image+mem::rva::ChrCtrlPostModules);
        poke<uint64_t>(image+targets::rva::LockTgtMan,manager);
        zero(manager+targets::off::Man_Target,16);
        poke<uint64_t>(image+targets::rva::CSCamera,cameraHolder);
        poke<uint64_t>(cameraHolder+targets::off::Cam_Object,cameraObject);
        poke<uint64_t>(image+mem::rva::WorldChrMan,world);
        zero(world+mem::off::WCM_LocalPlayer,8);
    }
    // The HUD data of a mission, with the lock sight part as its constructor leaves it.
    uintptr_t hud(){
        using namespace ac6;
        namespace o=lockhud::off;
        for(const auto& s:lockhud::kSignatures) for(uint8_t i=0;i<s.size;++i) bytes[image+s.rva+i]=s.bytes[i];
        poke<uint64_t>(image+lockhud::rva::CSFeMan,feMan);
        poke<uint64_t>(feMan+o::Fe_Data,hudData);
        const uintptr_t s=hudData+o::Data_Sight;
        for(size_t i=0;i<o::Sight_Size;++i) bytes[s+i]=0xCD;  // heap leftovers, as in the game
        poke<uint64_t>(s,image+lockhud::rva::SightVtable);
        poke<uint64_t>(s+o::Sight_ToPlace,s+o::Sight_Place);poke<uint64_t>(s+o::Sight_ToRange,s+o::Sight_Range);
        poke<uint64_t>(s+o::Sight_ToBegan,s+o::Sight_Began);poke<uint64_t>(s+o::Sight_ToShown,s+o::Sight_Shown);
        poke<uint64_t>(s+o::Sight_ToExtra,s+o::Sight_Extra);
        poke<uint8_t>(s+o::Sight_Look,0);poke<uint8_t>(s+o::Sight_Began,0);
        poke<uint8_t>(s+o::Sight_Shown,0);poke<uint8_t>(s+o::Sight_Extra,0);
        return s;
    }
    // What the game's per-frame update and view do with the part (0x140E78F10, 0x140FCED70).
    // Returns the byte the view's fade follows.
    uint8_t hudFrame(bool locked,float x,float y,int range){
        using namespace ac6;
        namespace o=lockhud::off;
        const uintptr_t s=hudData+o::Data_Sight;
        poke<uint8_t>(s+o::Sight_Look,0); // as in the game: it stays 0 through a lock
        poke(s+o::Sight_Place,x);poke(s+o::Sight_Place+4,y);poke(s+o::Sight_Range+4,range);
        poke<uint8_t>(s+o::Sight_Shown,locked);
        uint64_t to{};uint8_t seen{};
        (void)read(s+o::Sight_ToShown,&to,8);
        (void)read(to,&seen,1);
        poke<uint8_t>(s+o::Sight_Extra,seen);
        return seen;
    }
    void lockOn(uint64_t owner,ac6::mem::Vec3 point){
        using namespace ac6;
        poke<uint64_t>(manager+targets::off::Man_Target,entry);
        poke<uint64_t>(manager+targets::off::Man_HudTarget,entry);
        poke<uint64_t>(entry+targets::off::Entry_Point,object);
        poke<float>(entry+targets::off::Entry_Range,0.f);
        vec(object+targets::off::Point_Position,point);
        poke<uint64_t>(object+targets::off::Point_Owner,owner);
    }
    void release(){ zero(manager+ac6::targets::off::Man_Target,16); }
    void camera(ac6::mem::Vec3 right,ac6::mem::Vec3 up,ac6::mem::Vec3 forward,ac6::mem::Vec3 position,float fov){
        using namespace ac6;
        vec(cameraObject+targets::off::Cam_Right,right,0);vec(cameraObject+targets::off::Cam_Up,up,0);
        vec(cameraObject+targets::off::Cam_Forward,forward,0);vec(cameraObject+targets::off::Cam_Position,position);
        poke(cameraObject+targets::off::Cam_Fov,fov);
    }
    void player(ac6::mem::Vec3 position){
        using namespace ac6;
        poke<uint64_t>(world+mem::off::WCM_LocalPlayer,playerChr);
        poke<uint64_t>(playerChr,image+mem::rva::PlayerInsVtable);
        poke<uint64_t>(playerChr+mem::off::Chr_Modules,playerModules);
        poke<uint64_t>(playerModules+mem::off::Mod_Physics,playerPhysics);
        poke(playerPhysics+mem::off::Phys_Orientation,mem::Quat{});
        vec(playerPhysics+mem::off::Phys_Position,position);
    }
    uintptr_t character(uint64_t handle,int hp,int full){
        using namespace ac6;
        poke<uint64_t>(enemyChr+targets::off::Chr_Handle,handle);
        poke<uint64_t>(enemyChr+mem::off::Chr_Modules,enemyModules);
        poke<uint64_t>(enemyModules+mem::off::Mod_Data,dataModule);
        poke(dataModule+targets::off::Data_Hp,hp);
        poke(dataModule+targets::off::Data_MaxHp,full);
        return enemyChr;
    }
    // The last character() is a machine of the game's own, `radius` metres wide to each side, not an AC.
    void machine(float radius,int32_t npc=51000000){
        using namespace ac6;
        constexpr uintptr_t record=0x7FF400740000,row=0x7FF400750000;
        poke<uint64_t>(enemyChr,image+targets::rva::EnemyVtable);
        poke(enemyChr+targets::off::Chr_NpcId,npc);
        poke<uint64_t>(enemyChr+targets::off::Enemy_Npc,record);
        poke(record,npc);poke<uint64_t>(record+8,row);
        poke(row+targets::off::Npc_Radius,radius);
    }
};
}
