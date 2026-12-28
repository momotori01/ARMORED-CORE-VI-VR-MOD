#pragma once
#include "monitor_seams.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>

namespace ac6 {
// Where the start picture (boot_picture.hpp) writes the name and the state of
// each panel. The panels differ from core to core, so the places are looked for
// on the lines of MonitorSeams: the nearest one to the place that was agreed
// where the whole block is clear of every line and of the arms.
// x,y: azimuth and elevation from the fixed eye, radians * .8, the upper left
// corner of the block. The left side mirrors the right.
struct BootNames {
    static constexpr float wide=.0924f,high=.0570f;  // five letters; name, word and bar
    static constexpr float none=9;
    static constexpr unsigned panels=16;
    struct Place { float x,y; };
    // Panel 5 stands for the right side of the back when it is one panel (4).
    // 14 has none: nobody can read it there.
    static constexpr Place wanted(unsigned panel) noexcept {
        switch(panel&~1u){
        case 0: return panel?Place{-.045f,.640f}:Place{-.460f,.232f};
        case 2: return {-1.00f,.150f};
        case 4: return {-1.62f,.060f};
        case 6: return {-.85f,.460f};
        case 8: return {-.76f,.150f};
        case 10: return {-1.40f,.400f};
        case 12: return panel==12?Place{-.045f,.640f}:Place{none,none};
        default: return {none,none};
        }
    }
    static bool fits(unsigned row,unsigned panel,Place at) noexcept {
        constexpr float margin=.020f,arm=.245f;       // radians
        if(at.y>.80f || at.y-high<-.24f) return false; // letters too narrow overhead; the rail of the cabin
        const unsigned real=panel==5 && !hasFive(row)?4:panel;
        const auto side=MonitorSeams::unit({at.x<0?-1.02f:1.02f,.07f,.06f});
        for(const int k:{4,0,2,6,8,1,3,5,7}){          // the middle first: most places fail there
            const float a=(at.x+wide*.5f*float(k%3))/.8f,e=(at.y-high*.5f*float(k/3))/.8f;
            const MonitorSeams::Dir d{std::sin(a)*std::cos(e),std::sin(e),std::cos(a)*std::cos(e)};
            const auto line=MonitorSeams::nearest(row,d);
            if(line.panel!=real || line.angle<margin || MonitorSeams::dot(d,side)>std::cos(arm)) return false;
        }
        return true;
    }
    static Place find(unsigned row,unsigned panel) noexcept {
        Place want=wanted(panel);
        if(want.x==none) return want;
        if(panel&1 && panel>1) want.x=-want.x-wide;
        constexpr float step=.03f;
        Place best{none,none};
        float apart=none;
        for(int ring=0;ring<=16 && float(ring)*step<=apart;++ring) for(int i=-ring;i<=ring;++i) for(int j=-ring;j<=ring;++j){
            if(std::max(i<0?-i:i,j<0?-j:j)!=ring) continue;
            const Place at{want.x+step*float(i),want.y+step*float(j)};
            const float d=std::hypot(at.x-want.x,at.y-want.y);
            if(d<apart && fits(row,panel,at)){apart=d;best=at;}
        }
        return best;
    }
    // For the shader: bootNames[16*row+panel].
    static std::string shader(){
        std::string s="static const float2 bootNames[]={";
        for(unsigned row=0;row<MonitorSeams::count;++row) for(unsigned panel=0;panel<panels;++panel){
            const Place at=find(row,panel);
            char text[48];
            std::snprintf(text,sizeof(text),"float2(%.4f,%.4f),",double(at.x),double(at.y));
            s+=text;
        }
        s.back()='}';
        return s+";\n";
    }
private:
    static bool hasFive(unsigned row) noexcept {
        const auto& p=MonitorSeams::parts();
        for(unsigned i=p.first[row];i<p.first[row+1];++i)
            if(p.all[i].left==5 || p.all[i].right==5) return true;
        return false;
    }
};
} // namespace ac6
