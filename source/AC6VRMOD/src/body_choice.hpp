#pragma once
// BODY_SIZE of the settings into bodysize::step. Apart from body_size.hpp, which knows nothing of Windows.
#include "body_size.hpp"
#include "view_choice.hpp"

namespace ac6::bodysize {
template <class W> [[nodiscard]] inline int wanted() noexcept {
    if constexpr (requires { W::BodySize; }) return viewchoice::get(W::BodySize);
    else {
        // Without a row in the settings: the environment, one digit.
        static const int v = [] {
            wchar_t text[4]{};
            const auto n = GetEnvironmentVariableW(L"AC6VR_BODY_SIZE", text, 4);
            return n == 1 && text[0] >= L'0' && text[0] < L'0' + int(kCm.size()) ? text[0] - L'0' : kFirst;
        }();
        return v;
    }
}
inline void follow() noexcept { step.store(wanted<viewchoice::Which>(), std::memory_order_relaxed); }
}  // namespace ac6::bodysize
