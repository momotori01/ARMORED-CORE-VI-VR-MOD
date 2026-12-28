#pragma once
#include <cstdint>
namespace ac6 {
void startGarageTest();
void garageReady(bool allow);
// --memory-garage: from the first window show, no physical keyboard, mouse
// or controller is acquired (the synthetic keyboard stays available).
void isolateInput();
// AC TEST pad plan (AC6VR_TEST_PAD_PLAN): fills *state (XINPUT_STATE) and
// returns true for a game-image caller while a scripted pad step plays.
bool planPadState(unsigned user,void* state,uintptr_t caller);
// Only explicit offline garage launches use this. The title and the optional
// previous-exit dialog accept the same confirm button as CONTINUE.
struct GarageSequence {
    static constexpr uint64_t initialWait=18000, period=3500, hold=140;
    static constexpr unsigned limit=6;
    unsigned pulses=0;
    uint64_t last=0;
    bool stopped=false;
    bool coreMenu=false;
    bool tick(uint64_t elapsed,bool cameraPresent,bool physicalInput){
        const uint64_t delay=coreMenu?24000:initialWait,interval=coreMenu?5500:period;
        if(cameraPresent || physicalInput || elapsed>=delay+limit*interval) stopped=true;
        if(stopped || elapsed<delay) return false;
        if(!pulses || (elapsed-last>=interval && pulses<limit)){
            last=elapsed;
            ++pulses;
        }
        return elapsed-last<(coreMenu?240:hold);
    }
};
}
