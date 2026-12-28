#include "../src/hud_probe.hpp"
#include "ap_cases.hpp"
#include "hud_sequence_cases.hpp"
#pragma warning(push)
#pragma warning(disable:4244) // unused D3D fixture setup narrows a constant to UINT16
#include "seat_fixture.hpp"
#pragma warning(pop)
#include <iostream>
#include <vector>
#include <cstdlib>
#include <string_view>
#include <fcntl.h>
#include <io.h>

// Synthetic geometry only. This runs from CTest without Pillow or local captures.
static int synthetic(){
    if(!apCases()) return 16;
    constexpr unsigned w=1916,h=1080,pitch=w*4+32;
    std::vector<std::uint8_t> buffer(pitch*h);
    ac6::hud::Frame frame{buffer,pitch,w,h};
    auto line=[&](int x,int y,int length,int color=156){
        auto* dst=buffer.data()+pitch*y+4*x;
        std::memset(dst,color,4*length);
    };
    if(ac6::hud::playerBar(frame) || ac6::hud::findReticle(frame)) return 10;
    for(int y=891;y<=900;++y){
        line(126,y,1);line(476,y,1);
        if(y>=894 && y<=897) line(130,y,171);
    }
    for(int y=853;y<880;++y){
        for(int x=305;x<478;x+=36){
            line(x,y,4);line(x+23,y,4);
            if(y<857 || y>=876) line(x,y,27);
        }
    }
    if(ac6::hud::playerBar(frame)) return 11; // valid bar but no AP
    for(int y=866;y<=879;++y){
        int dx=(y-866)*3/5;
        line(134-dx,y,3);line(134+dx,y,3);
        if(y>=874 && y<=876) line(130,y,11);
        line(147,y,3);
        if(y<869 || (y>=873 && y<=875)) line(147,y,13);
        if(y<=874) line(159,y,3);
    }
    auto fill=ac6::hud::playerBar(frame);
    if(!fill || std::abs(*fill-.5f)>.005f) return 12;
    // Reuse the padded rows as 1920-wide rows. The native right tick is at
    // 476, and the first glyph starts at 302 on nine rows (gap at 301).
    // The resized 1916 grid samples 477 and 302 instead.
    auto native=frame;
    native.width=1920;
    for(int y=853;y<862;++y) line(302,y,1);
    for(int y=891;y<=900;++y){
        line(475,y,1,71);line(476,y,1,143);line(477,y,1,72);
        if(y>=894 && y<=897) line(130,y,342);
    }
    if(ac6::hud::playerBar(native)!=1.f) return 17;
    for(int y=891;y<=900;++y){line(476,y,1,71);line(477,y,1,143);}
    if(ac6::hud::playerBar(native)) return 18; // native glyphs, resized tick
    for(int y=853;y<862;++y){line(301,y,1);line(302,y,1,0);}
    if(ac6::hud::playerBar(native)!=1.f) return 19;
    for(int y=891;y<=900;++y){line(475,y,3,0);line(476,y,1);}
    if(ac6::hud::playerBar(native)) return 20; // resized glyphs, native tick
    for(int y=853;y<862;++y) line(301,y,1,0);
    for(int y=894;y<=897;++y) line(301,y,171,0);
    std::cout<<"Passed native and resized AP grids, rejected both mixed layouts\n";
    auto arcs=[&](int cx,int cy){
        for(int sign:{-1,1}){
            for(int radius:{146,166}) line(cx+sign*radius-4,cy,9);
            for(int dx=65;dx<=170;++dx) for(int dy=10;dy<=145;++dy){
                const int r2=dx*dx+dy*dy;
                if((146*146<=r2 && r2<=149*149) || (166*166<=r2 && r2<=169*169))
                    line(cx+sign*dx,cy+dy,1);
            }
        }
    };
    arcs(487,320);
    auto found=ac6::hud::findReticle(frame);
    if(!found || std::abs(found->u*w-487.5f)>1 || std::abs(found->v*h-320.5f)>1) return 13;
    if(!hud_checks::timeline(frame)) return 15;
    arcs(1001,570);
    if(ac6::hud::findReticle(frame)) return 14;
    std::cout<<"Passed synthetic HUD guard, reticle position, ambiguity and sequence checks\n";
    return 0;
}

// With arguments receive one tightly packed RGBA8 frame per invocation.
// Python supplies the labeled regression cases. No D3D device is created.
int main(int argc,char** argv){
    if(argc==1) return synthetic();
    if(argc!=4 || _setmode(_fileno(stdin),_O_BINARY)==-1) return 2;
    const unsigned w=std::strtoul(argv[1],nullptr,10),h=std::strtoul(argv[2],nullptr,10);
    const auto region=ac6::apRegion(w,h);
    if(!region) return 3;
    const bool fixture=std::string_view(argv[3])=="fixture";
    if(fixture && _setmode(_fileno(stdout),_O_BINARY)==-1) return 4;
    if(fixture && (w!=1916 || h!=1080)) return 4;
    const size_t pitch=w*4+32;
    std::vector<std::uint8_t> data(pitch*h,255);
    for(unsigned y=0;y<h;++y){
        auto* row=data.data()+pitch*y;
        if(!std::cin.read(reinterpret_cast<char*>(row),w*4)) return 5;
        if(fixture){
            ac6::SeatFixture::separate(row,y);
            if(!std::cout.write(reinterpret_cast<char*>(row),w*4)) return 7;
        }
    }
    ac6::hud::Frame f{data,pitch,w,h};
    if(std::string_view(argv[3])=="motion") return hud_checks::motion(f);
    auto truncated=f;
    truncated.rgba=truncated.rgba.first(pitch*h-33);
    auto shortRow=f;
    shortRow.pitch=w*4-1;
    auto wrongAspect=f;
    wrongAspect.height=h/2;
    for(auto bad:{shortRow,truncated,wrongAspect}){
        if(ac6::hud::playerBar(bad) || ac6::hud::findReticle(bad)) return 6;
    }
    auto bar=ac6::estimateAp(f.rgba.subspan(pitch*region->top+region->left*4),pitch,w,h);
    auto ap=ac6::hud::playerBar(f);
    auto sight=ac6::hud::findReticle(f);
    std::cout<<bar.value_or(-1)<<' '<<ap.value_or(-1);
    if(sight) std::cout<<' '<<sight->u*1916-.5<<' '<<sight->v*1080-.5
                       <<' '<<sight->innerLeft<<' '<<sight->outerLeft
                       <<' '<<sight->innerRight<<' '<<sight->outerRight;
    std::cout<<'\n';
}
