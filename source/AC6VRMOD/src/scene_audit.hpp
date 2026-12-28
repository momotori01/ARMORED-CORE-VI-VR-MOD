#pragma once
#include "stereo.hpp"
#include <array>
#include <cmath>

// AC TEST only. Audit the reflected scene CBV while its mapped copy is local.
// Retain only the six reflected matrices for the optional AC TEST CPU trace.
namespace ac6::sceneaudit {
using Matrix=std::array<float,16>;
struct Prefix {
    std::array<float,12> view;
    Matrix inverseViewProjection,inverseProjection;
};
static_assert(sizeof(Prefix)==176);
struct Constants {
    Prefix prefix;
    Matrix projection,inverseView,viewProjection;
};
static_assert(sizeof(Constants)==92*sizeof(float));
enum Stage:unsigned { missing, snapshot, declaration, range, mapping, sampled };
struct Report {
    unsigned stage{},extended{},finite{},perspective{},affine{},lens{},compatible{};
    unsigned rigid{},viewInverse{},rotationOnly{},projectionInverse{},vpInverse{};
    unsigned orientation{}; // bit 1 direct, bit 2 transposed
    Camera pose{};
    double basis[2]{},translation[2]{};
    int clipSign{};
    float focalY{};
    Constants constants{};
};
template<class Matrices,class Diagnostic>
inline void inspect(Report& report,const Matrices& data,const Diagnostic& d,const Prefix* prefix){
    report.stage=sampled;
    report.finite=d.finiteMask;report.perspective=d.perspectiveMask;
    report.affine=d.affineMask;report.lens=d.lensMask;
    report.compatible=d.lensMask & d.affineMask & d.perspectiveMask;
    if(d.finiteMask!=7)return;
    if(prefix){
        for(auto x:prefix->view)if(!std::isfinite(x) || std::abs(x)>1.e7f)return;
        for(auto m:{&prefix->inverseViewProjection,&prefix->inverseProjection})
            for(auto x:*m)if(!std::isfinite(x) || std::abs(x)>1.e7f)return;
    }
    for(unsigned t=0;t<2;++t){
        const auto bit=1u<<t;
        report.basis[t]=d.basisError[t];report.translation[t]=d.translationError[t];
        if(!(d.affineMask & bit))continue;
        const auto at=[&](const Matrix& m,int i,int j){return double(m[t?4*i+j:4*j+i]);};
        auto axis=[&](int i){return Vec{float(at(data.inverseView,i,0)),
                                       float(at(data.inverseView,i,1)),float(at(data.inverseView,i,2))};};
        Camera inv{axis(0),axis(1),axis(2),axis(3)};
        if(!inv.usable() || dot(inv.position,inv.position)>1.e12f)continue;
        report.rigid|=bit;
        if((report.affine & bit) && (report.perspective & bit)){
            report.orientation|=bit;
            report.pose=inv;
            report.focalY=float(at(data.projection,1,1));
            report.clipSign=at(data.projection,2,3)>0?1:-1;
        }
        if(!prefix)continue;
        auto reciprocal=[&](const Matrix& x,const Matrix& y){
            for(int i=0;i<4;++i)for(int j=0;j<4;++j){
                double xy=0,yx=0;
                for(int k=0;k<4;++k){
                    xy+=at(x,i,k)*at(y,k,j);
                    yx+=at(y,i,k)*at(x,k,j);
                }
                if(std::abs(xy-(i==j))>.002 || std::abs(yx-(i==j))>.002)return false;
            }
            return true;
        };
        // FC_MatrixView is declared as three packed columns of four floats.
        // Its storage is fixed by the reflection, independent of VP layout.
        Matrix view{};
        for(int i=0;i<4;++i)for(int j=0;j<3;++j)
            view[t?4*i+j:4*j+i]=prefix->view[4*j+i];
        view[15]=1.f;
        if(reciprocal(data.inverseView,view))report.viewInverse|=bit;
        auto invRotation=data.inverseView;
        for(int j=0;j<3;++j)invRotation[t?12+j:4*j+3]=0;
        if(reciprocal(invRotation,view))report.rotationOnly|=bit;
        if(reciprocal(data.projection,prefix->inverseProjection))report.projectionInverse|=bit;
        if(reciprocal(data.viewProjection,prefix->inverseViewProjection))report.vpInverse|=bit;
    }
    if(report.orientation==3){
        report.orientation=0;report.pose={};report.focalY=0;report.clipSign=0;
    }
    if(prefix && report.extended==2 && report.orientation)
        report.constants={*prefix,data.projection,data.inverseView,data.viewProjection};
}
} // namespace ac6::sceneaudit
