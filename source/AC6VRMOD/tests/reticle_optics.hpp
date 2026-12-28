#pragma once
// F10064 and F10171 offline controls only. Neither XR times nor identity are inferred.
// The point is the mean of the two normal-view b4 controls, not a seat-image fit.
namespace optics_test {
constexpr bool filtered=true;
constexpr Vec target{.03676527984f,8.204344721f,-164.4841701f};
constexpr double fov=.7853982, side=64.8; // 6% eye-height cap at this aspect
enum Gate { valid, masked, expired, unresolved, partial, badBlend, shared };
struct Trial {
    const char* name;
    double yaw=0, pitch=0;
    bool shifted=true;
    Gate gate=valid;
    unsigned full=3, visible=3; // geometry, before independent identity/visibility controls
};
constexpr Trial trials[]{
    {"centre",0,0,false}, {"offset"}, {"look-right",16}, {"look-left",-16},
    {"look-up",0,12}, {"look-down",0,-12},
    {"clip-left",35.5,0,true,valid,1}, {"clip-right",-35.5,0,true,valid,2},
    {"one-in-frame",37,0,true,valid,0,1},
    {"off-left",40,0,true,valid,0,0}, {"off-right",-40,0,true,valid,0,0},
    {"off-top",0,-26,true,valid,0,0}, {"off-bottom",0,26,true,valid,0,0},
    {"behind",150,0,true,valid,0,0},
    {"occluded",0,0,true,masked}, {"expired-key",0,0,true,expired},
    {"no-lock",0,0,true,unresolved}, {"bad-blend",0,0,true,badBlend},
    {"not-exclusive",0,0,true,shared}, {"left-only",16,0,true,partial},
    {"recover",0,0,false},
};
constexpr Trial turnTrials[]{
    {"centre",0,0,false}, {"offset"}, {"look-right",16},
    {"clip-one",-1,0,true,valid,2}, {"outside-one",-3,0,true,valid,0,2},
    {"outside",-6,0,true,valid,0,0}, {"behind",-130,0,true,valid,0,0},
    {"occluded",0,0,true,masked}, {"expired-key",0,0,true,expired},
    {"no-lock",0,0,true,unresolved}, {"bad-blend",0,0,true,badBlend},
    {"not-exclusive",0,0,true,shared}, {"left-only",16,0,true,partial},
    {"recover",0,0,false},
};
struct Point { double x{},y{}; };
struct Reference {
    Point pos[2]{};
    static constexpr double rad=3.14159265358979323846/180;
    bool setup(Pair& p,const Camera& seat,const Trial& t,bool turning) {
        // Centre ONCE, before simulated head motion. Rotate the baseline too.
        Seat tracker;
        XrView views[2]{};
        const double focal=540/std::tan(fov/2);
        const double yaw=t.yaw*rad,pitch=t.pitch*rad;
        if(yaw && pitch)return false; // one physical axis per control
        Rot rotation{float(std::sin(pitch/2)),float(-std::sin(yaw/2)),0,float(std::cos((pitch+yaw)/2))};
        for(int e=0;e<2;++e){
            const double cx=960+(t.shifted?(e?-22:22):0);
            const double cy=540+(t.shifted?(e?4:-4):0);
            auto edge=[&](double k){return float(std::atan(k/focal));};
            views[e].fov={edge(-cx),edge(W-cx),edge(cy),edge(cy-H)};
            views[e].pose={{0,0,0,1},{e?.032f:-.032f,0,0}};
            // Same b4 hypothesis through each readback. The HUD dot provides only an atlas pivot.
            const double z=turning?136.709150280361:164.8112795;
            const double x=((turning?1836.5843964021124:959.6069098979391)-960)*z/focal;
            const double y=(540-(turning?531.0001082198539:532.5346883918437))*z/focal;
            const double depth=z*std::cos(yaw+pitch)+x*std::sin(yaw)+y*std::sin(pitch);
            if(depth>0)pos[e]={cx+focal*(x*std::cos(yaw)-z*std::sin(yaw)-(e?.032:-.032))/depth,
                                 cy-focal*(y*std::cos(pitch)-z*std::sin(pitch))/depth};
        }
        if(!tracker.locate(p.time-1,seat,views,float(W)/H))return false;
        for(auto& v:views)v.pose={rotation,rotate(rotation,v.pose.position)};
        auto pair=tracker.locate(p.time,seat,views,float(W)/H);
        if(!pair || !pair->sampledTogether(p.time))return false;
        p=*pair;
        return true;
    }
    bool geometry(const Pair& p,const Trial& t)const{
        MarkerFrame frame;
        WorldMarker m{MarkerKind::enemyLock,1,target,{p.time,{0,0,1,1},{true,true}}};
        frame.build(p,std::span(&m,1));
        unsigned visible=0,full=0;
        for(int e=0;e<2;++e){
            auto draws=frame.draws(p.time,e);
            if(draws.empty())continue;
            if(draws.size()!=1)return false;
            visible|=1u<<e;
            const auto& q=draws.front().quad;
            auto matchesPixel=[](double a,double b){return std::abs(a-b)<.002;};
            if(!matchesPixel(W*q.anchor.x,pos[e].x)||!matchesPixel(H*q.anchor.y,pos[e].y))return false;
            auto uv=q.sourceUV;
            if(uv.left==0 && uv.right==1 && uv.top==0 && uv.bottom==1){
                full|=1u<<e;
                auto d=q.destinationUV;
                if(!matchesPixel((d.right-d.left)*W,side)||!matchesPixel((d.bottom-d.top)*H,side))return false;
            }
            std::cout<<" anchor"<<e<<"="<<double(W)*q.anchor.x<<","<<double(H)*q.anchor.y;
        }
        std::cout<<" visible="<<visible<<" full="<<full<<"\n";
        return visible==t.visible && full==t.full;
    }
    // Reference centres are in edge coordinates. Sample measured red and attenuation
    // independently. The full HUD never enters this sampler.
    int red(int e,UINT idx,const std::vector<Pixel>& tile,const std::vector<bool>& screen,int bg)const{
        constexpr int samples=filtered?2:1;
        double r=bg;
        if(std::abs(idx%W+.5-pos[e].x)>34 || std::abs(idx/W+.5-pos[e].y)>34)return bg;
        for(int b=0;b<samples;++b)for(int a=0;a<samples;++a){
            double u=(idx%W+(a+.5)/samples-pos[e].x)*T/side+63.5;
            double v=(idx/W+(b+.5)/samples-pos[e].y)*T/side+63.5;
            if(u<0 || v<0 || u>=127 || v>=127)continue;
            int i=int(u),j=int(v);
            for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx){
                auto k=(j+dy)*T+i+dx;
                double weight=(dx?u-i:1-(u-i))*(dy?v-j:1-(v-j));
                r+=weight*tile[k]*(screen[k]?1.-bg/255.:1.)/(samples*samples);
            }
        }
        return int(std::min(255.,std::round(r)));
    }
};
} // namespace optics_test
