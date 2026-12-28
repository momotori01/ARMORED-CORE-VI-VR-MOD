#pragma once
// What falling sparks land on: the highest surface of the cabin under the
// panels, in 2 cm cells of the seat frame. Made once from the cabin's own mesh.
#include <algorithm>
#include <array>
#include <cmath>
#include <span>

namespace ac6 {
class SparkFloor {
public:
    static constexpr int columns=70,rows=80;
    static constexpr float cell=.02f,left=-.70f,back=-.60f,none=-9,top=1;
    // Nothing is under the outer cells: a grain that gets there has left the cabin.
    float at(float x,float z) const noexcept {
        const int i=int(std::floor((x-left)/cell)),j=int(std::floor((z-back)/cell));
        return i<0 || j<0 || i>=columns || j>=rows?none:height[std::size_t(j*columns+i)];
    }
    bool ready() const noexcept {return made;}
    template<class Vertex> void make(std::span<const Vertex> mesh) noexcept {
        height.fill(none);
        for(std::size_t i=0;i+2<mesh.size();i+=3){
            const auto &a=mesh[i].pos,&b=mesh[i+1].pos,&c=mesh[i+2].pos;
            if(std::max({a.y,b.y,c.y})>=top) continue;
            put(a.x,a.y,a.z);put(b.x,b.y,b.z);put(c.x,c.y,c.z);
            const float area=(b.x-a.x)*(c.z-a.z)-(c.x-a.x)*(b.z-a.z);
            if(std::abs(area)<1e-9f) continue;
            const auto lane=[](float v,float from,int n){return std::clamp(int(std::floor((v-from)/cell)),0,n-1);};
            const int x0=lane(std::min({a.x,b.x,c.x}),left,columns),x1=lane(std::max({a.x,b.x,c.x}),left,columns);
            const int z0=lane(std::min({a.z,b.z,c.z}),back,rows),z1=lane(std::max({a.z,b.z,c.z}),back,rows);
            for(int z=z0;z<=z1;++z) for(int x=x0;x<=x1;++x){
                const float px=left+(float(x)+.5f)*cell,pz=back+(float(z)+.5f)*cell;
                const float u=((px-a.x)*(c.z-a.z)-(c.x-a.x)*(pz-a.z))/area,v=((b.x-a.x)*(pz-a.z)-(px-a.x)*(b.z-a.z))/area;
                if(u>=0 && v>=0 && u+v<=1) put(px,a.y+u*(b.y-a.y)+v*(c.y-a.y),pz);
            }
        }
        // The pilot sits here.
        for(float z=-.34f;z<.34f;z+=cell) for(float x=-.19f;x<.2f;x+=cell) put(x,.43f,z);
        made=true;
    }
private:
    std::array<float,columns*rows> height{};
    bool made{};
    void put(float x,float y,float z) noexcept {
        const int i=int(std::floor((x-left)/cell)),j=int(std::floor((z-back)/cell));
        if(i<0 || j<0 || i>=columns || j>=rows) return;
        auto& h=height[std::size_t(j*columns+i)];
        h=std::max(h,y);
    }
};
} // namespace ac6
