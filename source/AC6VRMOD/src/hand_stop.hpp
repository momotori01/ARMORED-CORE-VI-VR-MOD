#pragma once
#include "pilot.hpp"
#include "finger_feel.hpp"
#include "hand_screen.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

// The hand that is drawn stays in front of the panels, the switches, the frame of the monitor and the consoles beside the seat
// (BACKLOG 107). Nothing stops the real hand; it may end far behind a panel. The one in the picture stops on the surface and
// slides along it with the real hand. When the real hand draws back, so does it, at once and nearly as fast: that way it is the real
// hand again by and by, and it can go in anew while the real one is still behind the panel (BACKLOG 142).
// What is pushed is decided before this, by the real fingertip as far as the drawn one follows it: held().
namespace ac6 {
// The surfaces that a hand can meet, as the triangles that are drawn, in a grid.
class HandSolid {
public:
    static constexpr float reach=.026f;     // no ball of the hand is larger
    struct Hit {float distance=1e9f; Vec at{};};
    bool ready() const {return !faces.empty();}
    size_t size() const {return faces.size();}
    size_t entries() const {return lists.size();}
    void clear(){faces.clear();first.clear();lists.clear();}
    void add(Vec a,Vec b,Vec c,bool cap=false){
        const Vec lo{std::min({a.x,b.x,c.x}),std::min({a.y,b.y,c.y}),std::min({a.z,b.z,c.z})};
        const Vec hi{std::max({a.x,b.x,c.x}),std::max({a.y,b.y,c.y}),std::max({a.z,b.z,c.z})};
        if(!finite(a) || !finite(b) || !finite(c)) return;
        if(hi.x<low.x || hi.y<low.y || hi.z<low.z || lo.x>high().x || lo.y>high().y || lo.z>high().z) return;
        Vec n=cross(minus(b,a),minus(c,a));
        const float area=std::sqrt(dot(n,n));
        if(!(area>1e-9f)) return;
        n=scale(n,1/area);
        faces.push_back({a,minus(b,a),minus(c,a),n,dot(n,a),cap});
    }
    // After the last add().
    void build(){
        first.assign(size_t(nx)*ny*nz+1,0);
        lists.clear();
        for(int pass=0;pass<2;++pass){
            for(uint32_t i=0;i<faces.size();++i) cells(faces[i],[&](size_t to){
                if(!pass) ++first[to+1];
                else lists[at[to]++]=i;
            });
            if(!pass){
                for(size_t k=1;k<first.size();++k) first[k]+=first[k-1];
                lists.resize(first.back());
                at=first;
            }
        }
        at.clear();at.shrink_to_fit();
    }
    // The display of the core stops a hand as the panels do (hand_screen.hpp). It stands where it is seen: `beside`, how far out the hand
    // that asks is drawn, with the deck that it is over (SideDecks). The panels here are those of the stock cabin.
    HandScreen screen;
    float beside{};
    // The nearest surface to p that is nearer than `limit` (at most `reach`). Without the caps that go in under a finger, if so wished.
    bool nearest(Vec p,float limit,Hit& hit,bool caps=true) const {
        bool found=panel(p,limit,hit,caps);
        Hit glass;
        if(screen.nearest({p.x+beside,p.y,p.z},found?hit.distance:limit,glass.distance,glass.at)){glass.at.x-=beside;hit=glass;found=true;}
        return found;
    }
    bool panel(Vec p,float limit,Hit& hit,bool caps=true) const {
        const Vec q=scale(minus(p,low),1/cell);
        if(!(q.x>=0 && q.y>=0 && q.z>=0) || q.x>=nx || q.y>=ny || q.z>=nz || first.empty()) return false;
        const size_t here=index(int(q.x),int(q.y),int(q.z));
        bool found=false;
        float best=limit;
        for(uint32_t k=first[here];k<first[here+1];++k){
            const Face& f=faces[lists[k]];
            if(std::abs(dot(f.n,p)-f.d)>=best || (f.cap && !caps)) continue;
            const Vec on=closest(p,f);
            const Vec d=minus(p,on);
            const float r2=dot(d,d);
            if(r2<best*best){best=std::sqrt(r2);hit={best,on};found=true;}
        }
        return found;
    }
    // Does the way from a to b go through a surface? For the hand that is somewhere else than its picture.
    bool blocked(Vec a,Vec b) const {
        const Vec way=minus(b,a);
        const float length=std::sqrt(dot(way,way));
        const int steps=std::max(1,int(length/.012f));
        for(int i=0;i<=steps;++i){
            Hit hit;
            if(nearest(plus(a,scale(way,float(i)/float(steps))),.0065f,hit)) return true;
        }
        return false;
    }
private:
    static constexpr float cell=.03f;
    static constexpr int nx=50,ny=46,nz=44;
    static constexpr Vec low{-.75f,-.04f,-.35f};
    static constexpr Vec high(){return {low.x+nx*cell,low.y+ny*cell,low.z+nz*cell};}
    struct Face {Vec a,ab,ac,n; float d; bool cap;};
    std::vector<Face> faces;
    std::vector<uint32_t> first,lists,at;
    static size_t index(int x,int y,int z){return (size_t(z)*ny+y)*nx+x;}
    // Ericson, Real-Time Collision Detection 5.1.5.
    static Vec closest(Vec p,const Face& f){
        const Vec ap=minus(p,f.a);
        const float d1=dot(f.ab,ap),d2=dot(f.ac,ap);
        if(d1<=0 && d2<=0) return f.a;
        const Vec b=plus(f.a,f.ab),bp=minus(p,b);
        const float d3=dot(f.ab,bp),d4=dot(f.ac,bp);
        if(d3>=0 && d4<=d3) return b;
        const float vc=d1*d4-d3*d2;
        if(vc<=0 && d1>=0 && d3<=0) return plus(f.a,scale(f.ab,d1/(d1-d3)));
        const Vec c=plus(f.a,f.ac),cp=minus(p,c);
        const float d5=dot(f.ab,cp),d6=dot(f.ac,cp);
        if(d6>=0 && d5<=d6) return c;
        const float vb=d5*d2-d1*d6;
        if(vb<=0 && d2>=0 && d6<=0) return plus(f.a,scale(f.ac,d2/(d2-d6)));
        const float va=d3*d6-d5*d4;
        if(va<=0 && d4-d3>=0 && d5-d6>=0) return plus(b,scale(minus(c,b),(d4-d3)/((d4-d3)+(d5-d6))));
        const float g=1/(va+vb+vc);
        return plus(f.a,plus(scale(f.ab,vb*g),scale(f.ac,vc*g)));
    }
    template<class F> static void cells(const Face& f,F&& each){
        const Vec b=plus(f.a,f.ab),c=plus(f.a,f.ac);
        const auto range=[](float u,float v,float w,float from,int n,int& lo,int& hi){
            lo=std::max(0,int(std::floor((std::min({u,v,w})-reach-from)/cell)));
            hi=std::min(n-1,int(std::floor((std::max({u,v,w})+reach-from)/cell)));
        };
        int x0,x1,y0,y1,z0,z1;
        range(f.a.x,b.x,c.x,low.x,nx,x0,x1);range(f.a.y,b.y,c.y,low.y,ny,y0,y1);range(f.a.z,b.z,c.z,low.z,nz,z0,z1);
        constexpr float half=cell*.8661f+reach;     // a corner of the cell from its middle
        for(int z=z0;z<=z1;++z) for(int y=y0;y<=y1;++y) for(int x=x0;x<=x1;++x){
            const Vec m{low.x+(x+.5f)*cell,low.y+(y+.5f)*cell,low.z+(z+.5f)*cell};
            if(std::abs(dot(f.n,m)-f.d)>half) continue;
            const Vec d=minus(m,closest(m,f));
            if(dot(d,d)<=half*half) each(index(x,y,z));
        }
    }
};

class HandStop {
public:
    // What a finger is on, from the switches: the middle of the cap as it stands now, and the way in.
    struct Touch {bool on{}; Vec face{},push{}; bool down{};} touch[2];     // down: the button has gone in
    // How much the index finger of each hand is about to use a switch, 0..1 (SwitchNear). There the rest of the hand gives way: a hand on a
    // controller has its other fingers closed and under it, they meet the panel centimetres before the index does, and the whole hand
    // would wait there while the real finger pushes (BACKLOG 128). It turns about its fingertip instead, as a wrist is raised.
    Vec pulled[2]{};        // of the hand that comes in here: so far SwitchMagnet has moved it
    float toSwitch[2]{};
    static constexpr float mostTurn=fingerfeel::mostTurn;
    static constexpr float tau=.06f;            // back to the real hand along a surface
    static constexpr float press=.012f;         // the drawn finger goes so far ahead to be on its cap
    static constexpr float jump=.30f;           // further between two pictures: the hand was somewhere else
    static constexpr float leapt=3.0f;          // m/s: no finger goes from one button to the next so fast
    static constexpr float foundFor=.25f;       // s, at the most, that a hand which was elsewhere counts where it really is
    static constexpr float stride=.006f;        // shorter than the thinnest fingertip is thick: none gets behind a surface between two
    static constexpr int most=160;
    static constexpr float glideTime=.15f;
    static constexpr float lag=.012f,patience=.5f;  // on its way round an edge: so far behind it may hang, and so long
    static constexpr float catchUp=1.5f;        // metres a second along a surface, more than the real hand
    static constexpr float skin=.0012f;         // deeper in than this no step may end
    static constexpr float leave=.8f;           // drawing back, the picture goes so much of the way of the real hand
    static constexpr float enter=1.25f;         // and going in again so much of it: a second push needs no deeper stroke than the first
    static constexpr float sway=.003f;          // a hand in the air turns round by so much without meaning it
    static constexpr float left=.009f;          // in front of the face of a cap that is down
    static constexpr float middle=.0045f;       // of a cap: there the fingertip may be on it as it likes
    static constexpr float slip=fingerfeel::slip;   // a real finger so far beside its button has let go
    static constexpr float still=.002f;         // so far back is a hand that trembles on its button
    static constexpr float shy=.0045f;          // on one that it has not pushed yet: a hand that goes in slowly trembles as well
    static constexpr float astray_=.020f;       // so far to the side one that had left something
    static constexpr float slides=.005f;        // and so far to the side of it a hand that slides on
    static constexpr float clear_=.010f;        // the real hand is so far in front of where it was stopped
    static constexpr float ahead=.003f;         // and so far past its picture on the way out: something else holds that
    static constexpr float turning=22;          // rad/s: so fast the hand turns out of the way of what holds its finger off a panel, and faster as it goes faster
    static constexpr float fade=.30f;           // the real hand is out: what is left between the two goes in this time
    HandSolid solid;
    float outBy[2]{};           // how far out each hand is drawn (Cockpit::track, `slid`)

    // Balls that stand for the hand of the pilot's body (PLT02, right hand; bones and metres of the stored mesh).
    struct Ball {int bone; Vec at; float r; int digit;};    // digit: 0 thumb, 1 index, .. ; +8 its tip; -1 palm
    static constexpr Ball balls[]={
        {3,{.7130f,-.0503f,-.0207f},.0082f,9},{3,{.7007f,-.0415f,-.0235f},.0095f,1},{2,{.6840f,-.0247f,-.0290f},.0110f,1},
        {1,{.6690f,-.0111f,-.0317f},.0120f,1},{1,{.6578f,.0026f,-.0380f},.0130f,1},
        {6,{.7180f,-.0607f,-.0600f},.0082f,10},{6,{.7089f,-.0523f,-.0597f},.0105f,2},{5,{.6923f,-.0308f,-.0594f},.0115f,2},
        {4,{.6741f,-.0134f,-.0595f},.0125f,2},{4,{.6594f,-.0027f,-.0615f},.0130f,2},
        {9,{.7097f,-.0547f,-.0919f},.0081f,11},{9,{.6981f,-.0419f,-.0919f},.0100f,3},{8,{.6811f,-.0250f,-.0893f},.0110f,3},
        {7,{.6661f,-.0154f,-.0888f},.0115f,3},{7,{.6560f,-.0020f,-.0849f},.0130f,3},
        {12,{.6905f,-.0448f,-.1233f},.0073f,12},{12,{.6782f,-.0313f,-.1187f},.0088f,4},{11,{.6630f,-.0186f,-.1141f},.0095f,4},
        {10,{.6514f,-.0153f,-.1130f},.0087f,4},{10,{.6442f,-.0008f,-.1087f},.0120f,4},
        {15,{.6513f,-.0075f,.0232f},.0083f,8},{15,{.6367f,.0089f,.0096f},.0115f,0},{14,{.6258f,.0182f,-.0019f},.0135f,0},
        {13,{.6080f,.0205f,-.0133f},.0126f,0},{13,{.5863f,.0343f,-.0268f},.0190f,0},{13,{.6187f,.0440f,-.0080f},.0135f,0},
        {0,{.6326f,.0154f,-.0248f},.0155f,-1},{0,{.6497f,.0312f,-.0654f},.0165f,-1},{0,{.6353f,.0508f,-.0375f},.0125f,-1},
        {0,{.6055f,.0727f,-.1066f},.0129f,-1},{0,{.5801f,.0337f,-.0881f},.0230f,-1},{0,{.6250f,-.0012f,-.0910f},.0230f,-1},
        {0,{.6225f,.0656f,-.0723f},.0160f,-1},{0,{.6265f,.0388f,-.1099f},.0180f,-1},{0,{.6090f,.0764f,-.0370f},.0118f,-1}};
    static constexpr int count=int(std::size(balls));

    // Where the balls of the free hand of `g` are in the cabin, and how large. The hand is posed as the pilot's body has it.
    static void place(int i,const GlovePose& g,Vec (&at)[count],float (&r)[count]){
        Pilot hand;
        hand.nativeHands=true;
        // Drawn, the forefinger is straight (BACKLOG 189). Pointing, its end is at the same place and its middle up to 2.5 mm nearer to the thumb than
        // these balls. How a push feels was tuned with them, so they stay.
        hand.asStored=true;
        hand.size=bodysize::scale();        // as the one that is drawn: Pilot::update
        const float s=i?1.f:-1.f;
        hand.poseHand(i,g,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(g,i));
        for(int k=0;k<count;++k){
            const auto& joint=hand.fingers[16*i+balls[k].bone];
            at[k]=joint.at({balls[k].at.x*s,balls[k].at.y,balls[k].at.z});
            r[k]=balls[k].r*Pilot::norm(joint.x);
        }
    }
    void reset(){for(auto& h:hands) h={};}
    // So far the picture is from the real hand.
    Vec offset(int i) const {return hands[i].off;}
    // So far something else of the hand has kept the drawn fingertip from where the real one is, or from its cap, in the last picture.
    Vec held(int i) const {return hands[i].kept;}
    float turned(int i) const {return Pilot::norm(hands[i].lean);}
    // `aside` of a hand as SwitchMagnet is to have it. While the finger counts where it is seen, what the magnet has done comes back to it a
    // picture later, and with few of them a second it would swing from side to side: then no more than half of the way in one picture.
    Vec calm(int i,Vec aside,Vec shift,float dt) const {
        const float part=1-std::exp(-dt/.010f);         // of the way to a button, there
        if(!hands[i].leaves || !(dot(hands[i].back,hands[i].back)>0) || !(dot(aside,aside)>0) || !(part>.5f)) return aside;
        return plus(shift,scale(minus(aside,shift),.5f/part));
    }
    // Once per stereo pair, after everything that asks where the real hand is. A hand that is not free is on something it holds.
    void update(GlovePose (&poses)[2],float dt,const bool (&free)[2]){
        for(int i=0;i<2;++i){
            auto& g=poses[i];
            auto& h=hands[i];
            solid.beside=outBy[i];
            if(!solid.ready() || !g.visible || !g.basis.usable() || !free[i] || g.actuator[3]>0){
                const bool holds=g.visible && g.basis.usable();
                h={};
                if(holds){h.from=g.basis.position;h.held=true;}
                continue;
            }
            Vec real[count];
            float r[count];
            const float time=(dt>0 && dt<.25f)?dt:.0f;
            place(i,g,real,r);
            const GlovePose own=g;
            const Vec before=h.seen?h.real:g.basis.position;
            const float use=g.index<.5f?std::clamp(toSwitch[i],0.f,1.f):0.f,most=mostTurn*use;
            // Who has drawn back a little is about to push again: the hand stays as it is turned till the real one is out.
            Vec lean=scale(h.lean,(h.leaves || h.mine && !h.on || touch[i].on && !h.down && dot(h.back,h.back)>0) && h.loose<=0?1.f:std::exp(-time/(use>0?fingerfeel::turnBack:.06f)));
            if(const float now=Pilot::norm(lean);now>most) lean=scale(lean,std::max(most,now-6*time)/now);
            const Vec tip=real[0];
            const float turns=touch[i].on?most:std::min(most,std::max(Pilot::norm(h.lean),Pilot::norm(lean))+turning*time+25*Pilot::norm(minus(g.basis.position,before)));
            Hand best;              // the turn with which the least pushes it aside
            GlovePose bestShown;
            float least=-1;
            for(int round=0;;++round){
                const float angle=Pilot::norm(lean);
                GlovePose shown=g;
                Hand next=h;
                if(angle>1e-4f){
                    shown=about(g,tip,lean);
                    place(i,shown,real,r);
                }
                step(i,next,g,real,r,time,use>.5f && (!h.stopped || touch[i].on || h.mine && !h.leaves));
                next.lean=angle>1e-4f?lean:Vec{};
                // What holds the fingertip off, and where.
                int by=-1;
                next.kept=keptOff(i,next,real,r,by);
                const float far_=Pilot::norm(next.kept);
                // Not every turn helps: with a finger that lies on the panel itself, as under a tab, it is the worse the further it turns.
                const float shoved=Pilot::norm(next.shove);
                // And one that keeps the finger off the button that it is to push is the last choice.
                const float cost=shoved+(touch[i].on && !h.down && !h.leaves && far_>fingerfeel::keptOff?1.f:0.f);
                if(least<0 || cost<least-.0005f){best=next;bestShown=shown;least=cost;}
                // It turns back as soon as there is room, and not into what it lies on or has just left.
                if(!round && (next.leaves || h.leaves || touch[i].on) && next.stopped && angle<Pilot::norm(h.lean)-1e-4f){lean=h.lean;continue;}
                // On its way from one switch to the next, and the others meet what is there: that is something new, and the hand turns for it.
                const bool caught=next.leaves && !next.mine && next.stopped && shoved>ahead && dot(next.shove,next.out)<.7f*shoved
                    && dot(minus(own.basis.position,before),next.shove)<0;
                if(round<3 && (!next.leaves || next.mine || caught) && far_>.0008f && by>=0 && angle<turns-.001f){
                    const Vec away=caught?scale(next.shove,1/shoved):scale(next.kept,1/far_),arm=minus(next.at[by],next.at[0]);
                    const Vec side=cross(arm,away);
                    const float width=Pilot::norm(side);        // of the arm, across the way out
                    if(width>.012f){
                        lean=plus(lean,scale(side,std::min(.30f,far_/width)/width));
                        if(const float now=Pilot::norm(lean);now>turns) lean=scale(lean,turns/now);
                        continue;
                    }
                }
                // No turn is enough: the fingers that push nothing go into the panel then, and the one that pushes is where it should be.
                if(!h.slim && !next.leaves && use>.5f && far_>fingerfeel::keptOff && !(turns<most && angle>=turns-.001f)){h.slim=true;least=-1;continue;}
                // Nor does the finger wait far from its switch for a palm that is deep in something that is no button.
                if(!h.slim && next.leaves && !next.mine && dot(next.push,next.push)<.5f && use>.5f && Pilot::norm(next.off)>.03f){h.slim=true;least=-1;continue;}
                const bool other=touch[i].on && least>=0 && cost>least+.0005f;
                if(other) place(i,bestShown,real,r);
                h=other?best:next;
                g=other?bestShown:shown;
                break;
            }
            if(h.slim && dot(h.off,h.off)<1e-6f && open(i,h.at,r)) h.slim=false;     // out again, all of it
            // Off its cap: there is where it counts. Once the button is in, it is up to the real finger when it lets go: nothing goes in twice.
            const Touch& t=touch[i];
            h.down=t.on && (h.down || t.down);
            if(h.down || (t.on?-dot(h.kept,t.push):Pilot::norm(h.kept))<fingerfeel::keptOff) h.kept={};
            else if(t.on) h.kept=scale(t.push,std::min(0.f,dot(minus(h.at[0],real[0]),t.push)));
            // Once it has left the surface it counts where it is seen, and from there it goes in again: that far the real hand is ahead of it.
            // A button that is down goes by the real finger until it comes up (PushFinger).
            // The place by which the switches go lies beside the end of a finger that comes slantwise: here it is the end that touches.
            if(h.leaves){
                const float slant=std::clamp(dot(minus(real[0],Ignition::fingertip(own,i)),h.out)-r[0],-.012f,0.f);
                // Where another part of the hand has caught on something, the finger is not on what it is to push.
                // And it is shown nearer to the middle of its button than it is (SwitchMagnet): there it counts, too.
                h.back=h.tip?plus(plus(h.off,minus(pulled[i],scale(h.out,dot(pulled[i],h.out)))),scale(h.out,slant*std::min(1.f,Pilot::norm(h.off)/.010f))):Vec{};
                h.into=h.furthest=0;h.by=h.out;
            }
            else if(h.down || dot(h.off,h.off)<1e-8f || dot(h.out,h.by)<.7f) h.back={};     // it lies on something else now
            else if(dot(h.back,h.back)>0){
                // On the cap again, and in with it as fast as it came. Only what is new counts: a finger that trembles on it does not sink in.
                h.into-=dot(minus(own.basis.position,before),h.out);
                if(h.into>h.furthest){
                    h.back=minus(h.back,scale(h.out,std::min((enter-1)*(h.into-h.furthest),std::max(0.f,dot(h.back,h.out)))));
                    h.furthest=h.into;
                }
                // And never further from the real one than the finger is seen, in front of it as beside it.
                const float in=dot(h.back,h.out),most_=std::max(0.f,dot(h.off,h.out));
                const Vec across=minus(h.back,scale(h.out,in));
                const float is=Pilot::norm(across),seen=Pilot::norm(pulled[i])+Pilot::norm(minus(h.off,scale(h.out,dot(h.off,h.out))));
                const float least=t.on?in:std::min(0.f,dot(h.off,h.out));      // nor ahead of it by more, once it is off the button
                h.back=plus(scale(h.out,std::clamp(in,std::min(least,most_),most_)),is>seen?scale(across,seen/is):across);
            }
            // What is held down for a time does not come up by itself (fingerfeel::keeps): it does when the finger is seen to have left it.
            if(h.down && h.leaves && dot(minus(t.face,h.at[0]),t.push)-r[0]>left) h.down=false;
            if(!h.down && dot(h.back,h.back)>0) h.kept=h.back;
            // Its picture goes to the surface from in front of it. The real finger has done nothing of the kind, and it counts where it is until it
            // has been out: else a hand that is not seen for one picture, on a button, would push that again.
            if(h.blind || h.found>0) h.kept={};
            g.basis.position=plus(g.basis.position,h.off);
        }
    }
    // The hand turned about a place, `turn` = the axis by the angle.
    static GlovePose about(GlovePose g,Vec at,Vec turn){
        const float a=Pilot::norm(turn);
        if(a<1e-6f) return g;
        const Vec k=scale(turn,1/a);
        const float c=std::cos(a),s=std::sin(a);
        const auto go=[&](Vec v){return plus(plus(scale(v,c),scale(cross(k,v),s)),scale(k,dot(k,v)*(1-c)));};
        g.basis={go(g.basis.right),go(g.basis.up),go(g.basis.forward),plus(at,go(minus(g.basis.position,at)))};
        return g;
    }
private:
    struct Hand {
        Vec lean{},kept{};      // turned() and held()
        bool down{};            // the button that it is on has gone in
        bool slim{};            // nothing but the index finger is stopped
        bool seen{},held{};
        bool blind{};           // it has turned up with its finger in something: out of nowhere, or off a lever
        float found{};          // s: it was elsewhere a moment ago, and the drawn one is still on its way to it
        Vec from{};             // of the hand that let go: where it was
        Vec real{};             // the real hand in the last picture
        Vec at[count]{};        // the balls as they were shown
        Vec off{};
        float astray{},glide{};
        float route{},routeTime{};  // left of the way round an edge, seconds, and all of it
        float waits{};              // on that way, held up by something
        Vec corner[4]{};            // of that way, as offsets from the real hand
        int tried{};
        Vec out{};                  // the way off the surface that stops it
        float gone{},low{},peak{};  // of the real hand along that: now, at the deepest, and as far as it counts
        float plan{};               // so far off along that it should be as it leaves
        float dip{};                // and so far it has gone in again since then
        Vec deepest{};              // where it was there
        Vec face{},push{};          // the cap that it leaves
        bool on{};                  // it is on a cap,
        Vec cap{};                  // which was here in the last picture
        bool mine{};                // and that is still the one it is about: it is on it, or a little in front of it with the real hand behind
        Vec spot{};                 // the one that it pushes, as it stood when it came to it
        Vec aim{},then{};           // so far sideways from the real hand it stays on that; and in front of it, as it leaves
        Vec place{};                // so far it is to be in this picture, on its way there
        float loose{};              // what was left when the real hand was out
        bool leaves{};              // it has drawn back since the surface stopped it
        bool stopped{};             // a surface holds it up in this picture
        Vec shove{};                // by so much
        bool tip{};                 // and it is the finger that lies on it, not another part of the hand
        Vec back{};                 // so far it was from the real hand as it last left one
        Vec by{};                   // along this
        float into{},furthest{};    // on one again: so far the real hand has gone in since then, now and at the most
    } hands[2];
    // From where it should be to where the drawn end of the index finger is, when another part of the hand lies on something and the finger
    // itself on nothing. `by`: the ball that lies deepest on it.
    Vec keptOff(int i,const Hand& h,const Vec (&real)[count],const float (&r)[count],int& by) const {
        const Touch& t=touch[i];
        const bool on=t.on && finite(t.face) && finite(t.push);
        Vec off=h.off;
        const bool mine=!on && h.mine && dot(h.push,h.push)>.5f;
        if(on || mine){
            // In front of its cap, or beside where it is to be: the others have caught on something.
            const Vec in=on?t.push:h.push;
            Vec beside=minus(minus(h.off,scale(in,dot(h.off,in))),on && !h.leaves?h.place:h.aim);
            const float size=Pilot::norm(beside);
            if(h.leaves || mine) beside=scale(beside,size>middle?1-middle/size:0.f);
            off=on && !h.leaves?minus(beside,scale(in,std::max(0.f,dot(minus(t.face,h.at[0]),in)-r[0]))):beside;
        }
        if(dot(off,off)<1e-8f) return {};
        float best=.0009f;
        for(int k=0;k<count;++k){
            HandSolid::Hit hit;
            if(!solid.nearest(h.at[k],r[k]+best,hit)) continue;
            if(k<2){
                if(!on && !mine) return {};     // the finger is there
                continue;
            }
            best=hit.distance-r[k];
            by=k;
        }
        return by<0 && !h.slim?Vec{}:off;
    }
    // In front of the chest, where nothing is.
    static Vec home(int i){return {i?.20f:-.20f,.80f,.0f};}

    void step(int i,Hand& h,const GlovePose& g,const Vec (&real)[count],const float (&r)[count],float dt,bool quick){
        const Vec now=g.basis.position;
        const Vec gone=minus(now,h.real);
        bool fresh=!h.seen || dot(gone,gone)>jump*jump;
        // Further in one picture than a finger goes, and in the open: it has been found again. Nobody has followed it by eye from the button
        // that it was on, and what the drawn hand still has to make up for says nothing of the next one.
        if(!fresh && dt>0 && dot(gone,gone)>std::max(.030f*.030f,leapt*leapt*dt*dt) && !solid.blocked(home(i),real[0])){
            h.leaves=h.mine=h.tip=false;h.back=h.push=h.aim=h.then={};
            h.gone=h.low=h.loose=0;h.deepest=now;
            h.found=foundFor;
        }
        else if(fresh) h.found=foundFor;
        else h.found=dot(h.off,h.off)<.005f*.005f?0.f:std::max(0.f,h.found-dt);
        Vec want=h.off;
        if(const Touch& t=touch[i];t.on && finite(t.face) && finite(t.push) && (!h.on || !h.down && near2(h.cap,t.face)>.015f*.015f)){
            // From one that looks another way, with some of the way to the real hand left: the finger goes on where it is seen. That way
            // is now beside the new one, or the finger is ahead of the real one by it.
            const bool other=(h.leaves || dot(h.back,h.back)>0) && dot(h.out,t.push)>-.7f;
            if(h.on) h.mine=false;      // straight from one button to the next
            // A fast finger has pushed it by now, and a rocker that has gone over stands up elsewhere: then it is where the finger has come.
            // Pushed again it is the same one, and stands where it stood.
            // A tab and a toggle have two faces: come to the other one, the finger stays where it is seen.
            if(h.mine && dot(h.push,t.push)<.95f || other && h.tip){h.spot=h.at[0];h.aim=h.then=minus(h.off,scale(t.push,dot(h.off,t.push)));}
            else if(!(h.mine && near2(h.spot,t.face)<.02f*.02f)) h.spot=near2(real[0],plus(t.face,scale(t.push,dot(minus(real[0],t.face),t.push))))<.009f*.009f?t.face:real[0];
            // From here it goes in.
            if(!h.mine || other){
                const float from=h.gone;
                h.gone=h.low=-std::max(0.f,-dot(h.off,t.push));h.deepest=now;
                h.peak+=h.gone-from;h.dip+=h.gone-from;
            }
            if(other){
                h.out=h.by=scale(t.push,-1);h.into=h.furthest=0;
                h.leaves=false;
                if(!h.tip) h.back={};
            }
        }
        if(h.on && !touch[i].on){
            // The button stands where it stood again, and comes out under the finger: that is not inside it.
            const auto in=[&](float d){
                HandSolid::Hit hit;
                for(int k=0;k<index;++k) if(solid.nearest(plus(h.at[k],scale(h.push,-d)),.9f*r[k],hit)) return true;
                return false;
            };
            float d=0;
            while(d<.015f && in(d)) d+=.001f;
            if(d<.015f) for(Vec& p:h.at) p=plus(p,scale(h.push,-d));
        }
        h.on=touch[i].on;
        h.cap=touch[i].face;
        // Till the real hand is out, the finger is before the button that it has pushed: what the others touch does not take it away.
        h.mine=h.on || (h.mine && dot(h.off,h.off)>.003f*.003f && near2(h.at[0],h.spot)<.03f*.03f);
        if(fresh && open(i,real,r)){
            // In sight of the pilot, and free: there it is.
            const bool on=h.on;const Vec spot=h.spot;
            h=Hand{};h.seen=true;h.real=now;h.on=h.mine=on;h.spot=spot;
            settle(h,real,r,{});
            return;
        }
        if(fresh){
            // From where it was on its lever, else from the free air in front of the pilot, to where it is.
            // The whole hand has to have been free there: a hand can hold a lever with its fingers in a panel.
            Vec there[count];
            for(int k=0;k<count;++k) there[k]=plus(real[k],minus(h.from,now));
            const Vec back=minus(h.held && open(i,there,r)?h.from:home(i),now);
            for(int k=0;k<count;++k) h.at[k]=plus(real[k],back);
            want={};
            h.astray=h.glide=h.route=0;h.tried=0;
            h.gone=h.low=h.loose=0;h.deepest=now;h.push=h.aim=h.then={};h.leaves=h.mine=false;h.back={};
            h.blind=true;
        }else{
            if(h.blind && !solid.blocked(home(i),real[0])) h.blind=false;
            // Along the surface the picture follows the real hand, and does not snap over an edge.
            // Near a switch it is there sooner, once nothing is in its way: the finger is not to come to its button from beside where the real
            // one does.
            const auto follow=[&](float size){return quick?std::max(std::exp(-dt/fingerfeel::catchUp),1-dt/size):std::max(std::exp(-dt/tau),1-catchUp*dt/size);};
            float off=std::max(0.f,dot(want,h.out));
            Vec side=minus(want,scale(h.out,off));
            // What it brushed in the air has pushed it aside for a moment only.
            const float aside=h.leaves?std::max(0.f,off-h.plan):0.f;
            if(h.leaves && off>h.plan-.015f) off=h.plan;
            const float held_=off;
            // A button that is down has the fingertip: a real one that goes on at a slant does not take it to the next one. And who has drawn
            // back stays in front of it.
            const Touch& t=touch[i];
            const bool goesIn=t.on && t.down && !h.down;
            if((h.down || t.down) && t.on){
                const auto onto=[&](Vec d,float beside,float to){
                    const Vec across=minus(d,scale(t.push,dot(d,t.push)));
                    const float size=Pilot::norm(across);
                    return size>beside?scale(across,-std::min(slip,size-to)/size):Vec{};
                };
                h.aim=onto(minus(real[0],h.spot),middle,middle);
                h.then=onto(minus(minus(real[0],pulled[i]),h.spot),.75f*middle,.5f*middle);      // the next push is not to miss it
            }else if(!h.leaves && !h.mine) h.aim=h.then={};
            else{
                // The magnet lets go of it on the way out.
                h.aim=h.then;
            }
            h.place=h.aim;
            if(dot(h.aim,h.aim)>0){
                const Vec rest=minus(side,h.aim);
                // Where it is on its button already it stays. One that is beside it as it pushes is there at once.
                const Vec seen=minus(plus(real[0],side),h.spot),at=minus(seen,scale(t.push,dot(seen,t.push)));
                const bool there=t.on && dot(at,at)<(dot(h.back,h.back)>0?2.5f:1.2f)*middle*middle;
                if(const float size=Pilot::norm(rest);size>1e-6f) side=plus(h.aim,scale(rest,there?std::exp(-dt/.12f):goesIn?std::min(follow(size),std::max(.005f,size-.014f)/size):follow(size)));
                if(there) h.place=side;
            }else if(const float size=Pilot::norm(side);size>1e-6f)
                side=scale(side,std::clamp(1-dot(gone,side)/(size*size),0.f,1.f)*follow(size));
            // Off it: held on, till the real hand has come back a little from where it was deepest. Then the two go together, and only how far
            // the real one has come at the most counts: one that trembles in the air behind the panel does not bring the finger down on it.
            // So it is with a hand that went into what stops it. One that was only pushed aside by something follows the real one as it can.
            if(!(off>1e-6f)){h.gone=h.low=h.loose=0;h.deepest=now;h.push={};h.leaves=false;}
            else{
                h.gone+=dot(gone,h.out);
                const Vec from=minus(now,h.deepest),beside=minus(from,scale(h.out,dot(from,h.out)));
                const float slid=std::max(slides,1.5f*(h.gone-h.low));        // drawn back at a slant is drawn back all the same
                if(h.gone<=h.low || !h.leaves && dot(beside,beside)>slid*slid){
                    h.low=h.gone;h.deepest=now;
                    h.leaves=false;         // as deep again, and nothing has stopped it: that is not there any more
                }
                // Nothing is left of it, or it goes along something that is no button and is not on its way out: it slides on, as before.
                if(h.leaves && (off<still || dot(h.push,h.push)<.5f && dot(beside,beside)>std::max(astray_*astray_,slid*slid))){h.leaves=false;h.low=h.gone;h.deepest=now;}
                const float rests=h.mine && !h.down?shy:still;
                if(!h.leaves && h.gone-h.low>rests && (h.mine || -h.low>.5f*off)){h.leaves=true;h.tip=h.tip || h.mine;h.peak=h.low+rests;h.dip=h.peak-sway;}
                if(!h.leaves) off*=follow(off);
                else if(h.gone>h.peak){off-=(1-leave)*(h.gone-h.peak);h.peak=h.gone;h.dip=h.peak-sway;}
                else if(h.gone<h.dip){off-=(enter-1)*(h.dip-h.gone);h.dip=h.gone;}
                if(h.leaves && !touches(h,real,r) && (past(h,real,r) || h.gone>clear_ && open(i,real,r))){h.loose=std::max(h.loose,off);off-=h.loose*dt/fade;}
                else h.loose=0;
            }
            if(h.leaves && held_>1e-6f) h.then=scale(h.then,std::clamp(off/held_,0.f,1.f));
            h.plan=std::max(0.f,off);
            want=plus(side,scale(h.out,h.plan+(h.leaves && aside>1e-6f?aside*follow(aside):0.f)));
        }
        h.seen=true;h.held=false;h.real=now;
        const Touch& t=touch[i];
        int digit=-9;
        if(t.on && finite(t.face) && finite(t.push)){
            // The fingertip on the cap that it pushes.
            const int tip=0;        // the touch of every panel is that of the index finger
            digit=balls[tip].digit&7;
            const float before=dot(minus(t.face,plus(real[tip],want)),t.push)-r[tip];
            if(h.leaves && h.gone>h.dip) want=plus(want,scale(t.push,std::min(before,0.f)));     // the cap comes out under it
            else if(!h.leaves || before<=0){
                want=minus(want,scale(t.push,dot(want,t.push)));
                const float ahead=dot(minus(t.face,plus(real[tip],want)),t.push)-r[tip];
                want=plus(want,scale(t.push,std::min(ahead,press)));
                h.out=scale(t.push,-1);
                h.face=t.face;h.push=t.push;
                if(h.leaves){h.leaves=false;h.low=h.gone;h.deepest=now;}
            }
        }
        if(h.route>0){
            // Round the edge that holds it up, to the real hand. The surfaces stop it on this way as on any other.
            // It waits where the picture hangs behind, and goes on when that is over the edge; if it never is, another way is looked for.
            const Vec behind=minus(along(h.corner,1-h.route/h.routeTime),h.off);
            if(dot(behind,behind)<lag*lag) h.route=std::max(0.f,h.route-dt);
            else if((h.waits+=dt)>patience){h.route=0;h.astray=.45f;}
            if(!open(i,real,r)) h.route=0;
            else want=along(h.corner,1-h.route/h.routeTime);
            h.gone=h.low=0;h.deepest=now;h.leaves=h.mine=false;h.aim=h.then=h.back={};
        }
        if(h.glide>0){
            // No way round it was found: over to the real hand in a moment.
            const auto ease=[](float t){t=std::clamp(t/glideTime,0.f,1.f);return t*t*(3-2*t);};
            const float before=ease(h.glide);
            h.glide=std::max(0.f,h.glide-dt);
            h.back={};
            want=scale(h.off,before>0?ease(h.glide)/before:0.f);
            settle(h,real,r,want);
            return;
        }
        // From the last picture to this one in steps shorter than a fingertip is thick, pushed out of what it meets.
        float far2=0;
        for(int k=0;k<count;++k) far2=std::max(far2,near2(plus(real[k],want),h.at[k]));
        const int steps=std::clamp(int(std::ceil(std::sqrt(far2)/stride)),1,most);
        Vec push{},good{};
        bool felt=h.on;
        const int meets=h.slim?index:count;         // so many of the balls meet what is there
        const auto depth=[&](const Vec (&at)[count],Vec by){
            float worst=0;
            for(int k=0;k<meets;++k){
                const bool finger=digit>=0 && balls[k].digit>=0 && (balls[k].digit&7)==digit;
                const Vec p=plus(at[k],by);
                if(finger && balls[k].digit>=8 && near2(p,t.face)<.02f*.02f) continue;
                HandSolid::Hit hit;
                if(solid.nearest(p,r[k],hit,!finger)) worst=std::max(worst,r[k]-hit.distance);
            }
            return worst;
        };
        // What pushes one finger out can push another one through an edge: the way of every ball in this step.
        const auto crossed=[&](const Vec (&at)[count],Vec back,Vec by){
            for(int k=0;k<meets;++k){
                const bool finger=digit>=0 && balls[k].digit>=0 && (balls[k].digit&7)==digit;
                const Vec to=plus(at[k],by),way=minus(plus(at[k],back),to);
                const int n=int(std::sqrt(dot(way,way))/.003f);
                for(int j=1;j<=n;++j){
                    HandSolid::Hit hit;
                    if(solid.nearest(plus(to,scale(way,float(j)/float(n+1))),.0025f,hit,!finger)) return true;
                }
            }
            return false;
        };
        for(int s=1;s<=steps;++s){
            const float part=float(s)/float(steps);
            Vec at[count];
            for(int k=0;k<count;++k) at[k]=plus(h.at[k],scale(minus(plus(real[k],want),h.at[k]),part));
            float left=0;
            for(int pass=0;pass<12;++pass){
                left=0;
                for(int k=0;k<meets;++k){
                    const bool finger=digit>=0 && (balls[k].digit&7)==digit && balls[k].digit>=0;
                    const Vec p=plus(at[k],push);
                    if(finger && balls[k].digit>=8 && near2(p,t.face)<.02f*.02f) continue;
                    HandSolid::Hit hit;
                    if(!solid.nearest(p,r[k],hit,!finger)) continue;
                    const float in=r[k]-hit.distance;
                    if(in<=.0002f || hit.distance<1e-6f) continue;
                    push=plus(push,scale(minus(p,hit.at),in/hit.distance));
                    felt=felt || k<index;
                    left=std::max(left,in);
                }
                if(left<.0006f) break;
            }
            // Wedged, by an edge between two fingers for instance: it stays where it was. Step by step a little deeper is through, too.
            const int hold=h.slim || dot(h.lean,h.lean)>1e-8f?0:palm;       // turned about its fingertip, that is what stays
            const Vec stay=minus(good,scale(minus(plus(real[hold],want),h.at[hold]),1/float(steps)));
            const Vec moved=minus(push,stay);
            if((left>=.0006f && depth(at,push)>skin && depth(at,stay)<depth(at,push)) ||
               (dot(moved,moved)>.004f*.004f && crossed(at,stay,push))) push=stay;
            good=push;
        }
        if(const Touch& t=touch[i];t.on && t.down && !h.down && dot(push,push)>.0005f*.0005f){
            // An edge on the way has taken it aside, or lies where it was to go: on its button all the same, in this picture already, there,
            // straight in from where it was, or nearer to where it pushes it.
            Vec at[count];
            for(int k=0;k<count;++k) at[k]=plus(real[k],want);
            const auto along_=[&](Vec to){const Vec d=minus(to,at[0]);return minus(d,scale(t.push,dot(d,t.push)));};
            const Vec was=along_(h.at[0]),mid=along_(h.spot);
            const Vec off_=minus(was,mid);
            const float near_=dot(off_,off_)<2.5f*middle*middle?1.f:0.f;
            for(const Vec by:{Vec{},scale(was,.5f*near_),scale(was,near_),scale(mid,.5f),mid,scale(push,.25f),scale(push,.5f),scale(push,.75f)})
                if(depth(at,by)<=skin && !crossed(at,push,by)){push=by;break;}
        }
        h.shove=push;
        const Vec off=plus(want,push);
        const bool stopped=dot(push,push)>.0002f*.0002f;
        h.stopped=stopped;
        if(stopped && !h.leaves) h.tip=felt;
        // What it only brushes on its way out does not hold it. But with the real one past it on that way it is held by something new, and
        // goes on from there: the finger that has flicked one switch up comes down on the next.
        const bool past_=stopped && digit<0 && h.leaves && dot(off,h.out)<-ahead;
        if(const float size=Pilot::norm(off);stopped && size>1e-5f && (past_ || !(h.leaves && h.gone>h.dip))){
            if(digit<0) h.out=scale(off,1/size);
            if(past_){h.mine=false;h.loose=0;h.back=h.aim=h.then=h.push={};h.tip=felt;}
            if(past_ || dot(h.off,h.off)<1e-8f){h.gone=h.low=-size;h.deepest=now;}      // a fast one is that deep in it from the first
            if(h.leaves){h.leaves=false;h.low=h.gone;h.deepest=now;}
        }
        settle(h,real,r,off);
        // The real hand is out in the open, and its picture is held up by something else.
        const bool lost=h.route<=0 && dot(off,off)>.04f*.04f && stopped && open(i,real,r);
        h.astray=lost?h.astray+dt:0.f;
        if(!lost){h.tried=0;return;}
        // Every so far a few ways round, the short ones first.
        for(int n=0;n<4 && h.astray>.05f;++n,++h.tried){
            // The way out of where it is held up, often from under an edge towards the pilot, and the way in at the other end.
            struct Way {Vec out,in;};
            constexpr Way to[]={{{0,1,0},{0,1,0}},{{0,1,-.7f},{0,1,0}},{{0,0,-1},{0,0,-1}},{{.8f,0,-.6f},{.8f,0,-.6f}},{{-.8f,0,-.6f},{-.8f,0,-.6f}},
                {{.7f,.7f,-.4f},{.7f,.7f,0}},{{-.7f,.7f,-.4f},{-.7f,.7f,0}}};
            constexpr float lengths[]={.04f,.08f,.12f,.17f};
            const int k=h.tried%int(std::size(to)*std::size(lengths));
            const Way& way=to[k%int(std::size(to))];
            const float size=lengths[k/int(std::size(to))];
            const Vec corner[4]={off,plus(off,scale(way.out,size)),scale(way.in,size),{}};
            if(!clear(real,r,corner)) continue;
            float all=0;
            for(int leg=0;leg<3;++leg) all+=Pilot::norm(minus(corner[leg+1],corner[leg]));
            std::copy(std::begin(corner),std::end(corner),h.corner);
            h.route=h.routeTime=std::clamp(all/1.4f,.12f,.40f);
            h.waits=0;
            h.astray=0;h.tried=0;
            return;
        }
        if(h.astray>.6f){h.astray=0;h.glide=glideTime;}
    }
    // Out, over, and in to the real hand; t from 0 to 1.
    static Vec along(const Vec (&corner)[4],float t){
        t=std::clamp(t,0.f,1.f);t=t*t*(3-2*t);
        float all=0;
        for(int leg=0;leg<3;++leg) all+=Pilot::norm(minus(corner[leg+1],corner[leg]));
        float d=t*all;
        for(int leg=0;leg<3;++leg){
            const Vec way=minus(corner[leg+1],corner[leg]);
            const float size=Pilot::norm(way);
            if(d<size) return plus(corner[leg],scale(way,d/size));
            d-=size;
        }
        return corner[3];
    }
    bool clear(const Vec (&real)[count],const float (&r)[count],const Vec (&corner)[4]) const {
        for(int leg=0;leg<3;++leg){
            const Vec way=minus(corner[leg+1],corner[leg]);
            const int n=std::max(1,int(std::ceil(Pilot::norm(way)/.007f)));
            for(int s=leg?0:1;s<=n;++s){
                const Vec at=plus(corner[leg],scale(way,float(s)/float(n)));
                for(int k=0;k<count;++k){
                    HandSolid::Hit hit;
                    // It starts where it lies on a surface: there it may touch.
                    if(solid.nearest(plus(real[k],at),r[k]*(leg?.95f:.80f),hit)) return false;
                }
            }
        }
        return true;
    }
    static constexpr int thumb=20,palm=30,index=5;      // the balls before that are the index finger
    static float near2(Vec a,Vec b){const Vec d=minus(a,b);return dot(d,d);}
    static void settle(Hand& h,const Vec (&real)[count],const float (&)[count],Vec off){
        if(!finite(off)) off={};
        h.off=off;
        for(int k=0;k<count;++k) h.at[k]=plus(real[k],off);
    }
    // Nothing lies between the hand that is drawn and the real one: that is not behind the panel any more.
    bool past(const Hand& h,const Vec (&real)[count],const float (&r)[count]) const {
        const Vec d=minus(real[0],h.face);
        if(const float deep=dot(d,h.push);dot(h.push,h.push)>.5f && deep>-r[0] && dot(d,d)-deep*deep<.04f*.04f) return false;     // what stands free has air behind its cap
        for(int k=0;k<(h.slim?index:count);++k){
            const Vec way=minus(real[k],h.at[k]);
            const int n=1+int(std::sqrt(dot(way,way))/.003f);
            HandSolid::Hit hit;
            for(int j=0;j<=n;++j) if(solid.nearest(plus(h.at[k],scale(way,float(j)/float(n))),.0025f,hit)) return false;
        }
        return true;
    }
    // The real hand is in what stops the one that is drawn.
    bool touches(const Hand& h,const Vec (&real)[count],const float (&r)[count]) const {
        HandSolid::Hit hit;
        for(int k=0;k<(h.slim?index:count);++k) if(solid.nearest(real[k],r[k],hit)) return true;
        return false;
    }
    bool open(int i,const Vec (&real)[count],const float (&r)[count]) const {
        for(int k=0;k<count;++k){
            HandSolid::Hit hit;
            if(solid.nearest(real[k],r[k],hit)) return false;
        }
        return !solid.blocked(home(i),real[palm]);
    }
};
static_assert(HandStop::balls[20].digit==8 && HandStop::balls[0].digit==9 && HandStop::balls[30].bone==0 && HandStop::count==35);

// The parts of the cabin that stop a hand. The seat slides and is held, the sticks are taken hold of, tabs, toggles and the little
// levers go over under the finger: none of them stands in the way.
struct HandSolidParts {
    static bool stops(int part){
        return part==0 || (part>=4 && part<=7) || part==24 || part==26 || (part>=27 && part<=30) || part==39 || part==35 ||
               part==51 || part==52 || (part>=56 && part<64) || (part>=70 && part<82) || (part>=86 && part<89);
    }
    static bool cap(int part){return part==24 || (part>=26 && part<=30) || part==39 || part==51 || part==52 || (part>=70 && part<82) || (part>=86 && part<89);}
    // What the pixel shader leaves away of the floor in front of the seat (cockpit.cpp, ps(): parts 0 and 5).
    static bool drawn(int part,Vec p){
        const float x=std::abs(p.x),y=p.y,z=p.z;
        if((part!=0 && part!=5) || !(y<.463f && z>.30f && x<.274f)) return true;
        const bool rail=(x>.134f && x<.162f) || (x>.219f && x<.246f);
        const bool pedals=part==0 && x>.109f && y>.018f && y<.28f && z<.916f && (z>.70f || rail);
        return pedals || !(x<.112f || y<.29f || z>.915f);
    }
    template<class Vertex> static void fill(HandSolid& solid,std::span<const Vertex> mesh){
        solid.clear();
        for(size_t i=0;i+2<mesh.size();i+=3){
            const int part=int(mesh[i].part);
            const Vec &a=mesh[i].pos,&b=mesh[i+1].pos,&c=mesh[i+2].pos;
            if(!stops(part) || !drawn(part,scale(plus(plus(a,b),c),1/3.f))) continue;
            solid.add(a,b,c,cap(part));
        }
        solid.build();
    }
};
} // namespace ac6
