#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace ac6 {
// One worker owns this adapter. The host supplies only invited, authenticated
// peers. Close on membership changes and before the game tears down Steam.
class VoiceSteam {
public:
    VoiceSteam();
    ~VoiceSteam();
    VoiceSteam(const VoiceSteam&)=delete;
    VoiceSteam& operator=(const VoiceSteam&)=delete;
    bool open(std::uint64_t local,std::span<const std::uint64_t> peers);
    bool connected() const;
    void close();
    bool send(std::uint64_t target,std::span<const std::uint8_t> bytes);
    // A full discard pass does not prove the queue is empty. In that case
    // source remains zero and no bytes are written. Poll again within budget.
    static constexpr std::size_t discarded=SIZE_MAX;
    std::size_t receive(std::uint64_t& source,std::span<std::uint8_t> bytes);
private:
    struct State;
    std::unique_ptr<State> state;
};
}
