// The lamp of the microphone (voice_mark.hpp) without a GPU: every state has its own words and its own picture in both
// languages, and all of it fits. With a file name: writes the pictures one under the other, raw RGBA.
#include "voice_mark.hpp"
#include <cstdio>
#include <fstream>
#include <set>

int main(int count, char** args) {
    using namespace ac6;
    using namespace ac6::voicemark;
    int bad = 0;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"voice mark line %d: %s\n",__LINE__,#x);++bad;}}while(0)
    CHECK(kBox.x >= 0 && kBox.x + kBox.w <= 1920 && kBox.y + kBox.h <= 1080);
    CHECK(Face{}.text().empty());                              // no lobby: nothing on the screen
    LobbyEar ear;
    ear.own = 1;
    CHECK(Face::of(ear, true).level == 0);                     // no bars without an open microphone
    ear.mic = Mic::Open;
    CHECK(Face::of(ear, true).level == 4);
    ear.own = 0;
    CHECK(Face::of(ear, true).level == 0);
    ear.own = .05f;
    CHECK(Face::of(ear, true).level > 0 && Face::of(ear, true).level < 4);
    ear.mic = Mic::Closed;
    CHECK(Face::of(ear, true, true).text().empty() && !Face::of(ear, true, true).deaf);
    std::set<std::wstring_view> words;
    std::vector<Rgba> all, art;
    std::set<std::vector<uint8_t>> pictures;
    for (const bool ja : {true, false})
        for (const bool deaf : {false, true}) for (const auto mic : {Mic::Muted, Mic::Missing, Mic::Soon, Mic::Open}) {
            const Face f{mic, deaf, mic == Mic::Open ? 3 : 0, ja};
            CHECK(words.insert(f.text()).second != (deaf && mic > Mic::Missing));   // muted friends: the same words for these, another picture
            Ink ink;
            CHECK(ink.render(int(kBox.w), int(kBox.h), ja, {{f.text(), f.left(), 24, 21, FW_SEMIBOLD}}));
            // The words end before the bars.
            for (int y = 0; y < ink.height; ++y)
                for (int x = ink.width - 50; mic == Mic::Open && x < ink.width; ++x) CHECK(!ink.data[size_t(y) * ink.width + x]);
            compose(f, ink, art);
            CHECK(art.size() == size_t(kBox.w) * size_t(kBox.h));
            std::vector<uint8_t> raw;
            for (const auto& p : art) raw.insert(raw.end(), {p.r, p.g, p.b, p.a});
            CHECK(pictures.insert(raw).second);
            all.insert(all.end(), art.begin(), art.end());
        }
    if (count > 1) std::ofstream(args[1], std::ios::binary).write(reinterpret_cast<const char*>(all.data()), std::streamsize(all.size() * 4));
    if (bad) return 1;
    std::puts("lamp of the microphone: four states, with and without the friends, in two languages ok");
}
