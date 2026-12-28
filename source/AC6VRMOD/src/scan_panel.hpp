#pragma once
#include "controls.hpp"

namespace ac6 {
// A request is one edge, never a saved controller state. A live interval with
// no edge lets an unread request survive until the next game poll.
struct ScanRequest {
    int hand=-1;
    bool live=false;
};
struct ScanPanel {
    // CAB03 FRE / APUFRE cap centres, measured on the outward flat faces.
    static constexpr Vec upper{.357082f,.6587745f,.4900075f};
    static constexpr Vec lower{.357082f,.6403855f,.4733795f};
    static constexpr Vec push{0,-.67070f,.74172f};
    static constexpr float retry=.5f;
    static constexpr unsigned autoBit=1u<<19;
    bool automatic{};
    ScanRequest request{};
    void reset(){*this={};}
    // Nothing goes out, and the interval begins again after it. AUTO stays as the pilot left it.
    void rest(){request={};elapsed=0;}
    float pack(float keys) const {return keys+(automatic?float(autoBit):0.f);}

    // Once per stereo pair, after the shared interlock has selected one digit.
    // Auto retries are tied to the enabling controller, also when re-gripped: they wait while the headset has lost it.
    // Manual scan restarts the interval. Never queue missed attempts.
    void update(float dt,bool live,const GlovePose (&poses)[2],int manual,int toggle,bool purging){
        auto valid=[&](int hand){
            return (hand==0 || hand==1) && poses[hand].visible && poses[hand].basis.usable();
        };
        if(!live || (toggle>=0 && manual>=0)){reset();return;}
        if(!(dt>0 && dt<=.2f)){rest();return;}
        request={};
        if(purging){elapsed=0;return;}
        if(toggle>=0){
            if(automatic || !valid(toggle)){reset();return;}
            automatic=true;
            owner=toggle;
            manual=toggle; // immediate attempt, then 500 ms between attempts
        }
        request.live=true;
        if(manual>=0){
            if(!valid(manual)){rest();return;}
            request.hand=manual;
            elapsed=0;
        }else if(automatic && !valid(owner)) elapsed=0;
        else if(automatic && switchTimeReached(elapsed+=dt,retry)){
            request.hand=owner;
            elapsed=0;
        }
    }
private:
    int owner=-1;
    double elapsed{};
};
} // namespace ac6
