// Standalone, no headset, graphics context, game or shared build required.
#include "camera_filter_cases.hpp"
#include "cinema_cases.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

namespace {
using namespace ac6;
#define VERIFY(x) do { if(!(x)){ std::cerr<<__LINE__<<" failed: "<<#x<<"\n"; std::exit(1); } } while(false)
float norm(Vec p){return std::sqrt(dot(p,p));}
Rot turn(Vec axis,float degrees){
    float a=degrees*.00872664626f;
    Vec v=scale(axis,std::sin(a));
    return {v.x,v.y,v.z,std::cos(a)};
}
Rot compose(Rot a,Rot b){
    Vec x{a.x,a.y,a.z},y{b.x,b.y,b.z};
    Vec v=plus(cross(x,y),plus(scale(y,a.w),scale(x,b.w)));
    return {v.x,v.y,v.z,a.w*b.w-dot(x,y)};
}
struct Stats {
    int pairs{}, skipped{}, restarts{};
    float ipdError{}, differential{}, maskError{}, resumeError{};
};
constexpr XrTime second=1000000000;

// A cycle includes all directed switches among 60/90/120 FPS. Shorter
// stretches at 24/30/45 FPS model a missed budget, not a new headset mode.
constexpr int rates[]={60,90,120,90,60,120,60,30,90,24,120,45,60};

struct Sample {
    XrView eyes[2]{};
    float ipd{},aspect{};
    bool tracked{};
    bool read(std::istream& file){
        std::string line;
        do {if(!std::getline(file,line)) return false;} while(line.empty() || line[0]=='#');
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream in(line);
        Vec head{};
        int validPose,connected,w,h;
        double stamp;
        float yaw,pitch,roll;
        VERIFY(in>>stamp>>head.x>>head.y>>head.z>>yaw>>pitch>>roll>>ipd>>validPose>>connected>>w>>h);
        tracked=validPose && connected;
        if(!tracked) return true;
        VERIFY(w>0 && h>0);
        aspect=float(w)/h;
        Rot q=compose(turn({0,1,0},yaw),compose(turn({1,0,0},pitch),turn({0,0,1},roll)));
        in>>std::ws;
        bool optics=!in.eof();
        for(int i=0;i<2;++i){
            eyes[i].type=XR_TYPE_VIEW;
            eyes[i].pose={q,plus(head,rotate(q,{(i-.5f)*ipd,0,0}))};
            auto& a=eyes[i].fov;
            if(optics) VERIFY(in>>a.angleLeft>>a.angleRight>>a.angleUp>>a.angleDown);
            else a=i?XrFovf{-.75f,.96f,.82f,-.9f}:XrFovf{-.96f,.75f,.84f,-.91f};
        }
        return true;
    }
};

void replay(const std::string& file,int hz,Stats& s){
    std::ifstream f(file);
    VERIFY(f);
    Sample sample;
    Seat reference,seat;
    CameraFilter filter;
    int row=0;
    bool lost=false;
    XrTime elapsed=0;
    while(sample.read(f)){
        // The optical recordings use frame numbers, recovery uses seconds.
        // The mixed pass adds a four-frame 24 FPS dip every 113 rows.
        int rate=hz?hz:rates[(row/45)%12];
        if(!hz && row%113<4) rate=24;
        elapsed+=second/rate;
        XrTime time=second+elapsed;
        ++row;
        if(!sample.tracked){ ++s.skipped; lost=true; continue; }
        // Synthetic chassis only. Keep the recorded head poses and lens data.
        float t=float(elapsed)*1e-9f;
        float angle=row%180<90?0.f:1.73f;
        Camera raw;
        raw.right={std::cos(angle),0,-std::sin(angle)};
        raw.forward=cross(raw.right,raw.up);
        raw.position={.02f*t,.006f*std::sin(50.265482f*t),.15f*t};
        if(row%360>=180) raw.position.x+=16;
        auto base=filter.apply(time,raw,true);
        Vec shift=minus(base.position,raw.position);
        if(lost || row%90==0){
            ++s.restarts;
            s.resumeError=std::max(s.resumeError,norm(shift));
        }
        lost=false;
        auto pair=seat.locate(time,base,sample.eyes,sample.aspect);
        auto ref=reference.locate(time,raw,sample.eyes,sample.aspect);
        VERIFY(pair && ref);
        ++s.pairs;
        Vec gap=minus(pair->eye[1].camera.position,pair->eye[0].camera.position);
        s.ipdError=std::max(s.ipdError,std::abs(norm(gap)-sample.ipd));
        auto mask=projectCinema(*pair,base,.86f,16.f/9.f);
        VERIFY(mask);
        // A cut can move the same shot far from world zero. The opening in
        // seat space must not jump or acquire a different disparity.
        Camera distant=base;
        distant.position={8192.f,-4096.f,16384.f};
        auto farPair=seat.locate(time,distant,sample.eyes,sample.aspect);
        VERIFY(farPair);
        auto farMask=projectCinema(*farPair,distant,.86f,16.f/9.f);
        VERIFY(farMask);
        for(int i=0;i<2;++i){
            const Eye& e=pair->eye[i];
            const Eye& r=ref->eye[i];
            VERIFY(e.warp==r.warp && norm(minus(e.optical.forward,r.optical.forward))==0);
            VERIFY(norm(minus(e.cabin.position,r.cabin.position))==0);
            Vec residual=minus(minus(e.camera.position,r.camera.position),shift);
            s.differential=std::max(s.differential,norm(residual));
            for(int k=0;k<12;++k)
                s.maskError=std::max(s.maskError,std::abs(mask->eye[i].warp[k]-farMask->eye[i].warp[k]));
        }
    }
    VERIFY(row>0);
}

// Isolate recovery at a rate boundary. Before the skipped frame we stop
// the chassis so that every remaining displacement is stale filter state.
// Use the original 6DoF lens data from a different row in each trial.
bool transitions(const std::string& path,std::ostream& log){
    std::ifstream file(path);
    VERIFY(file);
    Sample sample;
    log<<"from,to,mode,residual_mm,ipd_error_mm,bob_ratio\n";
    float maxDrift[6]{},maxGap=0,maxRatio=0;
    for(int change=0;change<12;++change) for(int mode=0;mode<6;++mode){
        const int from=rates[change],to=rates[change+1];
        // mode 0 = continuous, 1/2/3 = skip after 0/1/3 new intervals,
        // 4 = skip with recenter, 5 = recenter only.
        int skip=mode==2?21:mode==3?23:20;
        CameraFilter filter,notified;
        Seat seat,ref;
        XrTime time=second;
        float residual=0,ipdError=0,input=0,output=0;
        for(int i=0;i<34;++i){
            VERIFY(sample.read(file) && sample.tracked);
            time+=second/(i<20?from:to);
            if(mode>=1 && mode<=4 && i==skip){
                // The existing request({}) path resets the filter without
                // recentering. Compare with a silently omitted request.
                notified.reset();
                continue;
            }
            bool reset=(mode==4 && i==skip+1) || (mode==5 && i==skip);
            if(reset){filter.reset();notified.reset();seat.recenter();ref.recenter();}
            Camera raw;
            raw.position.y=.006f*std::sin(50.265482f*float(time-second)*1e-9f);
            if(mode && i>=skip-1) raw.position.y=.008f;
            Camera filtered=filter.apply(time,raw,true);
            Camera signalled=notified.apply(time,raw,true);
            if(!mode && i>=20){
                input+=raw.position.y*raw.position.y;
                output+=filtered.position.y*filtered.position.y;
            }
            if(mode && i>=skip){
                float drift=norm(minus(filtered.position,raw.position));
                VERIFY(norm(minus(signalled.position,raw.position))==0);
                // At exactly double speed two new ticks equal one old tick.
                // The missing request can be invisible until the next sample.
                if(mode==1 && !(to==2*from && i==skip+1)) VERIFY(drift==0);
                residual=std::max(residual,drift);
            }
            auto pair=seat.locate(time,filtered,sample.eyes,sample.aspect);
            auto control=ref.locate(time,raw,sample.eyes,sample.aspect);
            VERIFY(pair && control);
            auto& l=pair->eye[0]; auto& r=pair->eye[1];
            ipdError=std::max(ipdError,std::abs(norm(minus(r.camera.position,l.camera.position))-sample.ipd));
            if(reset) VERIFY(norm(plus(l.cabin.position,r.cabin.position))<1e-5f);
            for(int j=0;j<2;++j){
                VERIFY(pair->eye[j].warp==control->eye[j].warp);
                VERIFY(norm(minus(pair->eye[j].cabin.position,control->eye[j].cabin.position))==0);
            }
        }
        float ratio=mode?0:std::sqrt(output/input);
        log<<from<<','<<to<<','<<mode<<','<<residual*1000<<','<<ipdError*1000<<','<<ratio<<'\n';
        maxDrift[mode]=std::max(maxDrift[mode],residual);
        maxGap=std::max(maxGap,ipdError);
        maxRatio=std::max(maxRatio,ratio);
    }
    std::cout<<"72 switches max_ipd_mm="<<maxGap*1000<<" max_bob_rms_ratio="<<maxRatio
             <<" max_residual_mm (boundary/one/three/gap+reset/reset)=";
    for(int m=1;m<=5;++m) std::cout<<' '<<maxDrift[m]*1000;
    std::cout<<std::endl;
    return maxGap<5e-6f && maxRatio<.65f && maxDrift[1]<.003f &&
           maxDrift[2]==0 && maxDrift[3]==0 && maxDrift[4]==0 && maxDrift[5]==0;
}

float dropout(std::ostream& trace,int hz){
    CameraFilter filter;
    float error=0;
    for(int i=0;i<hz*2;++i){
        // One missing request during a held pose. No reset is sent to apply.
        if(i==hz) continue;
        Camera raw;
        raw.position.y=i<hz-1?.006f*std::sin(50.265482f*i/hz):.008f;
        XrTime time=second+i*second/hz;
        auto out=filter.apply(time,raw,true);
        if(i>hz) error=std::max(error,std::abs(out.position.y-raw.position.y));
        trace<<hz<<','<<i<<','<<1000*raw.position.y<<','<<1000*out.position.y<<'\n';
    }
    return error;
}

// Combine independently optional events on the first good sample after a
// single skipped request. Include a reset while looking straight up, when
// the yaw anchor is undefined and the first valid pair must wait.
void overlap(int hz){
    const XrTime step=second/hz;
    for(int events=0;events<16;++events){
        CameraFilter filter;
        Seat seat;
        Camera raw;
        XrView views[2]{};
        auto look=[&](Rot q){
            for(int i=0;i<2;++i){
                auto& eye=views[i];
                eye.type=XR_TYPE_VIEW;
                eye.pose.orientation=compose(q,turn({0,1,0},i?3.f:-3.f));
                eye.pose.position=plus({.12f,1.6f,-.08f},rotate(q,{i?.049f:-.049f,0,0}));
                eye.fov=i?XrFovf{-.74f,.95f,.76f,-.93f}:XrFovf{-.96f,.74f,.77f,-.92f};
            }
        };
        look({0,0,0,1});
        for(int i=1;i<=4;++i){
            raw.position.y=.003f*i;
            auto moving=filter.apply(i*step,raw,true);
            VERIFY(seat.locate(i*step,moving,views,1.f));
        }
        XrTime now=6*step;
        if(events&1) raw.position={4.f,.5f,-2.f}; // same camera, new shot
        if(events&2) raw={{0,1,0},{0,0,1},{1,0,0},raw.position};
        if(events&4) { seat.recenter(); filter.reset(); }
        if(events&8){
            look(turn({1,0,0},90));
            if(events&4){
                // Mirrors Display::start: reject an unanchorable reset, retry
                // it on the next sample. No call to the filter for this pose.
                VERIFY(!Seat{}.locate(now,{},views,1.f));
                now+=step;
            } else {
                auto up=filter.apply(now,raw,true);
                VERIFY(norm(minus(up.position,raw.position))==0);
                VERIFY(seat.locate(now,up,views,1.f));
                now+=step;
            }
        }
        look(compose(turn({0,1,0},125),turn({0,0,1},18)));
        auto base=filter.apply(now,raw,true);
        VERIFY(norm(minus(base.position,raw.position))==0);
        VERIFY(norm(minus(base.forward,raw.forward))==0 && norm(minus(base.up,raw.up))==0);
        auto pair=seat.locate(now,base,views,1.f);
        VERIFY(pair && projectCinema(*pair,base,1.1f,1.6f));
        auto& l=pair->eye[0]; auto& r=pair->eye[1];
        Vec gap=minus(r.camera.position,l.camera.position);
        VERIFY(std::abs(norm(gap)-.098f)<1e-5f && dot(gap,l.camera.right)>.0979f);
        if(events&4) VERIFY(norm(plus(l.cabin.position,r.cabin.position))<1e-5f);
        for(auto& e:pair->eye){
            Vec v=e.cabin.position;
            Vec expected=plus(raw.position,raw.fromXR({v.x,v.y,-v.z}));
            VERIFY(norm(minus(e.optical.position,expected))<1e-5f);
        }
    }
}
}

int main(int argc,char** argv){
    VERIFY(argc==3 || argc==4);
    std::ofstream trace(argv[2]);
    VERIFY(trace);
    trace<<"hz,frame,raw_mm,filtered_mm\n";
    bool ok=true;
    for(int hz:{60,90,120,0}){
        Stats s;
        if(hz) overlap(hz);
        for(auto name:{"world-static-real-optics-1963","world-real-head-optics-1963",
                       "world-tracking-recovery","world-yaw-turn-pose-1280x1440",
                       "world-head-turn-pose-20261111","world-runtime-loss"})
            replay(std::string(argv[1])+"/"+name+".csv",hz,s);
        float drift=hz?dropout(trace,hz):0;
        std::cout<<(hz?std::to_string(hz):"mixed")<<" Hz pairs="<<s.pairs<<" skipped="<<s.skipped<<" cuts/recoveries="<<s.restarts
                 <<" max_ipd_mm="<<s.ipdError*1000<<" max_shift_error_mm="<<s.differential*1000
                 <<" restart_mm="<<s.resumeError*1000<<" lost_frame_mm="<<drift*1000
                 <<" mask_coeff_error="<<s.maskError<<"\n";
        ok &= s.ipdError<5e-6f && s.differential<5e-6f && s.resumeError==0 && drift==0 && s.maskError<1e-5f;
    }
    std::ofstream changes(argc==4 ? argv[3] : std::string(argv[2])+".cadence.csv");
    VERIFY(changes);
    ok &= transitions(std::string(argv[1])+"/world-real-head-optics-1963.csv",changes);
    changes.close();
    VERIFY(changes);
    trace.close();
    VERIFY(trace && ok);
    VERIFY(cameraFilterCases() && cinemaCases());
}
