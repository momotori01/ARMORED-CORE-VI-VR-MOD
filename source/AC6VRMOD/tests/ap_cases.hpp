#pragma once
#include "../src/ap_meter.hpp"
#include <cmath>
#include <vector>

inline bool apCases(){
    using namespace ac6;
    if(apRegion(0,0) || apRegion(3440,1440) || apRegion(1280,480) || apRegion(~0u,1080)) return false;
    for(unsigned layout:{1916,1920}) for(unsigned w:{1280,1916,1920,2560,3840}){
        if(w==1916 && layout!=1916) continue;
        const unsigned h=w==1916?1080:w*9/16;
        auto r=apRegion(w,h);
        if(!r || r->right>w || r->bottom>h) return false;
        if(w==1916 && (r->left!=118 || r->top!=888 || r->width()!=368 || r->height()!=16)) return false;
        const unsigned pitch=(4*r->width()+255)&~255u;
        std::vector<std::uint8_t> crop(pitch*r->height(),255);
        auto measure=[&](){return estimateAp(crop,pitch,w,h);};
        if(measure()) return false; // whiteout
        auto draw=[&](unsigned end,unsigned fault=0){
            for(unsigned j=0;j<r->height();++j){
                unsigned y=(2*(j+r->top)+1)*1080/(2*h);
                for(unsigned i=0;i<r->width();++i){
                    unsigned x=(2*(i+r->left)+1)*layout/(2*w);
                    bool bar=y>=894 && y<=897 && x>=130 && x<end;
                    bool mark=y>=891 && y<=900 && (x==126 || (fault!=1 && x==476));
                    if(fault==2 && x>=180 && x<200) bar=false;
                    if(fault==3 && y==894) bar=false;
                    if(fault==4 && x>=130 && x<end) bar=true;
                    auto* p=crop.data()+j*pitch+i*4;
                    p[0]=mark?114:bar?144:6;
                    p[1]=p[2]=fault==5 && bar?30:p[0];
                    p[3]=0;
                }
            }
        };
        for(unsigned end:{472,301,216,164}){
            draw(end);
            auto ap=measure();
            if(!ap || std::abs(*ap-(end-130.f)/342.f)>.006f) return false;
        }
        draw(130);
        if(measure()) return false; // missing fill, even with intact end markers
        draw(133);
        if(measure()) return false; // too short to separate from cap bleed
        for(unsigned fault=1;fault<=5;++fault){
            draw(301,fault);
            if(measure()) return false;
        }
        draw(472);
        crop.resize(pitch*(r->height()-1)+4*r->width()-1);
        if(measure() || estimateAp(crop,0,w,h) || estimateAp(crop,std::size_t(-1),w,h)) return false;
        if(estimateAp({},pitch,w,h) || estimateAp(crop,pitch,0,h)) return false;
    }
    return true;
}
