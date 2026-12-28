// The shared switch and warning of BACKLOG 55 (src/ally_lock.hpp).
#include "ally_lock.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"ally_lock line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
int main(){
    using namespace ac6::allylock;
    constexpr int64_t s=1'000'000'000;
    Board b;
    auto v=b.view(100*s);CHECK(!v.on && !v.ally && !v.turn && !v.warning && v.left==0 && v.name.empty());
    CHECK(b.press() && b.on() && b.view().turn==1);b.locked(true);CHECK(b.view().ally);
    CHECK(!b.press() && !b.view().ally && b.view().turn==2);          // off: no ally stays locked
    b.off();CHECK(b.view().turn==2);(void)b.press();b.off();CHECK(!b.on() && b.view().turn==4);
    b.warn(L"\u8AAD\u307F\u624B",100*s);v=b.view(100*s);CHECK(v.warning==1 && v.left==5 && v.name==L"\u8AAD\u307F\u624B");
    CHECK(b.view(99*s).left==5 && std::abs(b.view(104*s).left-1)<1e-6f && b.view(105*s).left==0 && b.view(500*s).left==0);
    b.warn(std::wstring(80,L'x'),110*s);v=b.view(111*s);CHECK(v.warning==2 && v.left==4 && v.name.size()==32);
    CHECK(!b.friendly(0) && !b.friendly(~uint64_t{}) && !b.friendly(0x1000F00010ull));
    b.friends({0x1000F00010ull,0,0x1000F00012ull});                    // two friends; the answer does not depend on the switch
    CHECK(!b.on() && b.friendly(0x1000F00010ull) && b.friendly(0x1000F00012ull) && !b.friendly(0x1000F00011ull) && !b.friendly(0));
    (void)b.press();CHECK(b.friendly(0x1000F00012ull));b.off();b.friends({});CHECK(!b.friendly(0x1000F00010ull));
    b.quiet();CHECK(b.view(111*s).left==0 && b.view(111*s).warning==2);
    std::puts("ally lock: the switch, the warning for 5 s, and its end ok");
    return 0;
}
