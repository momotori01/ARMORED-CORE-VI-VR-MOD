#include "camera.hpp"
#include "camera_work.hpp"
#include "slow_motion.hpp"
#include "view_mode.hpp"
#include "world_scale.hpp"
#include "training_view.hpp"
#include "seat_presentation.hpp"
#include "camera_filter.hpp"
#include "view_timing.hpp"
#include "seat_view_evidence.hpp"
#include "body_feed.hpp"
#include "view_mode.hpp"
#include "desktop_view.hpp"
#include "ac6_body.hpp"
#include "head_follow.hpp"
#include "seat_steady.hpp"
#include "pitch_lock.hpp"
#include "arm_clear.hpp"
#include "ac6_action.hpp"
#include "flinch.hpp"
#include "view_choice.hpp"
#include "view_level.hpp"
#include "seat_start.hpp"
#include "cinema_view.hpp"
#include "scene_step.hpp"
#include "ac6_parts.hpp"
#include "scene_copy.hpp"
#include "ac6_fades.hpp"
#include "own_head.hpp"
#include "part_fade.hpp"
#include "view_choice.hpp"
#include "own_parts.hpp"
#include "lens_effects.hpp"
#include "scene_behind.hpp"
#include "hook_watch.hpp"
#include "fit_choice.hpp"
#include "marker_native.hpp"
#include "actor_identity.hpp"
#include "core_training_pose.hpp"
#include "core_look.hpp"
#include "core_near.hpp"
#include "scene_depth.hpp"
#include "shadow_fit.hpp"
#include "game_quality.hpp"
#include "narrow_view.hpp"
#include "temp_aa.hpp"
#include "fine_follow.hpp"
#include "pose_receipt.hpp"
#include "draw_probe.hpp"
#include "background_input.hpp"
#include <charconv>
#include <cstdio>
#include <share.h>
#include "midhook.h"
#include "crash_note.hpp"
#include "log.h"
#include <mutex>
#include <cstring>

namespace ac6 {
namespace {
struct Matrix {
    struct Row { Vec xyz; float w; } rows[4];
    Camera camera() const { return {rows[0].xyz,rows[1].xyz,rows[2].xyz,rows[3].xyz}; }
};
struct RenderCamera {
    unsigned char prefix[16];
    Matrix world;
    unsigned char gap[8];
    float vertical;
    unsigned char later[nearplane::kAspect-0x5c];
    nearplane::Field aspect;
    unsigned char more[nearplane::kField-0x80];
    nearplane::Field nearest;
    unsigned char rest[nearplane::kFar-0xa4];
    nearplane::Field farthest;
};
static_assert(offsetof(RenderCamera,aspect)==nearplane::kAspect);
static_assert(offsetof(RenderCamera,farthest)==nearplane::kFar);
static_assert(offsetof(RenderCamera,nearest)==nearplane::kField);
static_assert(offsetof(RenderCamera,vertical)==0x58);
static_assert(offsetof(RenderCamera,world)==0x10);
std::mutex guard;
viewtiming::Capture timing;
std::mutex timingOutput;
viewproof::Originals originals;
viewproof::Writer proofWriter;
viewtiming::Writer timingWriter;
Seat seat;
XrTime centreAt{};
bool centreFirst{};
auto& fitProjection=fitview::on;
bool missionTorso=false;
CameraFilter cameraFilter;
MountSource filteredSource{};
BodyFeed feed;
MountedStep mountedStep;
// The controlled AC's torso from game memory (ac6_body.hpp). It needs no
// ticket: it is read on the game thread inside the camera write itself.
// 0 off, 1 missions only, 2 wherever the AC exists (garage inspection).
int bodyMode=1;
bool bodySupported=false;
body::Reader bodyReader;
body::BobSoftener bodyBob;
body::Bridge bodyBridge;
std::optional<body::Reading> rideSeat;  // the last seat, for a cutscene that begins or runs
bool rideWas{};                         // that seat was one of a cutscene
XrTime rideTime{};
// The own AC of a cutscene may be a copy on its stage (scene_copy.hpp).
scene::Ride ride;
uintptr_t copyParts{};      // the seat of this write is in a copy: where its actor keeps the part models. 0: in the controlled AC
uintptr_t copyWas{};
unsigned copyLines=0,copyLeftLines=0;
unsigned bodyBridgeLines=0;
// Where the game moves the drawn AC in one frame: the end of an assault boost, steps in the ground.
body::DrawnEase bodyEase;
// How far all of the easing together may take the eye from the drawn torso, and what it was (AC6VR_SEAT_LEASH, docs/body_camera.md).
body::Leash bodyLeash;
float leashLength=body::DrawnEase::kMost;
float leashFixed=-1; // AC6VR_SEAT_LEASH, for pictures to compare; else HEAD BOB says: 0 as the torso, 10, 20 or 40 cm
XrTime leashLogged=0;
bool headFollows=true; // the own head goes with the seat (head_follow.hpp). AC6VR_HEAD_FOLLOW=0, to compare
int bodyDrawn=-1; // the last one seen
unsigned bodyDrawnLines=0;
// AC6仕様: the upper body follows the aim up to about 45 degrees, beyond that
// only the lock ring moves on. The game's own torso does not pitch with the
// aim (docs/body_camera.md), so the seat takes the pitch over from the game
// camera of the same write. Always on: the user's decision, 2026-12-23. An AIM_FOLLOW=0 that an older launcher
// has kept does not count. AC6VR_TEST_AIM_FOLLOW=0 is for comparing pictures.
body::AimFollow aimFollow;
bool aimFollowOn=true;
unsigned aimFollowLines=0,aimFollowWide=0;
XrTime aimFollowLogged=0;
// AC6VR_BODY_BOB: 0 no softening, 1 light, 2 stronger, 3 (default) light, and the shake of a boost taken off.
int bodyBobLevel=3;
// While the own AC swings itself, with a blade, a kick, a stance, the seat looks along the sight (seat_steady.hpp, VR MENU: STEADY).
steady::Seat seatSteady;
steady::Place seatPlace; // and what the game moves the torso by in the one frame in which it begins
unsigned seatSteadyLines=0,seatFlinchLines=0,seatLeapLines=0;
// PITCH LOCK, on until the lever in the cockpit goes up. While it is on the view never tilts, and what hits the AC does not shake it (pitch_lock.hpp).
pitchlock::Lock pitchLock;
viewlevel::Level viewLevel;      // PITCH LOCK: the view, and not the seat (177)
viewlevel::Watch viewWatch;
XrTime viewLogged=0;
unsigned viewLines=0;
// A menu that stops the world stops the seat as well: its clock, for all that eases and swings in it, and its place (scene_behind.hpp).
behind::Outside outside;
behind::Clock worldClock;
XrTime seatClock=0;
behind::Still seatStill;
hookwatch::Watch hookWatch;
pitchlock::Sway seatSway;
pitchlock::Fallen seatFallen;
pitchlock::Down seatDown;
seatstart::Seat seatStart;         // level while a sortie begins (222)
pitchlock::Wreck seatWreck;       // PITCH LOCK: shot down the cockpit leans, and the view does not (191)
bool wreckLies=false;
unsigned wreckLines=0;
flinch::Watch seatFlinch;
bool armsAway=false;     // the AC lies beside the locked seat and gets up: its arms are not in the picture (Fallen::rises)
pitchlock::Watch lockWatch;
pitchlock::Facing seatFacing;
int pitchLockWas=-1;
unsigned lockLines=0;
XrTime lockLogged=0;
armclear::Clear armClearing; // VR MENU: NEAR_ARMS
float armClear=0,armClearMost=0; // metres: nothing of the own arms nearer than this in this frame (arm_clear.hpp), and the most of one motion
// Is the AC boosting, and the nodding of the seat while it does.
body::Thrust bodyThrust;
body::NodCalm bodyNod;
struct BodyUse {
    XrTime time{};
    Camera root{};
    MountSource source{};
    bool boosting{};
    bool hurried{};  // and with a shake that needs the longer leash
    Camera torso{};  // the seat where the drawn torso alone holds it
    body::Bone spine{};
    Vec origin{};    // of that bone
    body::Skeleton skeleton{};
    Vec behind{};    // the seat is kept that far from there on purpose (seatPlace)
} bodyUse;
const char* bodyIssue="off";
unsigned headSwings{},headSwingLines{};  // of the log
headfollow::Slips headSlips;
bool headAstray=false;   // in this camera write: the pilot sees no own head (headfollow::astray)
unsigned headBlink=0;    // AC6VR_HEAD_BLINK=n, to measure: the same in every n-th write, and a line in the log
// The engine's own draw switch of the player's core (ac6_parts.hpp). Written
// only inside the camera write below, on the game thread.
parts::CoreSwitch coreSwitch;
const char* coreExterior="idle";
unsigned partsAway{};   // CoreSwitch::Own
// The near-camera fade of the player's own parts (ac6_parts.hpp), stopped and
// given back in the same scope. fadeTestMs is for AC TEST only: see install.
parts::FadeSwitch fadeSwitch;
scene::CopyParts copied;    // the same two for the copy in a cutscene
ownparts::Watch ownParts;
bool lensTold=false,blurTold=false;
const char* nearFade="idle";
// The near-camera fade of everything else (ac6_fades.hpp): the game's shared table, changed while the seat is the view.
parts::WorldFades worldFades;
parts::Step worldFade=parts::Step::idle;
bool worldFadeConfigured=true;
// The seat's own near plane (core_near.hpp), 0 = the game's.
float seatNear=nearplane::kSeat;
float gameNear{},usedNear{};  // the last one replaced and what it became, for the log
bool fadeConfigured=true;
unsigned fadeTestMs=0;
// AC TEST only (AC6VR_TEST_CORE_HIDE=1): the training seat hides the core too.
bool coreTestSeat=false;
// Identity only. Never retain a transform or infer a seat from a game view.
// A mission producer is explicit. The compatibility path starts on its
// first confirmed bind, leaving ordinary head tracking alone without one.
struct TorsoContinuity {
    bool external{};
    MountSource active{},candidate{};
    XrTime candidateTime{},latest{};
    void interrupt(){candidate={};candidateTime=0;}
    bool accept(MountSource now,XrTime time){
        if(!now.actor || !now.model || !now.generation || time<=0){
            interrupt();
            return false;
        }
        // A new owner/generation must be independently resolved twice.
        // Only the second ticket's pose can be used.
        if(active.actor && now!=active &&
           (candidate!=now || time<=candidateTime || time-candidateTime>100000000)){
            candidate=now;
            candidateTime=time;
            return false;
        }
        active=now;
        interrupt();
        return true;
    }
} continuity;
std::optional<Tracking> pending;
cinemaview::Watch cinemaWatch;
Observed observed;
RenderCamera* last=nullptr;
float oldFov=0, lastFov=0;
bool overridden=false;
trainingview::Command calibration;
HWND calibrationWindow{};
corelook::Substitute lookSeat; // test option only
// Before the first row is read, the original camera pointer is already in RAX.
void inspect(ervr::MidHookRegs* registers,void*){
    auto cam=reinterpret_cast<RenderCamera*>(registers->rax);
    if(!cam) return;
    std::lock_guard<std::mutex> lock(guard);
    if(timing.armed()) timing.read(viewTimingQpc(),cam!=last);
    if(cam!=last) {
        calibration={};
        // A previously opened ticket cannot migrate to a different camera.
        if(last){pending.reset();feed.open(0);}
        continuity.interrupt();
        cameraFilter.reset();
        last=cam;
        overridden=false;
        observed.drawn.reset();
    }
    ++observed.reads;
    auto base=cam->world.camera();
    if(!base.usable()) { observed.fov=0; observed.drawn.reset(); return; }
    if(corelook::mode) base=lookSeat.seen(base);
    observed.base=base;
    observed.fov=cam->vertical;
    if(observed.drawn){
        auto& eye=observed.drawn->eye[0].camera;
        if(!sameView(base,eye) || !(std::abs(cam->vertical-lastFov)<.0001f))
            observed.drawn.reset();
    }
}

// Test option AC6VR_TEST_SEAT_LOOK, AC TEST only: the seat a headset would get
// (game memory), turned to the current fixed direction.
Camera lookFrom(const Camera& trainingSeatPose){
    if(!corelook::mode || !bodySupported) return trainingSeatPose;
    const auto reading=bodyReader.read(mem::process());
    const auto sample=reading && reading->mission?body::sample(*reading,1,Limits{}.unitsPerMetre):std::nullopt;
    const auto high=sample?sample->locate(1,Limits{}.unitsPerMetre):std::nullopt;
    static unsigned lines=0;
    if(lines<4){
        ++lines;
        LOGI("Seat look: training seat y=%.2f, memory seat %s y=%.2f",trainingSeatPose.position.y,
             high?"used":"unavailable",high?high->position.y:0.f);
    }
    if(!high) return trainingSeatPose;
    const auto view=corelook::turned(*high,corelook::current());
    return view.usable()?lookSeat.put(trainingSeatPose,view):trainingSeatPose;
}

// First write of a request: read the torso of this update. A repeated write
// inside the same request reuses that one reading, like a sealed feed.
bool memoryTorso(float unitsPerMetre,const Camera& game){
    if(!bodySupported || !pending || pending->cinema) return false;
    if(pending->plain){bodyIssue="normal-view";return false;}
    if(pending->body) return bodyUse.time==pending->time;
    bodyUse={};
    armClear=0;
    scene::Ride::Seat whose;
    if(pending->riding && scene::copySeat.load(std::memory_order_relaxed)){
        const auto playing=scene::remo(mem::process());
        whose=ride.look(mem::process(),playing?playing->number:0);
    }else ride.reset();
    const auto actor=whose.actor;
    if(!whose.rests) copyParts=whose.copy?whose.copy->set:uintptr_t{0};      // else the parts stay as they are, too
    auto reading=whose.rests?std::optional<body::Reading>{}:bodyReader.read(mem::process(),whose.copy?&whose.copy->from:nullptr);
    if(actor!=copyWas && reading && copyLines<200){
        copyWas=actor;
        ++copyLines;
        const auto at=reading->ground.position;
        LOGI("Seat in a cutscene: %s, core %u at %.1f %.1f %.1f",actor?"in the copy of the AC":"in the AC itself",reading->model,at.x,at.y,at.z);
    }
    if(reading) headfollow::restore(*reading,headfollow::link().look());
    // A cutscene may take the AC out of the player's hands: it is still the pilot's seat.
    if(reading && bodyMode==1 && !reading->mission && !pending->riding){
        bodyBridge.reset();
        bodyIssue="garage";
        return false;
    }
    if(reading){
        if(const auto missed=bodyBridge.misses(); missed && bodyBridgeLines<40){
            ++bodyBridgeLines;
            LOGI("Body camera bridged %u unreadable frame(s)",missed);
        }
        bodyBridge.good(*reading,pending->time);
    }else{
        // A single torn read must not throw the view back to the game camera.
        reading=bodyBridge.miss(pending->time);
        // Gone for a part of a cutscene: the pilot stays where the seat was last.
        if(!reading && pending->riding) reading=rideSeat;
    }
    if(!reading){
        if(!pending->riding) rideSeat.reset();
    }else{
        // The first shot of a cutscene, the next one, and the fight after it: at once, nothing swings over from the last place.
        if(rideSeat && (pending->riding || rideWas) && body::placedAnew(*rideSeat,*reading,unitsPerMetre,float(pending->time-rideTime)*1e-9f)){
            bodyEase.reset();
            bodyNod.reset();
            bodyBob.reset();
            seatSteady.reset();
            seatPlace.reset();
            pitchLock.reset();
            seatSway.reset();
            seatFallen.reset();
            seatDown.reset();
            seatWreck.reset();
            seatFlinch.reset();
            armsAway=false;
            cameraFilter.reset();
        }
        rideSeat=reading;
        rideWas=pending->riding;
        rideTime=pending->time;
    }
    if(!reading){bodyIssue=bodyReader.failure();return false;}
    auto sample=body::sample(*reading,pending->time,unitsPerMetre);
    if(!sample){bodyIssue="seat-rejected";return false;}
    if(int(reading->drawn)!=bodyDrawn){
        bodyDrawn=reading->drawn;
        if(bodyDrawnLines++<20) LOGI("Body camera follows the %s matrix",reading->drawn?"drawn":"model");
    }
    const auto plain=sample->locate(pending->time,unitsPerMetre);
    // Not on a monitor: there the picture turns with the aim, and the cockpit has to go along with it.
    const bool lockWanted=pitchlock::kSeatToo && viewchoice::get(viewchoice::PitchLock)==1 && !viewmode::desktop();
    if(!plain){bodyIssue="seat-rejected";return false;}
    leashLength=leashFixed>=0?leashFixed:body::leash(viewchoice::get(viewchoice::HeadBob));
    if(auto eased=bodyEase.apply(seatClock,*reading,*sample,unitsPerMetre,leashLength)) sample=std::move(eased);
    const Camera torsoAxes=sample->torso;   // before the nodding is taken off it and the aim put on
    const bool boosting=bodyBobLevel==3 && pending->filterBob && leashLength>0 &&
        bodyThrust.apply(seatClock,reading->ground.position,body::gait(reading->motion),unitsPerMetre);
    if(const float nod=bodyNod.apply(seatClock,reading->root,sample->torso,reading->generation,boosting); nod!=0)
        if(auto calmed=body::pitched(*sample,-nod,unitsPerMetre)) sample=std::move(calmed);
    // A cutscene begins while it is up: eased back to the plain torso view first.
    // `game` is the game's own camera of this write: its forward is the aim. Asked in every frame, or its clock stops and
    // it comes back in one jump.
    const bool follows=aimFollowOn && !pending->riding && scene::piloted.load(std::memory_order_relaxed) &&
        !body::felled(reading->motion);
    if(const float pitch=aimFollow.apply(seatClock,game,reading->root,sample->torso,reading->generation,{},follows); pitch!=0){
        if(auto tilted=body::pitched(*sample,pitch,unitsPerMetre)){
            sample=std::move(tilted);
            // Twice a second, at first; and for as long as the session goes where the seat stays behind the aim by more than 8 degrees.
            const auto upward=[&](Vec v){return std::asin(std::clamp(dot(v,reading->root.up),-1.f,1.f))*57.29578f;};
            const float seatUp=upward(sample->torso.forward);
            const bool wide=std::abs(upward(game.forward)-seatUp)>8;
            if((wide?aimFollowWide<3000:aimFollowLines<120) && std::abs(pitch)>.035f &&
               (pending->time<aimFollowLogged || pending->time-aimFollowLogged>500000000ll)){
                ++(wide?aimFollowWide:aimFollowLines);
                aimFollowLogged=pending->time;
                LOGI("Aim follow aim=%+.1f added=%+.1f deg, the seat %+.1f%s",upward(game.forward),pitch*57.29578f,seatUp,wide?", behind":"");
            }
        }
    }
    // Asked in every frame as well.
    float swayed=0;
    {
        const auto act=action::read(mem::process(),mem::module(mem::process(),reading->player,mem::off::Mod_AimTurn));
        auto doer=act.doer==action::Doer::own?steady::Doer::own:act.doer==action::Doer::foe || body::felled(reading->motion)?steady::Doer::foe:
                        act.doer==action::Doer::none?steady::Doer::none:steady::Doer::unknown;
        const bool down=body::felled(reading->motion);
        const bool lies=seatDown.apply(down,reading->motion);
        // Shot down with PITCH LOCK on (191): the cockpit leans the way the torso lies, by 20 degrees at most.
        seatWreck.step(seatClock,reading->generation,down,reading->motion,
                       viewchoice::get(viewchoice::PitchLock)==1 && !viewmode::desktop() && !pending->riding);
        // STB steadies the AC's own boosts as well. Locked, the seat does not turn with them in the first place.
        const auto steadied=steady::Amount(viewchoice::get(viewchoice::Steady));
        const bool rushes=steadied!=steady::Amount::off && doer==steady::Doer::none && !down && !pending->riding && pitchlock::rush(act.kind,act.motion);
        if(rushes && !lockWanted) doer=steady::Doer::own;
        // And the lean of a jump, from the crouch to the landing (171). The seat turns with the AC and goes where the torso goes, as ever.
        else if(steadied!=steady::Amount::off && doer==steady::Doer::none && !down && !pending->riding && !lockWanted && pitchlock::leap(act.kind,act.motion,reading->motion.value_or(-1))) doer=steady::Doer::leap;
        // What the foe does (143): a stagger, a light hit laid over anything else, and lying there until the AC stands again. Locked, the seat does not lean with any of
        // it; only its place goes more softly in a light hit, which the lock knows nothing of.
        const bool steadies=steadied!=steady::Amount::off && !pending->riding;
        const bool jerks=steadies && seatFlinch.apply(seatClock,flinch::read(mem::process(),uintptr_t(reading->player)),reading->generation);
        const bool struck=doer==steady::Doer::foe || pitchlock::struck(reading->motion.value_or(-1));
        if(steadies && !lockWanted){
            if(lies) doer=steady::Doer::down;
            else if(struck && doer!=steady::Doer::own) doer=steady::Doer::struck;
            else if(jerks && doer!=steady::Doer::own) doer=steady::Doer::flinch;
        }
        const bool wrecked=seatWreck.lies();                     // with every step of STB, and nothing of the torso's swing is left beside it
        if(wrecked) doer=steady::Doer::down;
        if(std::exchange(wreckLies,wrecked)!=wrecked && wreckLines++<100)
            LOGI("Shot down: the cockpit %s, it leans by %.0f deg",wrecked?"goes over with the AC":"is up again",seatWreck.lean()*57.29578f);
        const auto fallen=seatFallen.apply(seatClock,down,scene::piloted.load(std::memory_order_relaxed));
        static unsigned armsAwayLines=0;
        if(const bool rises=(lockWanted || steadies || wrecked) && !pending->riding && seatFallen.rises();std::exchange(armsAway,rises)!=rises && armsAwayLines++<60)
            LOGI("Own arms while the AC gets up: %s",rises?"out of the picture":"back");
        if(const auto level=pitchLock.apply(seatClock,reading->ground,seatWreck.seen(torsoAxes),sample->torso,reading->generation,
               pending->riding?pitchlock::Heading::slow:fallen?*fallen:doer==steady::Doer::own?pitchlock::Heading::with:pitchlock::Heading::hold,lockWanted,
               pitchlock::windUp(act.motion)?pitchlock::kWindUp:0.f,pitchlock::headingOf(game.forward)))
            if(auto locked=steady::seated(*sample,*level,unitsPerMetre)) sample=std::move(locked);
        if((lockWanted || steadies) && !pending->riding)
            swayed=down?pitchlock::Sway::kDown:struck?(lockWanted?pitchlock::Sway::kStruck:pitchlock::hits(steadied)):jerks?pitchlock::hits(steadied):0.f;
        if(rushes) swayed=swayed>0?std::min(swayed,pitchlock::rushes(steadied)):pitchlock::rushes(steadied);
        const auto held=seatSteady.apply(seatClock,game,reading->ground,sample->torso,reading->generation,
                                         wrecked?steady::Amount::high:steadied,doer,
                                         !pending->riding && (doer==steady::Doer::down || scene::piloted.load(std::memory_order_relaxed)),pitchLock.share(),
                                         seatWreck.seat(pitchLock.level(reading->ground),torsoAxes,reading->ground),viewmode::desktop()?0.f:steady::kSwift,
                                         steady::upright(sample->torso,reading->ground,aimFollow.current()*(1-pitchLock.share())));
        const float under=held?steady::angleOf(steady::between(*held,sample->torso))*57.29578f:0.f;
        const float clear=armClearing.apply(seatClock,under,seatSteady.leaps()?armclear::Cause::other:doer!=steady::Doer::own?armclear::Cause::keep:
                                            act.move==action::Move::melee || act.move==action::Move::kick?armclear::Cause::blow:armclear::Cause::other,
                                            viewchoice::get(viewchoice::NearArms)==1);
        if(held){
            if(auto seated=steady::seated(*sample,*held,unitsPerMetre)){
                sample=std::move(seated);
                armClear=clear;
                sample->sockets=armclear::sockets(armClear);
                armClearMost=std::max(armClearMost,armClear);
            }
        }
        if(const auto swung=seatSteady.take(); swung && (swung->by==steady::Doer::leap?swung->torso>5 && seatLeapLines++<150:swung->by==steady::Doer::flinch?seatFlinchLines++<80:seatSteadyLines++<200)){
            LOGI("Steady seat: a motion of %.2f s, the torso up to %.0f deg from the sight, the seat %.0f deg%s%s",
                 swung->seconds,swung->torso,swung->seat,swung->struck?", struck":"",
                 swung->by==steady::Doer::down?", shot down":swung->by==steady::Doer::struck?", a stagger":swung->by==steady::Doer::flinch?", a light hit":swung->by==steady::Doer::leap?", a jump":"");
            if(const float most=std::exchange(armClearMost,0.f);most>0) LOGI("Own arms in it: left out up to %.1f m from the eye",most);
        }
    }
    Vec behind=seatPlace.apply(seatClock,plain->position,reading->ground.position,body::DrawnEase::turned(*reading),reading->generation,
                               seatSteady.fixed() || pitchLock.share()>.5f,unitsPerMetre);
    behind=plus(behind,pitchLock.beside(plus(plain->position,behind),reading->ground));
    behind=plus(behind,seatSway.apply(seatClock,plus(plain->position,behind),reading->ground,reading->generation,swayed,unitsPerMetre));
    sample->torso.position=plus(sample->torso.position,behind);
    // The last word while a sortie begins (222): the AC gets up out of a deep bow then, in the dark, and neither that nor its sway reaches the seat.
    if(const auto eyes=sample->profile.mounted(sample->model,sample->torso,unitsPerMetre)){
        Camera open=sample->torso;
        open.position=eyes->position;
        if(const auto start=seatStart.apply(seatClock,seatstart::said.now(),reading->ground,pitchLock.level(reading->ground),open,!viewmode::desktop(),
                                            body::felled(reading->motion) || seatWreck.lies(),unitsPerMetre))
            if(auto seated=steady::seated(*sample,*start,unitsPerMetre)){
                const Vec by=minus(start->position,open.position);
                sample=std::move(seated);
                sample->torso.position=plus(sample->torso.position,by);
                behind=plus(behind,by);
            }
        static unsigned startLines=0;
        if(const auto seen=seatStart.take();seen && startLines<200){
            ++startLines;
            if(seen->over) LOGI("Start of a sortie: the seat was level for %.1f s; the torso leaned by up to %.1f deg, the seat by %.2f; the eyes up to %.2f m from where the AC had them",
                                seen->seconds,seen->torso*57.29578f,seen->seat*57.29578f,seen->moved);
            else LOGI("Start of a sortie: the seat stands level, cabin dark=%d, opening=%d",seatstart::said.now().dark,seatstart::said.now().opening);
        }
    }
    pending->body=std::move(sample);
    bodyUse={pending->time,reading->ground,{reading->model,uint64_t(reading->player),reading->generation},boosting,
             boosting && bodyThrust.hurried(reading->motion,unitsPerMetre),*plain,
             reading->bone,reading->spine.position,reading->skeleton,behind};
    bodyIssue="";
    return true;
}

// AC6 1.09. At +28 the three basis rows are complete. The position is still
// in XMM1 and will be stored by the game. Keep all four original W components.
void write(ervr::MidHookRegs* registers,void*){
    auto cam=reinterpret_cast<RenderCamera*>(registers->rdi);
    std::lock_guard<std::mutex> lock(guard);
    if(timing.armed()){
        const auto stamp=viewTimingQpc();
        const bool matched=cam && cam==last;
        timing.write(stamp,matched,cam!=nullptr);
        if(matched && receipt::probeEnabled.load(std::memory_order_relaxed))
            receipt::probe.observe(timing.frame(),stamp,(pending || calibration.observeOnly)?nullptr:&calibration);
        if(matched && !pending && calibration.issued && calibration.movingUntil &&
           !calibration.observeOnly && drawprobe::enabled.load(std::memory_order_relaxed))
            if(auto* slot=drawprobe::records.get(timing.frame()))slot->observe(stamp);
    }
    if(!cam || cam!=last) return;
    static slow::Motion motion;
    static unsigned motions=0;
    if(const auto s=motion.step(mem::process(),GetTickCount64(),slow::shared.load(std::memory_order_relaxed));
       s.event!=slow::Event::none && motions++<200)
        LOGI("Slow motion of an animation: %s, speed %.2f",
             s.event==slow::Event::began?"began":s.event==slow::Event::over?"over":"ended for the co-op",s.factor);
    // Off unless AC6VR_HIDE_FLAT_TEST=1: takes the flat lock sight off and back in turns (AC TEST).
    nativemarker::source.rehearse(mem::process(),(pending && pending->plain) || !viewmode::cockpit());
    if(const auto call=cameraWork.load(std::memory_order_acquire)) call();
    // Hidden only when this write puts the eyes on the torso read from game
    // memory. Every other way out of this function gives the core back.
    struct CoreScope {
        RenderCamera* cam;
        bool seat=false,trainingSeat=false,headset=false;   // headset: the game's own view in both eyes
        XrTime written=0;
        float outputAspect=0;
        ~CoreScope(){
            static nearplane::Width width;
            static uint64_t sampleAt=0,reportAt=0;
            static float lastDistance=0;
            static bool below=false;
            static unsigned reports=0;
            if(seat || (trainingSeat && coreTestSeat)){
                const auto now=GetTickCount64();
                if(width.output!=outputAspect){
                    width.begin(outputAspect);
                    lastDistance=0;
                    sampleAt=now+250;
                    reportAt=0;
                    below=false;
                }
                const bool check=seat && bodySupported && seatNear>0 && now>=sampleAt;
                nearplane::Lens lens{};
                if(check){
                    sampleAt=now+250;
                    lens=nearplane::culling(mem::process());
                    const float before=width.aspect();
                    width.sample(lens,cam->vertical,lastDistance,cam->farthest.value);
                    const float margin=lens.margin();
                    const bool low=margin>0 && margin<1;
                    if(width.aspect()!=before || low!=below) reportAt=0;
                    below=low;
                }
                const float wanted=nearplane::safe(seatNear,cam->vertical,cam->aspect.value,cam->farthest.value,width.aspect());
                const auto game=nearplane::pull(cam->nearest,wanted);
                lastDistance=game?wanted:0;
                if(game && (*game!=gameNear || std::abs(wanted-usedNear)>.005f)){
                    gameNear=*game;
                    usedNear=wanted;
                    LOGI("Seat near plane: game %.2f m, seat %.2f m (view %.3f rad, aspect %.3f, far %.0f m)",
                         *game,wanted,cam->vertical,cam->aspect.value,cam->farthest.value);
                }
                if(check && reports<300 && now>=reportAt){
                    ++reports;
                    reportAt=now+10000;
                    LOGI("Seat frustum: aspect camera=%.4f output=%.4f guarded=%.4f near=%.4f m | last view=%.4f aspect=%.4f near=%.4f far=%.0f corners=%.3fx",
                         cam->aspect.value,outputAspect,std::max(cam->aspect.value,width.aspect()),cam->nearest.value,
                         lens.vertical,lens.aspect,lens.nearest,lens.farthest,lens.margin());
                }
            } else {
                width={};
                lastDistance=0;
            }
            // What the picture's depth is measured from, for the markers behind things.
            if(cam->nearest.kind==1) scenedepth::store.lens(cam->nearest.value);
            // OWN HEAD, OWN ARMS, OWN LEGS: they change behind a band of noise (part_fade.hpp). All weapons go with the arms.
            const bool seated=seat || (trainingSeat && coreTestSeat);
            const auto unseen=[](viewchoice::Which w,unsigned part){return viewchoice::hidden(w)?part:0u;};
            const auto out=partfade::fade().hide((ownhead::hidden()?partfade::Head:0u)|unseen(viewchoice::HideArms,partfade::Arms|partfade::Weapons)|
                unseen(viewchoice::HideLegs,partfade::Legs),seated,GetTickCount64());
            static unsigned blinks=0;
            const bool blink=headBlink && seat && ++blinks%headBlink==0;
            if(blink && blinks/headBlink<=600) LOGI("Head blink: the picture for %lld",(long long)written);
            const unsigned astray=((headAstray || blink?unsigned(parts::CoreSwitch::OwnHead):0u)|
                                   (armsAway && seat?unsigned(parts::CoreSwitch::OwnArms)|parts::CoreSwitch::OwnWeapons:0u))&~out;   // for this frame, without the noise
            const auto inCopy=seat?copyParts:uintptr_t{0};
            auto& exterior=inCopy?copied.core:coreSwitch;
            auto& fading=inCopy?copied.fade:fadeSwitch;
            // Not to be written to now, in the last pictures of a cutscene for example: the seat rests, no part of it is touched.
            const bool gone=!copied.turn(mem::process(),inCopy) && inCopy;
            if(const auto left=copied.left(); left && copyLeftLines++<60)
                LOGI("Seat in a cutscene: the copy of the cut before is %s",*left?"still there, its parts are given back":"gone");
            if(inCopy){
                coreSwitch.apply(mem::process(),false);
                fadeSwitch.apply(mem::process(),false);
            }
            exterior.take(out|astray);
            if(seated) partfade::fade().at(written);
            coreExterior=parts::name(gone?parts::Step::held:exterior.apply(mem::process(),seated));
            // The patches over the arm roots are as large as these arms need.
            const auto arms=gone?CoreCover::arms.load(std::memory_order_relaxed):exterior.arms();
            if(CoreCover::arms.exchange(arms,std::memory_order_relaxed)!=arms)
                LOGI("Arm sockets: arms %u, patch %.3f m",arms,CoreCover::root(arms).radius);
            if(const auto away=gone?partsAway:exterior.away()&~astray;std::exchange(partsAway,away)!=away)
                LOGI("Own parts out of the picture: head %d, arms %d, legs %d, weapons %d",!!(away&parts::CoreSwitch::OwnHead),
                     !!(away&parts::CoreSwitch::OwnArms),!!(away&parts::CoreSwitch::OwnLegs),!!(away&parts::CoreSwitch::OwnWeapons));
            const auto head=gone?CoreCover::head.load(std::memory_order_relaxed):exterior.head();
            if(CoreCover::head.exchange(head,std::memory_order_relaxed)!=head)
                LOGI("Neck socket: head %u, patch %.3f m",head,CoreCover::collar(head).radius);
            const auto legs=gone?CoreCover::legs.load(std::memory_order_relaxed):exterior.legs();
            if(CoreCover::legs.exchange(legs,std::memory_order_relaxed)!=legs)
                LOGI("Lid of the legs: legs %u, patch %.3f m",legs,CoreCover::lid(legs).radius);
            const auto holders=gone?CoreCover::holders.load(std::memory_order_relaxed):exterior.holders();
            if(CoreCover::holders.exchange(holders,std::memory_order_relaxed)!=holders)
                LOGI("Holders of the shoulder weapons: left %u, right %u, patch %.3f m",holders&1,holders>>1,CoreCover::hangRadius);
            // AC TEST only: the training seat stops the fade in alternate
            // windows of fadeTestMs, so one unattended run records both.
            const bool test=trainingSeat && fadeTestMs && !((GetTickCount64()/fadeTestMs)&1);
            // The look option photographs what a headset gets: stopped throughout.
            const bool look=trainingSeat && !fadeTestMs && corelook::mode;
            // The arms in front of the pilot while the torso turns under the seat: the row first has the distance, then the parts have the row.
            const float clear=seat?armClear:0.f;
            worldFades.own(armclear::kRow,clear>0?clear-armclear::kBand:0.f,clear>0?clear+armclear::kBand:0.f);
            fading.own(clear>0 && worldFades.holding() && worldFades.allowed()?armclear::kSlots:0u,armclear::kRow);
            const auto fades=worldFades.apply(mem::process(),seat || test || look);
            nearFade=parts::name(gone?parts::Step::held:fading.apply(mem::process(),seat || test || look));
            static unsigned fadeLines=0;
            if(fades!=worldFade && fadeLines<200){
                ++fadeLines;
                LOGI("World fade: %s -> %s, %u rows",parts::name(worldFade),parts::name(fades),worldFades.held());
            }
            worldFade=fades;
            if(ownParts.look(GetTickCount64(),mem::process())) LOGI("Own parts: %s",ownParts.list().c_str());
            // The world behind a menu: drawn on for every picture that hangs on the head or stands around the cockpit.
            const auto menu=outside.picture(mem::process(),GetTickCount64(),seat || trainingSeat || headset?behind::View::cockpit:
                !viewmode::cockpit() || (pending && pending->cinema)?behind::View::game:behind::View::other);
            if(static bool first=true;first && outside.held()){first=false; LOGI("World behind a menu: the map's step found, kept sharp from now on");}
            if(menu==behind::Event::opened && outside.menus<=200) LOGI("World behind menu %u: drawn on=%d, the world stands=1",outside.menus,outside.held());
            if(menu==behind::Event::closed && outside.menus<=200)
                LOGI("World behind menu %u closed: blur in %u pictures, %.2f at most",outside.menus,outside.blurred,outside.most);
            hookWatch.look(mem::process(),GetTickCount64(),[](uintptr_t at,uint64_t ms,bool gone){
                LOGI("[midhook] %s at %016llX, %.0f s after it was put in",gone?"GONE: the game has its own code again":"there again",(unsigned long long)at,ms/1000.);
            });
            if(seat || trainingSeat) lenseffects::seat(GetTickCount64(),!viewmode::desktop());
            // They hang on the head in the game's own view as well: the blur comes out of where the pilot looks, not of where the
            // AC flies, and of the dark corners only the lower rim is in sight. On a monitor they stay as the game has them.
            else if(!viewmode::cockpit()) lenseffects::seat(GetTickCount64(),headset);
            if(const auto told=lenseffects::told.load(std::memory_order_acquire); told && !lensTold){
                lensTold=true;
                LOGI("Lens effects: left out from the seat; the game has colours apart=%d (%.3f, %.3f), corners %.3f",
                     told==2,lenseffects::seen.nearest,lenseffects::seen.farthest,lenseffects::seen.corners);
            }
            if(const float strength=lenseffects::blurred.load(std::memory_order_acquire); strength>0 && !blurTold){
                blurTold=true;
                LOGI("Lens effects: zoom blur left out, first strength %.3f",strength);
            }
        }
    } coreScope{cam};
    headAstray=false;
    ++observed.writes;
    observed.drawn.reset();
    if(calibration.observeOnly){
        // No edits to FOV, game rows or XMM. Use the same single-use 80 ms
        // command, native pose, movement bounds and foreground checks.
        if(calibration.issued && !pending && !overridden){
            auto original=cam->world.camera();
            const auto& pos=registers->xmm[1].f;
            original.position={pos[0],pos[1],pos[2]};
            const auto candidate=calibration.take(GetTickCount64(),original,cam->vertical);
            // background::focused: as for the applied seat below.
            if(candidate && observed.writes==1 && observed.reads==0 && calibrationWindow &&
               background::focused(calibrationWindow) && timing.armed() &&
               timing.frame()==calibration.sourceFrame+1)
                observed.nativeView={calibration.sourceFrame,original,*candidate,cam->vertical};
        }
        return;
    }
    if(overridden && cam->vertical==lastFov) cam->vertical=oldFov;
    overridden=false;
    if(calibration.issued && !pending){
        auto original=cam->world.camera();
        auto& pos=registers->xmm[1].f;
        original.position={pos[0],pos[1],pos[2]};
        const auto issued=calibration.issued;
        const auto checked=GetTickCount64();
        auto mounted=calibration.take(checked,original,cam->vertical);
        // background::focused: the real foreground, or in a background run
        // (AC6VR_BACKGROUND=1) the game's own window wherever it sits.
        if(mounted && observed.writes==1 && calibrationWindow &&
           background::focused(calibrationWindow)){
            if(corelook::mode) *mounted=lookFrom(*mounted);
            cam->world.rows[0].xyz=mounted->right;
            cam->world.rows[1].xyz=mounted->up;
            cam->world.rows[2].xyz=mounted->forward;
            pos[0]=mounted->position.x;pos[1]=mounted->position.y;pos[2]=mounted->position.z;
            observed.calibrationSource=calibration.sourceFrame;
            coreScope.trainingSeat=true;
            if(viewproof::enabled.load(std::memory_order_relaxed)) originals.pending={original,cam->vertical};
        }else if(!calibration.movingUntil && !calibration.mountUntil && calibration.lowNativeZ){
            observed.staticMiss={calibration.sourceFrame,issued,checked,mounted.has_value()};
        }
        return;
    }
    if(!pending || !(cam->vertical>cinemaview::kNarrowest && cam->vertical<3.14f)){
        if(pending){
            pending.reset();
            feed.open(0);
            continuity.interrupt();
            cameraFilter.reset();
        }
        return;
    }
    auto base=cam->world.camera();
    auto& xyz=registers->xmm[1].f;
    base.position={xyz[0],xyz[1],xyz[2]};
    Limits limits;
    limits.fitProjection=fitProjection && !pending->cinema;
    limits.home=pending->home; // seat lever, zero without a cockpit
    limits.open=pending->plain;
    if(!viewmode::desktop()) limits.world=worldscale::shown();
    if(static bool told=false;!std::exchange(told,true)) LOGI("World scale: %.2f",limits.world);
    limits.display=headroom::display.load(std::memory_order_relaxed);
    const bool stands=outside.stands(mem::process());
    seatClock=worldClock.at(pending->time,stands);
    bool fromMemory=memoryTorso(limits.unitsPerMetre,base);
    if(!pending->cinema){
        // Close the ticket at the first write, whichever source is used.
        auto fed=feed.seal();
        if(!fromMemory && !pending->plain) pending->body=std::move(fed);
    }
    auto mounted=pending->body && !pending->cinema ?
        pending->body->locate(pending->time,limits.unitsPerMetre):std::nullopt;
    fromMemory=fromMemory && mounted;
    if(!fromMemory) headfollow::link().put({});  // a cutscene, the normal view: the game's own head at once
    auto source=fromMemory?bodyUse.source:feed.source(mounted?pending->body->model:0);
    // The ticket checks guard the external producers only. A torso read from
    // the game's own player object on this thread is already current.
    if(!fromMemory && !pending->cinema && !pending->plain && (missionTorso || continuity.external) &&
       (!continuity.accept(source,pending->time) ||
        !mounted || !mountedStep.allow(pending->time,mounted->forward))){
        // The game supplied the current rows/position; the old VR FOV was
        // already restored above. Leave drawn empty for a zero-layer frame.
        pending.reset();
        feed.open(0);
        cameraFilter.reset();
        return;
    }
    if(source!=filteredSource){
        cameraFilter.reset();
        bodyBob.reset();
        filteredSource=source;
    }
    if(!fromMemory) seatStill.reset();
    const auto still=fromMemory?seatStill.look(bodyUse.root,bodyUse.source.generation,stands):std::nullopt;
    Camera seatBase=still?*still:mounted.value_or(base);
    // Soften the animated bob against the AC's own frame. Never the basis.
    if(still){}   // as it was, and nothing of it goes on
    else if(fromMemory && pending->filterBob && bodyBobLevel)
        seatBase.position=bodyBob.apply(seatClock,bodyUse.root,seatBase.position,
                                        bodyUse.source.generation,limits.unitsPerMetre,
                                        bodyBobLevel==2?body::BobSoftener::Config{.35f,.35f,.20f}:
                                                        body::soften(leashFixed>=0?0:viewchoice::get(viewchoice::HeadBob)),bodyUse.boosting);
    else bodyBob.reset();
    auto filtered=still?*still:cameraFilter.apply(seatClock,seatBase,pending->filterBob,limits.unitsPerMetre);
    if(viewmode::desktop()){
        // The pilot looks where the AC aims in this very frame: `base` is the game's own camera of this write.
        static Rot turn{0,0,0,1};
        if(const auto now=desktop::look(filtered,desktop::sight(base),desktop::framing().below(pending->aspect))) turn=*now;
        desktop::place(pending->eyes,turn,pending->aspect);
        seat.settle();
    }
    if(fromMemory){
        if(!still) filtered.position=bodyLeash.apply(seatClock,plus(bodyUse.torso.position,bodyUse.behind),filtered.position,leashLength,bodyUse.hurried,limits.unitsPerMetre);
        if(pending->time<leashLogged || pending->time-leashLogged>5000000000ll){
            leashLogged=pending->time;
            const auto slip=bodyLeash.take();
            LOGI("Seat to torso: at most %.1f cm, in a boost %.1f cm, %u of %u frames at the limit (%.0f cm), %.1f cm without it%s",
                 slip.furthest*100,slip.boost*100,slip.held,slip.frames,leashLength*100,slip.asked*100,
                 slip.asked>body::Leash::fault(leashLength)?", SEAT FAR":"");
            if(const auto off=std::exchange(headSlips,{});off.frames)
                LOGI("Head to seat: at most %.1f cm, %.1f deg, %u of %u frames over 3, %u without the head; the seat leaned %.0f to %.0f deg",
                     off.most.metres*100,off.most.degrees,off.off,off.frames,off.left,off.pitch[0],off.pitch[1]);
        }
        seatStill.put(filtered,bodyUse.root,bodyUse.source.generation);
        const float facing=seatFacing.apply(pending->time,filtered,bodyUse.source.generation);
        if(pitchLock.share()>=1) lockWatch.add(pitchlock::lean(filtered,bodyUse.root),pitchlock::lean(bodyUse.torso,bodyUse.root),
                                               std::sqrt(dot(bodyUse.behind,bodyUse.behind))/limits.unitsPerMetre,pitchLock.turning(),facing);
        if(pending->time<lockLogged || pending->time-lockLogged>5000000000ll){
            lockLogged=pending->time;
            if(const auto seen=std::exchange(lockWatch,{});seen.torso>5 && lockLines<400){
                ++lockLines;
                LOGI("Pitch lock: the torso leaned by up to %.0f deg, the seat by %.2f deg, up to %.2f m beside it; as shown it turned at up to %.0f deg/s, before STB %.0f, %u frames",
                     seen.torso,seen.seat,seen.beside,seen.shown,seen.turn,seen.frames);
            }
        }
        // The same for the own head, in the next pose. One that is not shown keeps the game's own, and so does its shadow.
        const float headHeld=std::max({pitchLock.share(),seatSteady.calm(),seatStart.share()});
        const auto turn=headFollows && !copyParts && !ownhead::hidden()?     // the copy is not turned: the seat is where its torso is
            headfollow::correction(bodyUse.spine,bodyUse.origin,bodyUse.torso,filtered,limits.unitsPerMetre,
                                   seatSteady.active() || pitchLock.share()>0 || seatStart.share()>0?3.2f:headfollow::kTurned,
                                   headfollow::reachOf(leashLength)+std::sqrt(dot(bodyUse.behind,bodyUse.behind))/limits.unitsPerMetre):std::nullopt;
        if(const auto is=headfollow::link().look();turn && is.holder && is.holder==bodyUse.skeleton.holder){
            const auto off=headfollow::slip(is.turn,*turn,headfollow::into(bodyUse.spine,minus(filtered.position,bodyUse.origin)),limits.unitsPerMetre);
            headSlips.add(off,std::asin(std::clamp(dot(filtered.forward,bodyUse.root.up),-1.f,1.f))*57.29578f,headHeld>.5f);
            headAstray=headfollow::astray(off,headHeld>.5f);
        }
        headfollow::link().put(turn?headfollow::Order{bodyUse.skeleton,headfollow::clockNow(),*turn,
            headfollow::swingOf(mem::process(),uintptr_t(bodyUse.source.actor),bodyUse.spine,bodyUse.origin,bodyUse.torso,filtered,limits.unitsPerMetre),
            0,seatSteady.fixed() || pitchLock.share()>.5f || seatStart.share()>.5f,headHeld,headfollow::reachOf(leashLength)+std::sqrt(dot(bodyUse.behind,bodyUse.behind))/limits.unitsPerMetre,seatSway.loose()}
            :headfollow::Order{});
        if(const auto& seen=headfollow::link();seen.swung+seen.missed+seen.wrong!=headSwings && headSwingLines<60){
            headSwings=seen.swung+seen.missed+seen.wrong;
            ++headSwingLines;
            LOGI("Own head: %u ends of a boost's swing foreseen, %u not, %u foreseen that did not come",seen.swung.load(),seen.missed.load(),seen.wrong.load());
        }
    }
    // PITCH LOCK: the last thing of all. Everything above is as it is without it.
    const bool level=viewchoice::get(viewchoice::PitchLock)==1 && !viewmode::desktop();
    if(!pending->cinema && !pending->plain){
        if(int(level)!=std::exchange(pitchLockWas,int(level))) LOGI("Pitch lock: %s",level?"on":"off");
        limits.tilt=viewLevel.apply(pending->time,level,filtered);
    }
    auto pair=seat.locate(pending->time,filtered,pending->eyes,pending->aspect,limits);
    if(!pair) return;
    if(centreAt && pending->time>=centreAt){
        const auto elapsed=pending->time-centreAt;
        if(elapsed>2'000'000'000) centreAt=0;
        else if(centreFirst || elapsed>=500'000'000){
            const auto eyes=scale(plus(pending->eyes[0].pose.position,pending->eyes[1].pose.position),.5f);
            const auto cabin=pair->cabin();
            const auto head=rotate(inverse(cabin.orientation),minus(eyes,cabin.position));
            const float x=.5f*(pair->eye[0].cabin.position.x+pair->eye[1].cabin.position.x);
            LOGI("Seat centre +%.1f ms: eyes %+.2f mm, tracked %+.2f mm right, home %+.2f mm, cinema=%d plain=%d",
                 double(elapsed)*1e-6,x*1000,head.x*1000,limits.home.x*1000,int(pending->cinema),int(pending->plain));
            centreFirst=false;
            if(elapsed>=500'000'000) centreAt=0;
        }
    }
    // A cutscene: the opening it is seen through, and the camera for that. Everything of it is of this one frame.
    {
        static unsigned lines=0;
        const bool cut=pending->cinema && !viewmode::desktop() && cinemaview::apply(*pair,filtered,cam->vertical,pending->aspect);
        cinemaview::wanted.store(cut,std::memory_order_relaxed);
        cinemaview::Watch::Seen was;
        const bool first=cut?cinemaWatch.add(filtered,cam->vertical,pending->aspect,*pair,was):cinemaWatch.end(was);
        if(first && lines<1500){
            ++lines;
            if(was.frames) LOGI("Cutscene cut %u was: %u pictures, lens %.1f to %.1f deg across, seen as %.1f to %.1f, up to %.2f times nearer, the eyes at most %.1f cm from the game's camera, drawn %.1f lenses wide",
                                cinemaWatch.cuts-cut,was.frames,was.lens[0],was.lens[1],was.shown[0],was.shown[1],was.nearer,was.off*100,was.wide);
            if(cut) LOGI("Cutscene cut %u: lens %.1f deg across, seen as %.1f, the eyes %.1f cm from the game's camera at xyz=%.3f %.3f %.3f fov=%.4f at=%llu",
                         cinemaWatch.cuts,cinemaWatch.now.lens[0],cinemaWatch.now.shown[0],cinemaWatch.now.off*100,filtered.position.x,filtered.position.y,filtered.position.z,cam->vertical,GetTickCount64());
        }
    }
    if(viewLevel.share()>=1 && pair->tilted()) viewWatch.add(filtered,*pair);
    if(pending->time<viewLogged || pending->time-viewLogged>5000000000ll){
        viewLogged=pending->time;
        if(const auto seen=std::exchange(viewWatch,{});seen.seat>5 && viewLines<1000){
            ++viewLines;
            LOGI("View level: the seat leaned by up to %.0f deg, the view by %.3f, %u pictures",seen.seat,seen.view,seen.frames);
        }
    }
    // Only as wide as the lenses (AC6VR_NARROW_VIEW=0: the whole width). The cinema, the normal view and the monitor keep the whole width.
    if(narrow::ready){
        const bool several=narrow::traffic.several.load(std::memory_order_relaxed),fits=narrow::fits(narrow::width.load(std::memory_order_relaxed));
        const bool rests=several || !fits || pending->cinema || pending->plain || viewmode::desktop() ||
            (narrow::takesTurns() && narrow::resting(2,GetTickCount64()));
        static bool told=false,wasSeveral=false;
        static unsigned turns=0;
        if(!told && !fits && narrow::width.load(std::memory_order_relaxed)){
            told=true;
            LOGI("Narrow view: off in this session, the picture's width is not whole tiles in every 80th");
        }
        if(several!=std::exchange(wasSeveral,several) && turns<100){
            ++turns;
            if(several) LOGI("Narrow view: off, other pictures begin beside the cockpit's (time %u); on again when it has been alone for %.0f s",
                             narrow::traffic.times.load(std::memory_order_relaxed),float(narrow::traffic.wait())*.001f);
            else LOGI("Narrow view: on again, the cockpit's picture is the only one");
        }
        static float before=1;
        const float part=rests || !narrow::requested()?1.f:narrow::held(before,narrow::part(shadowfit::share(*pair),pending->aspect),pending->aspect);
        if(!rests) before=part;
        static fine::Follow follow;
        const int points=!fine::follows() || narrow::fineness()<100?narrow::fineness():
            follow.now(GetTickCount64(),fine::replays,fine::period.load(std::memory_order_relaxed),fine::floor(narrow::width.load(std::memory_order_relaxed)),fine::choice.load(std::memory_order_relaxed));
        static int pointsLast=0;
        static unsigned pointLines=0;
        if(points!=pointsLast && fine::follows() && pointLines<400){
            ++pointLines;
            LOGI("Fineness: %d of 100 of the points, right eye %.2f ms of %.2f, choice %d at=%llu",points,follow.last(),fine::period.load(std::memory_order_relaxed)*1e-6,
                 fine::choice.load(std::memory_order_relaxed),GetTickCount64());
        }
        pointsLast=points;
        auto to=narrow::view(1,part,rests?100:points);
        if(to.columns && narrow::apply(*pair,part)) to.vertical=pair->verticalFov();
        else to={};
        scenedepth::store.part(to.columns?float(to.columns)/narrow::kSteps:1.f,to.columns?float(to.rows)/narrow::kRows:1.f);
        const auto was=narrow::recent.put(to,GetTickCount64());
        if(several && fits && !pending->cinema && !pending->plain && !viewmode::desktop()) narrow::traffic.camera(pair->verticalFov(),GetTickCount64());
        static unsigned lines=0;
        if(was!=to && lines<200){
            ++lines;
            LOGI("Narrow view: %u/80 of the width, drawn in %u/80 columns and %u/45 rows, view %.4f rad; so far %u pictures, %u others, %u cameras, %u passes",
                 to.part,to.columns,to.rows,to.vertical,narrow::narrowed.load(std::memory_order_relaxed),narrow::traffic.others.load(std::memory_order_relaxed),narrow::shaped.load(std::memory_order_relaxed),
                     narrow::asked.load(std::memory_order_relaxed));
        }
    }
    if(!pending->cinema) quality::cockpit.store(GetTickCount64(),std::memory_order_relaxed);
    // The lock point of the same game frame as this camera. Read only.
    if(!pending->cinema && !pending->riding && !pending->plain) nativemarker::source.capture(mem::process(),pending->time);
    auto& l=pair->eye[0].camera;
    oldFov=cam->vertical;
    pair->gameFov=oldFov;
    pair->gameBase=mounted?base:filtered;
    if(mounted){
        pair->lining=pending->body->lining(minus(filtered.position,fromMemory?bodyUse.torso.position:mounted->position),limits.unitsPerMetre);
        // The arms stay with the AC. The head is over the seat, and the cover of its neck with it.
        if(const auto head=headfollow::link().look();fromMemory && head.holder && head.holder==bodyUse.skeleton.holder){
            pair->lining->neck=pending->body->lining({},limits.unitsPerMetre).neck;
            pair->lining->neckOnSeat=true;
        }
    }
    pair->gameAspect=pending->aspect;
    cam->vertical=lastFov=pair->verticalFov();
    overridden=true;
    // The sun's shadow maps: only as wide as the lenses (off unless AC6VR_SHADOW_FIT is set).
    if(const int fit=shadowfit::requested()){
        const auto to=shadowfit::resting(fit,GetTickCount64())?shadowfit::View{}:shadowfit::view(*pair,pending->aspect*narrow::left(*pair));
        const auto was=shadowfit::wanted.exchange(to,std::memory_order_relaxed);
        if(was.vertical!=to.vertical || std::abs(was.shape-to.shape)>.01f)
            LOGI("Shadow fit: view %.3f rad, shape %.3f of %.3f, %u cameras so far",
                 to.vertical,to.shape,pending->aspect,shadowfit::narrowed.load(std::memory_order_relaxed));
    }
    cam->world.rows[0].xyz=l.right;
    cam->world.rows[1].xyz=l.up;
    cam->world.rows[2].xyz=l.forward;
    xyz[0]=l.position.x; xyz[1]=l.position.y; xyz[2]=l.position.z;
    observed.drawn=pair;
    observed.eyeWritten=true;
    observed.bodyMemory=fromMemory;
    coreScope.seat=fromMemory;
    coreScope.outputAspect=pending->aspect;
    coreScope.written=pending->time;
    coreScope.headset=pending->plain && !pending->cinema && !viewmode::desktop();
    observed.reads=0;
}
}
// Every place in the game's code that is changed from here is looked at from then on (hook_watch.hpp).
static void* installed(void* at,ervr::MidHookFn handler,void* data){
    // For good, as the stub of the hook is: a thread may still be in it.
    const auto hook=ervr::MidHookInstall(at,ac6::crashnote::edge<ervr::MidHookRegs>,new ac6::crashnote::Edge<ervr::MidHookRegs>{handler,data});
    if(hook) (void)hookWatch.add(mem::process(),reinterpret_cast<uintptr_t>(at),GetTickCount64());
    return hook;
}
bool attachCamera(){
    wchar_t fit[2]{};
    fitProjection=GetEnvironmentVariableW(L"AC6VR_FIT_PROJECTION",fit,2)==1 && fit[0]==L'1';
    wchar_t bodyOption[2]{};
    missionTorso=GetEnvironmentVariableW(L"AC6VR_MISSION_TORSO",bodyOption,2)==1 && bodyOption[0]==L'1';
    // Default: follow the AC's torso in missions. 0 keeps the game camera.
    wchar_t memoryOption[2]{};
    if(GetEnvironmentVariableW(L"AC6VR_BODY_CAMERA",memoryOption,2)==1 &&
       memoryOption[0]>=L'0' && memoryOption[0]<=L'2') bodyMode=memoryOption[0]-L'0';
    // Match both known call sites before installing either. No pattern fallback.
    constexpr unsigned char readSite[]={0x48,0x8b,0x46,0x28,0x48,0x8d,0x55,0xb7,
        0x0f,0x28,0x40,0x10,0x0f,0x29,0x45,0xb7};
    constexpr unsigned char writeSite[]={0x0f,0x28,0x43,0x10,0x0f,0x29,0x47,0x10,
        0x0f,0x28,0x4b,0x20,0x0f,0x29,0x4f,0x20,0x0f,0x28,0x43,0x30,0x0f,0x29,0x47,0x30,
        0x0f,0x28,0x4b,0x40,0x48,0x8b,0x5c,0x24,0x30,0x0f,0x29,0x4f,0x40};
    auto exe=reinterpret_cast<unsigned char*>(GetModuleHandleW(nullptr));
    auto readAt=exe+0x151ece6;
    auto writeAt=exe+0x6bfef6;
    if(std::memcmp(readAt,readSite,sizeof(readSite)) ||
       std::memcmp(writeAt,writeSite,sizeof(writeSite))) {
        LOGE("Unsupported camera sites. No camera changes.");
        return false;
    }
    auto readHook=installed(readAt+8,inspect,nullptr);
    if(!readHook) return false;
    if(!installed(writeAt+28,write,nullptr)){
        ervr::MidHookRemove(readHook);
        return false;
    }
    // Off by default: nothing is hooked, nothing changes. All three places or none.
    if(narrow::wantsAny() || quality::asked()){
        auto begin=exe+narrow::kBegin,shape=exe+narrow::kShape,scale=exe+narrow::kScale;
        const bool known=!std::memcmp(begin,narrow::kBeginBytes,sizeof(narrow::kBeginBytes)) &&
            !std::memcmp(shape,narrow::kShapeBytes,sizeof(narrow::kShapeBytes)) &&
            !std::memcmp(scale,narrow::kScaleBytes,sizeof(narrow::kScaleBytes));
        // Without a view that asks for it none of them does anything, so the order does not matter.
        const bool ready=known && installed(scale,narrow::scaling<ervr::MidHookRegs>,nullptr) &&
            installed(shape,narrow::shaping<ervr::MidHookRegs>,nullptr) &&
            installed(begin,[](ervr::MidHookRegs* r,void* p){
                narrow::beginning(r,p);
                // The game's own smoothing, when it was switched on here: with our numbers.
                using Did=taa::Holder::Did;
                const auto did=taa::beginning(r,quality::current.load(std::memory_order_acquire)>0);
                static std::atomic<int> lines{};
                if((did==Did::Took || did==Did::GaveBack) && lines.fetch_add(1)<60) LOGI("TempAA: %s, %u places, slack %g, sharpening %g, kept %g (-1: the map's)",did==Did::Took?"ours":"the game's again",
                    taa::wanted().places,double(taa::wanted().slack),double(taa::wanted().sharpen),double(taa::wanted().kept));
            },nullptr);
        narrow::ready=ready && narrow::wantsAny();
        LOGI("Narrow view: mode=%d fineness=%d known=%d hooked=%d",narrow::requested(),narrow::fineness(),known,ready);
    }
    // Off by default: nothing is hooked, nothing changes.
    if(quality::asked()){
        auto site=exe+quality::kSite;
        const bool known=!std::memcmp(site,quality::kBytes,sizeof(quality::kBytes));
        const bool ready=known && !quality::sets().empty() && installed(site,quality::beginning<ervr::MidHookRegs>,nullptr);
        LOGI("Game quality: sets=%zu known=%d hooked=%d",quality::sets().size(),known,ready);
    }
    // Off by default: nothing is hooked, nothing changes. Without the known code the option stays off.
    if(shadowfit::requested()){
        auto site=exe+shadowfit::kSite;
        const bool known=!std::memcmp(site,shadowfit::kBytes,sizeof(shadowfit::kBytes));
        const bool ready=known && installed(site,shadowfit::enter<ervr::MidHookRegs>,nullptr);
        LOGI("Shadow fit: mode=%d known=%d hooked=%d",shadowfit::requested(),known,ready);
    }
    // The blur of a boost is left out from the start (lens_effects.hpp), the step of the colours and corners is not touched for it.
    if(lenseffects::requested()){
        auto site=exe+lenseffects::kFunction;
        const bool known=!std::memcmp(site,lenseffects::kBytes,sizeof(lenseffects::kBytes));
        const bool ready=known && lenseffects::requested()!=lenseffects::blur && installed(exe+lenseffects::kSite,lenseffects::copied<ervr::MidHookRegs>,nullptr);
        LOGI("Lens effects: mode=%d known=%d hooked=%d",lenseffects::requested(),known,ready);
        auto blur=exe+lenseffects::kBlurSite;
        const bool same=!std::memcmp(blur,lenseffects::kBlurBytes,sizeof(lenseffects::kBlurBytes));
        const bool held=same && installed(blur,lenseffects::blurring<ervr::MidHookRegs>,nullptr);
        LOGI("Lens effects: zoom blur known=%d hooked=%d",same,held);
    }
    // The world behind a menu goes on being drawn. AC6VR_BEHIND_MENU=0: blurred and stopped, as the game has it (to compare).
    {
        wchar_t v[2]{};
        const bool asked=!(GetEnvironmentVariableW(L"AC6VR_BEHIND_MENU",v,2)==1 && v[0]==L'0');
        outside.on=asked && mem::supported(mem::process());
        LOGI("World behind a menu: enabled=%d known=%d, nothing of the game's code is changed for it",asked,mem::supported(mem::process()));
    }
    bodySupported=bodyMode && mem::supported(mem::process());
    // Default on for every part but the core. AC6VR_NEAR_FADE=0 keeps the
    // game's near-camera fade, =arms stops it for the arms only.
    wchar_t fadeOption[8]{};
    const auto fadeLength=GetEnvironmentVariableW(L"AC6VR_NEAR_FADE",fadeOption,8);
    fadeConfigured=!(fadeLength==1 && fadeOption[0]==L'0');
    const bool armsOnly=fadeLength==4 && !wcscmp(fadeOption,L"arms");
    if(armsOnly) fadeSwitch.slots(uint32_t{1}<<parts::Arms);
    if(armsOnly) copied.fade.slots(uint32_t{1}<<parts::Arms);
    for(auto* one:{&fadeSwitch,&copied.fade}){one->allow(fadeConfigured);one->linger(3);}
    // The same for enemies, buildings and equipment. Default on, AC6VR_WORLD_FADE=0 keeps the game's.
    wchar_t worldOption[2]{};
    worldFadeConfigured=!(GetEnvironmentVariableW(L"AC6VR_WORLD_FADE",worldOption,2)==1 && worldOption[0]==L'0');
    worldFades.allow(worldFadeConfigured);
    worldFades.linger(3);
    LOGI("World fade stop: enabled=%d",worldFadeConfigured);
    // AC TEST only: AC6VR_TEST_NEAR_FADE=<ms, 200..10000> also stops the fade
    // at the training seat, in alternate windows of that length.
    wchar_t fadeTest[8]{};
    const auto testLength=GetEnvironmentVariableW(L"AC6VR_TEST_NEAR_FADE",fadeTest,8);
    const auto testMs=testLength && testLength<8?wcstoul(fadeTest,nullptr,10):0;
    fadeTestMs=testMs>=200 && testMs<=10000?unsigned(testMs):0;
    LOGI("Near fade stop: enabled=%d armsOnly=%d testMs=%u",fadeConfigured,armsOnly,fadeTestMs);
    // Default 10 cm, further out where a wide view needs it (nearplane::safe).
    // AC6VR_SEAT_NEAR=<cm, 2..100>, 0 keeps the game's near plane.
    wchar_t nearOption[4]{};
    const auto nearLength=GetEnvironmentVariableW(L"AC6VR_SEAT_NEAR",nearOption,4);
    if(nearLength && nearLength<4) seatNear=float(wcstoul(nearOption,nullptr,10))*.01f;
    // Default on. AC6VR_CORE_HIDE=0 keeps the core's exterior drawn.
    wchar_t coreOption[2]{};
    const bool coreHidden=!(GetEnvironmentVariableW(L"AC6VR_CORE_HIDE",coreOption,2)==1 && coreOption[0]==L'0');
    for(auto* one:{&coreSwitch,&copied.core}){one->allow(coreHidden);one->linger(3);}
    // AC TEST only: the training seat is the one camera the add-on writes on a
    // mission without a headset. With this the core switch follows it as well.
    wchar_t coreTest[2]{};
    coreTestSeat=GetEnvironmentVariableW(L"AC6VR_TEST_CORE_HIDE",coreTest,2)==1 && coreTest[0]==L'1';
    if(coreTestSeat) LOGI("Core hide: also at the AC TEST training seat");
    wchar_t lookOption[2]{};
    if(GetEnvironmentVariableW(L"AC6VR_TEST_SEAT_LOOK",lookOption,2)==1 && lookOption[0]>=L'1' && lookOption[0]<=L'4'){
        corelook::mode=unsigned(lookOption[0]-L'0');
        LOGI("Seat look: fixed directions, mode=%u",corelook::mode.load());
    }
    bodyIssue=!bodyMode?"off":bodySupported?"not-read":"unsupported-build";
    wchar_t aimOption[2]{};
    aimFollowOn=GetEnvironmentVariableW(L"AC6VR_TEST_AIM_FOLLOW",aimOption,2)!=1 || aimOption[0]!=L'0';
    wchar_t bobOption[2]{};
    if(GetEnvironmentVariableW(L"AC6VR_BODY_BOB",bobOption,2)==1 &&
       bobOption[0]>=L'0' && bobOption[0]<=L'3') bodyBobLevel=bobOption[0]-L'0';
    wchar_t followOption[2]{};
    headFollows=!(GetEnvironmentVariableW(L"AC6VR_HEAD_FOLLOW",followOption,2)==1 && followOption[0]==L'0');
    wchar_t blinkOption[4]{};
    if(GetEnvironmentVariableW(L"AC6VR_HEAD_BLINK",blinkOption,4)-1<3u) headBlink=unsigned(std::wcstoul(blinkOption,nullptr,10));
    wchar_t leashOption[4]{};
    if(const auto n=GetEnvironmentVariableW(L"AC6VR_SEAT_LEASH",leashOption,4)) leashFixed=body::leash(leashOption,n);
    LOGI("Steady seat %d, head bob %d (0 as the AC, 1 up to 10 cm, 2 up to 20 cm, 3 up to 40 cm)",viewchoice::get(viewchoice::Steady),viewchoice::get(viewchoice::HeadBob));
    LOGI("Own arms in a blow: %s",viewchoice::get(viewchoice::NearArms)==1?"the near part left out":"as they are");
    LOGI("AC6 1.09 camera sites matched, body camera mode=%d supported=%d aim follow=%d bob=%d",
         bodyMode,bodySupported,aimFollowOn,bodyBobLevel);
    return true;
}
bool armTrainingView(const trainingview::Command& command,void* window){
    std::lock_guard lock(guard);
    if(!window || !command.issued || !last || pending || observed.writes ||
       !command.allowed()) return false;
    calibration=command;
    calibrationWindow=static_cast<HWND>(window);
    return true;
}
void allowCoreHide(bool on){coreSwitch.allow(on);copied.core.allow(on);fadeSwitch.allow(on && fadeConfigured);copied.fade.allow(on && fadeConfigured);worldFades.allow(on && worldFadeConfigured);}
// Everything that remembers the seat of the frames before. `guard` is held.
void forgetSeat(){
    cameraFilter.reset();
    bodyBob.reset();
    bodyThrust.reset();
    bodyNod.reset();
    aimFollow.reset();
    seatSteady.reset();
    seatPlace.reset();
    bodyUse={};
    bodyBridge.reset();
    bodyEase.reset();
    rideSeat.reset();
    filteredSource={};
}
void endMissionTracking(){
    std::lock_guard lock(guard);
    continuity={};
    mountedStep={};
    calibration={};
    pending.reset();
    feed.open(0);
    forgetSeat();
    headfollow::link().put({}); // the game's own head at once
    // Keep oldFov until the same game camera supplies its next native write.
}
void request(std::optional<Tracking> next,bool requireMount){
    std::lock_guard<std::mutex> lock(guard);
    calibration={};
    // Reacquisition after an automatic disarm still needs an independent
    // confirmed bind. Do not restore an old owner, generation or feed.
    if(next && requireMount && !missionTorso) continuity.external=true;
    if(next && (missionTorso || continuity.external)){
        // Reject an old source window, including after a tracking gap. A
        // repeated write inside one request still uses the same sealed pair.
        if(next->time<=continuity.latest) next.reset();
        else continuity.latest=next->time;
    }
    static bool plain=false;
    if(next && next->plain!=plain){
        // From the cabin to the game's own view, or back: nothing of the frames before.
        plain=next->plain;
        forgetSeat();
        mountedStep={};
        if(plain) continuity={};
        if(plain) headfollow::link().put({}); // or the last order for the own head stays for .15 s
    }
    if(next && next->recenter){
        const bool anchored=seat.recenterAt(next->time,next->eyes,next->aspect);
        centreAt=anchored && !viewmode::desktop()?next->time:0;
        centreFirst=true;
    }
    if(!next || next->cinema || pending) continuity.interrupt();
    if(!next || next->recenter || !next->filterBob) cameraFilter.reset();
    feed.open(next && !next->cinema && !next->plain && !next->body?next->time:0);
    // Only write() may populate this cache, from a sealed, confirmed feed.
    // A prefilled Tracking must not bypass the owner and ticket checks.
    if(next) next->body.reset();
    pending=next;
}
// In-process simulation adapters submit during this interval only.
// Draw callbacks are later than the view write and never issue tickets.
bool submitMissionTorso(const actor_identity::Revision& current,
                        const actor_identity::Snapshot& snapshot){
    std::lock_guard lock(guard);
    if(!missionTorso || !pending || observed.writes || pending->cinema || pending->body ||
       current.ticket<=0 || current.ticket!=pending->time || current.ticket!=feed.ticket())
        return false;
    const auto resolved=actor_identity::resolve(current,snapshot);
    if(resolved && resolved->torso){
        const auto& p=*resolved->torso;
        if(feed.confirm(p.confirmation) && feed.submitConfirmed(p.frame,p.confirmation.bind))
            return true;
    }
    // A contradictory or incomplete snapshot for the active ticket must
    // also revoke an earlier, not yet consumed packet for that same ticket.
    feed.open(0);
    return false;
}
extern "C" __declspec(dllexport) uint64_t AC6VRViewTicketV1(){
    std::lock_guard lock(guard);
    return uint64_t(feed.ticket());
}
extern "C" __declspec(dllexport) bool AC6VRConfirmTorsoV1(const TorsoConfirmation* c){
    if(!c) return false;
    std::lock_guard lock(guard);
    if(missionTorso || !feed.confirm(*c)) return false;
    continuity.external=true;
    continuity.latest=feed.ticket();
    return true;
}
extern "C" __declspec(dllexport) bool AC6VRSubmitTorsoV1(const TorsoFrame* p,
                                                       const rig::Joints* bind){
    if(!p || !bind) return false;
    std::lock_guard lock(guard);
    return !missionTorso && feed.submitConfirmed(*p,*bind);
}
Observed consume(){
    std::lock_guard<std::mutex> lock(guard);
    if(!observed.writes) continuity.interrupt();
    calibration={};
    if(timing.armed()) observed.timingId=timing.consume(viewTimingQpc());
    if(viewproof::enabled.load(std::memory_order_relaxed)) originals.seal(observed.timingId);
    pending.reset();
    feed.open(0);
    if(!observed.reads) observed.drawn.reset();
    Observed result=observed;
    result.bodyIssue=bodyIssue;
    result.coreExterior=coreExterior;
    result.nearFade=nearFade;
    result.torsoRequired=missionTorso || continuity.external;
    result.eyeWritten|=overridden;
    observed={};
    return result;
}

int64_t viewTimingQpc() noexcept {
    LARGE_INTEGER t{};
    return QueryPerformanceCounter(&t)?t.QuadPart:0;
}
bool stopViewTiming() noexcept {
    std::lock_guard output(timingOutput);
    {
        std::lock_guard lock(guard);
        timing.stop();
        originals={};
    }
    if(viewproof::enabled.load(std::memory_order_relaxed)){
        proofWriter.gap();
        static bool warned=false;
        if(!proofWriter.flush() && !warned){warned=true;LOGW("AC TEST seat views flush failed");}
    }
    return timingWriter.flush();
}
bool recordViewTiming(const std::wstring& folder,uint64_t frame,int64_t present,
                      const Observed& obs,bool measuring,uint64_t candidate,
                      int64_t poseBegin) noexcept {
    if(!measuring) return stopViewTiming();
    // This brackets candidate delivery on Present, not the earlier GPU draw.
    const auto poseEnd=viewTimingQpc();
    static const int64_t frequency=[]() -> int64_t {
        LARGE_INTEGER f{};
        return QueryPerformanceFrequency(&f)?f.QuadPart:0;
    }();
    std::lock_guard output(timingOutput);
    const bool flat=obs.reads==1 && obs.writes==1 && !obs.drawn && obs.base.usable() &&
                    obs.fov>.1f && obs.fov<3.14f;
    viewtiming::Row r{frame,candidate,present,poseBegin,poseEnd,frequency,obs.reads,obs.writes,flat};
    viewproof::Optical original;
    {
        std::lock_guard lock(guard);
        r.sample=timing.take(frame,obs.timingId,viewTimingQpc());
        if(viewproof::enabled.load(std::memory_order_relaxed))original=originals.take(r.sample.id);
    }
    if(viewproof::enabled.load(std::memory_order_relaxed) &&
       !proofWriter.append(folder,r,obs.calibrationSource,original,{obs.base,obs.fov},
                           viewproof::take(frame),obs.nativeView.source!=0)){
        static bool warned=false;
        if(!warned){warned=true;LOGW("AC TEST seat views incomplete");}
    }
    if(timingWriter.append(folder,r)) return true;
    std::lock_guard lock(guard);
    timing.stop();
    return false;
}

namespace {
SeatPreview previewSeat(const Camera& game,const SeatReading& raw){
    // The measured torso already contains its motion and tilt. The camera
    // supplies only the desired world direction, never a second body rotation.
    SeatPreview out{};
    out.seat=raw.seat;
    out.eyes[0]=raw.eyes[0];
    out.eyes[1]=raw.eyes[1];
    const auto f=game.forward;
    const Vec d{dot(f,raw.seat.right),dot(f,raw.seat.up),dot(f,raw.seat.forward)};
    out.aimDirection=d;
    if(d.z>.0001f) out.aim=XrVector2f{d.x/d.z,d.y/d.z};
    return out;
}
}

// Compare draw k with the recorded camera at k-1 only when both callbacks
// are adjacent. This correlation never moves either the draw or the XR clock.
std::optional<SeatReading> SeatProbe::measure(uint64_t frame,int64_t qpc,const Observed& obs,
        const corepose::Candidate* c,const Tracking* tracking){
    if(!frame || qpc<=0 || frame<=previous || qpc<=previousQpc) return {};
    SeatReading out{};
    out.frame=frame;
    out.qpc=qpc;
    if(previous && previous==frame-1 && previousFov>0){
        out.referenceFrame=previous;
        out.referenceQpc=previousQpc;
        out.reference=previousCamera;
        out.referenceFov=previousFov;
    }
    previous=frame;
    previousQpc=qpc;
    previousCamera=obs.base;
    const bool currentValid=obs.reads==1 && obs.writes==1 && !obs.drawn && obs.base.usable() &&
                            obs.fov>.1f && obs.fov<3.14f;
    previousFov=currentValid ? obs.fov : 0;
    if(tracking){
        if(tracking->cinema || tracking->time<=lastXr) return {};
        lastXr=tracking->time;
        if(tracking->recenter) head.recenter();
        if(!c){
            // A missing mesh must not shift the origin of a later head lean.
            Seat staged=head;
            if(staged.locate(lastXr,Camera{},tracking->eyes,tracking->aspect)) head=staged;
        }
    }
    if(!c || c->frame!=frame) return {};
    const Limits limits;
    const float units=limits.unitsPerMetre;
    auto fit=rig::place(c->model,c->bind);
    if(!fit) return {};
    // The producer has already changed axes and placed Spine1 in world space.
    // Its rigid projections currently assume one world unit per metre.
    auto seatCamera=fit->mounted(c->model,c->spine,units);
    if(!seatCamera) return {};
    auto matches=[&](Vec local,Vec world){
        Vec d=scale(minus(local,fit->spine),units);
        Vec error=minus(plus(c->spine.position,c->spine.fromXR({d.x,d.y,-d.z})),world);
        return finite(error) && dot(error,error)<=1.e-6f*units*units;
    };
    if(!matches(fit->eye,c->eye) || !matches(fit->neck,c->neck) ||
       !matches(fit->head,c->head) || !matches(fit->left,c->left) ||
       !matches(fit->right,c->right)) return {};
    out.model=c->model;
    out.seat=*seatCamera;
    if(tracking){
        Seat staged=head;
        auto pair=staged.locate(tracking->time,out.seat,tracking->eyes,tracking->aspect,limits);
        if(!pair || pair->time!=tracking->time) return {};
        head=staged;
        out.xrTime=pair->time;
        for(unsigned i=0;i<2;++i) out.eyes[i]=pair->eye[i].optical;
    }else{
        for(unsigned i=0;i<2;++i){
            out.eyes[i]=out.seat;
            out.eyes[i].position=plus(out.seat.position,scale(out.seat.right,(i?.032f:-.032f)*units));
        }
    }
    if(currentValid) out.preview=previewSeat(obs.base,out);
    return out;
}

bool SeatProbe::drain(){
    if(failed || !used) return !failed;
    FILE* f=_wfsopen(file.c_str(),created?L"ab":L"wbx",_SH_DENYWR);
    if(!f){failed=true;return false;}
    const bool written=std::fwrite(bytes,1,used,f)==used;
    failed=std::fclose(f)!=0 || !written;
    created=true;
    used=0;
    return !failed;
}
bool SeatProbe::flush(){
    previous=previousQpc=lastXr=0;
    head.recenter();
    return drain();
}
bool SeatProbe::record(const std::wstring& folder,uint64_t frame,int64_t qpc,
        const Observed& obs,const corepose::Candidate* candidate,const Tracking* tracking){
    if(failed || folder.empty()) return false;
    if(file.empty()){
        try{file=folder+L"seat-probe.tsv";}catch(...){failed=true;return false;}
        constexpr char header[]=
            "frame\tqpc\tmodel\tvalid\townerKnown\tunitsPerMetre\txrTime\trefFrame\trefQpc"
            "\tpx\tpy\tpz\trx\try\trz\tux\tuy\tuz\tfx\tfy\tfz"
            "\tlpx\tlpy\tlpz\tlrx\tlry\tlrz\tlux\tluy\tluz\tlfx\tlfy\tlfz"
            "\trpx\trpy\trpz\trrx\trry\trrz\trux\truy\truz\trfx\trfy\trfz"
            "\trefPx\trefPy\trefPz\trefRx\trefRy\trefRz\trefUx\trefUy\trefUz\trefFx\trefFy\trefFz\trefVerticalRad\n";
        used=sizeof(header)-1;
        std::memcpy(bytes,header,used);
    }
    // 58 fields, at most 20 digits per counter and shortest float output.
    if(sizeof(bytes)-used<1536 && !drain()) return false;
    const auto r=measure(frame,qpc,obs,candidate,tracking);
    char* pos=bytes+used;
    auto field=[&](auto value){
        pos=std::to_chars(pos,bytes+sizeof(bytes),value).ptr;
        *pos++='\t';
    };
    auto camera=[&](const Camera& c){
        for(Vec v:{c.position,c.right,c.up,c.forward}){field(v.x);field(v.y);field(v.z);}
    };
    field(frame);field(qpc);field(r?r->model:0u);field(unsigned(bool(r)));
    field(0u);field(Limits{}.unitsPerMetre);field(r?r->xrTime:0);
    field(r?r->referenceFrame:0);field(r?r->referenceQpc:0);
    if(r){camera(r->seat);camera(r->eyes[0]);camera(r->eyes[1]);}
    else for(unsigned i=0;i<36;++i) *pos++='\t';
    if(r && r->referenceFrame){camera(r->reference);field(r->referenceFov);}
    else for(unsigned i=0;i<13;++i) *pos++='\t';
    pos[-1]='\n';
    used=size_t(pos-bytes);
    return true;
}
} // namespace ac6
