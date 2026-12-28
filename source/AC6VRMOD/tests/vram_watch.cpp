// The watch over the graphics memory: when it speaks, when it leaves the mark for the launcher, and a real card if there is one.
#include "vram_watch.hpp"
#include "hd_cache.hpp"
#include <cstdlib>
#include <vector>
using namespace ac6::vram;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "vram_watch: line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
constexpr uint64_t MB = 1ull << 20;
int main() {
    using Say = Judge::Say;
    {   // once per second
        Judge j; int n = 0;
        for (uint64_t t = 0; t < 10000; t += 11) n += j.due(t);
        CHECK(n == 10);
    }
    {   // the way up is told in steps of 256 MB, the way down is not
        Judge j; int n = 0;
        for (uint64_t k = 0; k <= 40; ++k) n += j.look(k * 1000, {k * 100 * MB, 16000 * MB}) == Say::peak;
        CHECK(n == 13);
        for (uint64_t k = 40; k--;) CHECK(j.look((90 - k) * 1000, {k * 100 * MB, 16000 * MB}) == Say::nothing);
    }
    {   // full for ten seconds in a row, told once; nine seconds are a loading screen
        Judge j; (void)j.look(0, {7000 * MB, 8000 * MB}); int n = 0;
        for (uint64_t t = 1; t <= 10; ++t) n += j.look(t * 1000, {7700 * MB, 8000 * MB}) == Say::ranShort;
        CHECK(n == 0);
        CHECK(j.look(11000, {7000 * MB, 8000 * MB}) == Say::nothing);
        for (uint64_t t = 12; t <= 21; ++t) n += j.look(t * 1000, {7700 * MB, 8000 * MB}) == Say::ranShort;
        CHECK(n == 0);
        CHECK(j.look(22000, {7700 * MB, 8000 * MB}) == Say::ranShort);
        for (uint64_t t = 23; t <= 90; ++t) n += j.look(t * 1000, {7990 * MB, 8000 * MB}) == Say::ranShort;
        CHECK(n == 0);
    }
    {   // the share shrinks because another program takes the memory
        Judge j; (void)j.look(0, {5000 * MB, 15000 * MB}); bool ran = false;
        for (uint64_t t = 1; t <= 11; ++t) ran |= j.look(t * 1000, {5000 * MB, 5100 * MB}) == Say::ranShort;
        CHECK(ran);
    }
    CHECK(Judge{}.look(0, {5000 * MB, 0}) == Say::nothing);   // unknown
    {   // the mark, only for the pictures made on this PC
        const auto run = std::filesystem::temp_directory_path() / (L"ac6vr-vram-" + std::to_wstring(GetCurrentProcessId()));
        std::filesystem::create_directories(run / L"hdtex");
        // A complete BC1 cache, its highest original level, then several
        // broken inputs. A matching sample alone may never select a texture.
        using namespace ac6::finer;
        const auto file=run/L"hdtex"/L"frame.ac6hd";
        for(uint32_t format:{71u,98u,99u}){
            Level l{format,256,256,9,0,0};
            for(unsigned i=0;i<=l.mips;i++)l.bytes+=l.rowBytes(i)*l.rows(i);
            CHECK(l.valid());
            std::vector<unsigned char> bc(l.bytes,51),orig(l.oldTop(),29),out;
            std::memcpy(bc.data()+4*l.oldTop(),orig.data(),orig.size());
            l.sample=signature(orig.data(),orig.size());
            auto save=[&](uint32_t version,uint32_t width,uint32_t size){
                std::ofstream f(file,std::ios::binary);
                uint32_t words[8]{1,format,width,l.height,l.mips,uint32_t(l.sample),uint32_t(l.sample>>32),l.bytes};
                f.write(version==3?"AC6VRHD3":"AC6VRHD2",8);
                f.write(reinterpret_cast<const char*>(words),sizeof words);
                f.write(reinterpret_cast<const char*>(bc.data()),size);
            };
            Index idx;
            save(2,256,l.bytes);CHECK(!idx.add(file));
            save(3,255,l.bytes);CHECK(!idx.add(file));
            save(3,256,l.bytes-1);CHECK(!idx.add(file));
            save(3,256,l.bytes);CHECK(idx.add(file) && idx.entries.size()==1);
            CHECK(idx.load(orig.data(),l,out) && out==bc);
            orig[23]^=1;
            CHECK(signature(orig.data(),orig.size())==l.sample && !idx.load(orig.data(),l,out));
            orig[23]^=1;
            const auto twin=run/L"hdtex"/L"other.ac6hd";
            std::filesystem::copy_file(file,twin,std::filesystem::copy_options::overwrite_existing);
            CHECK(idx.add(twin));
            CHECK(idx.load(orig.data(),l,out) && out==bc);   // identical copies
            bc.back()^=1;save(3,256,l.bytes);                 // distant mip
            CHECK(!idx.load(orig.data(),l,out) && out.empty());
            bc.back()^=1;bc.front()^=1;save(3,256,l.bytes);  // new mip
            CHECK(!idx.load(orig.data(),l,out) && out.empty());
            bc[4*l.oldTop()+23]^=1;save(3,256,l.bytes);       // short signature collision
            CHECK(idx.load(orig.data(),l,out) && out.front()==51);
            save(3,256,1);CHECK(!idx.load(orig.data(),l,out) && out.empty());
            Level bad=l;bad.mips=100;CHECK(!bad.valid());
            bad=l;bad.width=4096;CHECK(!bad.valid());
            bad=l;bad.format=0;CHECK(!bad.valid());
        }
        const auto note = run / L"hdtex" / L"short.txt";
        const auto profile = [&](const char* pack) { std::ofstream(run / L"offline-hd.me3") << "profileVersion = \"v1\"\n\n# AC6VRHD3 path = 'hdtex/" << pack << "'\n"; };
        CHECK(!mark(run, {7 * MB, 8 * MB}) && !std::filesystem::exists(note));
        profile("test-steps");
        CHECK(!mark(run, {7 * MB, 8 * MB}) && !std::filesystem::exists(note));
        profile("mod");
        CHECK(mark(run, {7 * MB, 8 * MB}) && std::filesystem::file_size(note) > 10);
        std::filesystem::remove_all(run / L"hdtex");
        CHECK(!mark(run, {7 * MB, 8 * MB}));                  // no folder: no mark, no exception
        std::filesystem::remove_all(run);
    }
    {   // a real card
        Microsoft::WRL::ComPtr<IDXGIFactory4> f; Microsoft::WRL::ComPtr<IDXGIAdapter1> a; DXGI_ADAPTER_DESC1 d{};
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f))) && SUCCEEDED(f->EnumAdapters1(0, &a)) && SUCCEEDED(a->GetDesc1(&d))) {
            const auto r = read(card(d.AdapterLuid).Get());
            std::printf("card: %llu of %llu MB\n", static_cast<unsigned long long>(r.used >> 20), static_cast<unsigned long long>(r.share >> 20));
            CHECK((d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) || r.share > 0);
            Watch w; int asked = 0, lines = 0;                    // the whole way, as the add-on calls it
            for (uint64_t t = 0; t < 3000; t += 11) w.frame(t, [&] { ++asked; return d.AdapterLuid; }, L"nowhere\\addons\\", [&](const char*) { ++lines; });
            CHECK(asked == 1 && lines <= 1);
        }
        CHECK(!card(LUID{0x7fffffff, 0x7fffffff}));
        CHECK(!read(nullptr).share);
    }
    std::puts("vram_watch ok");
}
