#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

namespace ac6 {
inline bool isMeasured(std::string_view name){
    // Only the graphics pass seen in the local AC6 trace. Pipeline creation
    // alone does not establish a particle draw, let alone its emitter ID.
    if(name=="PS_VFX_SparkSingleTextureGlowLP.ppo.pdb") return true;
    for(auto prefix:{"GXSimple_BlendUI","GXScreenSpaceCascadedShadow","GXScreenSpaceShadow",
                     "GXRend_CompositeShadowMask","GXVolumetricFog_","GXFogVolume",
                     "MotionBlur","ToneMap_BrightPassTemporal","LensSimu2_ScaledTemporal"})
        if(name.starts_with(prefix)) return true;
    return false;
}
// Read only the debug-name chunk at pipeline creation. No shader dumps or
// per-draw descriptor walks. Empty results include stripped and invalid data.
inline std::string_view shaderLabel(const void* data,size_t size){
    auto p=static_cast<const unsigned char*>(data);
    if(!p || size<32 || std::memcmp(p,"DXBC",4)) return {};
    auto u32=[&](size_t at){
        std::uint32_t value;
        std::memcpy(&value,p+at,4);
        return size_t(value);
    };
    size_t length=u32(24), n=u32(28);
    if(length>size || length<32 || n>128 || n>(length-32)/4) return {};
    for(size_t i=0;i<n;++i){
        size_t start=u32(32+i*4);
        if(start<32+n*4 || start>length-12 || std::memcmp(p+start,"ILDN",4)) continue;
        size_t bytes=u32(start+4);
        if(bytes<4 || bytes>length-start-8) return {};
        size_t chars=p[start+10]+256u*p[start+11];
        if(!chars || chars>bytes-4 || chars>1024) return {};
        std::string_view name(reinterpret_cast<const char*>(p+start+12),chars);
        auto last=name.find_last_of("/\\");
        if(last!=name.npos) name.remove_prefix(last+1);
        if(name.size()>160) return {};
        for(unsigned char c:name) if(c<32 || c>126) return {};
        return name;
    }
    return {};
}
} // namespace ac6
