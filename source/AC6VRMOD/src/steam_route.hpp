#pragma once
#include "steam_pad.hpp"
#include <intrin.h>
#include <mutex>
#include <new>
#include <utility>

// Puts steampad::Pads between the game and the ISteamInput object of its process. The object
// starts with the address of its function table; it gets the address of a copy in which the
// functions below stand for Steam's. No code of Steam or of the game is changed, and nothing
// is written that outlives the process. Calls that do not come from the game's own image
// (the flat SteamAPI_ISteamInput_* functions, an overlay) go straight through.
//
// Lock order: this lock, then the pad lock inside the mix function. The display's thread
// takes this one only to attach.
namespace ac6::steampad {
class Route {
    static inline Pads pads;
    static inline std::mutex guard;
    static inline void* original[SlotCount]{};
    static inline void* table[1+SlotCount]{}; // the entry in front of a table is its type information
    static inline std::atomic<uintptr_t> begin{},end{};
    static inline std::atomic<unsigned> rounds{};

    static bool game(const void* caller){
        const auto a=reinterpret_cast<uintptr_t>(caller);
        return a>=begin.load(std::memory_order_relaxed) && a<end.load(std::memory_order_relaxed);
    }
    template<class R,class... A> static R straight(Slot s,void* self,A... a){
        return reinterpret_cast<R(*)(void*,A...)>(original[s])(self,a...);
    }
    static ULONGLONG now(){return GetTickCount64();}

    static int connected(void* self,Handle* out){
        if(!game(_ReturnAddress())) return straight<int>(Connected,self,out);
        std::lock_guard lock(guard);
        rounds.fetch_add(1,std::memory_order_relaxed);
        return pads.connected(self,out,now());
    }
    static Handle setHandle(void* self,const char* name){
        if(!game(_ReturnAddress())) return straight<Handle>(SetHandle,self,name);
        std::lock_guard lock(guard);
        return pads.setHandle(self,name,now());
    }
    static void activate(void* self,Handle c,Handle s){
        if(!game(_ReturnAddress())) return straight<void>(Activate,self,c,s);
        std::lock_guard lock(guard);
        pads.activate(self,c,s,now());
    }
    static Handle currentSet(void* self,Handle c){
        if(!game(_ReturnAddress())) return straight<Handle>(CurrentSet,self,c);
        std::lock_guard lock(guard);
        return pads.currentSet(self,c);
    }
    template<Slot slot> static void layer(void* self,Handle c,Handle s){
        if(!game(_ReturnAddress())) return straight<void>(slot,self,c,s);
        std::lock_guard lock(guard);
        pads.layer(slot,self,c,s);
    }
    static void dropLayers(void* self,Handle c){
        if(!game(_ReturnAddress())) return straight<void>(DropLayers,self,c);
        std::lock_guard lock(guard);
        pads.dropLayers(self,c);
    }
    static int layers(void* self,Handle c,Handle* out){
        if(!game(_ReturnAddress())) return straight<int>(Layers,self,c,out);
        std::lock_guard lock(guard);
        return pads.layers(self,c,out);
    }
    template<Slot slot> static Handle actionHandle(void* self,const char* name){
        if(!game(_ReturnAddress())) return straight<Handle>(slot,self,name);
        std::lock_guard lock(guard);
        return pads.actionHandle(slot==AnalogHandle,self,name,now());
    }
    // Structures come back through a hidden second argument, as from any member function.
    static Digital* digital(void* self,Digital* out,Handle c,Handle a){
        if(!game(_ReturnAddress())) return straight<Digital*>(DigitalData,self,out,c,a);
        std::lock_guard lock(guard);
        return pads.digital(self,out,c,a,now());
    }
    static Analog* analog(void* self,Analog* out,Handle c,Handle a){
        if(!game(_ReturnAddress())) return straight<Analog*>(AnalogData,self,out,c,a);
        std::lock_guard lock(guard);
        return pads.analog(self,out,c,a,now());
    }
    template<Slot slot> static int origins(void* self,Handle c,Handle s,Handle a,int32_t* out){
        if(!game(_ReturnAddress())) return straight<int>(slot,self,c,s,a,out);
        std::lock_guard lock(guard);
        return pads.origins(slot==AnalogOrigins,self,c,s,a,out,now());
    }
    static void vibration(void* self,Handle c,unsigned short l,unsigned short r){
        if(!game(_ReturnAddress())) return straight<void>(Vibration,self,c,l,r);
        std::lock_guard lock(guard);
        pads.vibration(self,c,l,r);
    }
    static bool panel(void* self,Handle c){
        if(!game(_ReturnAddress())) return straight<bool>(Panel,self,c);
        std::lock_guard lock(guard);
        return pads.panel(self,c);
    }
    static int inputType(void* self,Handle c){
        if(!game(_ReturnAddress())) return straight<int>(InputType,self,c);
        std::lock_guard lock(guard);
        return pads.inputType(self,c);
    }
    static bool may(const void* p,DWORD protections){
        MEMORY_BASIC_INFORMATION m{};
        return p && VirtualQuery(p,&m,sizeof(m)) && m.State==MEM_COMMIT && !(m.Protect&PAGE_GUARD) && (m.Protect&protections);
    }
    static constexpr DWORD writable=PAGE_READWRITE|PAGE_WRITECOPY,
        executable=PAGE_EXECUTE|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY,
        readable=writable|executable|PAGE_READONLY;
public:
    enum class Result { nothing,ready,attached,refused };
    // Called again and again: Steam may hand out another object after a restart of its API.
    static Result attach(void* input,uintptr_t gameBegin,uintptr_t gameEnd,Pads::Mix mix,void* context){
        if(!input) return Result::nothing;
        auto at=static_cast<void**>(input);
        if(*at==table+1) return Result::ready;
        auto theirs=static_cast<void**>(*at);
        if(!may(at,writable) || !may(theirs-1,readable) || !may(theirs+SlotCount-1,readable)) return Result::refused;
        const std::pair<Slot,void*> mine[]={
            {Connected,reinterpret_cast<void*>(&connected)},{SetHandle,reinterpret_cast<void*>(&setHandle)},
            {Activate,reinterpret_cast<void*>(&activate)},{CurrentSet,reinterpret_cast<void*>(&currentSet)},
            {AddLayer,reinterpret_cast<void*>(&layer<AddLayer>)},{DropLayer,reinterpret_cast<void*>(&layer<DropLayer>)},
            {DropLayers,reinterpret_cast<void*>(&dropLayers)},{Layers,reinterpret_cast<void*>(&layers)},
            {DigitalHandle,reinterpret_cast<void*>(&actionHandle<DigitalHandle>)},
            {DigitalData,reinterpret_cast<void*>(&digital)},{DigitalOrigins,reinterpret_cast<void*>(&origins<DigitalOrigins>)},
            {AnalogHandle,reinterpret_cast<void*>(&actionHandle<AnalogHandle>)},
            {AnalogData,reinterpret_cast<void*>(&analog)},{AnalogOrigins,reinterpret_cast<void*>(&origins<AnalogOrigins>)},
            {Vibration,reinterpret_cast<void*>(&vibration)},{Panel,reinterpret_cast<void*>(&panel)},
            {InputType,reinterpret_cast<void*>(&inputType)}
        };
        for(const auto& [slot,f]:mine) if(!may(theirs[slot],executable)) return Result::refused;
        std::lock_guard lock(guard);
        // A second object has the first one's table; anything else would leave calls of the
        // first with the functions of the second.
        if(table[1] && std::memcmp(original,theirs,sizeof(original))) return Result::refused;
        if(!table[1]){
            std::memcpy(original,theirs,sizeof(original));
            std::memcpy(table,theirs-1,sizeof(table));
            for(const auto& [slot,f]:mine) table[1+slot]=f;
            pads.bind(original,mix,context);
        }
        begin=gameBegin;end=gameEnd;
        InterlockedExchangePointer(at,table+1);
        return Result::attached;
    }
    static void offer(){pads.offer();}
    static unsigned asked(){return rounds.load(std::memory_order_relaxed);}
    // Not from the mix function, which runs under this lock.
    static Pads::Numbers numbers(){std::lock_guard lock(guard);return pads.numbers();}
#ifdef AC6VR_STEAM_ROUTE_TEST
    static void callers(uintptr_t b,uintptr_t e){begin=b;end=e;}
    static void forget(){ // as in a new process
        std::memset(table,0,sizeof(table));std::memset(original,0,sizeof(original));
        pads.~Pads();new(&pads) Pads;
    }
#endif
};
} // namespace ac6::steampad
