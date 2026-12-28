// The first draw into the picture of the interface (src/hud_first_draw.hpp), with the add-on's own hud.cpp as the build
// writes it: a command list that only notes where each draw lands. The frame of the ACS gauge is the first draw there,
// and must leave the game's picture, which both eyes are cut from, without coming up in the panel's ACS track, which has an
// outline of its own; the whole frame must stay when it comes first.
#include AC6_HUD_SOURCE
#include "reshade_stand_in.hpp"
#include <cstdio>
#include <vector>

namespace ervr {
Config& Cfg() { static Config c; return c; }
bool GameERPlayerActive() { return true; }
bool GameERForeignCamActive() { return false; }
bool GameERLoadingScreen() { return false; }
bool PatchesLetterboxRemoved() { return false; }
}
namespace ac6::passes::hudtrace {
void whiteBridge(reshade::api::command_list*, uint64_t, uint64_t, uint64_t, unsigned, int, unsigned, unsigned, unsigned, int, unsigned, bool) {}
}

namespace {
int failed = 0;
void check(bool ok, const char* what, int line) {
    if (!ok) { std::printf("failed at %d: %s\n", line, what); ++failed; }
}
#define CHECK(x) check((x), #x, __LINE__)

namespace ra = reshade::api;
constexpr uint64_t interfacePicture = 0x1000, screen = 0x2000;   // the resources; a view of one is its handle + 1

struct Gpu : standin::Device {
    uint64_t next = 0x9000;
    uint32_t w = 2560, h = 1440;
    ra::device_api get_api() const override { return ra::device_api::d3d12; }
    ra::resource get_resource_from_view(ra::resource_view v) const override { return {v.handle - 1}; }
    ra::resource_desc get_resource_desc(ra::resource) const override {
        return ra::resource_desc(w, h, 1, 1, ra::format::r8g8b8a8_unorm, 1, ra::memory_heap::gpu_only, ra::resource_usage::render_target);
    }
    bool create_resource(const ra::resource_desc&, const ra::subresource_data*, ra::resource_usage, ra::resource* out, void**) override {
        *out = {next += 0x100}; return true;
    }
    bool create_resource_view(ra::resource r, ra::resource_usage, const ra::resource_view_desc&, ra::resource_view* out) override {
        *out = {r.handle + 1}; return true;
    }
};
Gpu gpu;   // one for all: hud.cpp keeps the device its pictures came from, and asks it to take them back when the size changes
// Where the draws land. The game's own call goes through after the add-on's look at it, to the target bound by then.
struct Recorder : standin::List {
    Gpu* gpu{};
    uint64_t bound{};
    struct Draw { uint64_t into; uint32_t count; bool game; bool cut{}; };   // those a clear has not wiped again; cut: but a part of them
    struct Part { uint64_t of; ra::rect area; float with; };
    std::vector<Part> parts;
    std::vector<Draw> draws;
    std::vector<uint64_t> cleared;
    ra::device* get_device() override { return gpu; }
    void bind_render_targets_and_depth_stencil(uint32_t, const ra::resource_view* v, ra::resource_view) override { bound = v[0].handle - 1; }
    void clear_render_target_view(ra::resource_view v, const float* with, uint32_t n, const ra::rect* areas) override {
        if (n) {
            for (uint32_t i = 0; i < n; ++i) parts.push_back({v.handle - 1, areas[i], with[0]});
            for (auto& d : draws) d.cut |= d.into == v.handle - 1;
            return;
        }
        cleared.push_back(v.handle - 1);
        std::erase_if(draws, [&](const Draw& d) { return d.into == v.handle - 1; });
    }
    void draw(uint32_t n, uint32_t, uint32_t, uint32_t) override { draws.push_back({bound, n, false}); }
    void draw_indexed(uint32_t n, uint32_t, uint32_t, int32_t, uint32_t) override { draws.push_back({bound, n, false}); }

    void target(uint64_t picture) {
        const ra::resource_view v{picture + 1};
        bound = picture;
        ervr::OnBindRenderTargets(this, 1, &v, {});
    }
    void quad(uint32_t vertices) { ervr::OnDraw(this, vertices, 1, 0, 0); draws.push_back({bound, vertices, true}); }
    void indexed(uint32_t indices) { ervr::OnDrawIndexed(this, indices, 1, 0, 0, 0); draws.push_back({bound, indices, true}); }
    unsigned into(uint64_t picture) const { unsigned n = 0; for (auto& d : draws) n += d.into == picture; return n; }
};

void begin(bool redirect, bool learned) {
    ervr::g_active = true; ervr::g_redirect = redirect; ervr::g_captured = false; ervr::g_targetDraws = 0;
    ervr::g_targetMode = int(learned ? ervr::TargetMode::Learned : ervr::TargetMode::BackBuffer);
    ervr::g_learned = learned ? interfacePicture : 0;
    ervr::g_bb[0] = screen; ervr::g_bbCount = 1;
}

void rule() {
    using ac6::hudfirst::framesOwn;
    CHECK(framesOwn(1, 1, 0, 3) && framesOwn(1, 1, 0, 4));                           // the frame
    CHECK(!framesOwn(1, 1, 1, 228) && !framesOwn(1, 1, 0, 6) && !framesOwn(1, 1, 1, 6));   // the interface
    CHECK(!framesOwn(1, 1, 2, 1));                                                   // an indirect draw's count is no size
    CHECK(!framesOwn(2, 1, 0, 3) && !framesOwn(1, 0, 0, 3) && framesOwn(2, 2, 0, 3));
}

bool is(const ac6::hudfirst::Band& b, int l, int t, int r, int d) { return b.left == l && b.top == t && b.right == r && b.bottom == d; }
// The strip of the ACS track holds the game's frame (1080p: x 750 to 1170, y 894 to 904) and no row of the EN bar (from 910).
void track() {
    using ac6::hudfirst::acsTrack;
    CHECK(is(acsTrack(1920, 1080), 741, 889, 1180, 909));
    CHECK(is(acsTrack(2560, 1440), 988, 1185, 1573, 1212));
    CHECK(is(acsTrack(3840, 2160), 1483, 1779, 2359, 1817));
    CHECK(is(acsTrack(3440, 1440), 988 + 440, 1185, 1573 + 440, 1212));     // 21:9: the stage in the middle
    CHECK(is(acsTrack(1920, 1200), 741, 889 + 60, 1180, 909 + 60));         // 16:10
    for (uint32_t w = 640; w <= 7680; w += 16) {
        const auto b = acsTrack(w, w * 9 / 16);
        const float k = float(w) / 1920;
        CHECK(b.left >= 0 && b.left <= 750 * k && b.right >= 1171 * k && b.right <= int(w) && b.top <= 894 * k - .5f && b.bottom >= 905 * k + .5f && b.bottom < 910 * k + 1.5f);
    }
    ac6::hudfirst::Told t;
    CHECK(t.news(1, 228, 1920, 1080) && !t.news(1, 228, 1920, 1080) && t.news(1, 264, 2560, 1440) && t.news(0, 264, 2560, 1440));
    for (unsigned i = 0; i < 50; ++i) t.news(1, i, 1, 1);
    CHECK(!t.news(1, 999, 1, 1));   // eight lines at most
}

// Where the first draw of the interface has left its ink in the panel's two pictures: all but the ACS track, wiped with the
// colour each of them starts with, before anything else is drawn.
bool trackWiped(const Recorder& list, uint32_t first) {
    const uint64_t black = ervr::g_cap.tex[0].handle, white = ervr::g_cap.tex[1].handle;
    const auto b = ac6::hudfirst::acsTrack(list.gpu->w, list.gpu->h);
    unsigned cut = 0;
    for (const auto& d : list.draws) {
        if (d.cut != (d.count == first)) return false;
        cut += d.cut;
    }
    if (cut != 2 || list.parts.size() != 2 || list.parts[0].of != black || list.parts[0].with != 0 || list.parts[1].of != white || list.parts[1].with != 1) return false;
    for (const auto& p : list.parts) if (!is(b, p.area.left, p.area.top, p.area.right, p.area.bottom)) return false;
    return true;
}

// A battle's frame as recorded: the ACS gauge's frame first (228 indices at 1080p), then quads and more indexed draws. At
// another size of the picture the game may build the shape of another number of triangles: that must not matter.
void battle(uint32_t gauge, uint32_t w, uint32_t h) {
    Recorder list; list.gpu = &gpu; gpu.w = w; gpu.h = h;
    begin(true, true);
    list.target(interfacePicture);
    list.indexed(gauge); list.quad(6); list.indexed(30); list.quad(6); list.quad(6); list.indexed(54);
    CHECK(list.into(interfacePicture) == 0);                 // nothing is left in the picture both eyes are cut from
    const uint64_t black = ervr::g_cap.tex[0].handle, white = ervr::g_cap.tex[1].handle;
    CHECK(black && white && black != white);
    CHECK(list.into(black) == 6 && list.into(white) == 6);
    CHECK(trackWiped(list, gauge));                          // and nothing of the gauge's frame where the panel would show it
    CHECK(list.cleared == (std::vector<uint64_t>{black, white}));   // whole, once, before the first
    CHECK(list.draws.size() == 12 && list.draws[2].into == white && list.draws[2].count == 6);
    CHECK(list.draws.size() == 12 && list.draws[3].into == black && list.draws[3].count == 6 && list.draws[3].game);
    // The next frame, on the same list started over: the same again.
    ervr::OnResetCmdList(&list);
    begin(true, true);
    list.draws.clear(); list.parts.clear(); list.target(interfacePicture);
    list.indexed(gauge);
    CHECK(list.parts.empty() && list.into(interfacePicture) == 0);
    list.target(interfacePicture);                           // the game binds its picture again before each draw or not
    list.quad(6); list.indexed(30);
    CHECK(trackWiped(list, gauge) && list.into(interfacePicture) == 0);
}

// Another first draw (a menu, a message): on the panel like all the rest, but for the strip.
void otherFirst() {
    Recorder list; list.gpu = &gpu;
    begin(true, true);
    list.target(interfacePicture);
    list.quad(6); list.indexed(30);
    const uint64_t black = ervr::g_cap.tex[0].handle, white = ervr::g_cap.tex[1].handle;
    CHECK(list.into(interfacePicture) == 0 && list.into(black) == 2 && list.into(white) == 2 && ervr::g_captured && trackWiped(list, 6));
}

// Several lists at once (the hangar): nothing of the interface stays, and only the list with the first draw wipes the
// strip, when it draws again: another list may run before it or after it.
void lists() {
    Recorder one, two; one.gpu = two.gpu = &gpu;
    begin(true, true);
    one.target(interfacePicture); two.target(interfacePicture);
    one.indexed(264); two.quad(6); two.indexed(12);
    CHECK(one.parts.empty() && two.parts.empty());
    one.quad(6); two.quad(6);
    CHECK(trackWiped(one, 264) && two.parts.empty());
    CHECK(one.into(interfacePicture) == 0 && two.into(interfacePicture) == 0);
}

// The frame first in the target, as in ELDEN RING, and with the back buffer as the target: it stays, once.
void frameFirst() {
    for (const bool learned : {true, false}) for (const uint32_t vertices : {3u, 4u}) {
        Recorder list; list.gpu = &gpu;
        const uint64_t picture = learned ? interfacePicture : screen;
        begin(true, learned);
        list.target(picture);
        list.quad(vertices);
        CHECK(!ervr::g_captured);
        list.indexed(228); list.quad(6);
        CHECK(list.into(picture) == 1 && list.draws[0].into == picture && list.draws[0].count == vertices);
        CHECK(!list.draws[0].cut && trackWiped(list, 228));      // the interface's own first draw is the second one here
    }
}

// Flat frames (the title, a loading screen, the monitor's own picture): all of it stays where the game draws it.
void flat() {
    Recorder list; list.gpu = &gpu;
    begin(false, true);
    list.target(interfacePicture);
    list.indexed(228); list.quad(6); list.indexed(30);
    CHECK(list.into(interfacePicture) == 3 && list.draws.size() == 3 && list.cleared.empty() && list.parts.empty() && !ervr::g_captured);
}
// Other pictures are none of its business.
void others() {
    Recorder list; list.gpu = &gpu;
    begin(true, true);
    list.target(0x3000);
    list.quad(3); list.indexed(228);
    CHECK(list.into(0x3000) == 2 && list.parts.empty() && !ervr::g_captured);
}
}

int main() {
    ervr::Cfg().hudFirstDraw = 1;      // as src/addon.cpp sets it
    ervr::Cfg().hudKey = "dual";
    rule(); track();
    battle(228, 1920, 1080); battle(264, 2560, 1440); battle(1, 3840, 2160);
    otherFirst(); lists(); frameFirst(); flat(); others();
    std::printf(failed ? "%d failed\n" : "hud_first_draw ok\n", failed);
    return failed ? 1 : 0;
}
