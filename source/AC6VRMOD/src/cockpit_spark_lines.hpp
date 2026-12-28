#pragma once
// Where the lines of the monitor run beside, over and behind the head (CockpitSparkMounts::seams), for the sparks that come out
// of them. A monitor that keeps its lines part by part is asked (MonitorSeams::parts); of the older one the curves in monitor.hpp
// are worked out here, with the same numbers.
#include "monitor_seams.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace ac6 {
template<class M> struct SparkLines {
    struct Vec3 {
        float x{},y{},z{};
        friend Vec3 operator+(Vec3 a,Vec3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
        friend Vec3 operator-(Vec3 a,Vec3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
        friend Vec3 operator*(Vec3 a,float s){return {a.x*s,a.y*s,a.z*s};}
    };
    static float dot(Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static Vec3 cross(Vec3 a,Vec3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static Vec3 unit(Vec3 a){return a*(1/std::max(1e-9f,std::sqrt(dot(a,a))));}
    // Seat metres, right side: the point of a line nearest to the direction that is wanted, and how the line goes on from there.
    struct Line { Vec3 at,run{0,-1,0}; float length{}; };
    static constexpr float reach=.10f;
    // No place nearer to the seat's eye: the flash (5 cm towards the eye) stays 30 cm from a head that leans 15 cm.
    static constexpr float headRoom=.53f;

    static Line find(const typename M::Row& r,const std::array<float,2>& want){
        Line l;
        if constexpr(requires{M::parts();}){
            const auto& p=M::parts();
            const unsigned row=unsigned(&r-M::rows);
            const auto to=M::toward(want[0],want[1]);
            constexpr int steps=32;
            auto part=&p.all[p.first[row]];
            int from=0;
            float best=-2;
            // Lines of both sides only: the place is mirrored.
            for(unsigned i=p.first[row];i<p.first[row+1];++i) if(!p.all[i].one) for(int k=1;k<steps;++k){
                const auto way=M::along(p.all[i],float(k)/steps);
                const float near_=M::dot(way,to);
                if(near_<=best) continue;
                const auto q=M::on(r,way);
                if(std::hypot(q.x,q.y-M::eyeY,q.z-M::eyeZ)<headRoom) continue;
                best=near_;part=&p.all[i];from=k;
            }
            const auto at=[&](int k){const auto q=M::on(r,M::along(*part,float(k)/steps));return Vec3{q.x,q.y,q.z};};
            l.at=at(from);
            for(int way:{-1,1}){
                Vec3 end=l.at;
                for(int k=from+way;k>=0 && k<=steps && dot(end-l.at,end-l.at)<reach*reach;k+=way) end=at(k);
                longer(l,end);
            }
        }else{
            const float a=want[0]*.01745329f,e=want[1]*.01745329f;
            const Vec3 to{std::sin(a)*std::cos(e),std::sin(e),std::cos(a)*std::cos(e)};
            const Vec3 u=unit(cross({0,1,0},to)),v=cross(to,u);
            const auto dir=[&](float off,float round){
                const Vec3 side=u*std::cos(round*.01745329f)+v*std::sin(round*.01745329f);
                return to*std::cos(off*.01745329f)+side*std::sin(off*.01745329f);
            };
            // Outwards from the direction, all round, to the first line that is there. Some cores have none overhead: then the
            // place itself, on the display.
            Vec3 found=to;
            int which=-1;
            float nearest=32;
            for(int round=0;round<360;round+=10){
                float before[curves];
                for(int c=0;c<curves;++c) before[c]=curve(r,c,to);
                for(float off=1;off<nearest;off+=1){
                    const Vec3 d=dir(off,float(round));
                    for(int c=0;c<curves;++c){
                        const float now=curve(r,c,d);
                        if(before[c]*now<=0 && drawn(r,c,d)){
                            float low=off-1,high=off;
                            for(int i=0;i<12;++i){
                                const float m=.5f*(low+high);
                                (curve(r,c,dir(m,float(round)))*before[c]>0?low:high)=m;
                            }
                            if(high<nearest){nearest=high;found=dir(high,float(round));which=c;}
                        }
                        before[c]=now;
                    }
                }
            }
            l.at=on(found);
            if(which<0){
                l.length=reach;
                if(l.at.y>1.5f) l.run={0,0,1};
                return l;
            }
            for(float way:{-1.f,1.f}){
                Vec3 d=found,end=l.at;
                for(int i=0;i<24 && dot(end-l.at,end-l.at)<reach*reach;++i){
                    const Vec3 g=slope(r,which,d);
                    d=unit(d+unit(cross(d,g))*(way*.01745329f));
                    const Vec3 h=slope(r,which,d);
                    d=unit(d-h*(curve(r,which,d)/std::max(1e-6f,dot(h,h))));       // back onto the line
                    if(!drawn(r,which,d)) break;
                    end=on(d);
                }
                longer(l,end);
            }
        }
        l.length=std::min(l.length,.12f);
        // The whole stretch keeps that room.
        const auto far_=[&](float along){const Vec3 q=l.at+l.run*along-Vec3{0,M::eyeY,M::eyeZ};return std::sqrt(dot(q,q));};
        while(l.length>.005f && far_(l.length)<headRoom-.02f) l.length*=.5f;
        return l;
    }
    // How far a point is from the nearest line of a core, metres on the display, for the tests.
    static float beside(const typename M::Row& r,Vec3 p) requires(!requires{M::parts();}){
        const Vec3 d=p-eye;
        const float far_=std::sqrt(dot(d,d));
        float best=9;
        for(int c=0;c<curves;++c){
            const Vec3 g=slope(r,c,unit(d));
            best=std::min(best,far_*std::abs(curve(r,c,unit(d)))/std::max(.05f,std::sqrt(dot(g,g))));
        }
        return best;
    }
private:
    static void longer(Line& l,Vec3 end){
        const Vec3 way=end-l.at;
        const float far_=std::sqrt(dot(way,way));
        if(far_>l.length) l.length=far_,l.run=unit(way);
    }
    // monitor.hpp until 42a: the display, and the lines on it in the order of monitorPoint(). Zero on the line.
    static constexpr Vec3 eye{0,1.05f,-.28f};
    static constexpr int curves=6;
    static float clearance(Vec3 p){
        constexpr float bend=(.6029f-.4647f)/(.8634f*.8634f);
        const float side=.6029f-(.6029f-.4647f)*.25f-bend*(p.z+.1263f)*(p.z+.1263f);
        const float room=std::min({.7371f+.27f*.4894f-p.z-.27f*p.y-.29f*p.x*p.x,.89f+p.z,side-p.x,side+p.x});
        return std::min({p.y+.035f,1.62f-p.y,room-std::max(0.f,p.y-1.385f)});
    }
    static Vec3 on(Vec3 d){
        float low=0,high=2.5f;
        for(int i=0;i<24;++i){const float m=.5f*(low+high);(clearance(eye+d*m)>0?low:high)=m;}
        return eye+d*low;
    }
    static float curve(const typename M::Row& r,int c,Vec3 d){
        const float across=std::abs(d.x),far_=1+(across-1)*r.flat;
        const float wing=d.y-r.height*far_-d.z*(r.slope+r.bend*d.z);
        switch(c){
        case 0: return M::arch(r,d.x,d.y,d.z);
        case 1: return wing;
        case 2: return d.z+r.back*far_-d.y*(r.rake+r.curl*d.y);
        case 3: return r.row>0?wing+r.row*far_:9;              // on the port side only: not a place for both
        case 4: return r.roof>0?across-r.roof*d.y-d.z*(r.close+r.sweep*d.z):9;
        default:return r.bar>0?d.z+r.bar*d.y:9;
        }
    }
    static Vec3 slope(const typename M::Row& r,int c,Vec3 d){
        constexpr float h=.002f;
        const auto by=[&](Vec3 s){return (curve(r,c,d+s)-curve(r,c,d-s))/(2*h);};
        const Vec3 g{by({h,0,0}),by({0,h,0}),by({0,0,h})};
        return g-d*dot(g,d);
    }
    static bool drawn(const typename M::Row& r,int c,Vec3 d){
        if(d.x<.06f) return false;                             // the right side
        const Vec3 p=on(d);
        if(p.y<.52f+(.7371f-p.z)*((.6747f-.4894f)/(.7371f+.1263f))) return false;     // behind the trim
        if(c==0) return true;
        if(curve(r,0,d)<=0) return false;
        const bool below=curve(r,1,d)<0;
        return c==1 || (c==2 || c==3?below:!below);
    }
};
} // namespace ac6
