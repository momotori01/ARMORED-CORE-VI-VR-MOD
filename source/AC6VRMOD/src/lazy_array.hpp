#pragma once
// A big table of a diagnostic: made on first use, not by the compiler and not at load.
// `std::array<T,N> x{}` at namespace scope made cl.exe expand all of core_draw_log.hpp's 32768 rows, member by member:
// 7 GB of memory and 38 s for every source that includes it (measured 2026-12-23).
#include <cstddef>
#include <memory>
#include <mutex>

namespace ac6 {
template<class T,std::size_t N>
class LazyArray {
    std::once_flag once;
    std::unique_ptr<T[]> data;
public:
    T& operator[](std::size_t i){
        std::call_once(once,[&]{data=std::make_unique<T[]>(N);});
        return data[i];
    }
    static constexpr std::size_t size() noexcept {return N;}
};
} // namespace ac6
