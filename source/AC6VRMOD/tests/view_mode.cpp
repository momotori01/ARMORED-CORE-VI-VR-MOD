#include "view_mode.hpp"
#include <cstdio>
using namespace ac6::viewmode;
namespace {
int failed = 0;
void check(bool ok, const char* what) { if (!ok) { ++failed; std::printf("FAILED: %s\n", what); } }
}
int main() {
    using V = View;
    {
        Switch s;
        auto a = s.step(V::cockpit, true, 1000);
        check(a.now == V::cockpit && !a.dark && !a.turned, "nothing asked, nothing changes");
        a = s.step(V::normal, true, 1010);
        check(a.now == V::normal && a.dark && a.turned, "the view changes at once, and black");
        int black = 0;
        uint64_t ms = 1010;
        do { a = s.step(V::normal, true, ms += 11); black += a.dark; check(!a.turned, "it changes once"); } while (a.dark && black < 100);
        check(black == 5, "black until six pairs are through");
        a = s.step(V::cockpit, true, ms += 11);
        check(a.now == V::cockpit && a.dark && a.turned, "and back");
        // Back again while it is still black: the count begins anew.
        a = s.step(V::normal, true, ms += 11);
        black = 0;
        do { a = s.step(V::normal, true, ms += 11); black += a.dark; } while (a.dark && black < 100);
        check(black == 5, "a second change starts the count again");
    }
    {
        Switch s;
        (void)s.step(V::normal, true, 5000);
        check(s.step(V::normal, false, 5599).dark, "no pair yet: black");
        check(!s.step(V::normal, false, 5600).dark, "no pair comes: not black for ever");
    }
    {
        // The two choices as they come from the launcher, read once.
        _putenv_s("AC6VR_VIEW", "1");
        _putenv_s("AC6VR_DISPLAY", "11");
        check(!cockpit() && now() == V::normal && wanted() == V::normal && turns() == 0, "AC6VR_VIEW=1 begins in the normal view");
        check(!desktop(), "a value nobody writes counts as 0");
        _putenv_s("AC6VR_VIEW", "0");
        check(!cockpit(), "and it is not read again");
        check(!present(true, 100) && turns() == 0 && !dark(), "nothing asked");
        want(V::cockpit);
        check(!cockpit() && wanted() == V::cockpit, "a wish changes nothing in the middle of a frame");
        check(present(true, 111) && cockpit() && turns() == 1 && dark(), "it does with the next presented frame");
        check(!present(true, 122) && turns() == 1, "once");
        want(V::normal);
        want(V::cockpit);
        check(!present(true, 133) && turns() == 1, "changed and changed back within a frame: nothing happened");
    }
    std::printf(failed ? "view_mode: %d failed\n" : "view_mode: all passed\n", failed);
    return failed != 0;
}
