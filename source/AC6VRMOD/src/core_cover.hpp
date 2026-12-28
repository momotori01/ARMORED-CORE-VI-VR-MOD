#pragma once
#include "purge_mount.hpp"
#include <atomic>

namespace ac6 {
// Socket planes are in seat space. The neck and both shoulders carry the scan on
// every AC, also over an arm's own cap: the pilot sits inside the core, and the
// core is processed out of the picture there.
struct CoreCover : Lining {
    // An arm ends in a round lid with claws about it, a head and the legs in a lid of their own: nobody was to see
    // them, they stand in the core. Radius of the patch that hides them from every eye position on all 17 cores,
    // however the arm has turned, and how far outside the joint it stands. No larger: what lies round the lid is
    // finished armour. Measured on the parts' own shapes (docs/core_hide.md). First the entry
    // for arms that were not read yet: what tools/check_mounts.py reckons with, as the first head.
    struct Root { unsigned arm; float radius,depth; };
    static constexpr Root roots[]={
        {0,.335f,.07f},{8070,.230f,.020f},{4210,.265f,-.060f},{8030,.305f,0},{8031,.305f,0},
        {4010,.325f,-.060f},{8010,.330f,-.020f},{8040,.340f,-.040f},{8060,.345f,-.060f},{8020,.345f,-.010f},
        {3010,.350f,0},{7010,.350f,.020f},{1080,.435f,-.020f},{1400,.445f,-.060f},{1010,.450f,-.040f},
        {1011,.450f,-.040f},{6010,.450f,-.020f},{2010,.470f,0},{2210,.485f,-.040f},{5010,.550f,-.040f}};
    static constexpr const Root& root(unsigned arm){
        for(const auto& r:roots) if(r.arm==arm) return r;
        return roots[0];
    }
    // armDepth of monitorSockets. The rest of `depth` moves the socket itself.
    static constexpr float shaderDepth=.07f,shaderDrop=.02f;
    // The arms the player's AC has on, 0 unknown. Written by the camera hook.
    inline static std::atomic<unsigned> arms{};
    // What the height of the seat reckons with over the pilot (rig_anchor.hpp).
    static constexpr float collarRadius=.24f;
    // The lid under a head: how far above the neck joint the patch stands, and how far ahead of it. `longer`: how much more
    // it reaches ahead and back than a round one. The whole underside of 8010 is one blank plate, .8 m wide and 1.1 m long.
    struct Collar { unsigned head; float radius,above,ahead,longer; };
    static constexpr float wideCollar=.42f; // the limit of a patch there
    static constexpr Collar collars[]={
        {0,collarRadius,0,0,0},{1110,.175f,-.020f,-.005f,0},{1010,.180f,-.075f,-.020f,0},{1011,.180f,-.075f,-.020f,0},
        {8040,.180f,0,0,0},{8030,.200f,0,0,0},{8031,.200f,0,0,0},{1400,.205f,0,0,0},
        {1510,.205f,0,.015f,0},{8350,.205f,0,0,0},{9400,.205f,0,0,0},{8020,.205f,-.090f,-.030f,0},
        {8150,.215f,-.025f,-.005f,0},{6110,.225f,0,0,0},{8060,.225f,0,0,0},{6010,.230f,0,0,0},
        {1080,.235f,0,0,0},{3310,.235f,-.020f,-.005f,0},{3010,.240f,0,0,0},{3110,.240f,0,0,0},
        {4110,.240f,-.020f,-.005f,0},{7010,.240f,0,0,0},{2010,.245f,-.020f,-.005f,0},{5010,.265f,0,0,0},
        {5110,.270f,0,0,0},{8070,.270f,-.015f,-.005f,0},{4010,.290f,-.020f,-.005f,0},{8010,.375f,-.010f,.040f,.200f}};
    static constexpr const Collar& collar(unsigned model){
        for(const auto& c:collars) if(c.head==model) return c;
        return collars[0];
    }
    // The lid on the legs, from BD_Root, where they carry the core.
    struct Lid { unsigned legs; float radius,above,ahead; };
    static constexpr Lid lids[]={
        {0,.400f,.02f,0},{1010,.270f,.020f,0},{1011,.270f,.020f,0},{3310,.280f,0,.160f},{1410,.285f,.020f,0},
        {1510,.300f,.080f,0},{7510,.315f,.020f,0},{5510,.370f,.060f,0},{8010,.375f,0,0},{1400,.390f,0,0},
        {9400,.390f,0,0},{1080,.390f,.020f,0},{6320,.410f,0,.040f},{8020,.410f,.020f,.040f},{8350,.415f,0,0},
        {7010,.435f,0,.020f},{8060,.450f,0,0},{5010,.455f,0,-.020f},{3010,.455f,0,0},{6010,.455f,0,.040f},
        {1110,.465f,.100f,0},{8070,.540f,.040f,-.020f},{4410,.560f,.020f,0},{4010,.570f,.120f,.040f},
        {8040,.580f,.020f,0},{2010,.585f,0,0},{8030,.735f,.120f,.020f},{8031,.735f,.120f,.020f}};
    static constexpr const Lid& lid(unsigned model){
        for(const auto& l:lids) if(l.legs==model) return l;
        return lids[0];
    }
    // A shoulder weapon hangs on the core by a holder of its own (wp_?_8955; wp_?_8950 for a weapon of the hand that is
    // carried there), and that by a drum. The round end of the drum lies against the core: nobody was to see it. Its middle
    // from Spine1, metres out to its side, up and ahead: the core's own marks 13 and 14, .092 further in.
    struct Hang { unsigned core; float out,up,ahead; };
    static constexpr Hang hangRows[]={
        {1010,1.366f,1.547f,-1.855f},{1011,1.366f,1.547f,-1.855f},{1080,1.358f,2.193f,-2.729f},{1400,.908f,1.570f,-2.105f},
        {2010,1.433f,1.545f,-1.937f},{3010,1.088f,1.791f,-1.728f},{4010,1.277f,1.965f,-2.154f},{5010,2.082f,1.639f,-2.124f},
        {6010,1.591f,1.923f,-1.612f},{7010,1.490f,1.861f,-2.272f},{8010,3.717f,2.206f,-2.954f},{8020,1.309f,1.320f,-1.513f},
        {8030,1.445f,1.728f,-2.221f},{8031,1.445f,1.728f,-2.221f},{8040,1.237f,1.810f,-2.775f},{8060,.987f,1.539f,-1.789f},
        {8070,1.633f,2.095f,-2.118f}};
    static constexpr const Hang* hang(unsigned model){
        for(const auto& h:hangRows) if(h.core==model) return &h;
        return nullptr;
    }
    // The end is .176 m in radius and the drum .205 m: all of it, from every place of the eyes, takes .215.
    static constexpr float hangRadius=.235f;
    // On which side there is such a holder: 1 left, 2 right. Written by the camera hook.
    inline static std::atomic<unsigned> holders{};
    // The legs the player's AC has on, 0 not read yet. Written by the camera hook.
    inline static std::atomic<unsigned> legs{};
    // The head the player's AC has on, 0 not read yet. Written by the camera hook.
    inline static std::atomic<unsigned> head{};
    // With the head out of the pilot's picture (ac6_parts.hpp) its lid is as well: there is nothing to hide over the
    // neck, and a patch would float there. The shader finds no patch that lies below the eye, so its height goes there.
    static constexpr float nowhere=-1000.f;
    float neckHeight(bool lid)const{return lid?seen(neck).y:nowhere;}
    // How far the neck of a core leans ahead, in degrees. A head follows it, so that its lid is always square to it: that is
    // how the patch has to lie. Level, it left up to 19 cm of the lid in sight on 3010, where the neck is far ahead.
    static constexpr float lean(unsigned model){
        return model==3010?20.f:model==1080?25.f:model==1010 || model==1011 || model==8010?15.f:10.f;
    }
    // Radius, length and lean of the patch at the neck in the one number the shader has for them (monitorNeck): metres below
    // 1, whole centimetres below 128, then steps of 5 degrees.
    float patch()const{
        const auto& c=collar(head.load(std::memory_order_relaxed));
        return seen(radius)+std::ceil(c.longer*shown*100-.01f)+128*std::round(lean(core)/5);
    }
    // Down from Spine1 to BD_Root, where the legs carry the core: the resting pose of each core (core-joints.txt of the
    // measuring runs). 0: a core that was not measured, no patch.
    static constexpr float waistDrop(unsigned model){
        constexpr struct { unsigned core; float down; } drops[]={
            {1010,.903f},{1011,.903f},{1080,1.047f},{1400,.398f},{2010,1.297f},{3010,.796f},{4010,.431f},{5010,.648f},{6010,.520f},
            {7010,.438f},{8010,.499f},{8020,.863f},{8030,.508f},{8031,.508f},{8040,.739f},{8060,.872f},{8070,.223f}};
        for(const auto& d:drops) if(d.core==model) return d.down;
        return 0;
    }
    static CoreCover fromJoints(Vec neck,Vec top,Vec left,Vec right){
        if(!finite(neck) || !finite(top) || !finite(left) || !finite(right)) return {};
        const auto& c=collar(head.load(std::memory_order_relaxed));
        neck.y+=c.above;
        neck.z+=c.ahead;
        return {{neck,c.radius,left,right,true,true}};
    }
    // .2: the lowest neck is .57 m over the eye, and the seat rides up to .2 m (Calm) and .12 m (BobSoftener) against
    // the AC. The covers go with the AC and must not vanish then. CoreFit::valid is the strict test of the joints.
    bool valid()const{return finite(neck) && neck.y>eyePoint.y+.2f && radius>=.15f && radius<=wideCollar &&
                               finite(port) && port.x<-.65f &&
                               finite(starboard) && starboard.x>.65f;}
    // How many times as large as it is the AC is shown, about the resting eye (world_scale.hpp): the places and the radii as the shader
    // has to have them. .009: what is opaque reaches so far over the radius (monitorSockets), and that much does not grow.
    float shown{1};
    Vec seen(Vec at)const{return shown==1?at:plus(eyePoint,scale(minus(at,eyePoint),shown));}
    float seen(float wide)const{return wide*shown+std::max(0.f,shown-1)*.009f;}
    // The middle of the hub of an arm. The shader takes its own depth and drop off again.
    Vec hub(bool right,float depth)const{
        const float out=right?1.f:-1.f;
        const Vec at=right?starboard:port;
        return plus(seen({at.x+out*depth,at.y-shaderDrop,at.z}),{-out*shaderDepth,shaderDrop,0});
    }
    // The opaque insert that used to be appended here read as a floating box.
    // Nothing is added; cockpit.cpp still asks.
    static bool append(std::vector<PurgeMount::Vertex>&){return false;}
};
} // namespace ac6
