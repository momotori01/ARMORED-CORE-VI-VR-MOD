#include "training_view.hpp"
#include "controls.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
using namespace ac6;
using namespace ac6::trainingview;
#define CHECK(x) do{if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
namespace {
constexpr float fov=.7853982f;
Camera nativePose{{-1,0,0},{0,.9998477f,-.017452406f},{0,-.017452406f,-.9998477f},{0,12.8f,27.19965f}};
Camera pad{{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.34965f}};
void edgeCases(){
    CHECK(!native(nativePose,fov));
    for(bool moving:{false,true}){
        Trial t;
        auto p=pad;p.position.z+=.011f;
        CHECK(!atSeat(p) && t.spawn(nativePose,fov,p,false));
        for(unsigned i=0;i<32;++i)
            CHECK(!t.update(i+1,3000+30*i,3000+30*i,8070,nativePose,fov,p,true,false,moving));
        CHECK(t.atRest(p));
        auto drift=nativePose;drift.position.z+=.0015f;
        auto bad=t;
        CHECK(!bad.update(33,4000,4000,8070,drift,fov,p,true,false,moving) && bad.finished());
        auto c=t.update(33,4000,4000,8070,nativePose,fov,p,true,false,moving);
        CHECK(c && c->allowed() && matches(c->seat,p));
        auto a=*c,b=*c,d=*c;
        CHECK(!a.take(4020,drift,fov) && !b.take(4081,nativePose,fov));
        CHECK(!d.take(4020,p,fov));
        CHECK(c->take(4030,nativePose,fov) && !c->take(4031,nativePose,fov));
        auto wrong=p;wrong.position.x+=.01f;
        CHECK(!t.spawn(wrong,fov,p,true));
        bad=t;
        CHECK(!bad.update(34,4030,4030,8070,wrong,fov,p,true,true,moving) && bad.finished());
        bad=t;
        CHECK(!bad.update(34,4030,4030,8070,nativePose,fov,p,true,false,moving) && bad.finished());
        CHECK(t.update(34,4030,4030,8070,p,fov,p,true,true,moving));
    }
    Trial empty;
    CHECK(!empty.spawn(pad,fov,pad,true));
    auto far=nativePose;
    far.position.z=27.204f;CHECK(!empty.spawn(far,fov,pad,false));
    far.position.z=27.142f;CHECK(!empty.spawn(far,fov,pad,false));
    far=nativePose;far.position.x=.021f;CHECK(!empty.spawn(far,fov,pad,false));
    far=nativePose;far.position.y+=.021f;CHECK(!empty.spawn(far,fov,pad,false));
    far=nativePose;far.forward.z=0;CHECK(!empty.spawn(far,fov,pad,false));
    CHECK(!empty.spawn(nativePose,.8f,pad,false));
}
float worst=0,worstCentre=0;
unsigned tested=0;
Vec local(Camera b,Vec v){
    return plus(b.position,b.fromXR({v.x,v.y,-v.z}));
}
float distance(Vec a,Vec b){Vec d=minus(a,b);return std::sqrt(dot(d,d));}
void optics(Camera pose){
    Seat head;
    for(int phase=0;phase<2;++phase){
        XrView views[2]{};
        Rot q=phase?Rot{0,std::sin(.13f),0,std::cos(.13f)}:Rot{0,0,0,1};
        Vec travel=phase?Vec{.056f,.033f,-.047f}:Vec{};
        for(int eye=0;eye<2;++eye){
            views[eye].pose={q,plus(travel,rotate(q,{eye?.032f:-.032f,0,0}))};
            views[eye].fov=eye?XrFovf{-.7418557f,.9502754f,.7591124f,-.9331962f}:
                XrFovf{-.9585233f,.7353254f,.7693077f,-.9250515f};
        }
        Limits l{};l.fitProjection=phase!=0;
        auto pair=head.locate(++tested,pose,views,16.f/9,l);
        CHECK(pair && pair->sampledTogether(tested));
        for(auto& e:pair->eye){
            auto cabin=e;
            cabin.optical=e.cabin;
            cabin.optical.position=plus(eyePoint,e.cabin.position); // Cockpit::bind
            auto placed=local(pose,minus(cabin.optical.position,eyePoint));
            worstCentre=std::max(worstCentre,distance(placed,e.optical.position));
            for(float x:{-.3f,0.f,.3f})for(float y:{-.24f,0.f,.24f}){
                Vec panel=plus(eyePoint,{x,y,1.10f});
                auto a=cabin.project(panel),b=e.project(local(pose,minus(panel,eyePoint)));
                CHECK(a && b);
                worst=std::max({worst,2804*std::abs(a->x-b->x),2804*std::abs(a->y-b->y)});
            }
        }
    }
}
bool readPose(std::istream& in,Camera& c){
    for(auto v:{&c.position,&c.right,&c.up,&c.forward}) if(!(in>>v->x>>v->y>>v->z))return false;
    return c.usable();
}
struct Row{unsigned frame,ms,source,next,read;float angle;Camera view,body;};
void replay(int id){
    std::ifstream in(std::to_string(id)+".dat");
    std::vector<Row> rows;
    Row r{};
    while(in>>r.frame>>r.ms>>r.source>>r.next>>r.read>>r.angle){
        CHECK(readPose(in,r.view) && readPose(in,r.body));rows.push_back(r);
    }
    CHECK(in.eof() && rows.size()>32);
    auto first=std::find_if(rows.begin(),rows.end(),[&](const Row& a){return id==60328?a.ms>=4000:a.next!=0;});
    CHECK(first!=rows.end() && first-rows.begin()>=31);
    if(id==54184){
        unsigned high=0;
        for(auto at=first+1;at<rows.end() && at->read;++at){
            CHECK(matches(at->view,mountTarget()) && at->source+1==at->frame);
            optics(at->view);
            ++high;
        }
        CHECK(high==158);
        auto updated=mountTarget(first->view.position.z);
        optics(updated);
        CHECK(!matches(updated,mountTarget()));
        std::cout<<id<<" high historical="<<high<<" current target dz mm="<<1000*(updated.position.z-.343f)<<"\n";
        return;
    }
    Trial t;
    bool moving=id!=52932;
    unsigned n=0;
    for(auto it=first-31;it!=rows.end();++it){
        if(it>first && !it->read)break;
        bool applied=it->source!=0;
        CHECK(!applied || it->source+1==it->frame);
        auto cmd=t.update(it->frame,1000+it->ms,it->ms,8070,it->view,it->angle,it->body,true,applied,moving);
        CHECK(bool(cmd)==(id==60328 ? it==first : it->next!=0));
        if(cmd) CHECK(cmd->sourceFrame==it->frame && matches(cmd->seat,it->body));
        if(it==first)CHECK(cmd->take(cmd->issued+1,it->view,it->angle));
        if(it->read){
            CHECK(matches(it->view,(it-1)->body));
            optics(it->view);
            ++n;
        }
    }
    std::cout<<id<<" low hypothetical first="<<first->frame<<" reads="<<n<<" legacy native="<<native(first->view,fov)<<"\n";
    CHECK(n==(id==57800?136u:id==52932?206u:id==16416?156u:id==55632?89u:0u));
}
}
int main(int argc,char** argv)try{
    edgeCases();
    if(argc>1 && std::string(argv[1])=="--replay"){
        for(auto id:{57800,54184,52932,60328,16416,55632})replay(id);
        unsigned f,n=0;std::ifstream in("motion.dat");Camera p;
        while(in>>f){CHECK(readPose(in,p));optics(p);++n;}
        CHECK(n>0);
        std::cout<<"motion frames="<<n<<" mock pairs="<<tested<<" max UV px="<<worst<<" origin m="<<worstCentre<<"\n";
        CHECK(worst<.05f && worstCentre<.00001f);
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
