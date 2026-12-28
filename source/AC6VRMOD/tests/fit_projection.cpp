#include "stereo.hpp"
#include <cstdio>
#include <fstream>
#include <sstream>
#include <cstdlib>
#include <string>
#include <random>
using namespace ac6;
#define REQUIRE(x) do {if(!(x)){std::fprintf(stderr,"fit:%d %s\n",__LINE__,#x);std::exit(1);}}while(0)
static Rot turn(Vec a,float deg){
    float t=deg*.00872664626f,s=std::sin(t);
    return {s*a.x,s*a.y,s*a.z,std::cos(t)};
}
static Rot mul(Rot a,Rot b){
    Vec v{a.x,a.y,a.z},w{b.x,b.y,b.z};
    Vec u=plus(plus(scale(v,b.w),scale(w,a.w)),cross(v,w));
    return {u.x,u.y,u.z,a.w*b.w-dot(v,w)};
}
static XrVector2f source(const Eye& e,float u,float v){
    auto& w=e.warp;
    auto h=[&](int i){return w[i]+u*w[i+4]+v*w[i+8];};
    REQUIRE(h(2)>.02f);
    return {h(0)/h(2),h(1)/h(2)};
}
static float border(const Eye& e){
    float d=1;
    for(float u:{0.f,1.f})for(float v:{0.f,1.f}){
        auto a=source(e,u,v);
        d=std::min({d,a.x,a.y,1-a.x,1-a.y});
    }
    return d;
}
static Vec ray(Camera c,float x,float y){
    return plus(c.forward,plus(scale(c.right,x),scale(c.up,y)));
}
static float delta(XrVector2f a,XrVector2f b){
    return std::max(std::abs(a.x-b.x),std::abs(a.y-b.y));
}
static float grid(const Pair& p,int i,int steps){
    const auto& e=p.eye[i];
    float worst=0;
    for(int x=0;x<=steps;++x)for(int y=0;y<=steps;++y){
        float u=float(x)/steps,v=float(y)/steps;
        auto uv=source(e,u,v);
        auto w=ray(e.camera,(uv.x*2-1)*p.tanX,(1-2*uv.y)*p.tanY);
        auto back=e.project(plus(e.camera.position,scale(w,8)));
        REQUIRE(back);
        worst=std::max(worst,delta(*back,{u,v}));
    }
    return worst*2804;
}
static float disparity(const Pair& p){
    // A single world point seen by both eyes, compared with the raw XR views.
    float worst=0;
    for(float depth:{.45f,3.f,100.f})for(float h:{-.3f,.02f,.3f}){
        auto& o=p.eye[0].optical;
        Vec w=plus(o.position,scale(ray(o,h,.1f),depth));
        XrVector2f err[2];
        for(int i=0;i<2;++i){
            auto& e=p.eye[i];
            auto uv=e.project(w);REQUIRE(uv);
            auto s=source(e,uv->x,uv->y);
            auto q=minus(w,e.camera.position);
            float z=dot(q,e.camera.forward);
            REQUIRE(z>0);
            err[i]={s.x-(.5f+.5f*dot(q,e.camera.right)/(p.tanX*z)),
                    s.y-(.5f-.5f*dot(q,e.camera.up)/(p.tanY*z))};
        }
        worst=std::max(worst,delta(err[0],err[1]));
    }
    return worst*2804;
}
static float maxGrid=0,maxDiff=0,minEdge=1;
static int improved=0;
static void verify(const Pair& p,const Pair& ref,int steps){
    REQUIRE(p.sampledTogether(ref.time) && p.tanY<=ref.tanY);
    REQUIRE(dot(p.eye[0].camera.forward,p.eye[1].camera.forward)>.99998f);
    REQUIRE(dot(p.eye[0].camera.up,p.eye[1].camera.up)>.99998f);
    bool changed=p.tanY<ref.tanY;
    improved+=changed;
    for(int i=0;i!=2;++i){
        auto &e=p.eye[i], &b=ref.eye[i];
        REQUIRE(e.camera.usable());
        REQUIRE(e.view.fov.angleUp==b.view.fov.angleUp);
        for(auto v:{minus(e.camera.position,b.camera.position),minus(e.optical.forward,b.optical.forward),
                    minus(e.optical.up,b.optical.up),minus(e.cabin.forward,b.cabin.forward),
                    minus(e.cabin.position,b.cabin.position)}) REQUIRE(dot(v,v)==0);
        if(!changed) REQUIRE(e.warp==b.warp);
        float margin=border(e);
        REQUIRE(margin>=(changed?.001f:-.000005f));
        if(changed) minEdge=std::min(minEdge,margin);
        maxGrid=std::max(maxGrid,grid(p,i,steps));
    }
    maxDiff=std::max(maxDiff,disparity(p));
    REQUIRE(maxGrid<.04f && maxDiff<.04f);
}
static void stats(const Pair& p,const char* label){
    std::printf("%s tan %.6f %.6f vertical %.3f deg\n",label,p.tanX,p.tanY,p.verticalFov()*57.29578f);
    for(int i=0;i<2;++i){
        const auto& e=p.eye[i];
        auto spanX=source(e,1,.5f).x-source(e,0,.5f).x;
        auto spanY=source(e,.5f,1).y-source(e,.5f,0).y;
        auto a=source(e,.499f,.5f),b=source(e,.501f,.5f);
        auto c=source(e,.5f,.499f),d=source(e,.5f,.501f);
        std::printf("eye %d centre spans 1920 %.3fx%.3f 2560 %.3fx%.3f local centre at 1920: %.2fx%.2f edge margin %.6f\n",
                    i,1920*spanX,1080*spanY,2560*spanX,1440*spanY,960000*(b.x-a.x),540000*(d.y-c.y),border(e));
        XrVector2f corners[]={source(e,0,0),source(e,1,0),source(e,1,1),source(e,0,1)};
        float area=0;
        for(int j=0;j<4;++j){
            auto q=corners[j],r=corners[(j+1)%4];
            area+=.5f*(q.x*r.y-r.x*q.y);
        }
        std::printf("  source UV corners");
        for(auto q:corners) std::printf(" %.7f,%.7f",q.x,q.y);
        std::printf(" area %.3f%%, columns top/bottom %.2f/%.2f, vertical density top/bottom %.2f/%.2f\n",
            area*100,(corners[1].x-corners[0].x)*1920,(corners[2].x-corners[3].x)*1920,
            1080000*(source(e,.5f,.001f).y-source(e,.5f,0).y),
            1080000*(source(e,.5f,1).y-source(e,.5f,.999f).y));
    }
}
int main(int argc,char** argv){
    Seat baseline,fitted;
    Limits on{};on.fitProjection=true;
    XrView views[2]{};
    for(int i=0;i<2;++i){
        views[i].pose.orientation.w=1;views[i].pose.position.x=(i-.5f)*.065f;
        views[i].fov={-.8f,.8f,.8f,-.8f};
    }
    auto ref=baseline.locate(1,{},views,1),same=fitted.locate(1,{},views,1,on);
    REQUIRE(ref && same && ref->tanY==same->tanY);
    verify(*same,*ref,32);
    // The same solution works for opposite signs of the limiting axis.
    for(bool wide:{true,false})for(float sign:{-1.f,1.f}){
        for(auto& e:views){
            e.fov={-.8f,.8f,.8f,-.8f};
            if(wide) e.fov.angleLeft-=sign*.15f;
            else e.fov.angleUp+=sign*.15f;
        }
        float aspect=wide?.7f:2.f;
        auto a=baseline.locate(2,{},views,aspect),b=fitted.locate(2,{},views,aspect,on);
        REQUIRE(a && b && b->tanY<a->tanY);
        verify(*b,*a,32);
    }
    improved=0;
    views[0].fov.angleDown=1;
    REQUIRE(!fitted.locate(1,{},views,1,on));
    views[0].fov.angleDown=-.8f;
    REQUIRE(!fitted.locate(1,{},views,0,on));
    auto cut=*same;cut.eye[0].warp[4]*=1.03f;
    REQUIRE(border(cut.eye[0])<-.01f);
    auto shifted=*same;shifted.eye[1].warp[1]+=.01f;
    REQUIRE(disparity(shifted)>20 && grid(shifted,1,8)>20);
    std::mt19937 rng(34114);
    auto rnd=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(rng);};
    for(int k=1;k<=4096;++k){
        float aspect=rnd(.7f,2.5f);
        auto head=mul(turn({0,1,0},rnd(-175,175)),mul(turn({1,0,0},rnd(-60,60)),turn({0,0,1},rnd(-45,45))));
        for(int i=0;i<2;++i){
            auto &v=views[i];
            v.pose.position=rotate(head,{(i-.5f)*.064f,0,0});
            v.pose.orientation=mul(head,mul(turn({0,1,0},rnd(-6,6)),turn({1,0,0},rnd(-3,3))));
            if(i && (k&1)){
                auto q=v.pose.orientation;
                v.pose.orientation={-q.x,-q.y,-q.z,-q.w};
            }
            v.fov={-rnd(.55f,1.07f),rnd(.55f,1.07f),rnd(.55f,1.07f),-rnd(.55f,1.07f)};
        }
        auto a=baseline.locate(k,{},views,aspect),b=fitted.locate(k,{},views,aspect,on);
        REQUIRE(a&&b);verify(*b,*a,8);
    }
    std::printf("PASS synthetic 4096, fitted %d, edge/disparity fault controls OK\n",improved);
    if(argc>1){
        baseline.recenter();fitted.recenter();improved=0;
        std::ifstream csv(argv[1]);REQUIRE(csv);
        std::string row;
        int n=0;
        float minTan=10,maxTan=0;
        while(std::getline(csv,row)){
            if(row.empty() || row[0]=='#') continue;
            std::replace(row.begin(),row.end(),',',' ');
            std::istringstream in(row);
            double time;Vec pos;float yaw,pitch,roll,ipd;int tr,con,w,h;
            REQUIRE(in>>time>>pos.x>>pos.y>>pos.z>>yaw>>pitch>>roll>>ipd>>tr>>con>>w>>h);
            if(!tr || !con) continue;
            auto q=mul(turn({0,1,0},yaw),mul(turn({1,0,0},pitch),turn({0,0,1},roll)));
            for(int i=0;i<2;++i){
                auto& e=views[i];
                e.pose={q,plus(pos,rotate(q,{(i-.5f)*ipd,0,0}))};
                REQUIRE(in>>e.fov.angleLeft>>e.fov.angleRight>>e.fov.angleUp>>e.fov.angleDown);
            }
            ++n;
            auto a=baseline.locate(n,{},views,16.f/9),b=fitted.locate(n,{},views,16.f/9,on);
            REQUIRE(a && b);verify(*b,*a,16);
            if(n==1){stats(*a,"reference");stats(*b,"fitted");}
            minTan=std::min(minTan,b->tanY);maxTan=std::max(maxTan,b->tanY);
        }
        std::printf("Replay rows %d, fitted %d tanY variation %.8f\n",n,improved,maxTan-minTan);
        REQUIRE(n>0 && improved==n && maxTan-minTan<.00001f);
    }
    std::printf("PASS grid max %.6f px disparity residual max %.6f px (2804 scale), minimum fitted margin %.7f\n",
        maxGrid,maxDiff,minEdge);
}
