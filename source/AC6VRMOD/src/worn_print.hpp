#pragma once
// The small labels that came with the cabin's picture, drawn anew (docs/cockpit_sharp.md): the red ones at the sides of the
// dashboard, the name plates and the four black ones on the consoles, the warnings in the footwell, the orange and the yellow ones
// behind the seat, the two on the fire extinguisher. A point of the picture is 1.5 to 2.5 mm there, 5 to 8 minutes of arc from the seat.
// They stand, six to eight times as fine, on ground of the 4096 picture that no surface of the cabin uses: worn_draw.hpp draws them,
// cabin_sharp_test --draw writes them down and tools/prepare_cockpit_fine.py puts them in. Drawn here in the shader they cost every
// pixel of the cabin .2 ms in both eyes, shown or not, wherever the lines stood (RTX 4080); read from the picture next to nothing.
// Shader text only. The two walls share one picture, so at the left it runs backwards, and on the extinguisher it does too: here it reads
// the right way round everywhere.
namespace ac6 {
// After cabinSharpShader; sharpPaint has to have been called (sharpX, sharpY: how far a pixel goes).
inline constexpr char wornPrintShader[]=R"hlsl(
// In points of a picture 2048 wide. Middle; the way to the right for the reader; 1: down is a quarter turn clockwise from it, -1: the other way.
static const float4 wornAt[11]={float4(649.6,1616,-1,0),float4(160.5,1698,-1,0),float4(638,1990,0,1),
    float4(931,1168.5,0,-1),float4(931,1139.5,0,-1),float4(931,1109.5,0,-1),float4(931,1079,0,-1),float4(487.6,515.5,.0419,-.9991),
    float4(806,1499.2,0,1),float4(787.6,1499.5,0,1),float4(832.4,616.3,-.9976,.0698)};
static const float wornHand[11]={-1,-1,-1,1,1,1,1,1,1,1,-1};
static const float4 wornSize[11]={float4(-.1,.1,11.8,2.7),float4(-.15,-.05,11.75,8.35),float4(1.25,2.8,7.65,13), // the plate: middle, half size
    float4(.15,-.15,12.35,3.25),float4(.15,-.15,12.35,3.25),float4(.15,-.15,12.35,3.25),float4(.15,-.15,12.35,3.25),float4(0,0,23,10.2),
    float4(0,0,22.9,7.4),float4(0,-.8,23.2,10.2),float4(0,0,12.77,5.1)}; // the last but one with the red between the two
// Where each of them stands drawn: middle, in points of the 4096 picture, and how many of those one of the others gets.
static const float3 wornPlace[11]={float3(3112,2390,8),float3(3098,2500,8),float3(3658,116,8),float3(3984,318,8),float3(3256,754,8),float3(3256,686,8),float3(3256,618,8),float3(3946,214,6),float3(3142,2306,6),float3(3944,74,6),float3(2752,2462,8)};
// Where labels are, in squares of 64 points: a row each, the bit of a column. Nearly everywhere there is none.
static const uint wornRows[32]={0,0,0,0,0,0,0,0x80,0x80,0x3000,0,0,0,0,0,0,0x4000,0x4000,0x4000,0,0,0,0,0x1000,0,0x600,0x4,0,0,0,0x600,0x600};
// The label at a place of the picture: rgb, and how much of what is there gives way.
float4 wornPrint(float2 uv,bool left){
    const float2 at=uv*2048;
    const uint2 square=uint2(clamp(at,0,2047))>>6;
    [branch] if(!(wornRows[square.y]>>square.x&1)) return 0;
    uint k=11;
    float2 p=0;
    [loop] for(uint i=0;i<11;++i){
        const float2 v=at-wornAt[i].xy,r=wornAt[i].zw,q=float2(dot(v,r),dot(v,float2(-r.y,r.x))*wornHand[i])-wornSize[i].xy;
        if(all(abs(q)<wornSize[i].zw+.5)){p=q;k=i;}
    }
    if(k>10u) return 0;
    const float2 right=wornAt[k].zw,down=float2(-right.y,right.x)*wornHand[k];
    const float fine=wornPlace[k].z*.5*.85; // .85: letters as crisp as those of the instruments, calmer in motion than .7
    float2 a=float2(dot(sharpX,right),dot(sharpX,down))*fine,b=float2(dot(sharpY,right),dot(sharpY,down))*fine;
    if(k==8u || k==9u || left && (k<3u || k==7u || k==10u)){p.x=-p.x;a.x=-a.x;b.x=-b.x;} // the picture runs backwards at the left wall
    const float4 c=paint.SampleGrad(surface,(wornPlace[k].xy+p*wornPlace[k].z)/4096,a,b);
    return float4(c.rgb,1-c.a); // everywhere else the picture is solid
}
)hlsl";
} // namespace ac6
