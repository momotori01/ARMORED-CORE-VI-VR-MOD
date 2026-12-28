#pragma once
// The cabin's own pictures, sharp (docs/cockpit_sharp.md).
//
// The bought pictures are 4096 wide. Until 42l they were taken at half of that, and read a little blurred on purpose: at the
// seat that is 3 to 10 points a degree, where the headset shows nearly 20. Beside the labels that are drawn by the shader the
// rest of the cabin looked out of focus. Now
//   - the pictures come as they were made (cockpit-fine.ac6surf, tools/prepare_cockpit_fine.py; what is drawn for the last two
//     stands on ground that no surface uses),
//   - where a point of the picture is larger than a pixel its outlines are drawn again between the points: the picture says on
//     which side of an edge a place lies better than linear filtering shows it (sharpPaint),
//   - the grain of the seat's cover, too small for any of the pictures, is laid over it (cabinGrain). It fades before it is
//     smaller than a pixel.
//   - the small labels of the picture are drawn anew (worn_print.hpp).
//
//   AC6VR_CABIN_SHARP=0   off: the pictures, the shader and every pixel as before
#include <windows.h>
#include <cstring>
#include <filesystem>
#include <fstream>
namespace ac6 {
struct CabinSharp {
    static constexpr wchar_t file[]=L"cockpit-fine.ac6surf";
    // The file with the colours next. It has a name of its own: a version that cannot read it still finds the others.
    static bool open(const std::filesystem::path& folder,std::ifstream& in){
        if(!wanted()) return false;
        in.open(folder/file,std::ios::binary);
        char tag[8]{};
        return in.read(tag,8) && !std::memcmp(tag,"AC6SRF02",8);
    }
    static bool wanted(){
        wchar_t v[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_CABIN_SHARP",v,4)==1 && v[0]==L'0');
    }
};
// Reads paint and surface of the cabin's shader.
inline constexpr char cabinSharpShader[]=R"hlsl(
static const float sharpSide=4096;
static float3 sharpPlain=0;         // the picture as it is there, and its changes a pixel: who comes after sharpPaint need not look again
static float2 sharpX=0,sharpY=0;
float3 sharpPaint(float2 uv,uint part){
    const float2 dx=ddx(uv),dy=ddy(uv);
    const float3 plain=paint.Sample(surface,uv).rgb;
    sharpPlain=plain;sharpX=dx;sharpY=dy;
    float3 c=plain;
    const float2 wide=sqrt(float2(dot(dx,dx),dot(dy,dy)))*sharpSide; // points of the picture a pixel, its two sides
    [branch] if(part<96 && min(wide.x,wide.y)<1.3){ // the control sticks have pictures of their own, fine enough
        // Most of the cabin is plain paint: one look at the four points around finds the few places with an outline (the green has them all).
        // From .16 on: a tenth of what is seen. Fainter ones do not look sharper for it, and from .10 on it is a sixth.
        const float4 four=paint.GatherGreen(surface,uv);
        const float most=max(max(four.x,four.y),max(four.z,four.w)),least=min(min(four.x,four.y),min(four.z,four.w));
        // On the seat only from .30 on: the folds of its cover are no outlines, its warning and its fittings are far above.
        const float from=part==2?.30:.16;
        const float there=smoothstep(from,from+.10,(most-least)/(most+.004))*smoothstep(3,2,max(wide.x,wide.y));
        [branch] if(there>0){
            const float2 at=uv*sharpSide-.5,cell=floor(at),f=at-cell;
            // Sixteen points in four reads (cubic B-spline): the round outlines stay round.
            const float2 a=1-f,w0=a*a*a/6,w3=f*f*f/6,w1=2./3-.5*f*f*(2-f),w2=1-w0-w1-w3,s=w2+w3;
            const float2 lo=(cell-.5+w1/(w0+w1))/sharpSide,hi=(cell+1.5+w3/s)/sharpSide;
            const float3 c00=paint.SampleLevel(surface,lo,0).rgb,c10=paint.SampleLevel(surface,float2(hi.x,lo.y),0).rgb,
                         c01=paint.SampleLevel(surface,float2(lo.x,hi.y),0).rgb,c11=paint.SampleLevel(surface,hi,0).rgb;
            const float3 mid=lerp(lerp(c00,c10,s.x),lerp(c01,c11,s.x),s.y),grey=float3(.2126,.7152,.0722);
            const float4 g=float4(dot(c00,grey),dot(c10,grey),dot(c01,grey),dot(c11,grey));
            const float2 slope=.5*float2(g.y+g.w-g.x-g.z,g.z+g.w-g.x-g.y)/((hi-lo)*sharpSide); // of the grey, a point of the picture
            const float here=dot(mid,grey),steep=length(slope);
            const float2 to=slope/max(steep,1e-6);
            const float step_=(abs(dot(dx,to))+abs(dot(dy,to)))*sharpSide; // points of the picture a pixel, across the outline
            const float small=smoothstep(1.3,.8,step_); // from there on a pixel holds more than a point: the picture as it is
            [branch] if(small>0){
                // What lies on both sides of the outline. The outlines of the picture are up to five points wide themselves.
                float3 dark=mid,bright_=mid;
                float low=here,high=here;
                [unroll] for(int i=-3;i<=3;i+=2){
                    const float3 c1=paint.SampleLevel(surface,uv+to*i*(.95/sharpSide),0).rgb;
                    const float g1=dot(c1,grey);
                    if(g1<low){low=g1;dark=c1;}
                    if(g1>high){high=g1;bright_=c1;}
                }
                const float span=max(high-low,1e-5),t=(here-low)/span,turn=steep/span;
                const float edge=smoothstep(.16,.38,span/(high+low+.004))*smoothstep(.05,.14,turn); // only outlines: dirt and shades stay as they are
                c=lerp(plain,lerp(dark,bright_,smoothstep(0,1,saturate(.5+(t-.5)/max(1.25*turn*step_,.12)))),edge*small*there);
            }
        }
    }
    return c;
}
float grainHash(float3 p){p=frac(p*.1031);p+=dot(p,p.zyx+31.32);return frac((p.x+p.y)*p.z);}
// The grain of the seat's cover: xyz a small lean of it, w how much lighter it is. It stands on the picture, where no surface uses it
// (worn_draw.hpp), 128 points for 76.8 mm, and lies on the side that the surface shows most.
static const float2 grainPlace=float2(2760,2268); // its corner
float4 cabinGrain(float3 pos,float3 n){
    const float3 p=pos*1000,dx=ddx(p),dy=ddy(p);
    const float there=saturate(2-sqrt(max(dot(dx,dx),dot(dy,dy)))); // mm a pixel, the longer way: it fades before it is smaller than a pixel
    [branch] if(there<=0) return 0;
    const float3 m=abs(n);
    const bool top=m.y>max(m.x,m.z),side=!top && m.x>m.z;
    const float2 at=top?p.xz:side?p.yz:p.xy;
    // One look, as coarse as the longer way across the pixel: up to four of them, for a slanting pixel, look the same.
    const float level=max(0,.5*log2(max(dot(dx,dx),dot(dy,dy))/.36)); // a point of the picture is .6 mm
    const float3 s=(paint.SampleLevel(surface,(grainPlace+frac(at/76.8)*128)/sharpSide,level).rgb*6-3)*there;
    const float3 lean=top?float3(s.x,0,s.y):side?float3(0,s.xy):float3(s.xy,0);
    return float4(lean-n*dot(n,lean),s.z);
}
)hlsl";
}
