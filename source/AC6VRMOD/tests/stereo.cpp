#include "lean_hand.hpp"
#include "stereo.hpp"
#include "controls.hpp"
#include "pilot.hpp"
#include "pad.hpp"
#include "garage.hpp"
#include "shader_probe.hpp"
#include "ignition.hpp"
#include "markers.hpp"
#include "marker_frame_cases.hpp"
#include "voice_tx_cases.hpp"
#include "voice_damage_cases.hpp"
#include "voice_rx_cases.hpp"
#include "lever_cases.hpp"
#include "camera_filter_cases.hpp"
#include "pilot_cases.hpp"
#include "startup_panel.hpp"
#include "aux_cases.hpp"
#include "core_bounds.hpp"
#include "core_identity_cases.hpp"
#include "bind_rig_cases.hpp"
#include "rig_anchor.hpp"
#include "body_feed.hpp"
#include <fcntl.h>
#include <io.h>
#include <iomanip>
#include <charconv>
#include <set>
#include "switch_pulse_cases.hpp"
#include "cinema_cases.hpp"
#include "coop_cases.hpp"
#include "coop_lobby_cases.hpp"
#include "ap_cases.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
using namespace ac6;

#define CHECK(x) do { if (!(x)) {std::cerr<<__FILE__<<":"<<__LINE__<<" "<<#x<<"\n";std::exit(1);} } while(false)
static bool closeTo(float x,float y) {return std::abs(x-y)<.00002f;}
static Rot compose(Rot a,Rot b) {
    Vec v{a.x,a.y,a.z}, w{b.x,b.y,b.z};
    auto u=plus(plus(scale(v,b.w),scale(w,a.w)),cross(v,w));
    return {u.x,u.y,u.z,a.w*b.w-dot(v,w)};
}
static Rot turn(Vec axis,float degrees) {
    float a=degrees*.00872664626f,s=std::sin(a);
    return {s*axis.x,s*axis.y,s*axis.z,std::cos(a)};
}
static void views(XrView (&v)[2], Vec pos={}, Rot rot={0,0,0,1},float ipd=.064f) {
    for(int i=0;i<2;++i){
        v[i]={XR_TYPE_VIEW};
        v[i].pose={rot,plus(pos,rotate(rot,{(i-.5f)*ipd,0,0}))};
        v[i].fov=i?XrFovf{-.75f,.96f,.82f,-.9f}:XrFovf{-.96f,.75f,.84f,-.91f};
    }
}
static void pilotGeometry(){
    Seat seat;
    XrView v[2];
    views(v);
    auto centre=seat.locate(1,{},v,1);
    CHECK(centre);
    GlovePose gloves[2];
    for(int i=0;i<2;++i){
        HandInput h;
        h.position=minus(grips[i],eyePoint);
        h.position.z=-h.position.z;
        h.oriented=h.tracked=true;
        gloves[i].update(h,centre->panel);
        CHECK(gloves[i].visible);
        gloves[i].onHandle(i,{});
    }
    auto equal=[](Vec a,Vec b){return Pilot::norm(minus(a,b))<.00002f;};
    auto pose=[&](Vec move,Rot head,float ipd=.064f){
        views(v,move,head,ipd);
        auto pair=seat.locate(2,{},v,1);
        CHECK(pair);
        Pilot p;
        p.update(*pair,gloves);
        float palette[12*12]{};
        p.palette(palette);
        for(float x:palette) CHECK(std::isfinite(x));
        for(int i=0;i<2;++i){
            // Transform the suit's bind-pose landmarks from both sides of each joint.
            const float size=bodysize::scale();
            const float s=i?1.f:-1.f;
            const auto* arm=p.bone+2+i*5;
            const auto* leg=arm+2;
            Vec shoulder{s*.202785f,.476719f,-.049944f},elbow{s*.378035f,.283092f,-.084452f};
            Vec wrist{s*.586532f,.065954f,-.074236f};
            Vec a=arm[0].at(shoulder),b=arm[0].at(elbow),c=arm[1].at(wrist);
            CHECK(equal(a,plus(p.bone[1].at(shoulder),p.shouldered(i))) && equal(b,arm[1].at(elbow)));
            CHECK(closeTo(Pilot::norm(minus(b,a)),.277f*p.arm(i)) && closeTo(Pilot::norm(minus(c,b)),.306f*p.arm(i)));
            CHECK(b.y<(a.y+c.y)*.5f && b.x*s>0);
            CHECK(equal(c,Pilot::cuff(gloves[i],i)));
            CHECK(c.x*s>.35f && c.z<grips[i].z);

            Vec thigh{s*.114288f,-.059385f,0},knee{s*.140219f,-.466948f,.019598f};
            Vec foot{s*.169634f,-.888631f,-.082694f};
            Vec hip=leg[0].at(thigh),bend=leg[0].at(knee),ankle=leg[1].at(foot);
            CHECK(equal(hip,p.bone[0].at(thigh)) && equal(bend,leg[1].at(knee)));
            // As long as they are, and up to 7 % more where the pedal is out of reach; past that the sole leaves it.
            const Vec pedal=Pilot::ankle(i,Pilot::seated(pair->home,size).pedals,size);
            const float need=Pilot::norm(minus(pedal,hip)),longer=Pilot::give(need,.926f*size-.002f,Pilot::legGive);
            if(Pilot::norm(move)<.20f) CHECK(longer==1);     // sitting, whatever way the head goes: not at all
            CHECK(closeTo(Pilot::norm(minus(bend,hip)),.447f*size*longer) && closeTo(Pilot::norm(minus(ankle,bend)),.479f*size*longer));
            CHECK(bend.y>(hip.y+ankle.y)*.5f && bend.z>hip.z && bend.x*s>0);
            CHECK(equal(ankle,leg[2].at(foot)));
            CHECK(need<(.926f*size-.002f)*Pilot::legGive ? equal(ankle,pedal) : move.y>.25f && ankle.y>pedal.y);
            CHECK(equal(leg[2].z,scale({0,.77333f,.634f},size)));
        }
        return p;
    };
    const Rot level{0,0,0,1};
    auto neutral=pose({},level);
    // A nod turns the head on the neck: the eyes go ahead and down, and the chest stays (BACKLOG 115).
    const auto nod=[](Rot q){return minus(rotate(q,{0,.10f,-.085f}),{0,.10f,-.085f});};
    auto down=pose(nod(turn({1,0,0},-60)),turn({1,0,0},-60),.074f);
    CHECK(equal(neutral.bone[1].y,down.bone[1].y));
    CHECK(equal(neutral.bone[1].p,down.bone[1].p));
    auto left=pose({-.12f,0,0},turn({0,0,1},13));
    auto right=pose({.12f,0,0},turn({0,0,1},-13));
    CHECK(left.bone[1].y.x<-.1f && closeTo(left.bone[1].y.x,-right.bone[1].y.x));
    CHECK(left.bone[0].p.x<0 && closeTo(left.bone[0].p.x,-right.bone[0].p.x));
    auto yaw=pose(nod(turn({0,1,0},-60)),turn({0,1,0},-60));
    CHECK(yaw.bone[1].z.x>.1f && yaw.bone[1].z.x<.5f);
    CHECK(equal(yaw.bone[0].p,neutral.bone[0].p));
    auto forward=pose({0,0,-.18f},level);
    CHECK(forward.bone[1].y.z>neutral.bone[1].y.z+.15f);
    auto rise=pose({0,.32f,0},level);
    CHECK(rise.bone[0].p.y>neutral.bone[0].p.y+.08f);

    // Coincident and out-of-range goals must still produce two finite rigid links.
    for(Vec goal:{Vec{},Vec{0,2,0}}){
        auto chain=Pilot::solve({},goal,{0,1,0},.277f,.306f);
        CHECK(closeTo(Pilot::norm(chain.middle),.277f));
        CHECK(closeTo(Pilot::norm(minus(chain.middle,chain.tip)),.306f));
    }
}
static void geometry(const Pair& p,float ipd) {
    Vec distance=minus(p.eye[1].camera.position,p.eye[0].camera.position);
    CHECK(closeTo(std::sqrt(dot(distance,distance)),ipd));
    for (auto& e:p.eye) {
        auto r=e.source(p.tanX,p.tanY);
        CHECK(r.left>=-1e-6f && r.right<=1.000001f && r.top>=-1e-6f && r.bottom<=1.000001f);
        CHECK(r.left<r.right && r.top<r.bottom);
        auto c=e.camera;
        CHECK(!e.project(minus(c.position,c.forward)));
        auto uv=e.project(plus(c.position,c.forward));
        CHECK(uv && closeTo(r.left+uv->x*(r.right-r.left),.5f));
        CHECK(closeTo(r.top+uv->y*(r.bottom-r.top),.5f));
    }
}
static void recording(const char* path) {
    std::ifstream file(path);
    CHECK(file);
    std::string line;
    int good=0,skipped=0;
    Seat seat;
    while(std::getline(file,line)){
        if(line.empty() || line.front()=='#') continue;
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream row(line);
        double time;
        Vec position;
        float yaw,pitch,roll,ipd;
        int tracked,connected,w,h;
        CHECK(row>>time>>position.x>>position.y>>position.z>>yaw>>pitch>>roll>>ipd>>tracked>>connected>>w>>h);
        if(!tracked || !connected){ ++skipped; continue; }
        XrView v[2];
        views(v,position,compose(turn({0,1,0},yaw),compose(turn({1,0,0},pitch),turn({0,0,1},roll))),ipd);
        row>>std::ws;
        if(!row.eof())for(auto& e:v){
            auto& f=e.fov;
            CHECK(row>>f.angleLeft>>f.angleRight>>f.angleUp>>f.angleDown);
        }
        auto pair=seat.locate(good+1,{},v,float(w)/h);
        CHECK(pair);
        geometry(*pair,ipd);
        ++good;
    }
    CHECK(good>0);
    std::cout<<path<<" pairs="<<good<<" tracking gaps="<<skipped<<"\n";
}
// Replay the submitted draw stream through the actual C++ selector. Distinct
// files own distinct buffer namespaces. No ordering assumptions across files.
static void garageCandidates(const char* path,std::set<unsigned>& models){
    std::ifstream file(path);
    std::string line;
    CHECK(std::getline(file,line) && line.find("sample,frame,ms,list,draw,vb,")==0);
    CoreIdentity candidate;
    unsigned group=0,samples=0,identified=0,skipped=0;
    bool truncated=false;
    auto flush=[&](){
        if(!group) return;
        ++samples;
        if(truncated) ++skipped;
        else if(unsigned model=candidate.model()){
            ++identified;
            models.insert(model);
        }
        candidate.reset();
        truncated=false;
    };
    while(std::getline(file,line)){
        std::int64_t f[20]{};
        const char *p=line.data(),*end=p+line.size();
        for(unsigned i=0;i<20;++i){
            auto r=std::from_chars(p,end,f[i]);
            CHECK(r.ec==std::errc{} && (i==13 || f[i]>=0));
            p=r.ptr;
            if(i<19) CHECK(p!=end && *p++==',');
        }
        CHECK(p==end && f[0]>0 && f[0]>=group);
        if(f[0]!=group){flush();group=unsigned(f[0]);}
        truncated|=f[19]!=0;
        if(f[14]==1 && f[15]==0)
            candidate.observe(f[5],f[6],unsigned(f[7]),f[8],f[9],unsigned(f[10]),
                              unsigned(f[11]),unsigned(f[12]),int(f[13]));
    }
    flush();
    CHECK(samples && file.eof());
    std::cout<<samples<<" samples, "<<identified<<" resolved, "<<skipped<<" truncated\n";
}
int main(int argc,char** argv) {
    CHECK(coreIdentityCases());
    CHECK(bindRigCases());
    if(argc==2 && std::string(argv[1])=="--marker-preview"){
        CHECK(markerFrameCases());
        std::cout<<std::setprecision(9);
        MarkerFrame frame;
        for(int t=1;t<=19;++t){
            Pair pair{t};
            MarkerImage image{t,{0,0,1,1},{true,true}};
            WorldMarker hp{MarkerKind::health,1,{-.52f,.14f,2},image};
            WorldMarker goal{MarkerKind::goal,2,{3,-1,8},image};
            for(int i=0;i<2;++i){
                auto& e=pair.eye[i];
                e.optical.position.x=.01f*(t-1)+(i?.032f:-.032f);
                e.l=-1;e.r=1;e.u=.5f;e.d=-.5f;
                // Test ray at z=1 against a 3 cm wide pillar.
                float x=.5f*(hp.point.x+e.optical.position.x);
                hp.image.visible[i]=x<-.195f || x>-.165f;
            }
            frame.build(pair,std::array{hp,goal},VehicleSight{Camera{},12,{},image});
            for(int i=0;i<2;++i) for(auto d:frame.draws(t,i)){
                auto a=d.quad.anchor;
                auto r=d.quad.destinationUV;
                std::cout<<t<<" "<<i<<" "<<int(d.kind)<<" "<<a.x<<" "<<a.y
                         <<" "<<r.left<<" "<<r.top<<" "<<r.right<<" "<<r.bottom<<"\n";
            }
        }
        return 0;
    }
    if(argc==2 && std::string(argv[1])=="--garage-replay-stdin"){
        // Independent rigid fit from observed world points. The fixture
        // owns one virtual AC only. It cannot establish game ownership.
        Seat replay;
        BodyFeed feed;
        uint64_t tick{},previous{};
        unsigned model{},count=0;
        std::cout<<std::setprecision(9);
        while(std::cin>>tick>>model){
            CHECK(tick>previous && tick<1000000000 && rig::stock(model));
            previous=tick;
            rig::Joints j{};
            TorsoFrame pose{tick,1,1,model,1};
            Vec expected{};
            for(auto p:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right,
                        &pose.spine.right,&pose.spine.up,&pose.spine.forward,
                        &expected,&pose.spine.position,&pose.neck,&pose.head,&pose.left,&pose.right})
                CHECK(std::cin>>p->x>>p->y>>p->z);
            auto rest=rig::place(model,j);
            CHECK(rest);
            feed.open(tick);
            CHECK(feed.submit(pose,*rest));
            auto body=feed.seal();
            CHECK(body && !body->locate(tick+1,1));
            auto mount=body->locate(tick,1);
            CHECK(mount);
            auto close=[](Vec a,Vec b){auto d=minus(a,b);return dot(d,d)<1.e-9f;};
            CHECK(close(mount->position,expected));
            auto lining=body->lining();
            auto worldPoint=[&](Vec point){
                Vec d=minus(point,eyePoint);
                return plus(mount->position,mount->fromXR({d.x,d.y,-d.z}));
            };
            CHECK(lining.valid() && close(worldPoint(lining.neck),pose.neck) &&
                  close(worldPoint(lining.port),pose.left) && close(worldPoint(lining.starboard),pose.right));
            XrView views[2]{};
            for(unsigned i=0;i<2;++i){
                views[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
                views[i].fov={-.76f,.76f,.76f,-.76f};
            }
            auto pair=replay.locate(tick,*mount,views,16.f/9);
            CHECK(pair);
            std::cout<<tick<<" "<<model;
            for(auto& e:pair->eye){
                auto p=e.camera.position;
                std::cout<<" "<<p.x<<" "<<p.y<<" "<<p.z;
            }
            std::cout<<"\n";
            ++count;
        }
        CHECK(count && std::cin.eof());
        return 0;
    }
    if(argc==2 && std::string(argv[1])=="--rig-stdin"){
        CHECK(_setmode(_fileno(stdin),_O_BINARY)!=-1);
        unsigned n=0;
        while(std::cin.read(reinterpret_cast<char*>(&n),sizeof n)){
            CHECK(n && n<=(128u<<20));
            std::vector<unsigned char> payload(n);
            CHECK(std::cin.read(reinterpret_cast<char*>(payload.data()),n));
            auto joints=rig::read(payload);
            unsigned model=rig::modelNumber(payload);
            std::cout<<model<<std::setprecision(9);
            if(joints){
                auto& j=*joints;
                for(auto p:{j.root,j.spine,j.neck,j.head,j.left,j.right}) std::cout<<" "<<p.x<<" "<<p.y<<" "<<p.z;
            }
            std::cout<<std::endl;
        }
        CHECK(std::cin.eof() && !std::cin.gcount());
        return 0;
    }
    if(argc>1 && std::string(argv[1])=="--stock-draws"){
        std::set<unsigned> models;
        for(int i=2;i<argc;++i) garageCandidates(argv[i],models);
        for(auto model:models) std::cout<<model<<" ";
        std::cout<<"\n";
        CHECK(models.size()==17);
        return 0;
    }
    {
        using namespace ac6::corebounds;
        constexpr Layout l{8,8+32*stride,3};
        std::array<unsigned char,l.next> data{};
        data[2]=15;data[4]=31;
        for(int i=0;i<32;++i){
            float v[]={i*.1f,9.f-i*.05f,-.02f*i};
            std::memcpy(data.data()+l.vb+i*stride,v,sizeof(v));
        }
        auto b=measure(data.data(),data.size(),l);
        CHECK(b.count==32 && closeTo(b.hi[0],3.1f) && closeTo(b.lo[2],-.62f));
          CHECK(b.bands.front().count==2 && b.bands.back().count==2);
          std::vector<unsigned char> sample(600000);
          for(unsigned i=0;i<9500;++i){
              float xyz[]={float(i%100)*.02f-.99f,7.f+i*.0003f,float(i%300)*.01f-1.f};
              uint16_t index=uint16_t(i);
              std::memcpy(sample.data()+2*i,&index,2);
              std::memcpy(sample.data()+121600+i*stride,xyz,sizeof(xyz));
          }
          auto found=discover(sample.data(),sample.size());
          CHECK(found.vb==121600 && found.count==9500);
          sample[0]=sample[1]=255;
          CHECK(!discover(sample.data(),sample.size()).count);
        CHECK(!measure(data.data(),data.size()-1,l).count);
        data[2]=32;
        CHECK(!measure(data.data(),data.size(),l).count);
        data[2]=15;
        std::memset(data.data()+l.vb,255,4);
        CHECK(!measure(data.data(),data.size(),l).count);
    }
    CHECK(leverCases());
    CHECK(ignitionTests());
    CHECK(markerTests());
    CHECK(markerFrameCases());
    CHECK(voiceTxCases());
    CHECK(voiceDamageCases());
    CHECK(voiceRxCases());
    CHECK(cameraFilterCases());
    CHECK(pilotCases());
    CHECK(startupPanelTests());
    CHECK(auxCases());
    CHECK(switchPulseCases());
    CHECK(cinemaCases());
    CHECK(coopCases());
    CHECK(coopLobbyCases());
    CHECK(apCases());
    {
        using A=ac6::AuxSwitches;
        XINPUT_GAMEPAD busy{};
        busy.bLeftTrigger=busy.bRightTrigger=255;
        busy.wButtons=0xffff;
        for(int k=A::Scan;k<A::Count;++k){
            auto out=ac6::switchPad(busy,A::Slot(k),false);
            WORD flags=k==A::Scan?XINPUT_GAMEPAD_DPAD_DOWN:XINPUT_GAMEPAD_DPAD_LEFT;
            if(k==A::LeftShoulder) flags|=XINPUT_GAMEPAD_LEFT_SHOULDER;
            if(k==A::RightShoulder) flags|=XINPUT_GAMEPAD_RIGHT_SHOULDER;
            CHECK(out.wButtons==flags && out.bLeftTrigger==(k==A::LeftArm?255:0)
                  && out.bRightTrigger==(k==A::RightArm?255:0));
            auto pause=ac6::switchPad(busy,A::Slot(k),true);
            CHECK(pause.wButtons==XINPUT_GAMEPAD_START && !pause.bLeftTrigger && !pause.bRightTrigger);
            if(k!=A::Scan){
                XINPUT_GAMEPAD idle{};
                idle.bLeftTrigger=idle.bRightTrigger=30;
                ac6::combine(idle,out);
                CHECK(idle.bLeftTrigger==out.bLeftTrigger && idle.bRightTrigger==out.bRightTrigger);
            }
        }
    }
    pilotGeometry();
    GarageSequence unattended;
    CHECK(!unattended.tick(17999,false,false));
    CHECK(unattended.tick(18000,false,false));
    CHECK(!unattended.tick(18140,false,false));
    CHECK(unattended.tick(21500,false,false));
    CHECK(!unattended.tick(21510,true,false));
    CHECK(!unattended.tick(25000,false,false) && unattended.pulses==2);
    GarageSequence timeout,manual;
    for(unsigned i=0;i<60000;i+=10) timeout.tick(i,false,false);
    CHECK(timeout.pulses==6 && timeout.stopped);
    GarageSequence loaded;
    loaded.coreMenu=true;
    CHECK(!loaded.tick(23999,false,false) && loaded.tick(24000,false,false));
    for(unsigned i=24050;i<80000;i+=50) loaded.tick(i,false,false);
    CHECK(loaded.pulses==6 && loaded.last==51500 && loaded.stopped);
    CHECK(!manual.tick(18000,false,true) && !manual.tick(21500,false,false));
    CHECK(isMeasured("GXVolumetricFog_SceneComposite.ppo.pdb"));
    CHECK(isMeasured("GXScreenSpaceCascadedShadow_PCF9.ppo.pdb"));
    CHECK(isMeasured("GXSimple_BlendUI_Upsample_SDR2SDR_F.ppo.pdb"));
    CHECK(!isMeasured("GXSimple_DebugFont_F.ppo.pdb"));
    CHECK(isMeasured("PS_VFX_SparkSingleTextureGlowLP.ppo.pdb"));
    CHECK(!isMeasured("PS_VFX_SparkSingleTextureGlowLP.ppo.pdb.old"));
    CHECK(!isMeasured("CS_VFX_SparkParticleEmitCorrect.cpo.pdb"));
    unsigned char fixture[64]{};
    std::memcpy(fixture,"DXBC",4);
    fixture[24]=64; fixture[28]=1; fixture[32]=36;
    std::memcpy(fixture+36,"ILDN",4);
    fixture[40]=20; fixture[46]=14;
    std::memcpy(fixture+48,"post/smoke.pdb",14);
    CHECK(shaderLabel(fixture,64)=="smoke.pdb");
    for(size_t n=0;n<64;++n) CHECK(shaderLabel(fixture,n).empty());
    fixture[46]=255;
    CHECK(shaderLabel(fixture,64).empty());
    fixture[32]=255;
    CHECK(shaderLabel(fixture,64).empty());
    XrView v[2];
    Seat seat;
    // Even if the camera misses the reset frame, the origin must stay
    // where the user requested it. Keep actual movement after the reset.
    {
        Seat check;
        views(v,{.10f,1.65f,0});
        CHECK(check.recenterAt(1,v,1));
        auto p=check.locate(2,{},v,1);
        CHECK(p && closeTo(p->eye[0].cabin.position.x+p->eye[1].cabin.position.x,0));
        views(v,{.16f,1.65f,0});
        p=check.locate(3,{},v,1);
        CHECK(p && closeTo(.5f*(p->eye[0].cabin.position.x+p->eye[1].cabin.position.x),.06f));
        CHECK(check.recenterAt(4,v,1));
        p=check.locate(5,{},v,1);
        CHECK(p && closeTo(p->eye[0].cabin.position.x+p->eye[1].cabin.position.x,0));
        v[1].pose=v[0].pose;
        CHECK(!check.recenterAt(6,v,1));
    }
    views(v,{0,1.65f,0});
    auto pair=seat.locate(7,{},v,16.f/9);
    CHECK(pair && pair->time==7);
    geometry(*pair,.064f);
    auto disparity=[&](float z){
        float x[2];
        for(int i=0;i<2;++i){
            auto& eye=pair->eye[i];
            auto uv=eye.project({0,0,z});
            CHECK(uv);
            x[i]=eye.l+uv->x*(eye.r-eye.l);
        }
        return x[0]-x[1];
    };
    CHECK(closeTo(disparity(1),.064f) && closeTo(disparity(20),.0032f));
    views(v,{1,1.65f,0},turn({0,1,0},90));
    pair=seat.locate(8,{},v,1);
    CHECK(pair);
    geometry(*pair,.064f);
    // One metre to the side: only the wall stops the head (head_room.hpp).
    CHECK(pair->eye[0].camera.position.x>.38f && pair->eye[0].camera.position.x<.48f);
    CHECK(closeTo(pair->eye[0].camera.forward.x,-1));
    CHECK(closeTo(pair->panel.position.x,0) && closeTo(pair->panel.position.z,-2));
    seat.recenter();
    Camera rolled{{0,1,0},{-1,0,0},{0,0,1},{1,2,3}};
    pair=seat.locate(9,rolled,v,1);
    CHECK(pair && closeTo(pair->eye[0].camera.position.y,1.968f));
    CHECK(closeTo(pair->eye[1].camera.forward.z,1));
    Levers controls;
    HandInput hands[2]{};
    for(int i=0;i<2;++i){
        auto delta=minus(grips[i],eyePoint);delta.z=-delta.z;
        hands[i]={plus(pair->panel.position,rotate(pair->panel.orientation,plus(delta,{0,0,2}))),.10f,true,true};
        GlovePose glove;
        HandInput h=hands[i];
        h.oriented=true;h.rotation=pair->panel.orientation;
        glove.update(h,pair->panel);
        auto error=minus(glove.basis.position,grips[i]);
        CHECK(glove.visible && dot(error,error)<1e-9f && closeTo(glove.basis.forward.z,1));
        CHECK(closeTo(glove.grip,1) && closeTo(glove.index,.15f));
        h.trigger=.81f;h.pressure=.04f;
        glove.update(h,pair->panel);
        CHECK(closeTo(glove.index,1) && closeTo(glove.grip,.575f));
        glove.onHandle(i,{.5f,.8f});
        CHECK(glove.basis.usable() && closeTo(glove.grip,1));
        auto pos=glove.basis.position;
        glove.onHandle(i,{});
        CHECK(glove.basis.usable() && pos.x>glove.basis.position.x);
        CHECK(closeTo(glove.basis.up.y,restCos) && closeTo(glove.basis.up.z,restSin));
        CHECK(closeTo(grips[i].z,.17350154f) && closeTo(glove.index,.7315f));
        Vec fromGrip=minus(glove.basis.position,grips[i]);
        CHECK(closeTo(dot(fromGrip,glove.basis.up),-.015f));
        CHECK(closeTo(dot(fromGrip,glove.basis.forward),-.034f));
        CHECK(closeTo(dot(fromGrip,glove.basis.right),i?.016f:-.016f));
        CHECK(glove.actuator[3]==1 && closeTo(glove.actuator[2],.81f));
        h.stick={.8f,.6f};h.trigger=0;
        glove.update(h,pair->panel);glove.onHandle(i,{});
        CHECK(closeTo(glove.actuator[0],.8f) && closeTo(glove.actuator[1],.6f));
        CHECK(closeTo(glove.index,.691f) && closeTo(glove.grip,1));
        h.trigger=1;h.stick={.01f,-.01f};
        glove.update(h,pair->panel);glove.onHandle(i,{});
        CHECK(glove.actuator[0]==0 && glove.actuator[1]==0 && closeTo(glove.index,.741f));
        glove.onHandle(i,{},true);
        CHECK(glove.actuator[3]==2.f && closeTo(glove.grip,1));
        CHECK(closeTo(glove.basis.position.x,i?.385f:-.385f));
        h.oriented=false;glove.update(h,pair->panel);CHECK(!glove.visible);
        h.oriented=true;h.rotation={};glove.update(h,pair->panel);CHECK(!glove.visible);
    }
    for(auto& h:hands){h.oriented=true;h.rotation=pair->panel.orientation;}
    controls.update(hands,*pair);
    CHECK(controls.side[0].latched && controls.side[1].latched);
    hands[0].rotation=Handle::times(pair->panel.orientation,leansWith({.1f,0,0}));      // and they lean as they go
    hands[1].rotation=Handle::times(pair->panel.orientation,leansWith({0,0,.1f}));
    hands[0].position=plus(hands[0].position,rotate(pair->panel.orientation,{.1f,0,0}));
    hands[1].position=plus(hands[1].position,rotate(pair->panel.orientation,{0,0,-.1f}));
    hands[0].pressure=.06f;
    controls.update(hands,*pair);
    CHECK(closeTo(controls.side[0].axis.x,1) && closeTo(controls.side[1].axis.y,1));
    Buttons inputs[2]={{{0,1},1,true,true,true},{{0,1},.5f,true,true,true}};
    auto pad=typeA(controls,inputs);
    CHECK(pad.bLeftTrigger==255 && pad.bRightTrigger==128 && pad.sThumbLX==32767 && pad.sThumbRY==-32767); // pushed: looks down
    CHECK(pad.wButtons==(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_A|
        XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_B|XINPUT_GAMEPAD_LEFT_THUMB|XINPUT_GAMEPAD_RIGHT_THUMB|XINPUT_GAMEPAD_DPAD_DOWN|
        XINPUT_GAMEPAD_Y)); // both sticks pressed: the core expansion
    inputs[0].stick={-1,0};
    CHECK(!(typeA(controls,inputs).wButtons&XINPUT_GAMEPAD_DPAD_LEFT));
    hands[0].pressure=.05f; hands[1].tracked=false;
    controls.update(hands,*pair);
    CHECK(!controls.side[0].latched && !controls.side[1].latched);
    pad=typeA(controls,inputs);
    CHECK(!pad.wButtons && !pad.bLeftTrigger && !pad.bRightTrigger && !pad.sThumbLX && !pad.sThumbRY);
    controls.toggle=true;
    hands[0].pressure=.15f;
    controls.update(hands,*pair);
    hands[0].pressure=0;
    controls.update(hands,*pair);
    CHECK(controls.side[0].latched);
    hands[0].pressure=.15f;
    controls.update(hands,*pair);
    CHECK(!controls.side[0].latched);
    CHECK(closeTo(pair->panel.position.x,-1) && closeTo(pair->panel.position.z,0));
    Seat clearance;
    views(v);
    CHECK(clearance.locate(1,{},v,1));
    views(v,{0,0,1});
    auto back=clearance.locate(2,{},v,1);
    CHECK(back && closeTo(back->eye[0].cabin.position.z,-headroom::headrest));
    views(v,{0,0,-1});
    auto front=clearance.locate(3,{},v,1);
    CHECK(front && front->eye[0].cabin.position.z>.45f && front->eye[0].cabin.position.z<.90f);
    // Lean past each wall and into the folded upper corners. Neither eye may come to the display or into the seat back.
    for(float x:{-2.f,0.f,2.f}) for(float y:{-2.f,0.f,2.f}) for(float z:{-2.f,0.f,2.f}){
        views(v,{x,y,z},compose(turn({0,1,0},71),turn({0,0,1},26)),.098f);
        auto lean=clearance.locate(4,{},v,1);
        CHECK(lean);
        Vec gap=minus(lean->eye[1].cabin.position,lean->eye[0].cabin.position);
        CHECK(closeTo(std::sqrt(dot(gap,gap)),.098f));
        for(auto& e:lean->eye){
            Vec p=plus(eyePoint,e.cabin.position);
            CHECK(MonitorSeams::fill(MonitorSeams::rows[0],{p.x,p.y,p.z})<1 && p.y>.15f && p.z>-.60f);
        }
    }
    v[0].pose.orientation.w=NAN;
    CHECK(!seat.locate(10,{},v,1));
    views(v);
    v[1].fov.angleUp=INFINITY;
    CHECK(!seat.locate(11,{},v,1));
    views(v);
    v[0]=v[1];
    CHECK(!seat.locate(12,{},v,1));
    Seat headset;
    views(v);
    v[0].pose.orientation=turn({0,1,0},5);
    v[1].pose.orientation=turn({0,1,0},-5);
    pair=headset.locate(13,{},v,16.f/9);
    CHECK(pair);
    for(auto& e:pair->eye){
        CHECK(closeTo(e.camera.forward.x,0));
        CHECK(std::abs(e.optical.forward.x)>.08f);
        for(float u:{0.f,.5f,1.f})for(float y:{0.f,.5f,1.f}){
            auto h=[&](int i){return e.warp[i]+u*e.warp[i+4]+y*e.warp[i+8];};
            float sx=h(0)/h(2),sy=h(1)/h(2);
            CHECK(sx>-.00001f && sx<1.00001f && sy>-.00001f && sy<1.00001f);
            auto uv=e.project(plus(e.camera.position,{(sx*2-1)*pair->tanX,(1-sy*2)*pair->tanY,1}));
            CHECK(uv && closeTo(uv->x,u) && closeTo(uv->y,y));
        }
    }
    for(int i=1;i<argc;++i) recording(argv[i]);
    std::cout<<"stereo geometry OK\n";
}
