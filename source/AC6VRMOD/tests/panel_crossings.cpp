// Only projected footprints. Does not synthesize HUD art.
#include "cockpit.hpp"
#include <iostream>
#include <cmath>
int main(){
    using namespace ac6;
    Pair pair{42};
    for(UINT i=0;i<2;i++){
        Eye& e=pair.eye[i]; e.optical.position.x=i?.032f:-.032f;
        e.l=e.d=-1;e.r=e.u=1;
    }
    MarkerFrame frame;
    for(auto kind:{MarkerKind::health,MarkerKind::goal,MarkerKind::enemyLock}){
        for(int step=0;step<=20;step++){
            float x=95.f+64.f*step, y=866.f+55.f*step/20.f;
            WorldMarker item{kind,7,{16.f*(x/960.f-1),16.f*(1-y/540.f),16.f},
                             {42,{.2f,.3f,.6f,.7f},{true,true}}};
            frame.build(pair,std::array{item});
            for(UINT side=0;side<2;side++){
                auto span=frame.draws(42,side);
                if(span.size()!=1 || span[0].kind!=kind) return 1;
                auto d=span[0].quad.destinationUV;
                std::cout<<int(kind)<<' '<<step<<' '<<side<<' '<<int(floor(d.left*1920))<<' '
                         <<int(floor(d.top*1080))<<' '<<int(ceil(d.right*1920))<<' '
                         <<int(ceil(d.bottom*1080))<<'\n';
            }
        }
    }
}
