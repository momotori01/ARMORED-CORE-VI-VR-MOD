#pragma once
// Hot metal out of the seams of a damaged cockpit: a crack, a handful of orange
// grains that fly out, fall, hop on what they hit and go out dark red.
// Taken from the game's own effect of sparks on metal, f000201000 (Data0:/sfx/
// sfxbnd_commoneffects.ffxbnd.dcx), read from this PC's installation:
//  - the flash is its picture s31400_a, 8 steps in 0.1 s, turned at random
//  - grains cool from (1, .835, .749) to (1, .326, .102)
//  - the light is (1, .502, .251) and gone after 0.1 s
//  - smoke is the game's s20001_a
// An AC is as tall as a house; here it happens at arm's length. So speed, fall
// and life are those of real grains: 1.2 to 4 m/s, gravity and the drag of air.
// A blue arc (s16001_a) shows once, for a moment, when a heavy hit begins.
// Everything is a function of the time since the trigger, so both eyes of a
// pair show the same moment. No D3D here: cockpit_spark_pass.hpp draws it.
#include "cockpit_sparks.hpp"
#include "cockpit_spark_floor.hpp"
#include "monitor_seams.hpp"
#include "cockpit_spark_lines.hpp"
#include <algorithm>

namespace ac6 {
class SparkFx final:public CockpitSparks::Native {
public:
    using Time=CockpitSparks::Time;
    using Mode=CockpitSparks::Mode;
    using Mount=CockpitSparkMounts::Mount;
    using Site=CockpitSparkMounts::Site;
    struct Point {
        float x{},y{},z{};
        friend constexpr Point operator+(Point a,Point b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
        friend constexpr Point operator-(Point a,Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
        friend constexpr Point operator*(Point a,float s){return {a.x*s,a.y*s,a.z*s};}
    };
    // One camera-independent card, seat metres and linear light.
    struct Card {
        Point centre,across,along; // half extents
        float cell[4];             // left, top, right, bottom in the sheet
        float light[3];
        float kind;                // 0 flash, 1 arc, 2 grain, 3 glow, 4 and above smoke: 4 + how much it covers
    };
    static_assert(sizeof(Card)==17*sizeof(float));
    struct Lamp { Point pos; float power{}; };

    static constexpr unsigned maxBursts=12,maxGrains=96,puffs=3,embers=4,
        maxCards=maxBursts*(maxGrains+puffs+embers+embers/2+4);
    static constexpr float flashS=.1f,gravity=9.81f,drag=1.5f,exposureS=.013f,
        headM=.36f,clearM=.30f,          // no grain flies closer to the pilot's head; none is drawn closer to the eye
        lampS=.24f,smokeS=2.1f,emberS=4.5f,grainS=1.9f;
    static constexpr Point white{1,.8353f,.749f},orange{1,.3255f,.102f},hot{1,.29f,.055f},dying{1,.115f,.018f},
        lampColour{1,.502f,.251f},arcColour{.62f,.81f,1};
    static constexpr float totalS=smokeS;
    static constexpr float lasts(Mode m){return m==Mode::Shutdown?emberS:totalS;}

    // One crack.
    struct Size {
        unsigned grains;       // thrown out
        float slow,fast,       // m/s
              cone,            // half of the spread, radians
              during,          // seconds in which they come out
              flash,           // metres
              power,smoke;
        bool arc;
    };
    static constexpr Size size(const CockpitSparks::Cue& c){
        Size s{22,1.f,2.5f,.58f,.07f,.095f,.45f,.5f,false};                       // AP is low
        if(c.mode==Mode::Surge) s={44,1.4f,4.f,.66f,.12f,.17f,1,1,c.first};
        if(c.mode==Mode::Shutdown){
            if(c.sinceNs<1'300'000'000) s={48,.8f,3.6f,.72f,.42f,.18f,1,1,false};  // it goes down: a shower
            else if(c.sinceNs<11'000'000'000) s={34,1.1f,3.f,.64f,.10f,.13f,.8f,.8f,false};
            else s={20,1.f,2.4f,.58f,.07f,.095f,.5f,.4f,false};
        }
        if(c.again){s.grains=s.grains*3/5;s.flash*=.62f;s.power*=.6f;s.smoke=0;s.arc=false;}
        return s;
    }
    // The seam a crack sits on, the way its grains fly, and how far the seam
    // goes on from the mount. Never the way to the pilot's face.
    // `aimed`: the grains fly along `out`, whatever way the seam runs.
    struct Lane { Point run,out; float length; bool aimed{}; };
    static constexpr Lane lane(const Mount& m){
        const float s=m.pos.x<0?-1.f:1.f;
        switch(m.site){
        case Site::SideGap:     return {{0,-.150f,-.989f},{-s*.40f,.880f,.256f},.26f};
        case Site::MonitorFoot: return {{-s,0,0},{s*.52f,.62f,-.587f},.42f};
        // Beside, over and behind the head: past the pilot and down, as seen in the corner of the eye.
        case Site::Wall:        return {{0,-1,0},{-s*.24f,-.30f,.92f},.10f,true};
        case Site::WallHigh:    return {{0,-1,0},{-s*.28f,-.58f,.76f},.10f,true};
        case Site::RoofAhead:   return {{0,0,1},{s*.05f,-.72f,.69f},.10f,true};
        case Site::Roof:        return {{0,0,1},{s*.36f,-.86f,.36f},.10f,true};
        case Site::Behind:      return {{0,0,1},{s*.12f,-.76f,.64f},.10f,true};
        case Site::Footwell:    return {{0,.26f,-.966f},{-s*.58f,.74f,-.34f},.12f,true};
        // Along the forward arch of monitor.hpp, towards its middle.
        default:                return {{-s*.994f,.100f,-.027f},{-s*.12f,-.955f,.271f},.24f};
        }
    }

    // The overhead mounts lie on the edge of the front panel, and that edge has
    // another place on every core. Called with the row the monitor is drawn with.
    void follow(const MonitorSeams::Row& r) noexcept {
        const auto a=MonitorSeams::overhead(r,.24f),b=MonitorSeams::overhead(r,0);
        const Point at{a.x,a.y,a.z},way=Point{b.x,b.y,b.z}-at;
        seam={normal(way),{-.12f,-.955f,.271f},std::min(.24f,std::sqrt(dot(way,way)))};
        overhead=at;
        for(std::size_t i=0;i<lines.size();++i) lines[i]=Lines::find(r,CockpitSparkMounts::seams[i]);
        followed=true;
        glass=&r;
    }
    template<class Vertex> void settle(std::span<const Vertex> mesh) noexcept {floor.make(mesh);}
    bool ready{}; // pictures and pipeline are there (SparkPass)
    float air=.03f; // the light that smoke hangs in
    // Live check for the pass: nothing to do, nothing to bind.
    bool live(Time now) const noexcept {
        for(const auto& b:bursts) if(b.birth && age(b,now)<lasts(b.mode) && now>=b.birth) return true;
        return false;
    }
    bool cableReady(CockpitSparks::Id,CockpitSparks::Id,Mode mode) const noexcept override {
        return ready && mode!=Mode::Off;
    }
    bool trigger(const CockpitSparks::Cue& cue) noexcept override {
        if(!ready || cue.nowNs<=0 || cue.mode==Mode::Off) return false;
        auto& b=bursts[next++%maxBursts];
        ++count;
        cue_=cue;
        b.seed=mix(count*0x9e3779b9u^unsigned(cue.nowNs>>20));
        b.mode=cue.mode;
        b.size=size(cue);
        // Never more than two great flashes of light in any second, whatever comes together: the eyes of some people
        // cannot bear it. The others throw their grains all the same.
        if(b.size.power>.3f){
            if(great[0] && cue.nowNs-great[0]<1'100'000'000){
                b.size.flash*=.45f;
                b.size.power*=.15f;
            }else{
                great[0]=great[1];
                great[1]=cue.nowNs;
            }
        }
        b.lane=lane(cue.mount);
        b.at={cue.mount.pos.x,cue.mount.pos.y,cue.mount.pos.z};
        b.onGlass=followed && cue.mount.site>=Site::UpperSeam && cue.mount.site<=Site::Behind;
        if(followed && cue.mount.site==Site::UpperSeam){
            const float s=cue.mount.pos.x<0?-1.f:1.f;
            b.at={s*overhead.x,overhead.y,overhead.z};
            b.lane=seam;
            b.lane.run.x*=s;
            b.lane.out.x*=s;
        }
        if(followed && cue.mount.site>=Site::Wall && cue.mount.site<=Site::Behind){
            const float s=cue.mount.pos.x<0?-1.f:1.f;
            const auto& l=lines[std::size_t(cue.mount.site)-std::size_t(Site::Wall)];
            b.at={s*l.at.x,l.at.y,l.at.z};
            b.lane.run={s*l.run.x,l.run.y,l.run.z};
            b.lane.length=l.length;
        }
        // At arm's length the same flash would be a greater light than ahead.
        if(cue.mount.site>=Site::Wall && cue.mount.site<=Site::Behind){b.size.flash*=.72f;b.size.power*=.80f;}
        // Not twice on the same spot, but the cracks of one volley are.
        if(!cue.again) spot=unit(b.seed,1);
        b.at=b.at+b.lane.run*(b.lane.length*spot)+b.lane.out*.004f;
        if(b.onGlass) b.at=within(b.at);                                     // a line bends, `run` is straight
        b.birth=cue.nowNs;
        cue_.from={b.at.x,b.at.y,b.at.z};
        cue_.placed=true;
        scatter(b);
        return true;
    }
    // For the sound: how many cracks there have been, and the last one.
    unsigned cracks() const noexcept { return count; }
    const CockpitSparks::Cue& latest() const noexcept { return cue_; }
    void stop() noexcept override {} // What is in the air falls down.
    void clear() noexcept { for(auto& b:bursts) b.birth=0; great[0]=great[1]=0; }

    // Cards for this moment. `eye` (seat metres) turns the cards to the viewer.
    unsigned cards(Time now,Point eye,std::span<Card> out) const noexcept {
        unsigned n=0;
        const auto add=[&](const Card& c){ if(n<out.size()) out[n++]=c; };
        const auto facing=[&](Point c,float half,Point light,float kind){
            const Point f=normal(eye-c),r=normal(cross({0,1,0},f)),u=cross(f,r);
            Card q{c,r*half,u*half,{0,0,1,1},{light.x,light.y,light.z},kind};
            return q;
        };
        // Smoke first: it covers what is behind it, and the sparks are drawn over it.
        for(const auto& b:bursts){
            if(!b.birth || now<b.birth || b.size.smoke<=0) continue;
            const float t=age(b,now);
            for(unsigned k=0;k<puffs && t<smokeS;++k){
                const unsigned id=b.seed+4099*(k+1);
                const float born=.03f+.16f*float(k)+.1f*unit(id,1),a=t-born,life=1.2f+.7f*unit(id,2);
                if(a<0 || a>=life) continue;
                const float u=a/life,up=b.lane.out.y<0?.05f:.13f;
                Point c=b.at+b.lane.out*(.02f+.05f*u)+Point{.05f*(unit(id,3)-.5f)*a,up*a,.03f*(unit(id,4)-.5f)*a};
                if(b.onGlass) c=within(c);                                   // it does not drift through the display
                const Point look=eye-c;
                const float near_=std::clamp((std::sqrt(dot(look,look))-.40f)/.12f,0.f,1.f);
                const float cover=.13f*b.size.smoke*std::min(1.f,a/.18f)*(1-u)*(1-u)*near_;
                const float lit=air+.35f*b.size.power*lampLight(t);
                Card q=facing(c,.022f+.075f*u,Point{1,.86f,.74f}*lit,4+std::min(.9f,cover));
                turn(q,6.2831853f*unit(id,5)+.5f*a);
                puff(q.cell);
                if(cover>.002f) add(q);
            }
        }
        for(const auto& b:bursts){
            if(!b.birth || now<b.birth) continue;
            const float t=age(b,now);
            if(t<flashS){
                // The crack itself: the game's picture, flat to the pilot.
                const float half=.5f*b.size.flash*(1+.35f*t/flashS);
                Card q=facing(b.at+b.lane.out*(.25f*half),half,{},0);
                turn(q,6.2831853f*unit(b.seed,2));
                flash(unsigned(8*t/flashS),q.cell);
                paint(q,orange,7*std::sqrt(b.size.power));
                add(q);
                Card g=facing(b.at+normal(eye-b.at)*(.05f),.35f*b.size.flash,{},3);
                paint(g,lampColour,1.1f*b.size.power*(1-t/flashS));
                add(g);
            }
            if(b.size.arc && t<.075f){
                const float half=.085f*(1-4*t);
                Card q=facing(b.at+b.lane.out*(.3f*half),half,{},1);
                turn(q,6.2831853f*unit(b.seed,3));
                sheet((unsigned(8*unit(b.seed,4))+unsigned(t*30))&15u,q.cell);
                paint(q,arcColour,2.4f*(1-t/.09f));
                add(q);
            }
            for(unsigned k=0;k<b.grains;++k){
                const Grain& g=b.grain[k];
                const float a=t-g.born;
                if(a<0 || a>=g.life) continue;
                const Point p=place(g,a),tail=place(g,std::max(0.f,a-exposureS)),way=p-tail,mid=(p+tail)*.5f,look=eye-mid;
                // Neither its middle nor an end of it nearer than clearM.
                const Point ahead=eye-p,rear=eye-tail;
                const float distance=std::sqrt(dot(look,look)),nearest=std::sqrt(std::min({dot(look,look),dot(ahead,ahead),dot(rear,rear)})),
                            near_=std::clamp((nearest-clearM-.002f)/.08f,0.f,1.f);
                if(near_<=0) continue;
                // A line thinner than a pixel of the headset flickers. Keep
                // two pixels (0.1 degree) and give back the light instead.
                const float wide=std::max(g.wide,.00150f*distance),length=.5f*std::sqrt(dot(way,way));
                const Point along=length>1e-5f?way*(.5f/length):Point{0,1,0};
                const float u=a/g.life;
                Card q{mid,normal(cross(along,look))*wide,along*(length+wide),{0,0,1,1},{},2};
                paint(q,glow(u),bright(u)*g.heat*near_*(.35f+.65f*g.wide/wide));
                add(q);
            }
            // What the crack has left glowing on the edge of the panel.
            if(b.mode==Mode::Shutdown && t>=.05f) for(unsigned k=0;k<embers;++k){
                const unsigned id=b.seed+3571*(k+1);
                const float a=t-.05f-.4f*unit(id,1),life=1.4f+2.5f*unit(id,2)*b.size.power;
                if(a<0 || a>=life) continue;
                const float heat=(.35f+.9f*unit(id,5))*std::exp(-3.2f*a/life)*std::min(1.f,5*(1-a/life));
                const Point c=b.at+b.lane.run*(.09f*(2*unit(id,4)-1)*unit(id,6))+b.lane.out*.003f;
                Card q=facing(c,.0016f+.0026f*unit(id,3),{},3);
                paint(q,glow(.35f+.6f*a/life),3.2f*heat);
                add(q);
                if(k&1) continue;
                Card h=facing(c,.028f,{},3);
                paint(h,dying,.05f*heat);
                add(h);
            }
        }
        return n;
    }
    // The strongest flash also lights the panels around it (cockpit shader).
    Lamp lamp(Time now) const noexcept {
        Lamp best{};
        for(const auto& b:bursts){
            if(!b.birth || now<b.birth) continue;
            const float power=lampLight(age(b,now))*b.size.power;
            if(power>best.power) best={b.at+b.lane.out*.05f,power};
        }
        return best;
    }
    // Up at once, then it only falls.
    static float lampLight(float t){
        if(t<0 || t>=lampS) return 0;
        const float left=1-t/lampS;
        return 1.35f*std::min(1.f,.4f+t/.012f)*std::exp(-t/.075f)*std::min(1.f,3*left);
    }
private:
    // One leg of a grain's way, from where it started or last touched something.
    struct Leg { float from{}; Point at,speed; bool lies{}; };
    struct Grain { float born{},life{},wide{},heat{}; unsigned legs{}; Leg leg[3]; };
    struct Burst {
        Time birth{}; unsigned seed{}; Mode mode{Mode::Off}; Size size{}; Lane lane{}; Point at{};
        bool onGlass{};         // it sits on a line of the monitor, not on the cabin
        unsigned grains{}; Grain grain[maxGrains];
    };
    std::array<Burst,maxBursts> bursts{};
    SparkFloor floor;
    Lane seam{};            // starboard, from follow()
    // The display of the core, when the monitor has told it (follow): nothing flies or drifts through it. Under the canopy trim
    // the cabin itself is in the way (SparkFloor).
    const MonitorSeams::Row* glass{};
    bool outside(Point p) const noexcept {
        return glass && p.y>.52f+(.7371f-p.z)*((.6747f-.4894f)/(.7371f+.1263f)) && MonitorSeams::fill(*glass,{p.x,p.y,p.z})>1;
    }
    // Square to the display at a point near it, into the cabin.
    Point inward(Point p) const noexcept {
        constexpr float h=.004f;
        const auto f=[&](float x,float y,float z){return MonitorSeams::fill(*glass,{p.x+x,p.y+y,p.z+z});};
        return normal({f(-h,0,0)-f(h,0,0),f(0,-h,0)-f(0,h,0),f(0,0,-h)-f(0,0,h)});
    }
    // A point past the display: back to 1 cm before it, along the look from the seat.
    Point within(Point p) const noexcept {
        if(!glass || MonitorSeams::fill(*glass,{p.x,p.y,p.z})<=1) return p;
        const Point d=p-head;
        const float far_=std::sqrt(dot(d,d));
        const auto on=MonitorSeams::on(*glass,{d.x/far_,d.y/far_,d.z/far_});
        return Point{on.x,on.y,on.z}-d*(.01f/far_);
    }
    Point overhead{};
    // On the monitor's lines, right side: the point nearest to where it is wanted, and how the line goes on from there.
    using Lines=SparkLines<MonitorSeams>;
    std::array<Lines::Line,CockpitSparkMounts::seams.size()> lines{};
    float spot{};
    bool followed{};
    unsigned next{},count{};
    CockpitSparks::Cue cue_{};
    Time great[2]{};  // when the last two great flashes were, the older one first

    static Point fly(const Leg& l,float t){
        if(l.lies) return l.at;
        const float e=std::exp(-drag*t),s=(1-e)/drag,end=gravity/drag;
        return {l.at.x+l.speed.x*s,l.at.y+(l.speed.y+end)*s-end*t,l.at.z+l.speed.z*s};
    }
    static Point speed(const Leg& l,float t){
        const float e=std::exp(-drag*t),end=gravity/drag;
        return {l.speed.x*e,(l.speed.y+end)*e-end,l.speed.z*e};
    }
    static Point place(const Grain& g,float a){
        unsigned k=g.legs-1;
        while(k && a<g.leg[k].from) --k;
        return fly(g.leg[k],a-g.leg[k].from);
    }
    // White at the seam, orange for most of the way, dark red in the end.
    static Point glow(float u){
        if(u<.12f) return mixed(white,hot,u/.12f);
        return mixed(hot,dying,std::clamp((u-.45f)/.45f,0.f,1.f));
    }
    static float bright(float u){
        return u<.12f?14-8*u/.12f:u<.62f?6-2.6f*(u-.12f)/.50f:3.4f*std::pow(std::max(0.f,1-(u-.62f)/.38f),1.8f);
    }
    static constexpr Point head{0,1.05f,-.28f};
    // Throws the grains and follows each until it goes out.
    void scatter(Burst& b) noexcept {
        const Point aim_=normal(b.lane.out),run=b.lane.aimed?normal(cross(aim_,std::abs(aim_.x)<.8f?Point{1,0,0}:Point{0,0,1})):b.lane.run,
                    out=b.lane.aimed?aim_:normal(b.lane.out-run*dot(b.lane.out,run)),side=cross(run,out);
        b.grains=0;
        const unsigned thrown=std::min(b.size.grains,maxGrains);
        for(unsigned k=0;k<thrown && b.grains<maxGrains;++k){
            const unsigned id=b.seed+7919*(k+1);
            Grain g;
            // Most come with the crack, the rest trickle after it.
            const float late=unit(id,1);
            g.born=b.size.during*(late<.55f?.25f*late:late*late*late+.02f);
            g.life=.34f+.82f*unit(id,2)*(.45f+.55f*unit(id,17))+(out.y<0?.16f:0);
            g.wide=.0006f+.0010f*unit(id,3)*unit(id,4);
            g.heat=.55f+.6f*unit(id,5);
            Point from=b.at+b.lane.run*(.05f*(unit(id,6)-.5f));
            if(b.onGlass) from=within(from);
            for(unsigned aim=0;aim<4;++aim){
                const unsigned n=id+131*aim;
                const float tilt=b.size.cone*std::sqrt(unit(n,7)),round=6.2831853f*unit(n,8);
                Point dir=out*std::cos(tilt)+(run*std::cos(round)+side*std::sin(round))*std::sin(tilt);
                // Out of a line of the monitor: never into the panel beside it.
                if(b.onGlass){
                    const Point in=inward(from);
                    const float through=dot(dir,in);
                    if(through<0) dir=dir-in*(2*through);
                }
                const float quick=unit(n,9);
                g.legs=1;
                g.leg[0]={0,from,dir*(b.size.slow+(b.size.fast-b.size.slow)*quick*quick),false};
                if(follow(g,id)) break;
                g.legs=0;
            }
            if(!g.legs) continue;
            b.grain[b.grains++]=g;
            // Iron bursts: one grain in seven ends in a little star.
            if(unit(id,10)>.15f || g.life<.36f) continue;
            const float when=g.life*(.35f+.3f*unit(id,11));
            unsigned leg=g.legs-1;
            while(leg && when<g.leg[leg].from) --leg;
            if(g.leg[leg].lies) continue;
            const Point p=place(g,when),v=speed(g.leg[leg],when-g.leg[leg].from);
            b.grain[b.grains-1].life=when/.62f; // still bright when it bursts
            for(unsigned j=0;j<5 && b.grains<maxGrains;++j){
                const unsigned m=id+977*(j+1);
                const float y=2*unit(m,1)-1,r=std::sqrt(1-y*y),turn=6.2831853f*unit(m,2);
                Grain s;
                s.born=g.born+when;s.life=.10f+.12f*unit(m,3);s.wide=.00045f;s.heat=.8f;s.legs=1;
                s.leg[0]={0,p,v*.5f+Point{r*std::cos(turn),y,r*std::sin(turn)}*(.6f+.8f*unit(m,4)),false};
                if(follow(s,m)) b.grain[b.grains++]=s;
            }
        }
    }
    // Finds where a grain touches something. False: it would come near the face.
    bool follow(Grain& g,unsigned id) const noexcept {
        constexpr float step=1/120.f;
        Point was=g.leg[0].at;
        float free=.05f; // the seam itself is not in the way
        for(float a=step;a<g.life;a+=step){
            const Leg l=g.leg[g.legs-1];
            const Point p=fly(l,a-l.from),d=p-head;
            if(dot(d,d)<headM*headM) return false;
            // The display is a wall like any other: the grain comes back from it, slower. One that starts before it is
            // watched from the start; one that starts in a line of it has `free` to come out.
            if((a>=free || !outside(g.leg[0].at)) && outside(p)){
                if(g.legs==3){g.life=a;return true;}
                const Point in=inward(p);
                Point v=speed(l,a-l.from);
                const float through=dot(v,in);
                if(through<0) v=v-in*(2*through);
                const unsigned n=id+53*g.legs;
                const Point at=outside(was)?within(was):was;
                g.leg[g.legs++]={a,at,{.3f*v.x+.2f*(unit(n,13)-.5f),.3f*v.y,.3f*v.z+.2f*(unit(n,14)-.5f)},false};
                was=at;free=a+.02f;
                continue;
            }
            if(!floor.ready() || a<free){was=p;continue;}
            const float h=floor.at(p.x,p.z);
            if(h==SparkFloor::none){g.life=a;return true;}
            if(p.y>=h+.003f || p.y>SparkFloor::top){was=p;continue;}
            Point v=speed(l,a-l.from);
            const bool wall=h-was.y>.03f;
            const unsigned n=id+53*g.legs;
            const bool hop=g.legs<2 && unit(n,12)<.36f && dot(v,v)>.5f;
            Leg to{a,wall?was:Point{p.x,h+.003f,p.z},{},false};
            if(wall) to.speed={-.28f*v.x+.2f*(unit(n,13)-.5f),.35f*v.y,-.28f*v.z+.2f*(unit(n,14)-.5f)};
            else if(hop) to.speed={.5f*v.x+.5f*(unit(n,13)-.5f),(.24f+.22f*unit(n,15))*std::abs(v.y),.5f*v.z+.5f*(unit(n,14)-.5f)};
            else {to.lies=true;g.life=std::min(g.life,a+.12f+.30f*unit(n,16));}
            if(g.legs==3 || (wall && g.legs==2)){g.life=std::min(g.life,a+.08f);to.lies=true;}
            if(g.legs<3) g.leg[g.legs++]=to;
            if(to.lies) return true;
            was=to.at;free=a+.02f;
        }
        return true;
    }

    static float age(const Burst& b,Time now){return float(double(now-b.birth)*1e-9);}
    static constexpr unsigned mix(unsigned v){
        v^=v>>16;v*=0x7feb352du;v^=v>>15;v*=0x846ca68bu;v^=v>>16;
        return v;
    }
    static constexpr float unit(unsigned seed,unsigned use){return float(mix(seed+use*0x632be5abu)>>8)/16777216.f;}
    static constexpr float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static constexpr Point cross(Point a,Point b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static constexpr Point mixed(Point a,Point b,float t){return a+(b-a)*t;}
    static Point normal(Point a){
        const float n=dot(a,a);
        return n>1e-12f?a*(1/std::sqrt(n)):Point{0,0,1};
    }
    static void paint(Card& c,Point colour,float gain){
        c.light[0]=colour.x*gain;c.light[1]=colour.y*gain;c.light[2]=colour.z*gain;
    }
    static void turn(Card& c,float by){
        const float cs=std::cos(by),sn=std::sin(by);
        const Point r=c.across,u=c.along;
        c.across=r*cs+u*sn;c.along=u*cs-r*sn;
    }
    // Sheet 0: the flash, 4 x 2 cells, and under it the smoke, 2 x 1.
    static constexpr float edge=1/1024.f;
    static void flash(unsigned step,float (&cell)[4]){
        const float x=float(step%4)*.25f,y=float(step/4%2)*.25f;
        cell[0]=x+edge;cell[1]=y+edge;cell[2]=x+.25f-edge;cell[3]=y+.25f-edge;
    }
    static void puff(float (&cell)[4]){cell[0]=edge;cell[1]=.5f+edge;cell[2]=.5f-edge;cell[3]=1-edge;}
    // Sheet 1: 16 arcs.
    static void sheet(unsigned picture,float (&cell)[4]){
        const float x=float(picture%4)*.25f,y=float(picture/4)*.25f;
        cell[0]=x+edge;cell[1]=y+edge;cell[2]=x+.25f-edge;cell[3]=y+.25f-edge;
    }
};
} // namespace ac6
