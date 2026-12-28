#pragma once
namespace ac6 {
// An AC that is down, as it is seen from its seat (docs/emergency_camera.md): the picture tears and goes out panel by panel, the cabin is
// dark but for the sparks, the emergency supply comes on, and a spare camera gives a coarse, pale picture. The times are those of
// EmergencyCamera (cabin_emergency.hpp). Nothing that is large flashes more often than three times a second.
// The monitor. Entry wreckPs, behind bootPictureShader whose inputs it shares: BootPicture::wreck draws it.
inline constexpr char wreckShader[]=R"hlsl(
// Behind startupPanelShader, purgeLabelShader, monitorShader and bootPictureShader, whose inputs and helpers it shares.
// clock: seconds of the phase, 1 = there is a picture, seams style, phase of the sockets.
cbuffer Wreck:register(b1){
    float4 wreck;                   // 1 going dark, 2 the emergency camera, 3 going dark before a restart; seconds since the stop;
                                    // seconds the camera ran before phase 3; free
    float4 flash;                   // the light of a spark: seat position, power (SparkFx::lamp)
};
static const float3 grey=float3(.2126,.7152,.0722);
// How late each panel comes back: the front first, the sides next, the back last.
static const float backAt[16]={1.20,2.95,2.10,2.35,3.05,3.15,2.75,2.90,1.75,1.95,3.00,3.10,1.95,3.1,3.05,3.1};
// In what order they go when the AC is shot down: the front one last.
static const float goneAt[16]={.86,.20,.58,.40,.12,.16,.30,.26,.70,.52,.18,.10,.46,.2,.14,.2};
// Two of them never recover: dim, and at times the picture runs through. Not the front one and not the sides.
float broken(uint p){return p==1u || p==7u?1:0;}

static const uint wreckLetters[16]={8,17,8,7,15,8,3,12,6,99,12,2,17,8,7,2}; // EMERGENCY CAMERA
float wreckWord(float3 ray){
    float2 at=float2(atan2(ray.x,ray.z),asin(clamp(ray.y,-1.,1.)));
    const float unit_=.000165;                                               // radians: far away for both eyes
    float2 p=float2((at.x/unit_)+.5*(132.*16-20),(.300-at.y)/unit_+50);
    if(any(p<-12) || p.y>112 || p.x>=132.*16) return 0;
    uint slot=min(uint(max(p.x,0)/132),15u),id=wreckLetters[slot];
    if(id==99u) return 0;
    p.x-=132.*slot;
    float2 aa=fwidth(p);
    return saturate(.5+(8.-purgeGlyphDistance(p,id))/max(1.,max(aa.x,aa.y)));
}
// The outside as a cheap spare camera sees it: coarse, pale, a little warm. Colours stay recognisable: a machine can be told
// by its paint, and the sky from the ground.
float3 spare(float az,float el,float coarse){
    const float cell=coarse;
    float2 at=(floor(float2(az,el)/cell)+.5)*cell;
    float3 p;
    // Its three colours do not quite meet.
    p.r=blurred(seenAt(at.x+.0021,at.y),1.7).r;
    p.g=blurred(seenAt(at.x,at.y),1.7).g;
    p.b=blurred(seenAt(at.x-.0021,at.y),1.7).b;
    p=lerp(p,blurred(seenAt(az,el),2.6),.40);                                // the squares are soft: its lens is poor too
    float y=dot(p,grey);
    p=lerp(y,p,.62)*float3(1.09,.985,.85);
    // Little range: dark places stay a murky grey, bright ones run together.
    float mean=max(.004,dot(soft.SampleLevel(taps,.5,20).rgb,grey));
    p*=clamp(.055/mean,.55,1.9);
    p=p/(1+1.05*p)*.95+float3(.0042,.0036,.0030);
    return max(p,0);
}
// The covers of neck and arms are part of that picture: they go through the same lens, lose their colour like all the rest and are
// torn with it. `soften`: how far apart the taps lie, radians.
float4 cover(float3 eye,float az,float el,float soften){
    float4 c=0;
    [unroll] for(uint i=0;i<4;++i){
        float2 o=(i==0?float2(-.38,-.92):i==1?float2(.92,-.38):i==2?float2(.38,.92):float2(-.92,.38))*soften;
        float up=el+o.y,flat_=cos(up);
        float4 s=monitorSocketsTilted(eye,float3(sin(az+o.x)*flat_,sin(up),cos(az+o.x)*flat_),tilt.xy,float2(port.w,starboard.w),port.xyz,starboard.xyz,collar,monitorWaist(tilt.zw),hangLeft,hangRight,clock.w,0,0,0);
        c+=float4(s.rgb*s.a,s.a)*.25;
    }
    return c;                                                                // times its own opacity
}
float3 covered(float3 p,float4 k,float pale){
    float y=dot(k.rgb,grey);
    k.rgb=lerp(k.rgb,(lerp(y,k.rgb,.15)*float3(1.09,.985,.85)*.62+float3(.0042,.0036,.0030)*k.a),pale);
    return p*(1-k.a)+k.rgb;
}
float4 wreckPicture(float3 eye,float3 ray,float2 uv)
{
    const float t=clock.x,T=wreck.y;
    const int phase=int(wreck.x+.5);
    Seams g=seamsOf(clock.z);
    if(monitorFill(eye,g)>=1) return float4(0,0,0,1);
    MonitorPoint m=monitorPoint(eye,ray,g);
    const uint n=min(m.panel,15u);
    const float2 own_=panelOwn[min(n,11u)];
    const float id=frac(own_.x+(n>11u?.37*float(n-11u):0));
    const bool there=clock.y>.5;
    float3 d=normalize(ray),s=normalize(m.p-float3(0,1.05,-.28));
    float2 w=m.wrap,fw=max(fwidth(w),1e-5);
    if(any(fw>.05)) fw=.001;
    const float edge=min(abs(m.lines.x),abs(m.lines.w)+.02);
    const float cloud=.55*drift(w*6.5+id*40)+.45*drift(w*17+id*90);
    float az=atan2(d.x,d.z),el=asin(clamp(d.y,-1.,1.));
    const float up=asin(clamp(s.y,-1.,1.));                                  // on the glass, for the lines
    float3 c=0;
    float shown=0,back=0,mark=0;

    if(phase==1){
        // The picture tears more and more; then one panel after another falls in and is gone.
        // The glass at the feet, hidden behind the desk above it, is the first to go: the ground rushes past there.
        const float end=n==0 && up<-.48?.14:goneAt[n],left=end-t;
        back=left>0?1:.055*exp(left/.42);
        if(left>-.13 && there){
            // The light goes one way, down. Each panel tears anew five times a second; what is faster moves thin lines by a sixth of a
            // degree at most, and only once the picture is coarse and dark.
            const float tick=floor(t*5+id),bad=saturate(.25+max(0.,tick-id)/5/max(end,.05));
            float row=floor(w.y/.045+7*id),slip=monitorHash(float2(row,tick));
            az+=bad*step(.55,slip)*(slip-.77)*.50;
            az+=bad*(monitorHash(float2(floor(w.y/.0065),floor(t*24+id*5)))-.5)*.006*saturate(t/.22);
            // Squares and whole rows that no longer arrive: more and more, and none comes back.
            float2 block=floor(w/float2(.058,.029));
            const float gone=saturate(t/max(end,.05));
            float lost=max(step(1-.50*gone*gone,monitorHash(block+id*5)),step(1-.22*gone*gone,monitorHash(float2(block.y,3+id*9))));
            float3 p=spare(az,el,lerp(.006,.030,bad*monitorHash(float2(tick,3+id))));
            float3 clean=blurred(seenAt(az,el),1.2*bad);
            p=lerp(clean,p,saturate(t/.22));
            p=covered(p,cover(eye,az,el,.0005+.0040*saturate(t/.3)),saturate(t/.22));
            p=lerp(p,cubic(seenAt((block.x+.5)*.058/.62,el),4)*.42,lost);
            // Down to a line, and out.
            float fall=saturate(-left/.13),high=lerp(1.2,.004,sqrt(fall));
            float middle=n==0?.10:up;
            float in_=fall>0?saturate((high-abs(up-middle))/.02+.5)*(1-fall*fall):1;
            // An AC goes down among explosions. Within a quarter of a second a place shows the less light the more there is around it:
            // the squares keep their contrast, but nothing out there flashes through any more.
            float wide,tall,count;
            soft.GetDimensions(0,wide,tall,count);
            const float fade=lerp(1,.55,saturate(t/.6)),around=fade*dot(cubic(seenAt(az,el),max(count-5,0)),grey);
            const float most=exp(lerp(1.1,-3.2,smoothstep(0,.25,t)));
            c=p*in_*fade*most/(most+around);
            // Nor does a single line of light, as those of the floor, run through the squares.
            const float peak=exp(lerp(1.1,-3,smoothstep(0,.15,t)));
            c*=peak/(peak+dot(c,grey));
        }
        shown=left>0?1:0;
    }
    if(phase==2 || phase==3){
        // The emergency supply. The light behind the panels swells once, weakly, and fails; then it holds.
        const float late=.22*id;
        float first=.62*hump((t-.24-late*.6)/.115),hold=rise(.88,1.16,t-late);
        float lamp=phase==3?(wreck.z>1.2?1:0):max(first,hold*(1+.16*hump((t-1.26-late)/.05)));
        // Panel after panel the picture runs in, line by line, from the top.
        const float come=phase==3?-9:t-backAt[n];
        float front=lerp(1.35,-.95,saturate(come/.46)),open_=phase==3?1:come>0?saturate((up-front)/.03):0;
        float weak=broken(n);
        float level=phase==3?1:come>0?lerp(.72,1,rise(.5,1.1,come)):0;
        // It fails once more before it holds: this panel for a moment, not to black.
        level*=1-.60*hump((come-(n==0?.62:.40)-.15*id)/.045);
        if(there && open_>0){
            // Rows slip while it settles; later a narrow band now and then.
            float wild=phase==3?0:1-rise(.55,1.5,come);
            float tick=floor(T*12),row=floor(w.y/.032+7*id),slip=monitorHash(float2(row,floor(T*4+id)+id*31)); // four times a second: no flicker
            az+=wild*step(.60,slip)*(slip-.80)*.26;
            float beat=T/5.3+id*3,turn=floor(beat),gone=frac(beat)*5.3;
            float when=.6+3.6*monitorHash(float2(turn,11+n)),run=gone-when;
            if(run>0 && run<.34){
                float at=lerp(-.55,.75,monitorHash(float2(turn,23+n)))+run*.35;
                float band=smoothstep(.034,.020,abs(up-at));
                az+=band*(.055*(monitorHash(float2(floor(up/.006),tick))-.5)+.030);
                mark=band;
            }
            // The two bad ones: the picture runs up through the panel, a dark bar between two of them.
            float bar=0;
            if(weak>0){
                float roll=saturate(frac(T/7.3+id)*2.147),slide=frac(roll*roll*(3-2*roll)); // one whole turn in 3.4 s: slow, no jump, three flashes a second at most for eyes used to the dark
                // Within its own height: what is overhead stays overhead.
                float turn_=(el+1.6)/.8,y=frac(turn_+slide);
                el=(floor(turn_)+y)*.8-1.6;
                bar=slide>0?hump((min(y,1-y))/.030):0;
            }
            float3 p=covered(spare(az,el,.0066),cover(eye,az,el,.0052),1);
            p*=1-.85*bar;
            // Lines of the panel, and the noise of a picture with too little light.
            float2 grain=floor(w/.0036);
            float fine=saturate(.0052/max(fw.x,fw.y)-.6),noise=monitorHash(grain+floor(T*12)*float2(17,31))-.5;
            p+=(p*.42+.006)*noise*fine;
            p*=1+(.5+.5*sin(w.y*6.2831853/.0105)-.5)*.34*saturate(1.6-3*fw.y/.0105);
            p*=1+.09*hump((frac(w.y/1.7-T*.13+id)-.5)/.10);
            // Squares that have not arrived.
            float2 block=floor(w/float2(.060,.030));
            float stuck=step(.9955-.055*wild,monitorHash(block+floor(T*2.2+id*9)*float2(5,3)));
            p=lerp(p,cubic(seenAt((block.x+.5)*.06/.62,el),4)*.55,stuck);
            // Breathing of the supply; at times a panel sags. Slow, and never far down.
            float sag=0,o=floor(T/3.1+id*5),q=frac(T/3.1+id*5)*3.1;
            if(monitorHash(float2(o,47+n))>.70) sag=hump((q-1.5)/.085);
            p*=(1+.035*sin(T*4.4+id*6))*(1-(n==0?.16:.42)*sag);
            p*=lerp(1,.34,weak);
            // Darker towards the edge of the panel: the light behind it no longer reaches.
            p*=.55+.45*smoothstep(0,.12,edge);
            c=p*open_*level;
            c+=float3(1,.86,.68)*.050*hump((up-front)/.016)*(phase==3?0:saturate(1-come/.5));
        }
        shown=open_*level;
        // The light behind it, seen at the edges and where nothing covers it.
        float leak=.62*exp(-edge/.026)+.38*exp(-edge/.12);
        c+=float3(1,.80,.56)*lamp*(.0016+.030*leak*(.35+cloud*cloud)+.006*cloud*cloud)*lerp(1,.22,shown)*(1-.5*weak);
        back=lamp;
        if(phase==2){
            float ink=wreckWord(d)*rise(3.42,3.62,t);
            c=lerp(c,float3(.86,.50,.20)*.62,ink*(frac((t-3.42)/2.6)<.84?1:.30));
        }
        if(phase==3){
            // Switched over: the panels fall in together.
            float fall=saturate((t-.10*own_.y)/.22),high=lerp(1.25,.004,sqrt(fall));
            float in_=saturate((high-abs(up-.10))/.02+.5)*(1-fall*fall);
            c*=in_;back*=exp(-max(t-.12,0)/.16);shown*=in_;
        }
    }
    if(phase==1) c+=float3(.62,.74,.86)*back*(shown>0?0:1)*(.35*exp(-edge/.03)+.10*cloud)*.55;
    // Dead glass still mirrors a spark beside it.
    if(flash.w>0){
        float3 q=m.p-flash.xyz;
        float far2=dot(q,q);
        c+=float3(1,.502,.251)*flash.w*(.0011/(.010+far2)+.0016*exp(-far2*7))*(.5+.9*cloud);
    }
    float4 result=float4(max(c,0),1);
    float4 panel=monitorPanels(m,g.ink);
    result.rgb=lerp(result.rgb,panel.rgb*lerp(.10,.62,saturate(shown)),panel.a);
    return result;
}
float4 wreckPs(Screen v):SV_Target{
    float4 c=wreckPicture(origin.xyz,v.ray,v.uv);
    if(origin.w<.5) c.rgb=pow(saturate(c.rgb),1/2.2);
    return c;
}
)hlsl";
// The light in the cabin. In the shader of the cabin, before its main part.
inline constexpr char downCabinShader[]=R"hlsl(
// The cabin of an AC that is down. Its supply is gone: the only light is that of the eight switches and a spark, then the emergency
// lamp over the headrest, weak and warm, and what the spare picture gives off. cabin[0].w: the lamp, cabin[1].x: the picture, 0..1.
// passed: how much of the lamp the wearer's head lets by (night_lamp.hpp, headSeen), 1 for all but the body.
#ifndef SCENE_LIGHT
struct Skin {float3 paint;float rough,metal,ao;float3 n;float reach;}; // without the game's light: as in scene_light.hpp
#endif
float3 downCabin(Skin s,float3 pos,float3 face,float3 eye,bool hand,float passed){
    if(dot(s.n,eye)<.02) s.n=normalize(s.n+eye*(.02-dot(s.n,eye)));
    float3 c=s.paint*float3(1,.62,.36)*.00045*(.5+.5*s.n.y)*s.ao;           // enough to know that something is there
    [branch] if(abs(pos.x)>.26 && pos.y>.40 && pos.y<.74 && pos.z>.14 && pos.z<.54){
        // The lamps of the switches are on the battery: what they fall on is found at a glance, as before a cold start.
        static const float column[8]={-.4686,-.4418,-.4150,-.3815,-.3555,.3325,.3650,.3975};
        [unroll] for(uint k=0;k<8;++k){
            float3 d=float3(column[k]+(k<5?0:cabin[16].y),k<5?.5493:.5320,k<5?.3798:.3005)-pos;
            float far2=dot(d,d);
            float spill=(k<5?.000220:.000880)/((k<5?.000200:.000550)+far2)*saturate(1-far2/(k<5?.0056:.0085))*
                        (.25+.75*saturate(dot(s.n,d)*rsqrt(.000001+far2)));
            float on=cabin[5u+(k>>2)][k&3u];
            c+=(s.paint+.020)*spill*(on>=1?float3(.05,1,.16):float3(1,.05,.02)*saturate(on*2));
        }
    }
#ifdef NIGHT_LAMP
    [branch] if(cabin[0].w>0){
        float3 d=lampAt-pos;
        float r2=dot(d,d);
        float3 to=d*rsqrt(r2),r=reflect(-eye,s.n);
        float u=clamp((dot(r,d)*r.x-d.x)/max(1-r.x*r.x,.02),-lampHalf.x,lampHalf.x);
        float ahead=dot(-to,lampOut),beam=max(smoothstep(.18,.80,ahead),.085*smoothstep(-.62,.10,ahead));
        const float seen=lampSeen(pos,face)*passed;
        float light=cabin[0].w*beam*(hand?handSeen(seen):seen)/(r2*r2*.5+.24);
        const float3 weak=lampColour*float3(1,.80,.55);                     // the tube glows more than it shines
        c+=answer(s,normalize(d+lampX*u),eye,.012/sqrt(r2))*weak*(light*lerp(.08,1,s.ao*s.ao));
        c+=s.paint*weak*(cabin[0].w*.0010*s.ao*(.5+.5*s.n.y));
    }
#endif
    [branch] if(cabin[1].x>0){
#ifdef SCENE_LIGHT
        // The panels throw the light of their picture, as in play: less of it, and pale.
        float3 l=lit(s,pos-float3(deckGone,0,0),face,eye);     // its shade is that of the stock cabin
        c+=lerp(dot(l,float3(.2126,.7152,.0722)),l,.45)*float3(1.14,.82,.50)*(.40*cabin[1].x);
#else
        float3 l=float3(0,1.25,1.25)-pos;
        c+=s.paint*float3(1.14,.82,.50)*(cabin[1].x*.040*(.35+.65*saturate(dot(s.n,normalize(l)))));
#endif
    }
    return c;
}
)hlsl";
} // namespace ac6
