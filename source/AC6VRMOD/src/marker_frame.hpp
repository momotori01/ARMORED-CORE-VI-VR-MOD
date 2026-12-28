#pragma once
#include "markers.hpp"
#include <span>

namespace ac6 {
// Values are part of the in-process V1 packet. sight remains the vehicle's
// firing ray. enemyLock is an isolated widget attached to a target instance.
enum class MarkerKind : uint8_t { health=0, goal=1, sight=2, distance=3, enemyLock=4 };
inline constexpr bool worldMarkerKind(MarkerKind kind){
    return kind==MarkerKind::health || kind==MarkerKind::goal ||
           kind==MarkerKind::distance || kind==MarkerKind::enemyLock;
}
inline constexpr MarkerStyle distanceLabel{.080f,.024f};
// Provisional square at the existing world-marker height limit.
inline constexpr MarkerStyle enemyLockRing{.060f,.060f};
// What the eye pass really did with the markers it was given. Present thread only; for the log.
struct MarkerTally {
    unsigned eyes{};        // eye images a marker pass was recorded into
    unsigned shaded{};      // those of them where the scene's depth was at hand (scene_depth.hpp)
    const char* refused{};  // why the last set of markers was turned down, null when it was not
};
inline MarkerTally markerTally;
// The one reason that is no fault: the target is not in view, so there is nothing to draw.
inline constexpr const char* markerOutside="outside both eyes";
struct MarkerImage {
    XrTime time{};
    Rect crop{}; // Isolated widget tile in the dedicated atlas, before per-eye clipping.
    std::array<bool,2> visible{}; // Unknown visibility defaults to neither eye.
};
struct WorldMarker {
    MarkerKind kind{};
    uint64_t id{};
    Vec point{};
    MarkerImage image{};
    // Optional full spans in eye tangent space for this instance. Zero keeps
    // the kind's default. The common caps in projectMarker still apply. An image with its own span has
    // the world point at its centre, whatever the kind (the default health bar stands on it).
    XrVector2f span{};
    float body{}; // Metres the target itself may stand before its point (scene_depth.hpp). 0: the usual.
    // Above 0: seen this strongly, whatever of the scene stands before it.
    float over{};
    // The whole width and height of the image as vectors in the world, in place of `span`: for what hangs on the display of the cabin, and
    // so leans and turns with it. Without the caps.
    Vec across{},upright{};
    // How strongly it is seen where the scene lets it be seen, 0 to 1: behind something that much of what is left there. Not for `over`.
    float dim{1};
    bool hangs() const {return dot(across,across)>0 && dot(upright,upright)>0;}
};
struct VehicleSight {
    Camera vehicle;
    float depth{};
    XrVector2f aim{};
    MarkerImage image{};
};
struct MarkerDraw {
    MarkerKind kind;
    uint64_t id;
    MarkerQuad quad; // sourceUV now addresses the dedicated marker atlas.
    Rect tile; // Original texel boundaries, independent of clipping.
    Vec point; // Distinct depths can coincide on one eye's ray.
    bool clipped{}; // Preserve the eye-local result before atlas rounding.
    float body{}; // WorldMarker::body
    float over{}; // WorldMarker::over
    // What hangs(): how far the lower edge is to the right of the upper one, and the right one below the left one. UV of the eye.
    float slant{},slope{};
    float dim{1}; // WorldMarker::dim
};

// Where an eye's image lies in the game's picture, whose depth decides what is in front of a marker.
struct MarkerView {
    std::array<float,12> warp{};   // Eye::warp
    Vec position{},forward{};      // of the camera the game rendered with
    float distance(Vec p) const {return dot(minus(p,position),forward);}
};
// One build per stereo pair. Consume both spans before the next build.
// No pointer to the game, the input array or its texture is retained.
class MarkerFrame {
public:
    static constexpr size_t maxTargets=64;
    void build(const Pair& pair,std::span<const WorldMarker> targets,
               const std::optional<VehicleSight>& sight=std::nullopt){
        time=pair.time;
        count={};
        if(!time || !pair.eye[0].optical.usable() || !pair.eye[1].optical.usable()) return;
        for(size_t i=0;i<2;++i) views[i]={pair.eye[i].warp,pair.eye[i].camera.position,pair.eye[i].camera.forward};
        // Bound work even for malformed lists. Never resolve conflicts using
        // just the beginning of an incomplete list. Reserve the sight slot.
        if(targets.size()<=maxTargets){
            // Sort once, before per-eye clipping. A different order per eye
            // can give conflicting colours even for identical centre rays.
            struct Entry {WorldMarker mark; float depth;};
            std::array<Entry,maxTargets> entries;
            size_t used=0;
            for(size_t i=0;i<targets.size();++i){
                auto mark=targets[i];
                if(mark.image.time!=time || !mark.id || !finite(mark.point) || !worldMarkerKind(mark.kind))
                    continue;
                if(mark.kind==MarkerKind::enemyLock && sight && sight->image.time==time &&
                   overlap(mark.image.crop,sight->image.crop)) continue;
                bool unique=true;
                for(size_t j=0;j<targets.size();++j){
                    const auto& other=targets[j];
                    if(j==i || other.image.time!=time) continue;
                    if(mark.id!=other.id || mark.kind!=other.kind){
                        if(mark.kind==MarkerKind::enemyLock && overlap(mark.image.crop,other.image.crop)){
                            unique=false;break;
                        }
                        continue;
                    }
                    if(j<i || !same(mark,other)){unique=false;break;}
                    // A second observation must never unhide an occluded eye.
                    for(size_t eye=0;eye<2;++eye)
                        mark.image.visible[eye]&=other.image.visible[eye];
                }
                if(!unique || (!mark.image.visible[0] && !mark.image.visible[1])) continue;
                auto depth=[&](const Camera& c){return dot(minus(mark.point,c.position),c.forward);};
                float z=.5f*(depth(pair.eye[0].optical)+depth(pair.eye[1].optical));
                if(std::isfinite(z)) entries[used++]={mark,z};
            }
            std::sort(entries.begin(),entries.begin()+used,[](const Entry& a,const Entry& b){
                if(a.depth!=b.depth) return a.depth>b.depth;
                if(a.mark.kind!=b.mark.kind) return a.mark.kind<b.mark.kind;
                return a.mark.id<b.mark.id;
            });
            for(size_t i=0;i<used;++i){
                const auto& mark=entries[i].mark;
                auto style=mark.kind==MarkerKind::health?enemyHp:
                           mark.kind==MarkerKind::enemyLock?enemyLockRing:
                           mark.kind==MarkerKind::distance?distanceLabel:destination;
                if(mark.span.x>0 && mark.span.y>0 && std::isfinite(mark.span.x) && std::isfinite(mark.span.y)){
                    style={mark.span.x,mark.span.y};
                    // Everything of a waypoint is in the upper half of its image: .08 is .04 of ink.
                    if(mark.kind==MarkerKind::goal) style.tallest=.08f;
                }
                append(pair,mark,style);
            }
        }
        if(sight && sight->image.time==time){
            auto point=fcsPoint(sight->vehicle,sight->depth,sight->aim);
            if(point) append(pair,{MarkerKind::sight,0,*point,sight->image},reticle);
        }
    }
    bool current(XrTime stamp) const {return stamp && stamp==time;}
    std::span<const MarkerDraw> draws(XrTime stamp,unsigned eye) const {
        if(!current(stamp) || eye>=2) return {};
        return {output[eye].data(),count[eye]};
    }
    const MarkerView& view(unsigned eye) const {return views[eye&1];}
    // For markers still present in the shared HUD. Either eye missing or
    // clipped leaves the whole icon on the plane. Preserve painter order.
    template<class Accept>
    MarkerFrame paired(XrTime stamp,Accept accept) const {
        MarkerFrame result;
        if(!current(stamp)) return result;
        result.time=stamp;
        result.views=views;
        auto full=[](const MarkerDraw& d){
            auto r=d.quad.sourceUV;
            return !d.clipped && r.left==d.tile.left && r.top==d.tile.top &&
                   r.right==d.tile.right && r.bottom==d.tile.bottom;
        };
        auto right=draws(stamp,1);
        for(const auto& a:draws(stamp,0)){
            auto b=std::find_if(right.begin(),right.end(),[&](const MarkerDraw& d){
                return a.kind==d.kind && a.id==d.id;
            });
            if(b==right.end() || !full(a) || !full(*b) || !accept(a)) continue;
            result.output[0][result.count[0]++]=a;
            result.output[1][result.count[1]++]=*b;
        }
        return result;
    }
private:
    XrTime time{};
    std::array<size_t,2> count{};
    std::array<MarkerView,2> views{};
    std::array<std::array<MarkerDraw,maxTargets+1>,2> output{};
    static bool overlap(Rect a,Rect b){
        return a.left<b.right && b.left<a.right && a.top<b.bottom && b.top<a.bottom;
    }
    static bool same(const WorldMarker& a,const WorldMarker& b){
        auto x=a.image.crop,y=b.image.crop;
        return a.point.x==b.point.x && a.point.y==b.point.y && a.point.z==b.point.z &&
               a.span.x==b.span.x && a.span.y==b.span.y && a.over==b.over && a.dim==b.dim &&
               a.across.x==b.across.x && a.across.y==b.across.y && a.across.z==b.across.z &&
               a.upright.x==b.upright.x && a.upright.y==b.upright.y && a.upright.z==b.upright.z &&
               x.left==y.left && x.right==y.right && x.top==y.top && x.bottom==y.bottom;
    }
    void append(const Pair& pair,const WorldMarker& mark,MarkerStyle style){
        auto r=mark.image.crop;
        if(!(0<=r.left && r.left<r.right && r.right<=1 &&
             0<=r.top && r.top<r.bottom && r.bottom<=1)) return;
        if(mark.hangs()){hang(pair,mark);return;}
        auto quads=projectMarker(pair,mark.point,style);
        for(size_t eye=0;eye<2;++eye){
            if(!mark.image.visible[eye] || !quads[eye]) continue;
            auto q=*quads[eye];
            auto& s=q.sourceUV;
            const bool clipped=s.left!=0 || s.top!=0 || s.right!=1 || s.bottom!=1;
            s={std::lerp(r.left,r.right,s.left),std::lerp(r.top,r.bottom,s.top),
               std::lerp(r.left,r.right,s.right),std::lerp(r.top,r.bottom,s.bottom)};
            if(!(s.left<s.right && s.top<s.bottom)) continue;
            output[eye][count[eye]++]={mark.kind,mark.id,q,r,mark.point,clipped,mark.body,mark.over,0,0,mark.dim};
        }
    }
    // Its middle and its edges as this eye sees them. The rasterizer cuts it at the edge of the picture.
    void hang(const Pair& pair,const WorldMarker& mark){
        for(size_t eye=0;eye<2;++eye){
            const auto& e=pair.eye[eye];
            const auto at=e.project(mark.point);
            const auto l=e.project(plus(mark.point,scale(mark.across,-.5f))),r=e.project(plus(mark.point,scale(mark.across,.5f)));
            const auto t=e.project(plus(mark.point,scale(mark.upright,.5f))),b=e.project(plus(mark.point,scale(mark.upright,-.5f)));
            if(!mark.image.visible[eye] || !at || !l || !r || !t || !b) continue;
            const float w=r->x-l->x,slope=r->y-l->y,h=b->y-t->y,slant=b->x-t->x;
            const float x=.5f*(std::abs(w)+std::abs(slant)),y=.5f*(std::abs(h)+std::abs(slope));
            if(!std::isfinite(at->x+at->y+x+y) || !(at->x+x>0 && at->x-x<1 && at->y+y>0 && at->y-y<1)) continue;
            const bool clipped=at->x-x<0 || at->x+x>1 || at->y-y<0 || at->y+y>1;
            const Rect to{at->x-.5f*w,at->y-.5f*h,at->x+.5f*w,at->y+.5f*h};
            output[eye][count[eye]++]={mark.kind,mark.id,{*at,to,mark.image.crop},mark.image.crop,mark.point,clipped,mark.body,mark.over,slant,slope,mark.dim};
        }
    }
};
} // namespace ac6
