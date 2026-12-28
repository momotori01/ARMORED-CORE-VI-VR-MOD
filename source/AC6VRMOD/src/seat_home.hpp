#pragma once
#include "controls.hpp"
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace ac6 {
// Where the eyes are at home, from the stock position of CAB03, in cabin metres: y up, z towards the nose. x is always 0.
//
// The travel is what the pilot needs, not what the stock mesh leaves room for (BACKLOG 103): 20 cm to the front and to the
// back of the usual place, 15 cm up and down. The pedals come along and the knees fold (Pilot::seated), and the seat may go
// into the bulkhead behind it, where nobody looks.
struct SeatTravel {
    static constexpr float reach=.20f,rise=.15f;
    // The usual place: 10 cm ahead of the stock one, for a back that is upright instead of leaning (BACKLOG 115).
    static constexpr Vec rest{0,0,.10f};
    static constexpr float down=rest.y-rise,up=rest.y+rise,front=rest.z+reach,rear=rest.z-reach;
    static constexpr float back(float){return rear;}
    static Vec clamp(Vec p){
        if(!finite(p)) return rest;
        return {0,std::clamp(p.y,down,up),std::clamp(p.z,rear,front)};
    }
};
// The yellow and black lever beside the right of the seat. Squeeze it and the
// cabin is held in the hand, like a ladder: the hand going down lifts the
// pilot, the hand coming back brings the pilot forward. The lever stays on
// the cabin, so a held hand does not leave it. Releasing keeps the position.
// Taken and let go at once, without a pull, it is the recentre instead: the seat is adjusted to the pilot (BACKLOG 74).
class SeatHome {
public:
    // The bar stands this much above its stock height, to be found from the
    // seat. SeatMount lengthens the post below it. Clearance there: 10 mm to
    // the side of the right console, 11 mm to the pilot's thigh.
    static constexpr float raised=.030f;
    // Centre line of the painted bar and the capture distance around it.
    static constexpr Vec rear{.2806f,.3310f+raised,-.0450f},front{.2806f,.3830f+raised,.1910f};
    static constexpr float capture=.085f;
    static Vec nearest(Vec p){
        const Vec bar=minus(front,rear);
        const float t=std::clamp(dot(minus(p,rear),bar)/dot(bar,bar),0.f,1.f);
        return plus(rear,scale(bar,t));
    }
    Vec position=SeatTravel::rest; // always inside SeatTravel
    int owner=-1;        // hand holding the lever
    bool hover{};        // a free hand is inside the capture distance
    Vec contact{};       // held point on the bar, in cabin metres
    void place(Vec p){position=SeatTravel::clamp(p);}
    // Once after a grip that moved the seat has ended: time to save.
    bool moved(){return std::exchange(settled,false);}
    // Once after the lever was taken and let go within `brief` and the hand stayed within `calm`. The few millimetres that
    // it did move are taken back: the home position is what it was.
    static constexpr XrDuration brief=600'000'000;
    static constexpr float calm=.015f;
    bool tapped(){return std::exchange(tap,false);}
    // Once per displayed frame, before the camera of the same frame. Without the time of it there are no taps.
    // `panel` is the origin of the last recentre, without the seat shift.
    // `busy` marks a hand latched on a stick: it can never take the lever. It is taken where it is seen, and goes with the hand's own way.
    void update(const HandInput (&hands)[2],const Stands& panel,bool enabled,const bool (&busy)[2],XrTime now=0){
        hover=tap=false;
        if(!enabled){cancel();return;}
        for(int i=0;i<2;++i){
            const auto& h=hands[i];
            auto& s=side[i];
            const bool readable=h.tracked && finite(h.position) && std::isfinite(h.pressure) &&
                                h.pressure>=0 && h.pressure<=1;
            // An Index grip can switch between force and travel. Neither the
            // old threshold nor the old squeeze applies to the new source.
            if(!readable || (s.force.has_value() && *s.force!=h.force)){
                drop(i);
                s={};
                s.blocked=true;
                if(!readable) continue;
            }
            s.force=h.force;
            const float on=h.force?.10f:.75f,off=h.force?.05f:.45f;
            if(h.pressure<=off) s.blocked=false;
            const bool pressed=!s.blocked && (s.down?h.pressure>off:h.pressure>=on);
            // Without the shift: the hand relative to the recentred origin.
            const Vec raw=h.inSeat(panel.level);
            if(!finite(raw)){drop(i);s={};s.blocked=true;continue;}
            const Vec p=plus(h.inSeat(panel.seen),position),bar=nearest(p),gap=minus(p,bar);
            const bool inside=dot(gap,gap)<capture*capture;
            if(inside && !busy[i] && owner<0) hover=true;
            if(pressed && !s.down && inside && !busy[i] && owner<0){
                owner=i;
                contact=bar;
                start=raw;
                origin=position;
                since=now;
                quiet=true;
            }
            s.down=pressed;
            if(owner!=i) continue;
            const Vec moved=minus(raw,start);
            quiet&=dot(moved,moved)<calm*calm;
            if(!pressed || busy[i]){
                tap=!pressed && !busy[i] && quiet && since && now-since<=brief;
                if(tap) position=origin;
                drop(i);
                continue;
            }
            position=SeatTravel::clamp({0,origin.y-moved.y,origin.z-moved.z});
        }
    }
    // Drop the grip where it is. A hand still squeezing must open first.
    void cancel(){
        if(owner>=0) drop(owner);
        for(auto& s:side){
            s.blocked=true;     // also a hand that has closed meanwhile
            s.down=false;
        }
    }
    // The glove stays on the bar, also past an end stop or beside the seat.
    void hold(GlovePose& g) const {
        if(!g.visible) return;
        Vec bar=minus(front,rear);
        bar=scale(bar,1.f/std::sqrt(dot(bar,bar)));
        if(dot(bar,g.basis.forward)<0) bar=scale(bar,-1);
        Vec right=minus(g.basis.right,scale(bar,dot(g.basis.right,bar)));
        float n=dot(right,right);
        if(n<.04f){
            right=cross(g.basis.up,bar);
            n=dot(right,right);
        }
        right=scale(right,1.f/std::sqrt(n));
        g.basis={right,cross(bar,right),bar,contact};
        g.grip=1;
        g.index=std::max(g.index,.75f);
    }
private:
    struct Side {
        bool down{},blocked{};
        std::optional<bool> force;
    } side[2];
    Vec start{},origin{};
    XrTime since{};     // the grip
    bool settled{},quiet{},tap{};
    void drop(int i){
        if(owner!=i) return;
        owner=-1;
        const Vec d=minus(position,origin);
        settled|=dot(d,d)>1e-10f;
    }
};

// A hand finds the lever with the eyes on it, and a recentre takes the way the head looks for ahead. So the one that the lever
// asks for waits until the pilot has looked up again and holds the head still. Who goes on looking down gets none.
class LookUp {
    XrTime asked{},since{};
    Vec way{},place{};
public:
    static constexpr XrDuration still=250'000'000,longest=5'000'000'000;
    static constexpr float down=-.42f;      // 25 degrees. The lever is at 55
    void ask(XrTime now){asked=now;since=0;}
    void cancel(){asked=0;}
    bool waits() const {return asked!=0;}
    // Once per frame. The head in the tracking space, y up: where it is and where it looks, length 1. True: now.
    bool step(XrTime now,Vec at,Vec ahead){
        if(!asked) return false;
        if(now-asked>longest){asked=0;return false;}
        if(!finite(at) || !finite(ahead) || ahead.y<down){since=0;return false;}
        const Vec d=minus(at,place);
        if(!since || dot(ahead,way)<.9986f || dot(d,d)>.02f*.02f){     // 3 degrees, 20 mm
            since=now;
            way=ahead;
            place=at;
            return false;
        }
        if(now-since<still) return false;
        asked=0;
        return true;
    }
};

// AC6VR.seat.ini beside the add-on: two lines, metres. The launcher rewrites
// its own settings file as a whole, so this one stays separate. Nothing here
// is written to the game's saves. Counted from the usual place.
class SeatHomeFile {
    std::filesystem::path path;
public:
    explicit SeatHomeFile(std::filesystem::path p={}):path(std::move(p)){}
    bool enabled() const {return !path.empty();}
    static std::string text(Vec p){
        p=minus(p,SeatTravel::rest);
        char line[96]{};
        std::snprintf(line,sizeof(line),"[SeatHome]\nHeight=%.4f\nForward=%.4f\n",double(p.y),double(p.z));
        return line;
    }
    // Both numbers or nothing. A damaged file leaves the usual place.
    static std::optional<Vec> parse(std::string_view s){
        std::optional<float> y,z;
        bool section=false;
        while(!s.empty()){
            const auto end=s.find('\n');
            auto line=s.substr(0,end);
            s=end==s.npos?std::string_view{}:s.substr(end+1);
            while(!line.empty() && (line.back()=='\r' || line.back()==' ')) line.remove_suffix(1);
            if(!line.empty() && line.front()=='['){section=line=="[SeatHome]";continue;}
            if(!section) continue;
            for(auto [key,out]:{std::pair{std::string_view{"Height="},&y},std::pair{std::string_view{"Forward="},&z}}){
                if(!line.starts_with(key)) continue;
                const auto v=line.substr(key.size());
                float n{};
                const auto r=std::from_chars(v.data(),v.data()+v.size(),n);
                if(r.ec!=std::errc{} || r.ptr!=v.data()+v.size() || !std::isfinite(n) || std::abs(n)>1) return {};
                *out=n;
            }
        }
        if(!y || !z) return {};
        return SeatTravel::clamp(plus(SeatTravel::rest,{0,*y,*z}));
    }
    std::optional<Vec> load() const {
        if(!enabled()) return {};
        std::ifstream in(path,std::ios::binary);
        char bytes[512];
        in.read(bytes,sizeof(bytes));
        const auto n=in.gcount();
        if(n<=0 || n>=std::streamsize(sizeof(bytes))) return {};
        return parse({bytes,size_t(n)});
    }
    // Replace the file in one step: a crash leaves the old or the new one.
    bool save(Vec p) const {
        if(!enabled()) return false;
        std::error_code e;
        auto next=path;
        next+=L".new";
        {
            std::ofstream out(next,std::ios::binary|std::ios::trunc);
            out<<text(SeatTravel::clamp(p));
            if(!out.flush()){out.close();std::filesystem::remove(next,e);return false;}
        }
        std::filesystem::rename(next,path,e);
        if(!e) return true;
        std::error_code ignored;
        std::filesystem::remove(next,ignored);
        return false;
    }
};
} // namespace ac6
