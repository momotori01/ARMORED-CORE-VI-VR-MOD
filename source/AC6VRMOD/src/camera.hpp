#pragma once
#include "xr.hpp"
#include "training_view.hpp"
#include <string>
namespace ac6 {
namespace corepose { struct Candidate; }
namespace trainingview { struct Command; }
bool armTrainingView(const trainingview::Command& command,void* window);
// The game and Present may run on different threads.
bool attachCamera();
void request(std::optional<Tracking> next,bool requireMount=false);
// Explicit disarm only. A tracking interruption must use request({}).
void endMissionTracking();
// Any thread. false: the next camera write shows the player's core again
// and gives the near-camera fade of its parts back to the game, and both
// stay so. The writes themselves always happen on the game thread.
void allowCoreHide(bool on);
namespace actor_identity { struct Revision; struct Snapshot; }
// Opt-in, synchronous, before the first camera write. A rendering snapshot
// or a previous Present cannot establish either the owner or the XR ticket.
[[nodiscard]] bool submitMissionTorso(const actor_identity::Revision& current,
                                      const actor_identity::Snapshot& snapshot);
struct Observed {
    Camera base;
    float fov{};
    unsigned reads{}, writes{};
    std::optional<Pair> drawn;
    uint64_t timingId{}; // AC TEST only. Zero when no interval was armed.
    uint64_t calibrationSource{}; // Source Present of a flat calibration write.
    // Static AC TEST only. Preserve the exact clock samples consumed by take()
    // on a rejected write. Do not log or perform extra I/O under the camera lock.
    struct StaticMiss {
        uint64_t source{},issued{},checked{};
        bool taken{};
    } staticMiss;
    trainingview::NativeReceipt nativeView{};
    bool torsoRequired{},eyeWritten{};
    // The written eye stands on the AC's torso read from game memory.
    bool bodyMemory{};
    // Why it does not ("garage", "no-player", ...). Empty while it does.
    // Static text: safe to keep and to compare by pointer for change logging.
    const char* bodyIssue="";
    // Engine-side core switch after the last camera write (ac6::parts::name).
    // Static text as well.
    const char* coreExterior="idle";
    // Near-camera fade switch after the last camera write, same form.
    const char* nearFade="idle";
};
Observed consume();

// addon.cpp, inside the existing AC TEST manual/operation branch:
// const auto poseBegin = measuring ? viewTimingQpc() : 0;
// training = corelog::trainingPose(q,manualFrame,measuring);
// recordViewTiming(coreFolder,manualFrame,presentTime.QuadPart,obs,measuring,
//                  training ? training->frame : 0,poseBegin);
// Call stopViewTiming() on the same shutdown paths as seatProbe.flush().
// Only the current candidate's receipt is timed here, never its simulation tick.
int64_t viewTimingQpc() noexcept;
bool recordViewTiming(const std::wstring& folder,uint64_t coreFrame,int64_t presentQpc,
                      const Observed& obs,bool measuring,uint64_t candidateFrame,
                      int64_t poseBeginQpc=0) noexcept;
bool stopViewTiming() noexcept;

// Diagnostic only. A submitted drawing identifies neither the actor nor a
// simulation tick. Never pass a probe result to request() or BodyFeed.
struct SeatPreview {
    Camera seat{},eyes[2]{};
    Vec aimDirection{}; // current camera forward in pre-head torso axes (right/up/forward)
    std::optional<XrVector2f> aim; // right/up slopes only in front of the seat
};
struct SeatReading {
    uint64_t frame{},referenceFrame{};
    unsigned model{};
    int64_t qpc{},referenceQpc{};
    Camera seat{},reference{};
    float referenceFov{};
    XrTime xrTime{};
    Camera eyes[2]{};
    // Same frame, QPC, XR time and measured seat origin as this reading.
    // Independent of the k-1 reference. The original TSV stays raw.
    std::optional<SeatPreview> preview;
};
class SeatProbe {
    Seat head;
    XrTime lastXr{};
    uint64_t previous{};
    int64_t previousQpc{};
    Camera previousCamera{};
    float previousFov{};
    std::wstring file;
    char bytes[32768]{};
    size_t used{};
    bool created{},failed{};
    bool drain();
public:
    // Once per Present, including frames without a candidate. The optional
    // Tracking is the current complete pair, never the next frame's request.
    // With no XR input the eyes are neutral 64 mm references and xrTime is zero.
    std::optional<SeatReading> measure(uint64_t frame,int64_t qpc,const Observed& obs,
        const corepose::Candidate* candidate,const Tracking* tracking=nullptr);
    bool record(const std::wstring& folder,uint64_t frame,int64_t qpc,const Observed& obs,
        const corepose::Candidate* candidate,const Tracking* tracking=nullptr);
    bool flush();
};
}
