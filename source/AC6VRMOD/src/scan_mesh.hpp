#pragma once
#include "purge_mount.hpp"
#include "scan_panel.hpp"

namespace ac6 {
// Keep the original CAB03 positions, UVs, normals and triangle count.
// The sidewalls also share the original emissive texture. Include every face
// so that a different colour cannot leak through at a grazing view angle.
struct ScanMount {
    struct Range {unsigned first,count; Vec centre; unsigned part;};
    static constexpr Range ranges[]={
        {32540,38,ScanPanel::upper,26},
        {32578,38,ScanPanel::lower,39},
        {33948,40,{.386683f,.634544f,.465951f},40},
        {33988,40,{.404864f,.634544f,.465951f},40},
        {34028,40,{.4217395f,.634544f,.465951f},40}
    };
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()!=PurgeMount::stockVertices) return false;
        constexpr Vec vertical{0,.74172f,.67070f};
        for(auto r:ranges){
            const bool light=r.part==40;
            for(unsigned i=0;i<3*r.count;++i){
                const auto& v=mesh[3*r.first+i];
                Vec d=minus(v.pos,r.centre);
                float depth=dot(d,ScanPanel::push);
                if(v.part!=0 || !finite(d) || std::abs(d.x)>(light?.0045f:.0135f) ||
                   std::abs(dot(d,vertical))>(light?.0045f:.0111f) ||
                   depth<-.00002f || depth>(light?.0047f:.0032f) ||
                   (!light && i<18 && depth>.00002f)) return false;
            }
        }
        for(auto r:ranges) for(unsigned i=0;i<3*r.count;++i)
            mesh[3*r.first+i].part=float(r.part);
        return true;
    }
};

// Concatenate after purgeLabelShader. Local coordinates follow each original
// sloping face in millimetres. The travel direction has zero in-plane motion.
inline constexpr char scanShader[]=R"SCAN(
static const uint scanLetters[14]={0,12,2,3, 2,18,1,9, 2,12,12,8,0,0}; // SCAN / AUTO / ACCESS
float scanWord(float2 mm,uint start,float height,float aa){
    float2 scale=float2(508/22.6,100/height);
    float2 p=mm*scale+float2(254,50);
    uint col=(uint)clamp(floor(p.x/132),0.,3.);
    p.x-=132*col;
    float d=purgeGlyphDistance(p,scanLetters[start+col]);
    float width=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(9.2-d)/width)*min(1,18.4/width);
}
// Six letters where the cap has room for four: as high as before, only narrower. Each is drawn twice, .13 mm to either side,
// so that its upright strokes keep the weight of those of SCAN.
float accessWord(float2 mm,float aa){
    float2 scale=float2(802/22.8,100/8.2);
    float2 p=mm*scale+float2(401,50);
    uint col=(uint)clamp(floor(p.x/138),0.,5.);
    p.x-=138*col;
    float2 side=float2(.13*scale.x,0);
    float d=min(purgeGlyphDistance(p-side,scanLetters[8u+col]),purgeGlyphDistance(p+side,scanLetters[8u+col]));
    float width=max(.25,aa*max(scale.x,scale.y));
    return saturate(.5+(8.6-d)/width)*min(1,17.2/width);
}
)SCAN";
} // namespace ac6
