// The patch over the lid of the legs: under the seat on every core, fixed to the AC, and none for a core that was not measured.
#include "ac6_body.hpp"
#include <cstdio>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("core_cover_waist line %d: %s\n",__LINE__,#c);return 1;}}while(0)
int main(){
    const float units=Limits{}.unitsPerMetre;
    constexpr unsigned cores[]={1010,1011,1080,1400,2010,3010,4010,5010,6010,7010,8010,8020,8030,8031,8040,8060,8070};
    for(unsigned id:cores) for(unsigned legs:{0u,4010u,3310u,8030u}){
        CoreCover::legs=legs;
        const auto& lid=CoreCover::lid(legs);
        CHECK(lid.legs==legs);
        CHECK(CoreFit::known(id));
        const float drop=CoreCover::waistDrop(id);
        CHECK(drop>.2f && drop<1.4f);
        CoreFit fit;fit.id=id;fit.spine={0,.2f,.1f};
        // The seat 1.05 m over BD_Root and .10 m behind it, as on 4010.
        fit.eye={0,fit.spine.y-drop+1.05f,fit.spine.z-.10f};
        fit.neck=plus(fit.eye,{0,.9f,.1f});fit.head=plus(fit.neck,{0,.2f,.08f});
        fit.left=plus(fit.eye,{-1.7f,.6f,-.1f});fit.right=plus(fit.eye,{1.7f,.6f,-.1f});
        CHECK(fit.valid());
        BodySample still{1,id,Camera{{1,0,0},{0,1,0},{0,0,1},{120,-8,33}},fit,units};
        const auto cover=still.lining({},units);
        CHECK(cover.valid());
        CHECK(std::abs(cover.waist.x)<1e-4f && std::abs(cover.waist.y-(eyePoint.y-1.05f+lid.above))<1e-4f);
        CHECK(std::abs(cover.waist.z-(eyePoint.z+.10f+lid.ahead))<1e-4f);
        // The holders of the shoulder weapons: behind the pilot, over the eye, outside the seat, one the mirror of the other.
        const auto* hang=CoreCover::hang(id);
        CHECK(hang && hang->core==id && hang->out>.85f && hang->out<4 && hang->up>1.2f && hang->up<2.3f && hang->ahead<-1.4f && hang->ahead>-3.1f);
        for(int k=0;k<2;++k){
            const Vec want=plus(eyePoint,minus(plus(fit.spine,{k?hang->out:-hang->out,hang->up,hang->ahead}),fit.eye));
            CHECK(std::abs(cover.hangs[k].x-want.x)<1e-4f && std::abs(cover.hangs[k].y-want.y)<1e-4f && std::abs(cover.hangs[k].z-want.z)<1e-4f);
        }
        // The seat rides up against the AC: the lid goes down by as much, like the other covers.
        const auto up=still.lining(scale({0,.2f,0},units),units);
        for(int k=0;k<2;++k) CHECK(std::abs(cover.hangs[k].y-up.hangs[k].y-.2f)<1e-4f && std::abs(cover.hangs[k].x-up.hangs[k].x)<1e-4f);
        CHECK(std::abs(cover.waist.y-up.waist.y-.2f)<1e-4f && std::abs(cover.neck.y-up.neck.y-.2f)<1e-4f);
        // A lean of the seat turns the ray in the shader, not the place.
        const auto leaned=body::pitched(still,-.785f,units);CHECK(leaned);
        const auto down=leaned->lining({},units);
        CHECK(std::abs(down.waist.y-cover.waist.y)<.002f && std::abs(down.waist.z-cover.waist.z)<.002f);
    }
    CHECK(CoreCover::waistDrop(0)==0 && CoreCover::waistDrop(9999)==0);
    CoreFit strange;strange.id=9999;strange.eye={0,1,0};strange.spine={};strange.neck={0,1.9f,0};strange.head={0,2,0};
    strange.left={-1.7f,1.6f,0};strange.right={1.7f,1.6f,0};
    const auto none=strange.cover().waist;
    CHECK(none.x==0 && none.y==0 && none.z==0);
    for(const Vec& h:strange.cover().hangs) CHECK(dot(h,h)==0);       // a core that was not measured: no patch in the air
    CHECK(!CoreCover::hang(0) && std::size(CoreCover::hangRows)==std::size(cores) && CoreCover::hangRadius>=.215f && CoreCover::hangRadius<.26f);
    std::printf("core_cover_waist ok\n");
}
