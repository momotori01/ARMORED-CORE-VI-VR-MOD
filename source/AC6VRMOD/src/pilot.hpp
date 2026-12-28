#pragma once
#include "voice_panel.hpp"
#include "seat_home.hpp"
#include "stick_hand.hpp"
#include "pitch_hand.hpp"
#include <utility>

namespace ac6 {
// All distances in metres, in the same right/up/forward space as the cabin. The suit is made for 190 cm; every length of the
// body is times bodysize::scale(), the hands about the point that they hold.
struct Pilot {
    struct Joint {
        Vec x{1,0,0},y{0,1,0},z{0,0,1},p{};
        Vec direction(Vec v) const {return plus(plus(scale(x,v.x),scale(y,v.y)),scale(z,v.z));}
        Vec at(Vec v) const {return plus(p,direction(v));}
    };
    struct Chain {Vec middle,tip;};
    Joint bone[12]{};
    // PLT02 uses the original TECI arm fabric, including its integral gloves.
    // Slots 12/28 = palm, then three segments per digit in export order.
    static constexpr int jointCount=44;
    float fold[2]{}; // negative raises the thumb, positive closes it across the fist
    float cup[2]{};   // free palm only, 0..1. Also sent to the palm skin in cockpit.cpp.
    Vec assist[2]{}; // visual pad correction in cabin metres, never applied to the wrist
    bool assistThumb[2]{};
    bool nativeHands{};
    bool newStick{}; // the stick of stick.ac6mesh is in the hands
    bool asStored{}; // the forefinger of a free hand as the stored mesh has it, bent to the thumb: what stops the hand is worked out with that one
    float size=1;    // bodysize::scale() of the last update
    float arms=1;    // the arms of the last update, of those of 190 cm: `size`, or longer to reach the hands
    Vec shrug{};     // and how far its shoulders came along with them
    float decks[2]{};   // how far each lever's table has been slid from its stock place, metres to the right (BACKLOG 141)
    float stretch[2]{1,1}; // one arm, of `arms`: whatever is still missing to the hand
    Vec ahead[2]{};        // and its own shoulder, on top of `shrug`
    float arm(int i) const {return arms*stretch[i];}
    Vec shouldered(int i) const {return plus(shrug,ahead[i]);}
    Joint fingers[32]{};
    static Vec nativeWrist(const GlovePose& g,int i,bool newStick=false){
        const auto& h=g.basis;
        const float size=bodysize::scale();
        bool held=g.actuator[3]>0;
        if(held && newStick) return plus(h.position,scale(along(h,i?1.f:-1.f,stickhand::wrist),size));
        return plus(h.position,scale(plus(scale(h.right,(i?1.f:-1.f)*(held?.028f:.018f)),
               plus(scale(h.up,held?-.017f:-.020f),scale(h.forward,held?-.065f:-.084f))),size));
    }
    // Outward, up, forward of the hand on side s, in the cabin.
    template<class Basis> static Vec along(const Basis& h,float s,Vec v){
        return plus(scale(h.right,s*v.x),plus(scale(h.up,v.y),scale(h.forward,v.z)));
    }
    static Vec turned(Vec v,Vec turn){
        float a=norm(turn);
        if(a<1e-6f) return v;
        Vec k=scale(turn,1/a);
        float c=std::cos(a);
        return plus(plus(scale(v,c),scale(cross(k,v),std::sin(a))),scale(k,dot(k,v)*(1-c)));
    }
    // A corner keeps three weights, rounded down to 255ths, and a fourth bone that gets what is left. With three bones or fewer that is nothing but the
    // rounding, and the fourth is just any bone, mostly the pelvis or the chest. 1/255 of the way over there moved the corners about a joint of a finger
    // by some millimetres and left those of one bone where they belong: a step across the finger (BACKLOG 189). It belongs to the main bone, the first one.
    static unsigned ownBones(unsigned bones,unsigned weights){
        const int left=255-int(weights&255u)-int(weights>>8&255u)-int(weights>>16&255u);
        return left>0 && left<=2?(bones&0x3ffffu)|(bones&63u)<<18:bones;
    }
    // The forefinger of the stored mesh is bent sideways: seen from the back of the hand it goes 3 degrees away from the thumb at its middle joint
    // and 14 towards it at the last one (BACKLOG 189, by the outline of the finger). So its three bones carry it turned back about the back of the
    // hand, each by its own angle, and its joints are those of the straight finger. Then it is at right angles to the axis of its joints, and stays
    // in one plane however it bends. For the right hand, in the space of the rest mesh.
    static constexpr Joint straightened[3]={
            {{.994654f,.005578f,-.103114f},{.005578f,.994181f,.107581f},{.103114f,-.107581f,.988835f},{.007443f,-.007766f,.066188f}},
            {{.995398f,.004801f,-.095704f},{.004801f,.994991f,.099850f},{.095704f,-.099850f,.990389f},{.006999f,-.007302f,.061026f}},
            {{.970867f,.030396f,-.237685f},{.030396f,.968288f,.247983f},{.237685f,-.247983f,.939154f},{.028616f,-.029856f,.164304f}}};
    static constexpr Vec straightPivots[3]={{.650710f,.004440f,-.038690f},{.679896f,-.023760f,-.034767f},{.697116f,-.040409f,-.032245f}};
    static Joint straight(const Joint& j,int k){
        const Joint& t=straightened[k];
        return {j.direction(t.x),j.direction(t.y),j.direction(t.z),j.at(t.p)};
    }
    void poseHand(int i,const GlovePose& g,Vec wrist,Vec tip){
        Joint* hand=fingers+16*i;
        cup[i]=0;
        if(!g.visible){
            // Keep the complete relaxed glove attached when tracking is lost.
            for(int k=0;k<16;++k) hand[k]=bone[3+5*i];
            return;
        }
        const auto& h=g.basis;
        float s=i?1.f:-1.f;
        bool held=g.actuator[3]>0;
        Vec out=scale(h.right,s);
        // Bind orientation is mirrored about the torso. Thumb is +Z in bind.
        auto local=[&](Vec p){
            return plus(scale(out,p.x),plus(scale(h.up,p.y),scale(h.forward,p.z)));
        };
        Joint palm{scale(local({.72194f,0,.69196f}),s*size),scale(local({.69196f,0,-.72194f}),size),scale(h.up,size)};
        palm.p=minus(tip,palm.direction(wrist));
        hand[0]=palm;
        // Phalanx pivots in the unmodified rest mesh, measured in metres.
        constexpr Vec pivots[5][3]={
            {{.65071f,.00444f,-.03869f},{.67889f,-.02271f,-.02883f},{.69542f,-.03864f,-.02308f}},
            {{.65514f,.00054f,-.06094f},{.68497f,-.03100f,-.06022f},{.70292f,-.04985f,-.05980f}},
            {{.65059f,.00153f,-.08305f},{.67555f,-.02274f,-.09070f},{.69264f,-.03951f,-.09594f}},
            {{.64090f,.00402f,-.10555f},{.65977f,-.01346f,-.11186f},{.67452f,-.02733f,-.11679f}},
            {{.58969f,.06241f,-.04714f},{.61298f,.03434f,-.01091f},{.63051f,.01298f,.00974f}}};
        const bool clasp=g.actuator[3]<0;       // round the lever PITCH LOCK (pitch_grip.hpp)
        // What is worked out for the right hand, in its own frame. The left hand is the mirror image.
        constexpr Joint flat{{.72194f,0,.69196f},{.69196f,0,-.72194f},{0,1,0}};     // the palm of a free hand
        const auto place=[&](const Joint& j){
            Joint r{scale(along(h,s,j.x),s*size),scale(along(h,s,j.y),size),scale(along(h,s,j.z),size)};
            r.p=plus(tip,scale(along(h,s,j.p),size));
            return r;
        };
        const auto fromWrist=[&](Joint j){j.p=minus({},j.direction({wrist.x*s,wrist.y,wrist.z}));return j;};
        // Rotate just one chain from its knuckle. Keep all bone lengths,
        // palm, wrist and the four other fingers exactly where they were.
        const auto guideTip=[&](){
            if(asStored || clasp || (held && (g.straight<=0 || assistThumb[i])) || !(dot(assist[i],assist[i])>1e-12f)) return;
            const int d=assistThumb[i]?4:0;
            Joint* finger=hand+1+3*d;
            Vec root=pivots[d][0],pad=d?Vec{.6513f,-.0075f,.0232f}:Vec{.7130f,-.0503f,-.0207f};
            root.x*=s;pad.x*=s;
            const Vec base=finger[0].at(root),reach=minus(finger[2].at(pad),base);
            const Vec axis=scale(cross(reach,scale(assist[i],held?g.straight:1.f)),1/std::max(.0025f,dot(reach,reach)));
            for(int k=0;k<3;++k){
                Joint& j=finger[k];
                j={turned(j.x,axis),turned(j.y,axis),turned(j.z,axis),plus(base,turned(minus(j.p,base),axis))};
            }
        };
        if(clasp || held && newStick){
            float over=std::min(1.f,g.press[0]+g.press[1]),on=1-over;
            const float amount[6]={g.actuator[0]*s*on,g.actuator[1]*on,g.actuator[3]>1?on:0.f,g.press[0],g.press[1],g.actuator[2]};
            const Joint root=fromWrist(clasp?flat:Joint{stickhand::palm[0],stickhand::palm[1],stickhand::palm[2]});
            hand[0]=place(root);
            for(int d=0;d<5;++d){
                Joint prev=root;
                for(int k=0;k<3;++k){
                    Vec turn=stickhand::turns[d][k],shift{};
                    // The stick is as thick for everybody: the fingers of a smaller hand lie further open around it, or they would
                    // be up to 9 mm inside (index to little finger, thumb; by the triangles 1.3 mm are left at 150 cm). The index goes further
                    // with the trigger for that, and stays within 2 mm of it.
                    constexpr float opens[5]={1.85f,.9f,.65f,.65f,0};
                    turn=scale(turn,1-opens[d]*(1-size)*(d?1.f:1-g.straight));
                    if(d==4) for(int m=0;m<5;++m){
                        turn=plus(turn,scale(stickhand::moves[m][k],amount[m]));
                        if(!k) shift=plus(shift,scale(stickhand::shifts[m],amount[m]));
                    }
                    if(d==4 && !k) shift=plus(shift,scale(stickhand::lift,4*over*on));
                    if(d==0) turn=plus(turn,scale(stickhand::moves[5][k],amount[5]*(1+9*(1-size))));
                    // Off the trigger with a small arc at the two last joints, as the finger of a free hand is (BACKLOG 170): the last two lose the whole
                    // of stickhand::turns, all three on the same way. The root is to the palm as that of a free hand is, too, neither to the
                    // thumb nor back (183). Where it ends, FingerPoint::further says.
                    constexpr Vec points[3]={{.030718f,.044081f,.188590f},{0,0,.799835f},{0,0,.538565f}};
                    if(d==0 && !clasp) turn=plus(turn,scale(points[k],g.straight));
                    if(clasp) turn=pitchhand::turns[d][k];
                    Joint next{prev.direction(turned({1,0,0},turn)),prev.direction(turned({0,1,0},turn)),prev.direction(turned({0,0,1},turn))};
                    const Vec pivot=d?pivots[d][k]:straightPivots[k];
                    next.p=minus(prev.at(plus(pivot,shift)),next.direction(pivot));
                    hand[1+d*3+k]=place(d?next:straight(next,k));
                    prev=next;
                }
            }
            guideTip();
            return;
        }
        // Cumulative flexion, measured around the moving lever. Only the
        // index follows trigger travel once a hand is latched.
        constexpr float gripAngles[4][3]={{.52f,1.71f,2.05f},{.68f,1.75f,2.34f},
                                         {.65f,1.63f,2.25f},{.49f,1.44f,1.87f}};
        constexpr float close[3]={.70f,1.95f,2.70f};
        // The ring and little metacarpals roll in around the central ray.
        // Keep the wrist, precision digits and stored collision pose fixed.
        if(!held && !asStored && !clasp){
            const float open=std::clamp((1-g.grip)/.85f,0.f,1.f);
            cup[i]=open*open*(3-2*open);
        }
        // 227: the first .15 of the control curve means rest, not a flat hand.
        // Cumulative radians (MCP, +PIP, +DIP). The middle knuckle bends
        // most at its base, the ring at the PIP, the little at the tip.
        // An uncovered index still uses the exact pointing seam below.
        // 228: leave a 4.5 / 3 degree arc in the pointing finger.
        // Balance it about the knuckle to keep the calibrated pad in place.
        constexpr float rest[4][3]={{-.105f,-.026460f,.025900f},{.349f,.908f,1.117f},
                                    {.367f,.995f,1.239f},{.384f,1.082f,1.361f}};
        // 227b: relative flexion of 58/80/45 degrees, 62/82/45 for
        // the little finger, accumulated for this rig (MimikakiTest).
        constexpr float fist[3]={1.012291f,2.408554f,3.193953f};
        constexpr float pinky[3]={1.082104f,2.513274f,3.298672f};
        constexpr float together[4]={.095f,.012f,-.166f,-.218f};
        constexpr float tucked[4]={0,.002f,-.207f,-.271f};
        // HandStop::place uses the stored contact hull. The purge rockers
        // and the thumb contact are calibrated to it even for a bent finger.
        for(int d=0;d<5;++d){
            Joint prev=palm;
            if(cup[i]>0 && (d==2 || d==3)){
                // Continue the skin arch at the two mobile knuckles.
                const float u=std::clamp((-pivots[d][0].z-.059f)/.049f,0.f,1.f);
                prev.p=minus(prev.p,scale(out,.005f*u*u*(3-2*u)*size*cup[i]));
            }
            float t=std::clamp(((d==0?g.index:g.grip)-.15f)/.85f,0.f,1.f);
            if(d==0 && !held && !asStored){
                // Bent first and turned to the thumb as a whole then: with the turn first it went round a cone, off to the side.
                // The native glove bends more sharply than the two-joint
                // collision finger. Match its pad around light contact.
                t-=.36f*t*(1-t);
                constexpr float tilt=.1030f;
                const float u=std::cos(tilt),v=std::sin(tilt);
                Joint last=fromWrist(flat);
                for(int k=0;k<3;++k){
                    const float bend=fist[k]*t+rest[0][k]*(1-t),c=std::cos(bend),b=std::sin(bend);
                    const auto turn=[&](Vec a){
                        const Vec q=flat.direction(a);
                        const float z=q.x*b+q.z*c;
                        return Vec{q.x*c-q.z*b,q.y*u+z*v,z*u-q.y*v};
                    };
                    Joint next{turn({1,0,0}),turn({0,1,0}),turn({0,0,1})};
                    next.p=minus(last.at(straightPivots[k]),next.direction(straightPivots[k]));
                    hand[1+k]=place(straight(next,k));
                    last=next;
                }
                continue;
            }
            for(int k=0;k<3;++k){
                Vec pivot=pivots[d][k];
                pivot.x*=s;
                float bend,tilt;
                if(d==4){
                    bend=(held?.68f-.004f*g.actuator[0]*s-.025f*g.actuator[1]-
                          (g.actuator[3]>1?.025f:0.f):.20f+.20f*t)+.028f*k;
                    tilt=held?.10f-.055f*g.actuator[1]+(g.actuator[3]>1?.012f:0.f):.24f-.01f*t;
                    if(!held && !asStored){
                        // Bring the thumb across the outside of the folded
                        // fingers. Oppose at the base first, then curl the tip.
                        constexpr float across[3]={.60f,.74f,.90f},over[3]={.31f,.95f,1.43f};
                        // Release toward a lightly flexed resting thumb. The
                        // distal joint turns back toward the fingers.
                        constexpr float lift[3]={.19f,.295f,.43f};
                        constexpr float up[3]={-.060f,.045f,.175f};
                        const float amount=std::abs(fold[i]);
                        bend+=((fold[i]<0?lift[k]:across[k])-bend)*amount;
                        tilt+=((fold[i]<0?up[k]:over[k])-tilt)*amount;
                    }
                }else if(held || asStored){
                    bend=held?gripAngles[d][k]+(d==0?.115f*g.actuator[2]:0.f):close[k]*t-.06f*(1-t);
                    tilt=held?(d==0?.27f:d==1?.03f:d==2?-.14f:-.20f):(d==0?.095f:0.f);
                }else{
                    bend=(d==3?pinky[k]:fist[k])*t+rest[d][k]*(1-t);
                    tilt=together[d]+(tucked[d]-together[d])*t;
                }
                float c=std::cos(bend),b=std::sin(bend),u=std::cos(tilt),v=std::sin(tilt);
                auto turn=[&](Vec axis){
                    Vec q=palm.direction(axis);
                    float x=dot(q,out),y=dot(q,h.up),z=dot(q,h.forward);
                    float yy=y*u-z*v,zz=z*u+y*v;
                    return local({x*c-zz*b,yy,x*b+zz*c});
                };
                Joint next{turn({1,0,0}),turn({0,1,0}),turn({0,0,1})};
                next.p=minus(prev.at(pivot),next.direction(pivot));
                hand[1+d*3+k]=prev=next;
            }
        }
        guideTip();
    }
    void fullPalette(float* dest) const {
        palette(dest);
        dest+=12*12;
        for(auto& m:fingers){
            float rows[12]={m.x.x,m.y.x,m.z.x,m.p.x,m.x.y,m.y.y,m.z.y,m.p.y,m.x.z,m.y.z,m.z.z,m.p.z};
            for(float v:rows) *dest++=v;
        }
    }
    static float norm(Vec v){return std::sqrt(dot(v,v));}
    static Vec unit(Vec v,Vec fallback){
        float d=norm(v);
        return d>1e-6f?scale(v,1.f/d):fallback;
    }
    static Chain solve(Vec root,Vec goal,Vec pole,float a,float b){
        Vec delta=minus(goal,root);
        Vec axis=unit(delta,{0,0,1});
        float d=std::clamp(norm(delta),std::abs(a-b)+.001f,a+b-.001f);
        Vec hint=std::abs(axis.y)<.9f?Vec{0,1,0}:Vec{0,0,1};
        Vec side=unit(cross(axis,pole),unit(cross(axis,hint),{1,0,0}));
        Vec bend=cross(side,axis);
        float run=(a*a-b*b+d*d)/(2*d);
        float height=std::sqrt(std::max(0.f,a*a-run*run));
        return {plus(root,plus(scale(axis,run),scale(bend,height))),plus(root,scale(axis,d))};
    }
    // The shortest way from the second line to the first, both from end to end.
    static Vec between(Vec p,Vec p1,Vec q,Vec q1){
        const Vec u=minus(p1,p),v=minus(q1,q),w=minus(p,q);
        const float a=std::max(1e-8f,dot(u,u)),b=dot(u,v),e=std::max(1e-8f,dot(v,v)),c=dot(u,w),f=dot(v,w),d=a*e-b*b;
        float s=d>1e-9f?std::clamp((b*f-c*e)/d,0.f,1.f):0.f;
        const float t=std::clamp((b*s+f)/e,0.f,1.f);
        s=std::clamp((b*t-c)/a,0.f,1.f);
        return minus(plus(p,scale(u,s)),plus(q,scale(v,t)));
    }
    // Where the elbow goes for a free hand that is past the stick of its side: up and outwards about the line from the shoulder to
    // the wrist, as far as the forearm needs to go over the stick and not through it, at most 60 degrees. Each step goes by what is
    // still in the way, so an even movement of the hand gives an even one of the elbow. A hand at the stick or on this side of it
    // changes nothing, and nor does a forearm between the stick and the wall: it would come nearer.
    static Vec overStick(int i,const GlovePose& g,Vec socket,Vec goal,Vec pole,float a,float b,float size,float deck=0){
        if(!g.visible || g.actuator[3]!=0) return pole;
        const float s=i?1.f:-1.f;
        const float off=std::min(std::clamp((norm(minus(g.basis.position,plus(grips[i],{deck,0,0})))-.07f)/.07f,0.f,1.f),std::clamp((goal.z-.06f)/.08f,0.f,1.f));
        if(!(off>0)) return pole;
        const Vec foot{deck+s*.361f,.540f,.135f},head{deck+s*.375f,.710f,.150f};
        const Vec line=unit(minus(goal,socket),{0,0,1}),up=unit(minus(pole,scale(line,dot(pole,line))),{0,1,0}),out=scale(cross(line,up),-s);
        const float room=.055f+.045f*size;
        const auto turned=[&](float t){return plus(scale(up,std::cos(t)),scale(out,std::sin(t)));};
        float t=0,inner=0;
        for(int k=0;k<8;++k){
            const Chain arm=solve(socket,goal,turned(t),a,b);
            const Vec gap=between(arm.middle,arm.tip,foot,head);
            if(!k) inner=std::clamp((.070f-s*gap.x)/.050f,0.f,1.f);
            t+=.131f*std::clamp((room-norm(gap))/.03f,0.f,1.f);
        }
        return turned(t*off*off*(3-2*off)*inner*inner*(3-2*inner));
    }
    // `wide`: the scale across the bone. Along it, it is as long as the way from `to` to `tip`.
    static Joint segment(Vec start,Vec end,Vec to,Vec tip,float wide=1){
        Vec src=minus(end,start),dst=minus(tip,to);
        Vec a=unit(src,{0,1,0}),b=unit(dst,a);
        Vec spin=cross(a,b);
        float cosAngle=std::clamp(dot(a,b),-1.f,1.f);
        Vec fallback=std::abs(a.x)<.8f?Vec{1,0,0}:Vec{0,0,1};
        Vec k=unit(spin,unit(cross(a,fallback),{0,0,1}));
        float sine=norm(spin);
        float ratio=norm(dst)/norm(src);
        auto turn=[&](Vec v){
            Vec rotated=plus(plus(scale(v,cosAngle),scale(cross(k,v),sine)),scale(k,dot(k,v)*(1-cosAngle)));
            return plus(scale(rotated,wide),scale(b,dot(a,v)*(ratio-wide)));
        };
        Joint result{turn({1,0,0}),turn({0,1,0}),turn({0,0,1})};
        result.p=minus(to,result.direction(start));
        return result;
    }
    static Vec cuff(const GlovePose& glove,int i){
        auto& h=glove.basis;
        // The closed glove's liner is about 105 mm behind the palm. Its
        // wrist target must also account for the 42 mm of bone beyond the
        // sleeve ring. Free pointing already offsets that ring in solve().
        bool held=glove.actuator[3]>0;
        float side=held?.010f:.030f;
        return plus(h.position,scale(plus(scale(h.right,i?side:-side),scale(h.forward,held?-.048f:-.087f)),bodysize::scale()));
    }
    // The soles stay on the pedals: a smaller foot has its ankle nearer to the plate, a large one clears the panel beside it.
    // `slide`: Seated::pedals.
    static Vec ankle(int i,float slide=0,float size=1){
        const float less=.122f*(1-size),x=.19f-.14f*std::max(0.f,size-.9f);
        return {i?x:-x,.162f-.634f*less,.652f+.77333f*less+slide};
    }
    // What fits itself to a pilot of this size with the eyes at `home` (SeatTravel).
    struct Seated {
        Vec seat;       // the shift of the seat from its stock place: under the eyes as deep as this pilot sits tall, and so far
                        // behind them that the headrest is where the head is when the back is upright
        Vec hips;       // the middle of the hips over its cushion
        float pedals;   // how far the pedals stand ahead of their stock place, on their rails. Never ahead of it
        float folded;   // 0..1: they would have to be ahead of it. The knees fold, the hips and the seat give way to the back
        float up;       // the hips are this much higher than the cushion asks for: they do not go into the floor
    };
    static constexpr float pedalBack=-.46f,tuck=.12f;
    static Seated seated(Vec home,float size){
        Seated r{};
        r.seat=plus(home,{0,.745f-.878f*size,-.12f});
        r.hips=plus(r.seat,{0,.285f+.177f*size,-.210f});
        r.up=std::max(0.f,.222f-r.hips.y);
        r.hips.y+=r.up;
        // The pedals come to the feet: these legs reach them from here with a little bend.
        const Vec foot=ankle(1,0,size);
        const float leg=.93f*.926f*size,y=foot.y-(r.hips.y-.059385f*size),x=foot.x-.114288f*size;
        const float slide=r.hips.z+std::sqrt(std::max(.1f,leg*leg-x*x-y*y))-foot.z;
        r.pedals=std::clamp(slide,pedalBack,0.f);
        const float back=std::clamp(.7f*slide,0.f,tuck);
        r.folded=back/tuck;
        r.seat.z-=back;
        r.hips.z-=back;
        return r;
    }
    // A limb that is a little too short for its place grows by up to `most` before the body has to move.
    static float give(float want,float have,float most){return std::clamp(want/have,1.f,most);}
    static constexpr float armGive=1.18f,legGive=1.07f,shoulderGive=.07f; // the arms: as long as those of 190 cm, and this much more
    // How far a side deck may come in while the legs are drawn (BACKLOG 148). Up to there the knees make room, at every place of the
    // seat. The legs of 190 cm meet each other before that.
    static constexpr float deckRoom(float size){return size>.97f?.080f:.100f;}
    // How far the slab of the deck on side `s` (deck_mesh.hpp) could be in until it meets this leg: balls along the bones, as thick as
    // the suit is there. Against the mesh of the suit that is 4 mm careful in the middle of all places, and 11 mm hopeful at the worst.
    static float legRoom(float s,Vec root,Vec knee,Vec foot,float size){
        constexpr float low=.480f,high=.5094f,rear=-.0212f,front=.3549f,edge=.3024f;
        struct Limb{Vec from,to;float wide[3],tall;};
        const Limb limbs[]={{root,knee,{.0846f,.1048f,.0797f},.8188f},{knee,foot,{.0750f,.0991f,.0411f},1.1649f}};
        float room=9;
        for(const auto& l:limbs) for(int k=0;k<16;++k){
            const float t=k/15.f;
            const Vec p=plus(l.from,scale(minus(l.to,l.from),t));
            const float r=size*(l.wide[0]*(1-t)*(1-2*t)+l.wide[1]*4*t*(1-t)+l.wide[2]*t*(2*t-1));
            const float dy=std::max({0.f,low-p.y,p.y-high})/l.tall,dz=std::max({0.f,rear-p.z,p.z-front}),w=r*r-dy*dy-dz*dz;
            if(w<=0) continue;
            // Its front corner is cut off.
            const float z=std::clamp(p.z,rear,front),cut=.634f*std::clamp(z-.3134f,0.f,.0399f)+2.375f*std::max(0.f,z-.3533f);
            room=std::min(room,edge+cut-s*p.x-std::sqrt(w));
        }
        return room;
    }
    // The pole of the leg on side `i` with its knee gone in by `turn`, about the line from the hip to the sole; both ends stay.
    static Vec kneeIn(int i,float turn,Vec root,Vec sole,Vec pole){
        if(!(turn>0)) return pole;
        const Vec line=unit(minus(sole,root),{0,0,1}),up=unit(minus(pole,scale(line,dot(pole,line))),{0,1,0});
        Vec inwards=cross(line,up);
        if((i?1.f:-1.f)*inwards.x>0) inwards=scale(inwards,-1);
        return plus(scale(up,std::cos(turn)),scale(inwards,std::sin(turn)));
    }
    static float legStretch(Vec root,Vec sole,float size){return size*give(norm(minus(sole,root)),.926f*size-.002f,legGive);}
    // Where the legs fold, the knees go up and a little apart.
    static Vec legPole(int i,const Seated& in){return {(i?.12f:-.12f)*(1-in.folded),1,0};}
    static float legRoom(int i,float turn,Vec root,Vec sole,Vec pole,float size){
        const float legs=legStretch(root,sole,size);
        const Chain leg=solve(root,sole,kneeIn(i,turn,root,sole,pole),.447f*legs,.479f*legs);
        return legRoom(i?1.f:-1.f,root,leg.middle,leg.tip,size);
    }
    // How far the knee goes in beside a deck that is `in` further in than its stock place: where the seat stands high, the thigh would
    // be in the slab. By just as much as is missing.
    static constexpr float kneeMost=.40f,kneeKeeps=.011f;
    static float besideDeck(int i,float in,Vec root,Vec sole,Vec pole,float size){
        if(!(in>0)) return 0;
        const float need=in+kneeKeeps*std::min(1.f,in/.02f);
        float turn=0;
        for(int k=0;k<10;++k){
            const float missing=need-legRoom(i,turn,root,sole,pole,size);
            if(!(missing>0)) break;
            turn=std::min(kneeMost,turn+missing/.16f);
        }
        return turn;
    }
    // The hips lean after the head by `x`, and the thigh with them. Over a deck that has come in they stop earlier: at half of what is
    // free with the knee as far in as it goes. The back bends the rest (update).
    static float hipsAside(float x,float in,Vec hips,const Seated& seat,float size){
        if(!(in>0) || x==0) return x;
        const int i=x>0;
        const Vec root=plus(hips,scale(Vec{i?.114288f:-.114288f,-.059385f,0},size));
        const float room=legRoom(i,kneeMost,root,ankle(i,seat.pedals,size),legPole(i,seat),size)-in;
        const float most=std::clamp(.5f*room,0.f,std::max(0.f,.070f-.5f*in));
        return std::clamp(x,-most,most);
    }
    static constexpr float upperArm=.277f,forearm=.306f;
    // A hand in the air (BACKLOG 138). People of one height differ by 10 cm and more in their reach, and a shoulder goes along with
    // the arm. So where the arm is all but straight the chest comes forward and the shoulder after the hand, and the arm grows by
    // the rest: the glove is where the real hand is. Beyond `farthest` from the shoulder it is no hand of someone who sits here.
    static constexpr float chestGive=.03f,shoulderOwn=.06f,bent=.93f,farthest=1.10f;
    static constexpr float sleeveEnd=.0436f; // from the wrist to the end of the sleeve
    static float tuckIn(float size,float arms){return sleeveInset*size+sleeveEnd*(arms-size);}
    // The distal sleeve ring is 38..45 mm behind the bind wrist. While
    // pointing, solve the ring centre inside the glove, not the bare wrist.
    static constexpr float sleeveInset=.042f;
    float slid[2]{};     // how far each hand has gone to the right with a side deck (deck_slide.hpp)
    static float pointing(const GlovePose& glove,int i){
        if(!glove.visible || glove.actuator[3]!=0) return 0;
        // Thumb presses can be made with the index curled.
        Vec thumb=AuxSwitches::thumbtip(glove,i);
        float gap=.12f*.12f;
        for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k){
            Vec d=minus(thumb,AuxSwitches::buttons[k]);
            gap=std::min(gap,dot(d,d));
        }
        float u=std::clamp((.12f-std::sqrt(gap))/.06f,0.f,1.f);
        float assist=u*u*(3-2*u);
        // The COM toggle and volume knob take either digit. Cover the full
        // horizontal drag and lift away, independent of switch state.
        Vec toggle=VoicePanel{}.tip();
        auto radioDistance=[&](Vec p){
            Vec a=minus(p,toggle),b=minus(p,VoicePanel::knob);
            return std::min(dot(a,a),dot(b,b));
        };
        auto fade=[](float d2){
            float t=std::clamp((.22f-std::sqrt(d2))/.13f,0.f,1.f);
            return t*t*(3-2*t);
        };
        assist=std::max(assist,fade(radioDistance(thumb)));
        if(glove.index>=.5f) return assist;
        Vec tip=Ignition::fingertip(glove,i);
        float nearest=radioDistance(tip);
        auto measure=[&](Vec cap){
            Vec d=minus(tip,cap);
            nearest=std::min(nearest,dot(d,d));
        };
        for(Vec cap:Ignition::buttons) measure(cap);
        for(Vec cap:AuxSwitches::buttons) measure(cap);
        for(Vec cap:AuxSwitches::keyFace) measure(cap);
        // Fade before capture and after release, independently of the switch
        // latch. A long hold or a pause pulse must not change the arm pose.
        return std::max(assist,fade(nearest)*std::clamp((.5f-glove.index)/.15f,0.f,1.f));
    }
    // Find the smallest shared shoulder displacement that keeps both fixed
    // handles within reach. Each cuff defines a ball in displacement space.
    static Vec gripLean(Vec a,Vec b,float size=1){
        const float reach=(upperArm+forearm)*size-.001f;
        if(dot(a,a)<dot(b,b)) std::swap(a,b);
        float d=norm(a);
        if(d<=reach) return {};
        Vec shift=scale(a,(d-reach)/d);
        if(norm(minus(b,shift))<=reach+1e-6f) return shift;
        // Both arms constrain the solution. The intersection circle lies
        // halfway between the centres, perpendicular to the line joining them.
        Vec centre=scale(plus(a,b),.5f),half=scale(minus(a,b),.5f);
        Vec normal=unit(half,{1,0,0});
        Vec radial=minus(centre,scale(normal,dot(centre,normal)));
        float radius=std::sqrt(std::max(0.f,reach*reach-dot(half,half)));
        return minus(centre,scale(unit(radial,{0,0,0}),radius));
    }
    // Input tests use the separate glove seam. PLT02's distal index pad
    // has a different contour. Limit its depth on the two stock scan caps
    // without moving the tracked input, changing either latch or scaling bones.
    float scanFit(int i,const GlovePose& g,float& contact) const {
        if(!nativeHands || !g.visible || g.actuator[3]!=0 || g.index>=.5f) return 0;
        Vec d=minus(Ignition::fingertip(g,i),ScanPanel::upper);
        float z=dot(d,ScanPanel::push);
        Vec row{0,.74172f,.67070f};
        float y=dot(d,row),pitch=dot(minus(ScanPanel::upper,ScanPanel::lower),row);
        float margin=std::max(std::abs(d.x),std::min(std::abs(y),std::abs(y+pitch)));
        float nearKey=std::clamp((.095f-std::max(margin,std::abs(z)))/.060f,0.f,1.f)
                     *std::clamp((.5f-g.index)/.15f,0.f,1.f);
        contact=nearKey*std::clamp((.024f-margin)/.014f,0.f,1.f);
        return nearKey;
    }
    // Seated, with both hips against the cushion. Little shoulder movement
    // for a glance; share a sustained look over the shoulder with the trunk.
    // Keep the chosen side across the rear seam and when looking vertically.
    XrTime chestTime{};
    float chestYaw{};
    int rearSide{};
    float turnChest(Vec gaze,XrTime now){
        constexpr float rad=.01745329252f;
        float dt=chestTime && now>=chestTime?float(now-chestTime)*1e-9f:-1.f;
        chestTime=now;
        bool cut=dt<0 || dt>.30f;
        if(cut && now) rearSide=0;
        if(gaze.x*gaze.x+gaze.z*gaze.z<.018f) return chestYaw;
        float a=std::atan2(gaze.x,gaze.z)/rad;
        if(std::abs(a)<151) rearSide=0;
        if(std::abs(a)>166 && !rearSide)
            rearSide=(std::abs(a)>177 && std::abs(chestYaw)>5*rad?chestYaw:a)<0?-1:1;
        float d=std::abs(a),t=std::clamp((d-12)/136.f,0.f,1.f);
        float goal=(rearSide?float(rearSide):(a<0?-1.f:1.f))*rad*26*t*t*(3-2*t);
        if(cut || !now) chestYaw=goal;
        else chestYaw+=std::clamp((goal-chestYaw)*(1-std::exp(-dt/.085f)),-dt*1.85f,dt*1.85f);
        return chestYaw;
    }
    // Roll only. Transport the palm's transverse axis onto the forearm
    // before measuring twist so a wrist bend cannot pull the elbow around.
    float sleeve[2]{};
    bool trackedRoll[2]{};
    static Vec wristBind(int i){return {i?.586532f:-.586532f,.065954f,-.074236f};}
    static Vec foreAxis(int i){
        return unit(minus(wristBind(i),{i?.378035f:-.378035f,.283092f,-.084452f}),{0,0,1});
    }
    void followRoll(int i,bool visible){
        float& angle=sleeve[i];
        if(!visible || !nativeHands){angle=0;trackedRoll[i]=false;return;}
        const auto& arm=bone[3+5*i];
        const auto& palm=fingers[16*i];
        Vec axis=foreAxis(i),guide=unit(cross(axis,{0,0,1}),{1,0,0});
        Vec along=unit(arm.direction(axis),axis),hand=unit(palm.direction(axis),along);
        if(dot(hand,along)<-.996f) return;
        auto swing=segment({},hand,{},along);
        Vec a=unit(arm.direction(guide),guide),b=unit(swing.direction(palm.direction(guide)),a);
        float roll=std::atan2(dot(along,cross(a,b)),dot(a,b));
        // Opposite sides of +/-pi describe neighbouring rolls. Unwrap them
        // before distributing roll along the sleeve. Rebase on reacquisition.
        if(trackedRoll[i]) roll=angle+std::remainder(roll-angle,6.283185307f);
        angle=roll;
        trackedRoll[i]=true;
    }
    Joint turnedCuff(int i) const {
        const Joint& arm=bone[3+5*i];
        Vec wrist=wristBind(i),axis=scale(unit(arm.direction(foreAxis(i)),{}),sleeve[i]);
        Joint c{turned(arm.x,axis),turned(arm.y,axis),turned(arm.z,axis)};
        c.p=minus(arm.at(wrist),c.direction(wrist));
        return c;
    }
    // `upright`: as if he and the cabin were both upright, for the arms of the AC (armtrace::Trace).
    void update(const Pair& pair,const GlovePose (&gloves)[2],float scanTravel=0.f,bool upright=false){
        // The hips sit in the seat and lean with it. The back bends from there to the head, wherever that is. The hands are where they are seen.
        const auto at=[&](int i){return upright?pair.upright(i):pair.eye[i].cabin;};
        const Camera l=at(0),r=at(1);
        // The head against the seat. The body is posed on the seat at its stock
        // place, then the trunk is carried along: hands and pedals stay put.
        const Vec home=pair.home;
        Vec move=minus(scale(plus(l.position,r.position),.5f),home);
        Vec gaze=unit(plus(l.forward,r.forward),{0,0,1});
        Vec up=unit(plus(l.up,r.up),{0,1,0});
        size=bodysize::scale();
        // The head turns on the neck, 10 cm under and 8.5 cm behind the eyes. A nod swings the eyes ahead and down; the chest
        // stays, and the open collar of the suit stays behind the chin (BACKLOG 115).
        move=minus(move,minus(plus(scale(up,.10f),scale(gaze,.085f)),{0,.10f,.085f}));
        // Under a view that is kept level (PITCH LOCK) the cabin leans and the head does not: to the seat he bows, though he looks straight ahead. His neck goes back
        // and to the side with that. What it would go up is left out, or he rose from the cushion whenever the AC looks up.
        if(!upright && pair.tilted()) move.y-=std::max(0.f,.10f-rotate(pair.tilt,{0,.10f,-.085f}).y);
        // Rising, the back straightens over the first few centimetres, then
        // the hips leave the cushion and follow, a little ahead as well, so
        // that the neck does not grow longer.
        const float rise=std::max(0.f,move.y);
        const float lift=.85f*rise*rise/(rise+.035f),slide=.15f*lift;
        const Seated in=seated(home,size);
        Vec hip=plus({0,lift,.12f*move.z+slide},in.hips);
        const float hipsLean=.18f*move.x,aside=hipsAside(hipsLean,move.x>0?-decks[1]:decks[0],hip,in,size);
        hip.x+=aside;
        // Keep the independent AC arm trace and the stored collision pose unchanged.
        float yaw=upright || asStored?.23f*std::atan2(gaze.x,std::max(.3f,gaze.z)):turnChest(gaze,pair.time);
        Vec lateral{std::cos(yaw),0,-std::sin(yaw)};
        // From the hips to the neck: 7 degrees back at rest, as one sits upright against a seat. The head goes where it likes in
        // the cabin (BACKLOG 113), so a way that is longer than the back takes the hips along, and one that is shorter folds it.
        constexpr float spine=.509f;
        const Vec way{.70f*move.x+.045f*up.x+(hipsLean-aside),.5052f*size-in.up+(move.y>0?.36f:.90f)*move.y,
                      -.0620f*size+tuck*in.folded+.79f*move.z-slide};
        const float longer=norm(way)-spine*size;
        Vec axis=unit(way,{0,1,0});
        hip=plus(hip,scale(axis,std::max(0.f,longer-.100f)));
        hip.y-=std::max(0.f,-move.y-.25f);
        bone[0]={{size,0,0},{0,size,0},{0,0,size},hip};
        Vec front=unit(cross(lateral,axis),{0,0,1});
        // The suit includes a tall collar. Fit the trunk between the cushion
        // and the neck, keeping the viewer's eyes above the open collar.
        // A straightening back is up to 2.6 cm longer at the neck.
        float height=.92f*size*std::clamp(1+longer/(spine*size),.65f,1.f)+.060f*rise/(rise+.050f);
        bone[1]={scale(cross(axis,front),size),scale(axis,height),scale(front,.88f*size),hip};
        constexpr Vec shoulders[2]={{-.202785f,.476719f,-.049944f},{.202785f,.476719f,-.049944f}};
        const Vec on[2]={ankle(0,in.pedals,size),ankle(1,in.pedals,size)};
        Vec goals[2],targets[2]{},single[2]{};
        float point[2]{},weight[2]{},contact[2]{};
        int held=-1;
        for(int i=0;i<2;++i){
            goals[i]=gloves[i].visible?(nativeHands?nativeWrist(gloves[i],i,newStick):cuff(gloves[i],i)):
                     plus(in.hips,{(i?.271f:-.271f)*size,.046f*size,.138f*size});
            GlovePose stock=gloves[i];      // its place among the switches of the stock cabin
            stock.basis.position.x-=slid[i];
            point[i]=pointing(stock,i);
            float scanReach=scanFit(i,gloves[i],contact[i]);
            weight[i]=gloves[i].visible && gloves[i].actuator[3]!=0?1.f:point[i];
            if(!weight[i]) continue;
            if(!point[i]) held=i;
            Vec d=minus(goals[i],bone[1].at(shoulders[i]));
            // Allow 6 mm of elbow bend before lockout. Bound the additional
            // lean for a hand pointing across the cabin at the opposite panel.
            targets[i]=single[i]=d;
            if(point[i]>0){
                float distance=norm(d)+(nativeHands?0.f:sleeveInset*size)+.006f;
                Vec axis=unit(d,{});
                targets[i]=single[i]=scale(axis,std::min(.732f,distance));
                // Only the free left reach benefits from an extra 55 mm
                // of shoulder motion. Keep both-hand and lever limits intact.
                if(i==0 && scanReach>0) single[i]=scale(axis,std::min(.732f+.055f*scanReach,distance));
            }
        }
        // The hands are where the real ones are, whatever this body measures. So first the arms grow as far as they have to, then
        // the shoulders come along, and only the rest of the way takes the chest: that brings the open collar under the eyes
        // (BACKLOG 115). A hand that comes near a switch counts as far as it is there (`weight`).
        arms=size;
        for(int i=0;i<2;++i) if(weight[i]>0)
        {
            // (A longer forearm has its sleeve further from the wrist, and reaches that much further into the glove: tuckIn.)
            const float cuffs=nativeHands?0.f:sleeveEnd*point[i];
            arms=std::max(arms,size*(1+weight[i]*(give(norm(single[i])+.006f-cuffs*size,(upperArm+forearm-cuffs)*size,armGive/size)-1)));
        }
        if(!nativeHands) for(int i=0;i<2;++i) if(point[i]>0){
            const Vec more=scale(unit(single[i],{}),sleeveEnd*(arms-size)*point[i]);
            targets[i]=plus(targets[i],more);
            single[i]=plus(single[i],more);
        }
        shrug={};
        // Blend the one- and two-hand solutions continuously. A latched
        // lever has unit weight throughout the other hand's approach.
        if(weight[0] || weight[1]){
            Vec shift{};
            for(int i=0;i<2;++i){
                float w=weight[i]*(1-weight[1-i]);
                if(w>0) shift=plus(shift,scale(gripLean(single[i],single[i],arms),w));
            }
            if(weight[0]*weight[1]>0){
                Vec both=gripLean(targets[0],targets[1],arms);
                if(point[0] || point[1]){
                    // Incompatible reaches (for example, crossed hands) must
                    // not displace a latched wrist or fold the torso sideways.
                    Vec base=held<0?Vec{}:gripLean(targets[held],targets[held],arms);
                    Vec extra=minus(both,base);
                    both=plus(base,scale(extra,.15f/std::max(.15f,norm(extra))));
                    if(held>=0){
                        Vec d=minus(targets[held],both);
                        both=plus(both,gripLean(d,d,arms));
                    }
                }
                shift=plus(shift,scale(both,weight[0]*weight[1]));
            }
            shrug=scale(shift,std::min(1.f,shoulderGive*size/std::max(1e-6f,norm(shift))));
            bone[1].y=plus(bone[1].y,scale(minus(shift,shrug),1.f/shoulders[0].y));
        }
        const float whole=(upperArm+forearm)*arms;
        const auto missing=[&](int i){return minus(goals[i],plus(bone[1].at(shoulders[i]),shrug));};
        const auto upTo=[](float most,float want){return most*(1-std::exp(-std::max(0.f,want)/most));};
        float lean=0;
        for(int i=0;i<2;++i) if(gloves[i].visible){
            const Vec d=missing(i);
            lean+=(1-weight[i])*upTo(chestGive,.4f*(norm(d)-bent*whole))*std::max(0.f,unit(d,{}).z);
        }
        // Not for eyes that look straight down: that would bring the open collar within 3 cm of them.
        lean=std::min(lean,chestGive)*std::clamp((gaze.y+.95f)/.25f,0.f,1.f);
        bone[1].y=plus(bone[1].y,{0,0,lean/shoulders[0].y});
        for(int i=0;i<2;++i){
            ahead[i]={};
            stretch[i]=1;
            if(!gloves[i].visible) continue;
            const float loose=1-weight[i];
            Vec d=missing(i);
            ahead[i]=scale(unit(d,{}),loose*upTo(shoulderOwn*size,norm(d)-bent*whole));
            d=minus(d,ahead[i]);
            // Straight only at the very end: a little longer already while there is still a bend.
            // (A longer forearm reaches further into the glove as well: tuckIn.)
            const float cuffs=nativeHands?0.f:point[i];
            const float want=(norm(d)+.0015f+cuffs*(sleeveInset-sleeveEnd)*size)/(upperArm+forearm-cuffs*sleeveEnd);
            const float t=want/arms-1,soft=.05f*loose;
            stretch[i]=std::clamp(1+.5f*(t+std::sqrt(t*t+soft*soft)),1.f,std::max(1.f,farthest/whole));
        }
        for(int i=0;i<2;++i){
            float s=i?1.f:-1.f;
            int j=2+i*5;
            Vec shoulder=shoulders[i],elbow{s*.378035f,.283092f,-.084452f};
            Vec wrist{s*.586532f,.065954f,-.074236f};
            Vec socket=plus(bone[1].at(shoulder),shouldered(i));
            const float upperLength=upperArm*arm(i),foreLength=forearm*arm(i);
            float inset=nativeHands?0.f:tuckIn(size,arm(i))*point[i];
            // A raised pointing hand needs room for the elbow behind it.
            float raised=point[i]*std::clamp((goals[i].y-.87f)/.20f,0.f,1.f);
            Vec pole{s*(.48f-.18f*raised),-1.f,-.35f-1.75f*raised};
            // While reaching past the inner edge of the left stick to the
            // radio, tuck the elbow in slightly. Leave the tracked hand and
            // the outer approach alone. Blend out before crossing the stick.
            if(i==0 && point[i]>0){
                Vec delta=minus(goals[i],plus(grips[0],{decks[0],0,0}));
                float inside=std::clamp(std::min(delta.x,.18f-delta.x)/.060f,0.f,1.f);
                float past=std::clamp((delta.z-.080f)/.080f,0.f,1.f);
                pole.x+=.25f*inside*past*point[i];
            }
            pole=overStick(i,gloves[i],socket,goals[i],pole,upperLength,foreLength-inset,size,decks[i]);
            Chain arm=solve(socket,goals[i],pole,upperLength,foreLength-inset);
            if(contact[i]>0){
                poseHand(i,gloves[i],wrist,arm.tip);
                Vec pad=fingers[16*i+3].at({s*.715f,-.050f,-.021f});
                // Measured PLT02 pad radius 7.4 mm, allow 0.4 mm compression.
                float depth=dot(minus(pad,ScanPanel::upper),ScanPanel::push)+.007f*size
                            -AuxSwitches::faceDepth(AuxSwitches::Scan,scanTravel);
                if(depth>0){
                    Vec back=scale(ScanPanel::push,contact[i]*std::min(depth,.018f));
                    arm=solve(socket,minus(arm.tip,back),pole,upperLength,foreLength);
                }
            }
            arm.tip=plus(arm.tip,scale(unit(minus(arm.tip,arm.middle),{}),inset));
            bone[j]=segment(shoulder,elbow,socket,arm.middle,size);
            bone[j+1]=segment(elbow,wrist,arm.middle,arm.tip,size);
            if(nativeHands) poseHand(i,gloves[i],wrist,arm.tip);
            followRoll(i,gloves[i].visible);
            Vec thigh{s*.114288f,-.059385f,0},knee{s*.140219f,-.466948f,.019598f};
            Vec foot{s*.169634f,-.888631f,-.082694f};
            Vec legRoot=bone[0].at(thigh);
            const float legs=legStretch(legRoot,on[i],size);
            const Vec stock=legPole(i,in);
            Chain leg=solve(legRoot,on[i],kneeIn(i,besideDeck(i,-s*decks[i],legRoot,on[i],stock,size),legRoot,on[i],stock),.447f*legs,.479f*legs);
            bone[j+2]=segment(thigh,knee,legRoot,leg.middle,size);
            bone[j+3]=segment(knee,foot,leg.middle,leg.tip,size);
            // Pedal plane is measured from the local cockpit mesh.
            Joint sole{{size,0,0},{0,.634f*size,-.77333f*size},{0,.77333f*size,.634f*size}};
            sole.p=minus(leg.tip,sole.direction(foot)); // on the pedal, as far as the legs go
            bone[j+4]=sole;
        }
    }
    void palette(float* dest) const {
        for(auto& m:bone){
            float rows[12]={m.x.x,m.y.x,m.z.x,m.p.x,m.x.y,m.y.y,m.z.y,m.p.y,m.x.z,m.y.z,m.z.z,m.p.z};
            for(float v:rows) *dest++=v;
        }
    }
};
}
