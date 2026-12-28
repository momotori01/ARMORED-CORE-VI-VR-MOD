// Offline native and PLT01 comparison. No render device or game connection.
#include "pilot.hpp"
#include <cstdio>
#include <fstream>
using namespace ac6;
int main(int argc,char** argv){
    if(argc!=2)return 2;
    std::ofstream out(argv[1]);
    if(!out)return 2;
    out.precision(9);
    Pair pair{};
    float maxGrip=0,maxSeam=0;
    for(int frame=0;frame<=368;++frame){
        GlovePose poses[2]{};
        for(int i=0;i<2;++i){
            auto& g=poses[i];
            float s=i?1.f:-1.f;
            g.visible=frame!=5;
            if(frame==0||frame>=6){
                float a=frame*.01745329252f;
                XrVector2f axis=frame<8?XrVector2f{}:XrVector2f{std::sin(a),std::cos(a)};
                g.actuator={axis.x,axis.y,frame==6?1.f:frame==7?0.f:.5f+.5f*axis.x,0};
                g.onHandle(i,axis,frame==6||frame>=180);
            }else{
                float a=frame==2?1.05f:frame==3?-1.05f:0.f;
                g.basis={{1,0,0},{0,std::cos(a),-std::sin(a)},{0,std::sin(a),std::cos(a)},{s*.30f,.78f,.121f}};
                g.index=.15f;
                g.grip=frame==4?1.f:.15f;
            }
        }
        for(bool native:{false,true}){
            Pilot p{};
            p.nativeHands=native;
            p.update(pair,poses);
            float palette[Pilot::jointCount*12];
            p.fullPalette(palette);
            for(int i=0;i<2;++i){
                const auto& g=poses[i];
                Vec wrist{i?.586532f:-.586532f,.065954f,-.074236f};
                Vec joint=p.bone[3+5*i].at(wrist);
                if(native){
                    auto& hand=p.fingers[i*16];
                    maxSeam=std::max(maxSeam,Pilot::norm(minus(hand.at(wrist),joint)));
                    for(int k=0;k<16;++k){
                        auto& m=p.fingers[i*16+k];
                        if(!finite(m.p)||!(dot(cross(m.x,m.y),m.z)>.99f*p.size*p.size*p.size))return 3;
                    }
                    if(g.actuator[3])maxGrip=std::max(maxGrip,Pilot::norm(minus(joint,Pilot::nativeWrist(g,i))));
                }
                if(frame>=8&&frame%45!=0)continue;
                out<<frame<<' '<<native<<' '<<i<<' '<<g.index<<' '<<g.grip;
                for(float x:g.actuator)out<<' '<<x;
                for(Vec v:{g.basis.right,g.basis.up,g.basis.forward,g.basis.position,
                           Ignition::fingertip(g,i),AuxSwitches::thumbtip(g,i),joint})
                    out<<' '<<v.x<<' '<<v.y<<' '<<v.z;
                for(float x:palette)out<<' '<<x;
                out<<'\n';
            }
        }
    }
    std::printf("369 paired poses, max native joint seam %.5f mm, grip %.5f mm\n",1000*maxSeam,1000*maxGrip);
    return out.good()&&maxSeam<.00001f&&maxGrip<.00002f?0:1;
}
