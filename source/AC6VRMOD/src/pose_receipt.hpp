#pragma once
#include "core_training_pose.hpp"
#include "core_actors.hpp"
#include "core_mount_sample.hpp"
#include "seat_shadow.hpp"
#include <atomic>
#include <filesystem>
#include <fstream>
#include <string_view>

// CPU-only diagnostics for the moving-seat AC TEST. Never used by the
// camera, player feed, XR timing or game. A matching final observation is
// retrospective only: later submissions can still invalidate an early match.
namespace ac6::receipt {
struct Actor {
    uint64_t generation{},ticket{},serial{};
    bool sameRefs{};
    bool operator==(const Actor&) const = default;
};
struct Pair {
    Actor player,trainer;
    bool operator==(const Pair&) const = default;
};
inline Pair identify(const coreactors::Frame& checked) noexcept {
    Pair pair{};
    if(checked.rejected)return {};
    for(unsigned i=0;i<checked.rows.size();++i){
        const auto& row=checked.rows[i];
        if(!row.main && !row.other)continue;
        if(!row.world || row.main!=row.other || row.main!=row.valid ||
           row.ambiguous || row.stale || !row.generation || !row.ticket)return {};
        if(!row.gbuffer)continue; // Low-detail shadow passes carry no new pose.
        auto proof=row.checked();
        auto& actor=i?pair.trainer:pair.player;
        if(actor.serial || !row.submission.serial || !proof ||
           proof->pose.matches!=(i?8u:15u))return {};
        actor={row.generation,row.ticket,row.submission.serial,
            std::string_view(proof->state)=="same-references"};
    }
    return pair.player.serial && pair.trainer.serial?pair:Pair{};
}
inline bool equal(Vec a,Vec b) noexcept {return a.x==b.x && a.y==b.y && a.z==b.z;}
inline bool identical(const corepose::Candidate& a,const corepose::Candidate& b) noexcept {
    return a.frame==b.frame && a.model==b.model &&
        equal(a.spine.position,b.spine.position) && equal(a.spine.forward,b.spine.forward) &&
        equal(a.spine.up,b.spine.up) && equal(a.spine.right,b.spine.right) &&
        equal(a.eye,b.eye) && equal(a.neck,b.neck) && equal(a.head,b.head) &&
        equal(a.left,b.left) && equal(a.right,b.right) &&
        equal(a.bind.root,b.bind.root) && equal(a.bind.spine,b.bind.spine) &&
        equal(a.bind.neck,b.bind.neck) && equal(a.bind.head,b.bind.head) &&
        equal(a.bind.left,b.bind.left) && equal(a.bind.right,b.bind.right);
}
struct Sample {
    uint64_t attempts{},busy{},generation{},seatSerial{},pairSerial{};
    int64_t begin{},seatReady{},pairReady{};
    corepose::Candidate seat{};
    Pair pair{};
    bool finalSeat{},stock{},finalStock{};
    int64_t mountReady{},rootReady{};
    bool matches(uint64_t current,const std::optional<corepose::Candidate>& actual)const noexcept {
        return seatReady>0 && generation && generation==current && actual && identical(seat,*actual);
    }
};
// Read-only AC TEST diagnostics. The callback is not allowed to produce a
// camera, wait for a submission, or use the preceding frame as a fallback.
// Independent 8070 B4 timing diagnostic. It remains possible to test
// the rigid eye when no trainer draw exists. This never makes a pair.
inline Actor rootKey(const coreactors::Frame& frame) noexcept {
    const auto& r=frame.rows[0];
    if(frame.rejected || r.stale || r.ambiguous || !r.generation || !r.ticket ||
       !r.submission.serial || r.main==0 || r.main>4 || r.other!=r.main ||
       r.valid!=r.main || r.gbuffer!=1)return {};
    const auto* proof=r.checked();
    if(!proof || proof->tested!=26 || proof->pose.matches!=15 || !proof->state)return {};
    const std::string_view refs=proof->state;
    if(refs!="same-references" && refs!="other-unresolved")return {};
    return {r.generation,r.ticket,r.submission.serial,refs=="same-references"};
}
struct Root {
    corepose::Candidate seat{};
    Actor key{};
    int64_t ready{};
};
struct Copy {
    corepose::Candidate seat;
    Pair pair;
    Camera upper;
    int64_t pairReady{},mountReady{};
};
struct Attempt {
    uint64_t frame{};
    unsigned visits{};
    int64_t write{};
    Copy read;
    Root root{};
    seatshadow::Write shadow{};
};
class Probe {
    std::atomic_flag guard=ATOMIC_FLAG_INIT;
    Copy offer{};
    Root rootOffer{};
    Attempt result{};
public:
    void publishRoot(const Sample& s,Actor key) noexcept {
        if(!s.stock || !s.seat.frame || s.seat.model!=8070 || !s.generation ||
           key.generation!=s.generation || !key.ticket || !key.serial ||
           s.seatReady<=0 || s.rootReady<s.seatReady)return;
        if(guard.test_and_set(std::memory_order_acquire))return;
        rootOffer={s.seat,key,s.rootReady};
        guard.clear(std::memory_order_release);
    }
    void publish(const Sample& s,const Camera* upper=nullptr) noexcept {
        if(!s.seat.frame || s.seat.model!=8070 || s.pairReady<=0 ||
           !s.pair.player.serial || !s.pair.trainer.serial ||
           (upper && (!s.stock || s.mountReady<s.pairReady || !upper->usable())))return;
        if(guard.test_and_set(std::memory_order_acquire))return;
        offer={s.seat,s.pair,upper?*upper:Camera{},s.pairReady,upper?s.mountReady:0};
        guard.clear(std::memory_order_release);
    }
    void observe(uint64_t frame,int64_t write,const trainingview::Command* cmd=nullptr) noexcept {
        if(!frame || write<=0 || guard.test_and_set(std::memory_order_acquire))return;
        if(result.frame==frame)++result.visits;
        else{
            result={frame,1,write,{},{}};
            result.shadow=seatshadow::observe(cmd);
            if(rootOffer.seat.frame==frame && rootOffer.ready>0 && rootOffer.ready<write)
                result.root=rootOffer;
            if(offer.seat.frame==frame && offer.pairReady>0 && offer.pairReady<write){
                result.read=offer;
                if(result.read.mountReady>=write){
                    result.read.mountReady=0;
                    result.read.upper={};
                }
            }
        }
        guard.clear(std::memory_order_release);
    }
    Attempt consume(uint64_t frame) noexcept {
        if(!frame || guard.test_and_set(std::memory_order_acquire))return {};
        Attempt r{};
        if(result.frame==frame){r=result;result={};}
        if(offer.seat.frame==frame)offer={};
        if(rootOffer.seat.frame==frame)rootOffer={};
        guard.clear(std::memory_order_release);
        return r;
    }
};
inline std::atomic<bool> probeEnabled{};
inline Probe probe;
inline void recordAccess(const std::wstring& folder,uint64_t frame,const Sample& s,
                         bool finalPair,const training_mount::Review* mount,
                         const coreactors::Frame& final){
    const auto a=probe.consume(frame);
    const auto& p=a.read;
    const auto& root=a.root;
    const bool rootOK=a.visits==1 && s.finalSeat && s.stock && s.finalStock &&
        final.rows[0].main==4 && root.ready>0 && root.ready==s.rootReady &&
        root.key==rootKey(final) && identical(root.seat,s.seat);
    const bool pairOK=a.visits==1 && finalPair && p.pairReady>0 && p.pairReady==s.pairReady &&
        p.pair==s.pair && identical(p.seat,s.seat);
    const bool mountOK=pairOK && mount && p.mountReady>0 && p.mountReady==s.mountReady &&
        coreskin::same(p.upper,mount->eye);
    const auto& model=final.rows[0];
    const auto key=rootKey(final);
    auto rigid=s.seat.spine;
    rigid.position=s.seat.eye;
    const bool current=s.finalSeat && s.stock && s.finalStock && model.main==4 &&
        key.serial && s.generation==key.generation && s.seat.frame==frame && s.seat.model==8070;
    seatshadow::record(folder,{frame,model.generation,model.ticket,model.submission.serial,
        model.timing.b4End,model.submission.qpc,rigid,current,key.sameRefs},
        a.shadow,a.visits,a.write,root.ready,actortiming::frequency(),rootOK);
    static std::ofstream stream;
    static bool opened{};
    if(!opened){
        opened=true;
        stream.open(std::filesystem::path(folder)/L"pose-access.tsv",std::ios::binary);
        stream<<"coreFrame\twriteQpc\tvisits\tpairReadQpc\tmountReadQpc\tpairEqual\tmountEqual"
                "\trootReadQpc\trootGeneration\trootTicket\trootSubmit\trootEqual\n";
    }
    // pairReadQpc/mountReadQpc are the source timestamps in the copy.
    if(stream)stream<<frame<<'\t'<<a.write<<'\t'<<a.visits<<'\t'<<p.pairReady<<'\t'
                    <<p.mountReady<<'\t'<<int(pairOK)<<'\t'<<int(mountOK)<<'\t'
                    <<root.ready<<'\t'<<root.key.generation<<'\t'<<root.key.ticket<<'\t'
                    <<root.key.serial<<'\t'<<int(rootOK)<<'\n';
    stream.flush();
}

// Present only, after the collector lock is released. Never serialize poses.
inline bool save(const std::wstring& folder,uint64_t frame,const Sample& s,
                 const coreactors::Frame& final,bool paired){
    static std::ofstream stream;
    static bool opened{};
    static unsigned count{};
    if(!opened){
        opened=true;
        stream.open(std::filesystem::path(folder)/L"pose-receipt.tsv",std::ios::binary);
        stream<<"coreFrame\tfrequency\tattempts\tbusy\tbeginQpc\tseatQpc\tseatSerial\tseatGeneration"
                "\tpairQpc\tpairSerial\tplayerGeneration\tplayerTicket\tplayerSubmit"
                "\ttrainerGeneration\ttrainerTicket\ttrainerSubmit\tsameReferences"
                "\tmountQpc\tfinalMountMatch\tfinalSeatMatch\tfinalPairMatch\n";
    }
    if(!stream || count>=65536)return false;
    ++count;
    const auto& a=s.pair.player;
    const auto& b=s.pair.trainer;
    const bool finalPair=s.finalSeat && s.pairReady>0 && paired && identify(final)==s.pair;
    const auto measured=finalPair && s.stock && s.finalStock && s.mountReady>0 ?
        trainingview::checkedMount(final,s.seat,s.generation,true).measured : std::nullopt;
    const bool finalMount=measured.has_value();
    try{recordAccess(folder,frame,s,finalPair,measured?&*measured:nullptr,final);}
    catch(...){} // A failed optional sidecar must not disable the original stream.
    stream<<frame<<'\t'<<actortiming::frequency()<<'\t'<<s.attempts<<'\t'<<s.busy<<'\t'<<s.begin
          <<'\t'<<s.seatReady<<'\t'<<s.seatSerial<<'\t'<<s.generation<<'\t'<<s.pairReady
          <<'\t'<<s.pairSerial<<'\t'<<a.generation<<'\t'<<a.ticket<<'\t'<<a.serial
          <<'\t'<<b.generation<<'\t'<<b.ticket<<'\t'<<b.serial<<'\t'<<int(a.sameRefs && b.sameRefs)
          <<'\t'<<s.mountReady<<'\t'<<int(finalMount)<<'\t'<<int(s.finalSeat)<<'\t'<<int(finalPair)<<'\n';
    return bool(stream.flush());
}
}
