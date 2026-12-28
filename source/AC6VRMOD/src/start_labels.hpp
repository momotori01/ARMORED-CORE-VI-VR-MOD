#pragma once
// The names of the eight start-up switches and of the starter (BACKLOG 56): printed on the panels, and on the centre display
// before the start and before a restart. Power (BATT A, BATT B, MAIN BUS), control (GEN, ACS, FCS), motion and picture (ACT, MON),
// ignition. The old prints beside them that looked soft are printed anew.
// Shader text only, after allyPanelShader. Paint: never lit, the same in every state (docs/start_labels.md).
namespace ac6 {
inline constexpr char startLabelsShader[]=R"hlsl(
// S T A N D B Y R E O L I C F P G H M U W K, 21 V, 22 X, 99 a space.
static const uint startText[148]={
    12,9,7,8,99,0,6,0,              // 0 CORE SYS
    15,8,3,                         // 8 GEN
    2,12,0,                         // 11 ACS
    13,12,0,                        // 14 FCS
    2,12,1,                         // 17 ACT
    17,9,3,                         // 20 MON
    17,2,11,3,99,14,9,19,8,7,       // 23 MAIN POWER
    5,2,1,1,99,2,                   // 33 BATT A
    5,2,1,1,99,5,                   // 39 BATT B
    17,2,11,3,99,5,18,0,            // 45 MAIN BUS
    11,15,3,11,1,11,9,3,            // 53 IGNITION
    9,3,                            // 61 ON
    9,13,13,                        // 63 OFF
    5,9,9,0,1,8,7,99,99,            // 66 BOOSTER
    7,2,4,                          // 75 RAD
    2,18,1,9,                       // 78 AUTO
    10,8,21,8,7,                    // 82 LEVER
    2,10,10,6,99,                   // 87 ALLY
    9,20,                           // 92 OK
    2,7,17,                         // 94 ARM
    0,2,13,8,                       // 97 SAFE
    17,2,0,1,8,7,                   // 101 MASTER
    21,9,10,                        // 107 VOL
    7,8,14,2,11,7,                  // 110 REPAIR
    20,11,1,                        // 116 KIT
    4,8,1,2,12,16,                  // 119 DETACH
    12,9,12,20,14,11,1,99,16,2,1,12,16, // 125 COCKPIT HATCH
    7,8,10,8,2,0,8,                  // 138 RELEASE
    1,2,15                          // 145 TAG
};
// The eight in the order of Ignition: first letter, count.
static const uint2 startNames_[8]={uint2(8,3),uint2(11,3),uint2(14,3),uint2(17,3),uint2(20,3),uint2(33,6),uint2(39,6),uint2(45,8)};
// q: millimetres from the middle of the word, y down. narrow: how wide the letters are beside their own shape.
float startWord(float2 q,uint2 word,float high,float narrow,float weight,float aa){
    if(abs(q.y)>high*.72) return 0;
    float whole=-20,dist=200,scale=100/high;
    [loop] for(uint k=0;k<word.y;++k) whole+=allyAdvance(startText[word.x+k]);
    float2 p=float2(q.x*scale/narrow+.5*whole,q.y*scale+50);
    if(p.x<-20 || p.x>whole+20) return 0;
    [loop] for(uint i=0;i<word.y;++i){
        uint id=startText[word.x+i];
        if(p.x>-20 && p.x<132 && id!=99u) dist=min(dist,allyGlyph(p+float2(id==11u?-11:0,0),id));
        p.x-=allyAdvance(id);
    }
    return saturate(.5+(weight-dist)/max(aa*scale,.01));
}
float startLine(float2 p,float2 from,float2 to,float half_,float aa){
    float2 d=abs(p-.5*(from+to))-.5*abs(to-from);
    return saturate(.5+(half_-max(d.x,d.y))/aa);
}
// Where an old print is. hide 0..1; the panel goes on under it, between the texture at `a` and at `b` (steps in uv), t of the way.
// whole: not only the print goes, all of the texture does. under: in the shade of a socket or a lamp. own: the shade in the picture stays.
struct StartPrint { float ink,hide; float2 a,b; float t,whole,under,own; };
void startHide(inout StartPrint s,float2 mm,float4 box,bool across,float2 step_){
    float2 d=min(mm-box.xy,box.zw-mm);
    float in_=saturate(min(d.x,d.y)/.9+1);
    if(in_<=s.hide) return;
    float2 at=across?float2(mm.x,box.x):float2(mm.y,box.y);
    float wide=across?box.z-box.x:box.w-box.y;
    s.hide=in_;
    s.a=step_*(at.y-1.6-at.x);
    s.b=step_*(at.y+wide+1.6-at.x);
    s.t=saturate((at.x-at.y+1.6)/(wide+3.2));
}
// The corner of a frame: only the side at y is free of lines.
void startCorner(inout StartPrint s,float2 mm,float4 box,float y,float2 step_){
    float2 d=min(mm-box.xy,box.zw-mm);
    float in_=saturate(min(d.x,d.y)/.9+1);
    if(in_<=s.hide) return;
    s.hide=in_;s.a=s.b=step_*(y-mm.y);
}
// pos: seat metres, n: towards the eye. key: one of the two keys, not the plate under them. wide: printWide, see the top of ps.
StartPrint startPrint(float3 pos,float3 n,bool key,float4 wide){
    StartPrint s=(StartPrint)0;
    const float3 slope=float3(0,.67070,-.74172);
    if(pos.x<0 && dot(n,slope)>.995){
        // The lower plate on the left. mm.y counts from the button IFF OVERRIDE.
        float2 mm=float2(pos.x+.4535,-dot(pos.yz-float2(.57159,.41419),float2(.74172,.67070)))*1000;
        float high=dot(pos,slope)*1000-76.15;
        if(mm.y<-38 || mm.y>82 || abs(mm.x-40)>78) return s;
        float aa=max(.08,max(wide.x,wide.w));
        if(mm.y<22){
            // The plate of COM and of the master switch. COM and its words are radioInk; here are the frames and what is on the right.
            if(mm.x<34 || abs(high)>.4) return s;
            const float2 down_=float2(0,4.1249e-4),right_=float2(4.1163e-4,0);
            [loop] for(uint i=0;i<8;++i){
                const float at[4]={37.2,64.6,69.2,111.8};
                float x=at[i&3u],y=i<4u?-35.2:19.3;
                startCorner(s,mm,float4(x-2.2,y-2.2,x+2.2,y+2.2),i<4u?-38.4:22.4,down_);
            }
            startHide(s,mm,float4(35.6,-37.4,66.6,-32.8),false,down_);startHide(s,mm,float4(35.6,17.4,66.6,21.2),false,down_);
            startHide(s,mm,float4(35.4,-34,39.0,18.6),true,right_);startHide(s,mm,float4(62.6,-34,66.4,18.6),true,right_);
            startHide(s,mm,float4(67.4,-37.4,113.8,-33.4),false,down_);startHide(s,mm,float4(67.4,17.4,113.8,21.2),false,down_);
            startHide(s,mm,float4(67.2,-36,71.4,18.6),true,right_);startHide(s,mm,float4(109.8,-36,114.0,18.6),true,right_);
            startHide(s,mm,float4(80.0,-30.8,95.0,-22.6),false,down_);startHide(s,mm,float4(79.4,8.4,97.4,16.6),false,down_);
            startHide(s,mm,float4(103.0,-31.6,109.4,17.0),true,right_);
            float2 q=mm-float2(88.0,-7.4);
            float ring=length(q);
            s.ink=saturate(.5+(.55-abs(ring-14.6))/aa);
            q=abs(mm-float2(90.6,-8.0));
            s.ink=max(s.ink,max(startLine(q,float2(0,27.4),float2(21.0,27.4),.40,aa),startLine(q,float2(21.0,0),float2(21.0,27.4),.40,aa)));
            q=abs(mm-float2(50.9,-8.0));
            s.ink=max(s.ink,max(startLine(q,float2(0,27.4),float2(13.7,27.4),.40,aa),startLine(q,float2(13.7,0),float2(13.7,27.4),.40,aa)));
            if(mm.x>102){
                uint row=(uint)clamp(floor((mm.y+31.4)/8.2),0,5);
                s.ink=max(s.ink,startWord(mm-float2(106.6,-27.3+8.2*row),uint2(101+row,1),4.8,.86,8.6,aa));
            }else if(mm.y<-22.4 || mm.y>8){
                const float at=mm.y<0?-27.6:12.6;
                const float2 p=abs(mm-float2(95.4,at));
                s.ink=max(s.ink,max(startWord(mm-float2(84.6,at),uint2(107,3),4.2,.80,8.8,aa),
                                    max(startLine(p,float2(0,0),float2(4.2,0),.42,aa),mm.y<0?startLine(p,float2(0,0),float2(0,4.2),.42,aa):0)));
            }else s.ink=max(s.ink,startLine(float2(abs(mm.x-88.0),mm.y+7.4),float2(14.6,0),float2(17.0,0),.42,aa));
            return s;
        }
        if(mm.y<29) return s;
        if(!key && abs(high)<.4){
            startHide(s,mm,float4(-26,41.2,50,54.4),false,float2(0,4.3016e-4));
            uint k=mm.x<-1.2?0u:mm.x<25.2?1u:2u;
            s.ink=startWord(mm-float2(-14.4+26.45*k,51.8),startNames_[k],4.6,.80,8.8,aa);
            s.ink=max(s.ink,startWord(mm-float2(12.0,45.9),uint2(0,8),2.8,.76,9.4,aa));
            float2 q=float2(abs(mm.x-12.0),mm.y);
            s.ink=max(s.ink,max(startLine(q,float2(13.6,45.9),float2(36.6,45.9),.34,aa),startLine(q,float2(36.6,45.9),float2(36.6,49.2),.34,aa)));
        }else if(key && mm.y>50 && mm.y<67.6 && abs(abs(mm.x-84.85)-13.35)<8){
            // The two keys. They go in along the normal: mm stays.
            bool right=mm.x>84.85;
            float2 q=mm-float2(right?98.2:71.5,58.6);
            startHide(s,q,float4(-7.2,-4.0,7.4,4.2),false,float2(0,4.8209e-4));
            s.ink=startWord(q,startNames_[right?4:3],4.3,.76,9.0,aa);
        }
        return s;
    }
    if(n.y<.995 || pos.y<.505 || pos.y>.5165) return s;
    if(pos.x<0){
        // BOOSTER and RAD (the radiator), on the plate in front of the levers.
        float2 mm=float2(pos.x+.4535,.3250-pos.z)*1000;
        if(abs(pos.y-.51225)>.0004 || mm.y<-24 || mm.y>27) return s;
        float aa=max(.08,max(wide.x,wide.z));
        const float2 down_=float2(0,5.2483e-4),right_=float2(5.2450e-4,0);
        startHide(s,mm,float4(-23.4,-20.8,5.0,-13.4),false,down_);
        startHide(s,mm,float4(-16.6,12.6,-4.8,19.8),false,down_);
        startHide(s,mm,float4(51.2,-19.8,62.0,-12.8),false,down_);
        startHide(s,mm,float4(51.2,12.6,64.0,19.8),false,down_);
        startHide(s,mm,float4(72.2,-16.4,81.2,16.0),true,right_);
        bool apu=mm.x>30;
        if(mm.x>70 && abs(mm.y)<16.5){
            uint row=mm.y<-5.7?0u:mm.y<5.5?1u:2u;
            s.ink=startWord(mm-float2(76.6,-11.3+11.2*row),uint2(75+row,1),6.4,.86,8.2,aa);
        }else{
            float2 q=mm-float2(apu?56.8:-10.7,mm.y<0?-16.9:16.2);
            s.ink=mm.y>0?startWord(q,uint2(63,3),4.0,.80,8.8,aa):apu?startWord(q,uint2(61,2),4.0,.80,8.8,aa):startWord(q,uint2(66,7),3.8,.80,8.8,aa);
        }
        return s;
    }
    float2 mm=float2(pos.x-.3980,.2550-pos.z)*1000;
    if(mm.y<-82 || mm.y>228) return s;
    float aa=max(.08,max(wide.x,wide.z));
    if(abs(pos.y-.50937)<.0004){
        // The deck on the right: three toggles in a frame, where start_deck.hpp puts them.
        const float2 down_=float2(-1.84301e-4,0),right_=float2(0,-1.84365e-4);
        const bool hatch=mm.y>80;
        if(mm.y>66 && (mm.y<93 || mm.x<40.4 || mm.x>96.4)) return s;
        // Print and stains of the bought cabin show where they stood. The bare plate beside the four push buttons goes on over them, and
        // over the outlines of those, which are in its shade: they stand further ahead now (desk_keys.hpp). There the plate has a side more.
        // Beside the red lever it is only the print that goes: a point of the picture is 1.3 mm there. The shade of the lever is its own.
        s.hide=smoothstep(0,1,hatch?min(min((mm.x-40.4)/2,(96.4-mm.x)/2),min((mm.y-93)/3,(227-mm.y)/3)):
                              min(min((mm.x+lerp(85.4,89.6,smoothstep(22,30,mm.y)))/3.5,(82-mm.x)/3.5),min((mm.y+76)/3,(65.8-mm.y)/5.2)));
        s.whole=1;s.own=hatch?1:0;
        float2 one=float2(46+36*abs(2*frac(mm.x/72+.13)-1),34+24*abs(2*frac(mm.y/48+.31)-1)),
               two=float2(46+36*abs(2*frac(mm.x/97+.62)-1),34+24*abs(2*frac(mm.y/61+.77)-1));
        s.a=right_*(one.x-mm.x)+down_*(one.y-mm.y);
        s.b=right_*(two.x-mm.x)+down_*(two.y-mm.y);
        s.t=.5+.35*sin(mm.x*.071)*sin(mm.y*.093+1);
        if(hatch){
            // What the red lever does, in a frame that is open to the wall, as the bought one was.
            const float2 h=float2(mm.x,abs(mm.y-159.8));
            s.ink=max(startLine(h,float2(44.3,0),float2(44.3,61.8),.45,aa),startLine(h,float2(44.3,61.8),float2(91.8,61.8),.45,aa));
            if(mm.y>202){
                const bool low=mm.y>211;
                s.ink=max(s.ink,startWord(mm-float2(68.6,low?216.2:209.0),low?uint2(138,7):uint2(125,13),4.4,.58,9.0,aa));
            }
            return s;
        }
        float2 q=float2(mm.x+33.0,mm.y);
        int k=q.x<-16.25?-1:q.x<16.25?0:1;
        float x=q.x-32.5*k;
        if(mm.y<-66.5) s.ink=startWord(q-float2(0,-72.0),uint2(23,10),4.4,.72,8.8,aa);
        else if(mm.y<-55) s.ink=startWord(float2(x,mm.y+60.5),startNames_[6+k],4.4,k>0?.58:.66,9.0,aa);
        else s.ink=startWord(float2(x,mm.y+39.0),uint2(61,2),4.0,.80,9.0,aa);     // up; OFF would stand behind the caps
        float2 hex=abs(float2(x,mm.y+23.3));
        float edge=min(max(hex.y-10.8,dot(hex,float2(.866,.5))-10.6),length(float2(x,mm.y+49.0))-5.0);
        const float caps[3]={-65.5,-33.0,-.5};       // the row of desk_keys.hpp
        [unroll] for(uint cap=0;cap<3;++cap) edge=min(edge,max(abs(mm.x-caps[cap])-12.0,abs(mm.y-5.81)-11.8)+.6);
        s.under=saturate(1-edge/3.6);
        s.under*=s.under;
        q.x=abs(q.x);
        s.ink=max(s.ink,max(startLine(q,float2(22.6,-72.0),float2(47.0,-72.0),.45,aa),startLine(q,float2(47.0,-72.0),float2(47.0,-14.4),.45,aa)));
        return s;
    }
    return s;
}
// On the rail over the starter.
float startIgnition(float3 pos,float4 wide){
    float2 mm=float2(pos.x-.262215,.49515-pos.y)*1000;
    if(abs(mm.y)>3 || abs(mm.x)>16) return 0;
    return startWord(mm,uint2(53,8),3.3,.80,9.0,max(.08,max(wide.x,wide.y)));
}
// The centre display while switches are missing: the names as on the panels, five and three, under each what it says.
// Channels as in startupPanel. down: before a restart, one row of names, those that are missing stand out. Linear RGB.
float3 startStates(float2 uv,float4 first,float4 second,bool down){
    float2 mm=float2((uv.x-.5)*616,uv.y*231.5);
    float aa=max(.25,max(fwidth(mm.x),fwidth(mm.y)));
    const float at[8]={-250,-196,-142,-88,-34,70,151,238};
    const float edge[8]={-223,-169,-115,-61,16,110,190,400};
    uint k=0;
    [unroll] for(uint i=0;i<7;++i) k+=mm.x>edge[i]?1u:0u;
    float set=saturate(k<4u?first[k]:second[k-4u]);
    bool ok=set>=1;
    const float3 amber=float3(.46,.24,.076),pale=float3(.30,.235,.16),green=float3(.062,.40,.135);
    float2 q=mm-float2(at[k],down?206:155);
    float name=startWord(q,startNames_[k],down?8.0:9.8,k<5u?.86:.72,8.8,aa);
    if(down) return name*(ok?green*.45:float3(.62,.205,.050));
    float3 c=name*(ok?pale*1.25:pale*.52);
    // What it says: a short bar, OK as soon as the switch has latched.
    if(ok) c+=green*startWord(q-float2(0,18.5),uint2(92,2),8.2,.86,9.2,aa);
    else c+=amber*(.20+.50*set)*startLine(q,float2(-8,18.5),float2(8,18.5),.60,aa);
    // The two groups that have a title on the panel.
    float2 g=mm.x<20?float2(-196,72):float2(154,117);
    float2 p=float2(mm.x-g.x,mm.y-135);
    float title=startWord(p,mm.x<20?uint2(0,8):uint2(23,10),6.0,.86,8.8,aa),half_=mm.x<20?29.5:36.5;
    p.x=abs(p.x);
    float frame=max(startLine(p,float2(half_,0),float2(g.y,0),.32,aa),startLine(p,float2(g.y,0),float2(g.y,6),.32,aa));
    return c+pale*(.62*title+.40*frame);
}
)hlsl";
} // namespace ac6
