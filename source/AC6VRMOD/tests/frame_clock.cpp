// A display time that is not later than the last frame's: once or twice the frame goes without a picture of its own, the
// third time in a row (or far back at once) the clock has moved and ours goes on. What the runtime is told stays its own time.
#include "frame_clock.hpp"
#include <cstdio>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
using namespace ac6::frameclock;

// At compile time too: the rule has no state but the struct.
constexpr bool rule() {
    Clock c;
    int64_t shift = 0, begun = 100;
    if (c.step(begun, 0, 11, shift) != Step::forward || begun != 100 || shift) return false;      // the first of a connection
    begun = 111;
    if (c.step(begun, 100, 11, shift) != Step::forward || c.run) return false;
    begun = 111;                                                                                  // the same again
    return c.step(begun, 111, 11, shift) == Step::stale && begun == 111 && !shift && c.run == 1 && c.stale == 1 && !c.back;
}
static_assert(rule());

int main() {
    constexpr int64_t ms = 1'000'000, period = 11'111'111;
    Clock c;
    int64_t shift = 5 * ms, last = 0, runtime = 1000 * ms;
    // As Display::start uses it: `last` only follows a frame that was not stale.
    const auto frame = [&](int64_t told) {
        runtime = told;
        int64_t begun = told + shift;
        const Step s = c.step(begun, last, period, shift);
        if (s != Step::stale) last = begun;
        return s;
    };
    // Forward, at any pace.
    CHECK(frame(1000 * ms) == Step::forward && last == 1005 * ms);
    CHECK(frame(1000 * ms + period) == Step::forward && frame(1000 * ms + 3 * period) == Step::forward && shift == 5 * ms);
    const int64_t before = last;

    // The same time once, a little earlier once: both go without a picture, nothing moves, and forward again ends it.
    CHECK(frame(runtime) == Step::stale && last == before && shift == 5 * ms);
    CHECK(frame(runtime - 2 * ms) == Step::stale && last == before && c.run == 2);
    CHECK(frame(runtime + 2 * ms + period) == Step::forward && c.run == 0 && last == before + period);
    auto told = c.told();
    CHECK(told.stale == 2 && told.moved == 0 && told.back == 2 * ms);
    told = c.told();
    CHECK(told.stale == 0 && told.back == 0);

    // Three in a row: the third one moves the clock. Our time is one refresh after the last frame, the runtime's is its own.
    const int64_t stuck = runtime, held = last;
    CHECK(frame(stuck) == Step::stale && frame(stuck) == Step::stale);
    CHECK(frame(stuck) == Step::moved && last == held + period && last - shift == stuck && c.run == 0);
    // From there the runtime's own steps are ours again.
    CHECK(frame(stuck + period) == Step::forward && last == held + 2 * period && last - shift == stuck + period);
    told = c.told();
    CHECK(told.stale == 2 && told.moved == 1 && told.back == 0);

    // Far back at once (a clock that was set): no frame is lost to waiting.
    const int64_t behind = runtime - 3'000 * ms, was = last;
    CHECK(frame(behind) == Step::moved && last == was + period && last - shift == behind);
    CHECK(frame(behind + period) == Step::forward && last == was + 2 * period);
    told = c.told();
    CHECK(told.moved == 1 && told.stale == 0 && told.back == 3'000 * ms);

    // Not quite that far: waited for. A period the runtime does not tell: a millisecond.
    const int64_t at = last;
    CHECK(frame(runtime - (Clock::distant - period) + 1) == Step::stale && last == at);
    CHECK(frame(runtime) == Step::stale);
    int64_t begun = last - 7, s2 = 0;
    Clock d;
    d.run = Clock::patience - 1;
    CHECK(d.step(begun, last, 0, s2) == Step::moved && begun == last + ms && s2 == ms + 7);

    // A new connection: the count of a row does not reach over it.
    Clock e;
    int64_t b = 50, s3 = 0;
    CHECK(e.step(b, 100, period, s3) == Step::stale && e.run == 1);
    b = 10;
    CHECK(e.step(b, 0, period, s3) == Step::forward && e.run == 0 && b == 10 && s3 == 0);

    std::puts("frame_clock ok");
    return 0;
}
