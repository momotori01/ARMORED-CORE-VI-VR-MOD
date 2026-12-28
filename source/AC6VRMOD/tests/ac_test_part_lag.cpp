#include "core_draw_log.hpp"
#include <iostream>
#include <sstream>
#include <fstream>
#include <cassert>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
using namespace partlag;
int main(int argc,char** argv){
    constexpr unsigned f=10217;
    partshape::Batch b{};
    for(unsigned o:{303728u,416144u,152128u,1064192u}){
        partshape::Pass p{f,1,o,1,0,0,"Gbuf","Gbuf",false};
        p.targets={f,5,{1,1920,1080},{2,1920,1080},true};p.view={f,0,0,1920,1080};
        b.submit(p,f,10,o==303728?61:o==416144?63:65,o);
    }
    assert(complete(b,f,false) && !complete(b,f+1,false) && !complete(b,f,true));
    for(unsigned i=0;i<9;++i){
        auto z=b;
        if(i==0)z.rows[1].partial=true;
        if(i==1)z.rows[0].targets.known=false;
        if(i==2)z.rows[2].generation=66;
        if(i==3)z.rows[0].ps="Velo";
        if(i==4)z.lost=true;
        if(i==5)z.add(z.rows[0]);
        if(i==6)z.used--;
        if(i==7)z.rows[0].view.stamp--;
        if(i==8)z.rows[1].generation=61;
        assert(!complete(z,f,false));
    }
    Camera old;old.position={0,7.260576f,.323f};
    corepose::Candidate p{};p.frame=f;p.model=8070;p.eye=old.position;p.eye.z+=.40f;p.spine=old;
    auto act=[&](unsigned stamp=10217,unsigned elapsed=6032,unsigned overdue=232,unsigned src=10216){
        return decide(f,src,elapsed,overdue,stamp,old,&p);
    };
    assert(act()==Action::align && act(f-1)==Action::hold);
    assert(act(f,5599)==Action::hold && act(f,6250)==Action::regular);
    assert(act(f,5000,59)==Action::regular && act(f,5099,0)==Action::regular);
    assert(act(f,5100,0)==Action::hold && act(f,5250,59)==Action::hold);
    assert(act(f,5828,637)==Action::align && act(f,5828,5829)==Action::regular);
    assert(act(f,6000,900)==Action::regular && act(f,5999,899)==Action::align);
    assert(act(f,6000,400)==Action::regular && act(f,5999,399)==Action::align);
    assert(act(f,5800,400)==Action::align && act(f,5800,0,0)==Action::regular);
    p.eye.x=.17f;assert(act()==Action::hold);
    p.eye=old.position;p.eye.z-=.4f;assert(act()==Action::hold);
    p.model=1010;assert(act()==Action::regular);
    p.model=8070;p.frame--;assert(act()==Action::regular);
    if(argc>1){
        const bool early=argc==3 && std::string_view(argv[2])=="early";
        const unsigned expected=early?9176:10217;
        std::ifstream file(argv[1]);assert(file);
        auto camera=[&](Camera& c){
            for(auto v:{&c.position,&c.right,&c.up,&c.forward})file>>v->x>>v->y>>v->z;
            assert(file && c.usable());
        };
        unsigned frame,source,elapsed,overdue,n=0,aligned=0,held=0,rows=0;
        while(file>>frame>>source>>elapsed>>overdue>>n){
            ++rows;camera(old);camera(p.spine);p.eye=p.spine.position;p.frame=frame;
            partshape::Batch observed;
            for(unsigned j=0;j<n;++j){
                partshape::Pass h;h.stamp=frame;
                unsigned g,known,l,notValid;std::string vs,ps;
                auto& t=h.targets;
                file>>l>>h.draw>>g>>h.offset>>vs>>ps>>h.partial>>known>>t.count>>t.color.w>>t.color.h>>t.depth.w>>t.depth.h>>h.view.width>>h.view.height>>notValid;
                assert(file);t.known=known;t.stamp=h.view.stamp=frame;
                h.vs=vs=="Gbuf"?"Gbuf":"other";h.ps=ps=="Gbuf"?"Gbuf":"other";
                if(notValid)observed.lost=true;
                observed.submit(h,frame,l,g,h.offset);
            }
            if(overdue==9999 || aligned)continue;
            auto a=decide(frame,source,elapsed,overdue,complete(observed,frame,false)?frame:0,old,&p);
            assert(a!=Action::regular);
            if(a==Action::align){assert(frame==expected);++aligned;}
            if(a==Action::hold)++held;
        }
        assert(file.eof() && aligned==1 && held && rows==(early?247u:257u));
        std::cout<<"PASS replay frames="<<rows<<" held="<<held<<" aligned="<<expected<<"\n";
    }
    std::cout<<"PASS AC TEST lag conditions\n";
}
