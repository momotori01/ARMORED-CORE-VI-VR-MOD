#pragma once
#include "core_training_pose.hpp"

namespace ac6::training_mount {
// CPU review of an already paired, checked BD8070 G-buffer draw only.
// b4 and b5 are alternatives in world space. Never pre-multiply by b4.
struct Key {
    uint64_t frame{},generation{},ticket{};
    unsigned model{};
    bool operator==(const Key&)const=default;
};
struct Skin {
    unsigned slot{},index{};
    Camera matrix{};
};
struct Draw {
    Key key;
    Camera b4;
    std::array<Skin,4> skin;
    bool sameReferences{},paired{};
};
struct Review {
    static constexpr bool ownerKnown=false,hypothesisOnly=true;
    Camera eye;
    Vec pan,neck,head,left,right; // rigid cover, NOT animated attachment joints
    Vec motionLeft,motionRight;   // branch deltas for cover diagnostics only
    Vec b4Eye,lowerEye;
    float independentGap; // largest of three proxy displacements (m)
};
inline Camera basis(Camera raw) {
    raw.right=scale(raw.right,-1);
    raw.forward=scale(raw.forward,-1);
    return raw;
}
inline Vec point(const Camera& b, Vec p) {
    return plus(b.position,b.fromXR({p.x,p.y,-p.z}));
}
// key must be obtained from the checked actor entry, bind from the
// associated current upload. No retained pose, camera writes or tickets.
inline std::optional<Review> inspect(Key key,const rig::Joints& bind,const Draw& draw) {
    if(key.model!=8070 || !key.frame || !key.generation || !key.ticket ||
       key!=draw.key || !draw.sameReferences || !draw.paired || !draw.b4.usable()) return {};
    constexpr unsigned ids[]{4,8,11,13};
    for(unsigned i=0;i<4;++i){
        auto& s=draw.skin[i];
        if(s.slot!=ids[i] || s.index!=ids[i] || !s.matrix.usable()) return {};
    }
    auto fit=rig::place(8070,bind);
    if(!fit) return {};
    auto lower=basis(draw.skin[0].matrix), upper=basis(draw.skin[1].matrix);
    // The skin maps rest coordinates to world. bindPose adds the spine
    // once, mounted then applies (eye - spine), so the bind origin cancels.
    auto body=BodySample::bindPose(key.frame,8070,upper,*fit,1.f);
    if(!body) return {};
    auto eye=body->locate(key.frame,1.f);
    if(!eye) return {};
    auto delta=minus(eye->position,point(upper,fit->eye));
    if(!finite(delta) || dot(delta,delta)>1e-8f) return {};
    auto l=point(upper,bind.left), r=point(upper,bind.right);
    auto dl=minus(point(basis(draw.skin[2].matrix),bind.left),l);
    auto dr=minus(point(basis(draw.skin[3].matrix),bind.right),r);
    auto hip=minus(point(lower,bind.spine),body->torso.position);
    auto gap=std::sqrt(std::max({dot(dl,dl),dot(dr,dr),dot(hip,hip)}));
    if(!std::isfinite(gap)) return {};
    // AC6CAB03 upper cushion surface median of the 9x9 central sample.
    constexpr Vec panCentre{0,.2808303f,-.16f};
    return Review{*eye,point(upper,plus(fit->eye,minus(panCentre,eyePoint))),
                  point(upper,bind.neck),point(upper,bind.head),l,r,dl,dr,
                  point(basis(draw.b4),fit->eye),point(lower,fit->eye),gap};
}
} // namespace ac6::training_mount
