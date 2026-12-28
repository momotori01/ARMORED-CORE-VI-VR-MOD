// Read only saved RGB images. Never publish a request or call the game.
#include "garage_inspect_win.hpp"
#include <cstdio>
#include <fstream>
#include <cstring>
#include <string>
#include <vector>
using namespace ac6::inspect;
namespace ervr {
void Log(LogLevel, const char*, ...) {}
} // namespace ervr
#define TEST(c)                                                                                              \
    do {                                                                                                     \
        if (!(c)) {                                                                                          \
            std::printf("FAIL %d %s\n", __LINE__, #c);                                                       \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)
using Bytes = std::vector<uint8_t>;
static Bytes crop(const std::string& path, Crop r) {
    std::ifstream f(path, std::ios::binary);
    std::string format;
    int w = 0, h = 0, top = 0;
    if (!(f >> format >> w >> h >> top) || format != "P6" || top != 255 || (w != 1920 && w != 640) ||
        h != w * 9 / 16 || f.get() != '\n')
        return {};
    Bytes pixels(3 * w * h);
    if (!f.read(reinterpret_cast<char*>(pixels.data()), pixels.size()) || f.peek() != EOF)
        return {};
    if (r.x > 1920 || r.w > 1920 - r.x || r.y > 1080 || r.h > 1080 - r.y)
        return {};
    unsigned scale = 1920 / w;
    Bytes out;
    for (unsigned y = r.y; y < r.y + r.h; ++y)
        for (unsigned x = r.x; x < r.x + r.w; ++x)
            for (unsigned c = 0; c < 3; ++c)
                out.push_back(pixels[3 * (y / scale * w + x / scale) + c]);
    return out;
}
static Bytes rgba(const Bytes& rgb) {
    Bytes out;
    for (size_t i = 0; i < rgb.size(); i += 3)
        out.insert(out.end(), {rgb[i], rgb[i + 1], rgb[i + 2], 255});
    return out;
}
int main() {
    Session s{};
    s.number = 18;
    s.frame = 6000;
    s.width = 1920;
    s.height = 1080;
    s.phase = Session::Phase::Await;
    s.published = 15000;
    s.review.stage = 3;
    s.testRequestImage = 12;
    s.review.acTest = s.review.operation = s.review.leftUsed = s.operationConfirmed = true;
    TEST(s.trainerReady(15001) && s.testImageReady(15001));
    TEST(!s.trainerReady(14999) && !s.trainerReady(20000) && s.imageLimit() == 40);
    for (auto p : {&s.review.acTest, &s.review.operation, &s.review.leftUsed, &s.operationConfirmed}) {
        *p = false;
        TEST(!s.trainerReady(15001));
        *p = true;
    }
    s.stale = true;
    TEST(!s.trainerReady(15001));
    s.stale = false;
    s.acTestStarted = true;
    TEST(!s.trainerReady(15001));
    s.acTestStarted = false;
    s.width = 640;
    TEST(!s.trainerReady(15001));
    s.width = 1920;
    const std::string root = "offline/addons/ac-test-20261221-";
    for (std::string run : {"210946-60220", "211851-836", "213035-23084"}) {
        const auto pre = root + run + "/inspect-0";
        const auto a = pre + (run == "210946-60220" ? "09.ppm" : "17.ppm");
        const auto b = pre + (run == "210946-60220" ? "10.ppm" : "18.ppm");
        for (auto box : {Trainer::ap, Trainer::en}) {
            auto expected = crop(a, box), actual = rgba(crop(b, box)), menu = rgba(crop(pre + "02.ppm", box));
            TEST(!expected.empty() && !actual.empty() && !menu.empty());
            TEST(trainerHudMatch(box, expected, actual, 4 * box.w, Pixels::RGBA));
            TEST(!trainerHudMatch(box, expected, menu, 4 * box.w, Pixels::RGBA));
            TEST(!trainerHudMatch(box, expected, {}, 4 * box.w, Pixels::RGBA));
            for (size_t i = 0; i < actual.size(); i += 4)
                std::swap(actual[i], actual[i + 2]);
            TEST(trainerHudMatch(box, expected, actual, 4 * box.w, Pixels::BGRA));
            for (size_t i = 0; i < actual.size(); i += 4) {
                uint32_t v = (uint32_t(actual[i + 2]) << 2) | (uint32_t(actual[i + 1]) << 12) |
                             (uint32_t(actual[i]) << 22);
                std::memcpy(&actual[i], &v, 4);
            }
            TEST(trainerHudMatch(box, expected, actual, 4 * box.w, Pixels::RGB10));
        }
    }
    std::puts("PASS three actual HUD pairs, RGBA/BGRA/RGB10, menu and empty rejection");
    const int refs[] = {17, 18, 71, 98, 73, 75, 76, 77, 78, 79, 79, 107};
    static_assert(std::size(refs) == std::size(Trainer::steps));
    unsigned actions = 0;
    for (unsigned i = 0; i < std::size(Trainer::steps); ++i) {
        const auto row = Trainer::steps[i];
        const auto path = i < 2 ? root + "213035-23084/inspect-0" + std::to_string(refs[i]) + ".ppm"
                          : refs[i] == 98 ? root + "202313-53528/manual-0098.ppm"
                          : refs[i] == 107 ? root + "202313-53528/manual-0107.ppm"
                          : root + "204500-58728/manual-00" + std::to_string(refs[i]) + ".ppm";
        auto a = crop(path, row.a), b = crop(path, row.b);
        TEST(!a.empty() && !b.empty());
        char hash[17]{};
        std::snprintf(hash, sizeof(hash), "%016llx", Trainer::signature(a, b));
        auto cmd = std::string(row.name) + " " + hash;
        TEST(s.trainerReady(15001));
        TEST(s.trainer.stage() == row.name);
        for (auto bad : {"UP", "ENTER", "BUY", "LEFT", "TRAINER_APPLY", "TRAINER_HUD 0123456789ABCDE0",
                         "TRAINER_HUD 0", "TRAINER_HUD 1234567890abcdef DOWN"})
            TEST(!s.trainer.parse(bad, s.number, s.frame, s.command));
        TEST(!s.trainer.parse(cmd + "0", s.number, s.frame, s.command));
        TEST(s.trainer.parse(cmd, s.number, s.frame, s.command));
        TEST(!s.trainer.parse(cmd, s.number, s.frame, s.command));
        TEST(s.trainer.approved(a, b) && !s.testImageReady(15001));
        b.back() ^= 1;
        TEST(!s.trainer.approved(a, b));
        b.back() ^= 1;
        a[0] ^= 1;
        TEST(!s.trainer.approved(a, b));
        a[0] ^= 1;
        if (i >= 2) {
            ++actions;
            bool stable = matches(row.a, a, rgba(a), 4 * row.a.w, Pixels::RGBA) &&
                          matches(row.b, b, rgba(b), 4 * row.b.w, Pixels::RGBA);
            TEST(stable);
            if (refs[i] == 98 || refs[i] == 107) {
                const auto faded = crop(root + "204500-58728/manual-0080.ppm", row.a);
                TEST(!faded.empty() && !matches(row.a, faded, rgba(faded), 4 * row.a.w, Pixels::RGBA));
            }
        }
        std::printf("%s %s\n", std::string(row.name).c_str(), hash);
        if (i == 1)
            ++actions;
        s.trainer.commit(s.number, s.frame);
        TEST(s.imageLimit() == 80 && !s.trainerReady(15001));
        TEST(!s.trainer.parse(cmd, s.number + 2, s.frame + 2, s.command));
        ++s.number;
        ++s.frame;
        TEST(!s.testImageReady(15001) && !s.trainerReady(15001));
        ++s.number;
        ++s.frame;
        TEST(s.testImageReady(15001) == s.trainer.done());
    }
    TEST(actions == 11 && s.trainer.stage() == "TRAINER_DONE" && !s.trainerReady(15001));
    TEST(!s.testImageReady(20000));
    std::puts("PASS ordered protocol, 11 actions, two-frame gates, invalid request, signature, late and "
              "repeated denial");
    std::puts("NOTE image 80 is faded; a fresh readable PAUSE title is required");
}
