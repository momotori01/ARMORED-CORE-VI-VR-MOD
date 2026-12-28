#pragma once
#include <array>
#include <cstdint>
#include <cstring>

// A stripped SM4/5 shader still declares CB dimensions in its token stream.
// Inspect just b0/b1, space0 at pipeline creation. Never retain bytecode.
namespace ac6::passes::hudtrace {
struct Declarations {
    const char* source="missing";
    std::array<unsigned,2> bytes{};
};
inline Declarations declarations(const void* code,size_t size,bool vertex){
    const auto p=static_cast<const unsigned char*>(code);
    if(!p || size<32 || size>(4u<<20) || std::memcmp(p,"DXBC",4)) return {"other"};
    auto word=[p](size_t at){
        uint32_t x;
        std::memcpy(&x,p+at,4);
        return x;
    };
    const auto n=word(28);
    if(word(24)!=size || n>128 || n>(size-32)/4) return {"invalid"};
    size_t start=0,length=0;
    for(unsigned i=0;i<n;++i){
        size_t at=word(32+4*i);
        if(at<32+4*n || at>size-8 || word(at+4)>size-at-8) return {"invalid"};
        if(!std::memcmp(p+at,"DXIL",4)) return {"dxil"};
        if(std::memcmp(p+at,"SHDR",4) && std::memcmp(p+at,"SHEX",4)) continue;
        if(start) return {"invalid"};
        start=at+8;
        length=word(at+4);
    }
    if(!start) return {"no-code"};
    if(length<8 || length%4 || length/4>65536 || word(start+4)!=length/4) return {"invalid"};
    unsigned model=word(start)&0xffff;
    if((word(start)>>16)!=unsigned(vertex) ||
       (model!=0x40 && model!=0x41 && model!=0x50 && model!=0x51)) return {"model"};
    const bool sm51=model==0x51;
    Declarations result{sm51?"sm51":"sm4-5"};
    for(size_t at=start+8,end=start+length;at<end;){
        const unsigned op=word(at),kind=op&0x7ff;
        unsigned words=(op>>24)&127;
        if(kind==53){ // CUSTOMDATA stores its full length in the following word.
            if(end-at<8 || word(at+4)<2) return {"invalid"};
            words=word(at+4);
        }
        if(!words || words>(end-at)/4) return {"invalid"};
        if(kind==89){ // DCL_CONSTANT_BUFFER, immediate register and size in float4s
            if((op&0x80fff000) || words!=(sm51?7u:4u) ||
               word(at+4)!=(sm51?0x00308e46u:0x00208e46u)) return {"operand"};
            const auto reg=word(at+(sm51?12:8));
            const auto vectors=word(at+(sm51?20:12));
            if(sm51 && word(at+16)!=reg) return {"array"};
            if(reg<2 && (!sm51 || !word(at+24))){
                if(!vectors || vectors>4096 || result.bytes[reg]) return {"invalid"};
                result.bytes[reg]=vectors*16;
            }
        }
        at+=4*words;
    }
    return result;
}
} // namespace ac6::passes::hudtrace
