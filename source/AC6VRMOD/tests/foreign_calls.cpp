// Whose D3D12 call: a module's own code is told by the address the call returns to, the scope looks like our present for
// one hook, nothing costs anything while no such module is loaded, and the valve lets go when everything looks foreign.
#include "foreign_calls.hpp"
#include <cstdio>
#include <cstring>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
using namespace ac6::foreign;

// As a hook sees it: the address it returns to is in the code that called it.
__declspec(noinline) static bool calledFromMarked() { return within(_ReturnAddress()); }
__declspec(noinline) static bool hook(bool& inside, What what, bool* during) {
    const Scope scope{inside, _ReturnAddress(), what};
    *during = inside;
    return scope.theirs();
}
static uint64_t self() {
    const auto* at = reinterpret_cast<const unsigned char*>(GetModuleHandleW(nullptr));
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(at + reinterpret_cast<const IMAGE_DOS_HEADER*>(at)->e_lfanew);
    return pack(uintptr_t(at), nt->OptionalHeader.SizeOfImage);
}

static const void* mine_() { return reinterpret_cast<const void*>(&self); }

int main() {
    // The word for a module.
    static_assert(pack(0, 4096) == 0 && pack(0x10000, 0) == 0 && pack(0x10001, 4096) == 0);
    static_assert(holds(pack(0x7ff612340000, 0x2000), 0x7ff612340000) && holds(pack(0x7ff612340000, 0x2000), 0x7ff612341fff));
    static_assert(!holds(pack(0x7ff612340000, 0x2000), 0x7ff612342000) && !holds(pack(0x7ff612340000, 0x2000), 0x7ff61233ffff));
    static_assert(holds(pack(0x7ff612340000, 0x1001), 0x7ff612341fff) && !holds(0, 0));
    static_assert(pack(0x10000, size_t(1) << 36) == 0);     // too large to be a module: nothing

    // Nothing loaded: nothing marked, nothing counted, the flag untouched.
    sweep();
    CHECK(state.marked == 0 && !within(&state) && !calledFromMarked());
    bool inside = false, during = true;
    CHECK(!hook(inside, What::submit, &during) && !during && !inside && state.games == 0 && state.theirs == 0);
    char line[300];
    CHECK(text(line, sizeof line) == 0);

    // This program as the module: a call from its code is told, one from elsewhere is not.
    const unsigned mine = kNamed, other = kNamed + 1;
    set(mine, self());
    CHECK(state.marked == 1 && calledFromMarked() && within(mine_()) && !within(GetModuleHandleW(L"kernel32.dll")));
    CHECK(hook(inside, What::submit, &during) && during && !inside);          // inside for the hook, and given back
    CHECK(hook(inside, What::signal, &during) && during && !inside && hook(inside, What::made, &during) && hook(inside, What::reset, &during));
    CHECK(state.theirs == 1 && state.games == 0);
    // Inside our present already: left alone and not counted.
    inside = true;
    CHECK(!hook(inside, What::submit, &during) && during && inside && state.theirs == 1);
    inside = false;
    CHECK(text(line, sizeof line) > 0 && std::strstr(line, "made=1 reset=1 submissions=1 signals=1, modules=1") && !std::strstr(line, "GUARD OFF"));
    CHECK(text(line, sizeof line) == 0);
    // sweep() keeps what was set by hand and finds none of the names.
    sweep();
    CHECK(state.marked == 1 && calledFromMarked());

    // The game's own: another module's code is marked, this program is the game.
    set(mine, 0);
    set(other, pack(0x10000000, 0x1000));
    state.theirs = 0;
    state.games = 0;
    CHECK(state.marked == 1 && !calledFromMarked() && within(reinterpret_cast<void*>(uintptr_t(0x10000800))));
    CHECK(!hook(inside, What::submit, &during) && !during && state.games == 1 && state.theirs == 0);

    // The valve. Presents with the game's submissions beside the module's: never.
    uint64_t now = 5000;
    const auto theirs = reinterpret_cast<const void*>(uintptr_t(0x10000010));
    state.games = 0;
    for (unsigned i = 0; i < 3 * kValve; ++i) {
        CHECK(note(theirs, What::submit) && !note(mine_(), What::submit));
        presented(now += 11);
    }
    CHECK(!state.open && state.marked == 1);
    // Presents with nothing at all (a pause): not counted.
    for (unsigned i = 0; i < 3 * kValve; ++i) presented(now += 11);
    CHECK(!state.open);
    // Only the module's, one present short: still shut, and one of the game's starts the count again.
    for (unsigned i = 0; i + 1 < kValve; ++i) { CHECK(note(theirs, What::submit)); presented(now += 11); }
    CHECK(!state.open);
    CHECK(!note(mine_(), What::submit));
    presented(now += 11);
    for (unsigned i = 0; i + 1 < kValve; ++i) { CHECK(note(theirs, What::submit)); presented(now += 11); }
    CHECK(!state.open && note(theirs, What::submit));
    presented(now += 11);
    // Open: everything is the game's again, and the log says so.
    CHECK(state.open && !note(theirs, What::submit) && within(theirs));
    set(mine, self());
    CHECK(!hook(inside, What::signal, &during) && !during && !inside);
    CHECK(text(line, sizeof line) > 0 && std::strstr(line, "GUARD OFF"));

    std::puts("foreign_calls ok");
    return 0;
}
