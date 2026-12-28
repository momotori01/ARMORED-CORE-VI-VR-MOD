#pragma once
// Names of other players that this session has seen (the co-op's friends list), only to take them out of a VR bug report
// (report_filing.hpp). Kept in memory; any thread.
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>

namespace ac6::report {
class Players {
    std::mutex gate;
    std::vector<std::wstring> all;
public:
    void add(const std::wstring& name) {
        const std::lock_guard lock(gate);
        if (!name.empty() && all.size() < 5000 && std::find(all.begin(), all.end(), name) == all.end()) all.push_back(name);
    }
    [[nodiscard]] std::vector<std::wstring> list() {
        const std::lock_guard lock(gate);
        return all;
    }
};
inline Players& players() {
    static Players one;
    return one;
}
}  // namespace ac6::report
