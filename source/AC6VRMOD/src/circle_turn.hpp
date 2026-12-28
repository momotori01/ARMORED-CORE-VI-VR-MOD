#pragma once
// A knob that is turned by drawing small circles on it with a fingertip (BACKLOG 152). Nobody draws his circle round the middle of the
// knob: it lies beside it, is small, is an egg. So it is not the angle about the middle that counts, which leaps when the finger passes
// near that, but which way the finger is going: that turns once round with every circle, wherever it lies and whatever its size. A finger
// that only crosses the knob goes one way all the time and turns nothing.
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace ac6 {
class CircleTurn {
public:
    // The way is that of a short rope behind the finger: a hand trembles by less than its length, so that cannot wind it up.
    static constexpr float rope=.0028f;     // metres
    static constexpr float sure=.90f;      // radians: so far round, and it is a circle. Then what has been drawn so far counts, too
    static constexpr float back=1.9f;       // a rope that was slack and pulls the other way: the finger has turned back, not gone round
    static constexpr float calm=.018f;      // s, the finger smoothed
    static constexpr float catches=.032f;   // s, in which the knob comes after it at first
    void gone(){*this=CircleTurn{};}
    bool turning() const {return is;}
    // Once for each pair of pictures, with the finger on the face of the knob, metres to the right and up as the pilot sees it.
    // How far the knob goes in this one, radians, clockwise more than 0.
    float step(float x,float y,float dt){
        if(!(dt>0) || !std::isfinite(x) || !std::isfinite(y)){gone();return 0;}
        if(!seen){seen=true;x0=px=qx=x;y0=py=qy=y;return 0;}
        const float a=1-std::exp(-dt/calm),tx=px+(x-px)*a,ty=py+(y-py)*a;
        // Quarter of a rope by quarter: a quick finger goes far between two pictures.
        const float far_=std::hypot(tx-px,ty-py);
        const int n=std::clamp(int(std::ceil(far_/(rope*.25f))),1,400);
        const float sx=(tx-px)/float(n),sy=(ty-py)/float(n);
        for(int k=0;k<n;++k){px+=sx;py+=sy;pull();}
        // For a short centred arc, require both the finger's direction
        // and its position round the dial to turn the same way. Lateral
        // passes and off-centre circles retain the original threshold.
        const float r0=std::hypot(x0,y0),r=std::hypot(px,py);
        const float arc=std::atan2(y0*px-x0*py,x0*px+y0*py);
        const bool centred=r0>=.005f && r0<=.019f && std::abs(r-r0)<.0025f &&
                           arc*drawn>0 && std::abs(arc)>.52f && gone_>.0028f;
        if(!is && std::abs(drawn)>=(centred?.36f:sure)){
            is=true;
            // What the rope did not see: it was slack at first, and hangs back by half its length. The rounder the way, the more.
            drawn+=std::copysign(std::min(most,missed*rope*std::abs(drawn)/std::max(rope,gone_)),drawn);
        }
        if(!is) return 0;
        const float now=drawn*(1-std::exp(-dt/catches));
        const float out=std::abs(drawn-now)<.0005f?drawn:now;
        drawn-=out;
        return out;
    }
private:
    static constexpr float pi=3.14159265f,missed=1.5f,most=.7f;
    float px{},py{},qx{},qy{};      // the finger, and the end of the rope
    float way{},drawn{};            // which way it pulls; so far round that the knob has not gone yet
    float gone_{};                  // the way of the finger since it goes round, metres
    float along{},bent{};           // the last 2 cm of it or so: how long, and how far round in that
    float owed{},turned{};          // after it has turned back: what the rope has not seen, and so far round since then
    float x0{},y0{};
    bool seen{},has{},is{},slack{};
    void pull(){
        const float dx=px-qx,dy=py-qy,d=std::hypot(dx,dy);
        if(d<rope){slack|=d<rope*.45f;return;}
        const float to=std::atan2(dy,dx),by=std::remainder(to-way,2*pi),fades=std::exp(-(d-rope)/.02f);
        gone_+=d-rope;
        qx=px-dx/d*rope;qy=py-dy/d*rope;
        way=to;
        if(!has){has=true;gone_=0;}
        else if(!slack || std::abs(by)<back){
            drawn-=by;
            along=along*fades+d-rope;bent=bent*fades-by;
            if(owed!=0 && std::abs(turned-=by)>.15f){
                if(turned*owed>0) drawn+=owed;
                owed=0;
            }
        }
        else if(!is) drawn=gone_=0; // to and fro is no circle
        else{
            // Turned back on the circle: the end of the rope has stayed where it was while the finger went past it, and hung behind before. As
            // round as the way was, so far has the finger gone meanwhile. It counts once the way does bend the other way.
            owed=-std::copysign(std::min(most,2*std::asin(std::min(.9f,rope*std::abs(bent)/std::max(along,rope)))),bent);
            bent=-bent;turned=0;
        }
        slack=false;
    }
};
} // namespace ac6
