// src/flare_once.hpp: the lens flares' fade stays out of the second eye's run.
#include "flare_once.hpp"
#include <cmath>
#include <iostream>
using namespace ac6::flareonce;
static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)

static_assert(isFlare("..\\..\\..\\Dist\\FNR\\WIN_D3D12_Pdb\\Renderer\\Ffx\\CS_GXFfxtessellateLensFlare.cpo.pdb"));
static_assert(isFlare("Ffx/CS_GXFfxtessellateLensFlare"));
static_assert(isFlare("CS_GXFfxtessellateLensFlare.cpo"));
static_assert(!isFlare("Ffx\\CS_GXFfxtessellateLensFlareClear.cpo.pdb"));   // sets the buffer up
static_assert(!isFlare("Ffx\\PS_GXFfxtessellateLensFlare.ppo.pdb"));        // draws it: every eye
static_assert(!isFlare("Vfx\\CS_VFX_StandardParticleEmit.cpo.pdb"));
static_assert(!isFlare("CS_GXFfxtessellateLensFlare\\other.cpo"));
static_assert(!isFlare(""));

static_assert(!use(0, false, 0) && !use(0, true, 0) && !use(0, true, 3000));
static_assert(use(1, false, 0) && use(1, false, 3000) && use(1, false, 123456789));
static_assert(use(1, true, 0) && use(1, true, 2999) && !use(1, true, 3000) && !use(1, true, 5999) && use(1, true, 6000));

// The game's shader, as its code reads (CS_GXFfxtessellateLensFlare.txt, 505 to 560): the kept value goes one step
// towards the goal and stops on it.
static float fade(float was, float goal, float step) {
    const float d = was - goal;
    if (d < 0) return step > -d ? goal : was + step;
    if (d > 0) return d < step ? goal : was - step;
    return was;
}
// Frames until a flare that comes into view is fully there. runs: how often the shader runs in a frame.
static int framesToShow(int runs) {
    float v = 0;
    int frames = 0;
    while (v < .2f && frames < 1000) { for (int i = 0; i < runs; ++i) v = fade(v, .2f, .2f / 30); ++frames; }
    return frames;
}

int main() {
    // What the part is for. One run a frame is the game's own pace; a second run for the other eye halves the time.
    const int once = framesToShow(1), twice = framesToShow(2);
    CHECK(once >= 29 && once <= 31);
    CHECK(twice * 2 >= once - 1 && twice * 2 <= once + 1);
    // One eye sees the source, the other does not: with two runs the value each eye draws with differs for good.
    float v = .1f, leftDraws = 0, rightDraws = 0;
    for (int i = 0; i < 100; ++i) { leftDraws = v = fade(v, .2f, .01f); rightDraws = v = fade(v, 0, .01f); }
    CHECK(std::fabs(leftDraws - rightDraws) > .009f);
    // With one run both eyes draw with the first eye's value.
    v = .1f;
    for (int i = 0; i < 100; ++i) { leftDraws = v = fade(v, .2f, .01f); rightDraws = v; }
    CHECK(leftDraws == rightDraws && leftDraws == .2f);

    // The pipelines: known by their address, forgotten when another pipeline is made there.
    int a, b, c;
    List l;
    bound(l, &a);
    CHECK(!l.flare);
    pipelines.made(&a, true);
    pipelines.made(&b, false);
    bound(l, &a); CHECK(l.flare);
    bound(l, &b); CHECK(!l.flare);
    bound(l, nullptr); CHECK(!l.flare);
    bound(l, &c); CHECK(!l.flare);

    // Nothing is left out until a present has said so.
    bound(l, &a);
    CHECK(!leaveOut(l) && left.load() == 0);
    SetEnvironmentVariableW(L"AC6VR_FLARE_ONCE", L"1a");   // before the first look at it
    CHECK(requested() == 1 && own().turns);
    CHECK(frame(0));
    CHECK(leaveOut(l) && left.load() == 1);
    bound(l, &b);
    CHECK(!leaveOut(l) && left.load() == 1);               // another compute shader: recorded as before
    bound(l, &a);
    CHECK(!frame(3000));                                   // its turn to rest
    CHECK(!leaveOut(l) && left.load() == 1);
    CHECK(frame(6000) && leaveOut(l) && left.load() == 2);
    pipelines.made(&a, false);                             // a graphics pipeline at that address now
    bound(l, &a);
    CHECK(!leaveOut(l));

    std::cout << (failed ? "FAILED\n" : "flare_once ok\n");
    return failed;
}
