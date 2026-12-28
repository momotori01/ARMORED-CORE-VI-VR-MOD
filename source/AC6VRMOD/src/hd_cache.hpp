#pragma once
// AC6VRHD3 is a local render cache, never a game archive. All offsets and
// lengths are checked before allocating storage or handing bytes to D3D.
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>
#include <unordered_map>
#include <utility>

namespace ac6::finer {
namespace fs=std::filesystem;
struct Level {
    uint32_t format{},width{},height{},mips{};
    uint64_t sample{};
    uint32_t bytes{};
    bool same(const Level& b) const noexcept {
        return format==b.format && width==b.width && height==b.height && mips==b.mips && sample==b.sample && bytes==b.bytes;
    }
    uint32_t block() const {return format==71?8u:16u;} // BC1 or BC7
    static bool side(uint32_t v){return v>=256 && v<=2048 && !(v&(v-1));}
    uint32_t oldTop() const {return width/4*(height/4)*block();}
    uint32_t rowBytes(unsigned i) const {return std::max(1u,(width*2>>i)/4)*block();}
    uint32_t rows(unsigned i) const {return std::max(1u,(height*2>>i)/4);}
    bool valid() const {
        if(!side(width) || !side(height) || (format!=71 && format!=98 && format!=99) || !mips || mips>12 ||
           !(std::max(width,height)>>(mips-1))) return false;
        uint32_t total=0;
        for(uint32_t i=0;i<=mips;++i) total+=rowBytes(i)*rows(i);
        return total==bytes;
    }
};
struct Slice {
    Level level;
    fs::path file;
    uint64_t offset{};
};
inline uint64_t signature(const unsigned char* p,size_t length){
    uint64_t n=14695981039346656037ULL;
    if(!p || length<1024)return 0;
    for(size_t i=0;i<64;++i){
        const auto start=(length/16-1)*i/63*16;
        for(size_t j=0;j<16;++j)n=(n^p[start+j])*1099511628211ULL;
    }
    return n;
}
inline bool readLevel(std::istream& in,Level& v){
    uint32_t s[7]{};
    if(!in.read(reinterpret_cast<char*>(s),sizeof s))return false;
    v={s[0],s[1],s[2],s[3],uint64_t(s[4])|(uint64_t(s[5])<<32),s[6]};
    return v.valid();
}
struct Index {
    std::unordered_multimap<uint64_t,Slice> entries;
    bool add(const fs::path& file){
        std::ifstream in(file,std::ios::binary|std::ios::ate);
        if(!in || in.tellg()<12 || in.tellg()>512LL*1024*1024) return false;
        auto length=uint64_t(in.tellg());
        in.seekg(0);
        char magic[8]{};uint32_t count=0;
        if(!in.read(magic,8) || std::memcmp(magic,"AC6VRHD3",8)!=0 ||
           !in.read(reinterpret_cast<char*>(&count),4) || !count || count>64)return false;
        std::vector<Slice> parts;
        for(unsigned i=0;i<count;++i){
            Level v;
            if(!readLevel(in,v))return false;
            uint64_t at=uint64_t(in.tellg());
            if(at>length || v.bytes>length-at)return false;
            parts.push_back({v,file,at});
            if(!in.seekg(v.bytes,std::ios::cur))return false;
        }
        if(uint64_t(in.tellg())!=length)return false;
        for(auto& x:parts)entries.emplace(x.level.sample,std::move(x));
        return true;
    }
    // The short sample only narrows the search. Require a byte-for-byte
    // match of the game's entire first level, including the paint mask.
    bool load(const unsigned char* old,const Level& l,std::vector<unsigned char>& data) const {
        data.clear();
        if(!old || !l.valid())return false;
        // Several stock parts share their first mip but have different
        // smaller mips. A match must identify ONE complete chain, even
        // if the same chain is present under several part names.
        std::vector<unsigned char> found;
        const auto range=entries.equal_range(l.sample);
        for(auto i=range.first;i!=range.second;++i){
            const auto& slot=i->second;
            if(!slot.level.same(l))continue;
            std::ifstream in(slot.file,std::ios::binary);
            Level now;
            if(!in.seekg(std::streamoff(slot.offset-28)) || !readLevel(in,now) || !now.same(l))return false;
            std::vector<unsigned char> next(l.bytes);
            if(!in.read(reinterpret_cast<char*>(next.data()),l.bytes))return false;
            if(std::memcmp(old,next.data()+4*l.oldTop(),l.oldTop()))continue;
            if(found.empty()) found=std::move(next);
            else if(next!=found)return false;
        }
        data=std::move(found);
        return !data.empty();
    }
};
}
