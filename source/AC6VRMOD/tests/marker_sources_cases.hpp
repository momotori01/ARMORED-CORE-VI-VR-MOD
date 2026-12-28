#pragma once
#define AC6VR_MARKER_BRIDGE 1
#include "marker_sources.hpp"
#undef AC6VR_MARKER_BRIDGE
#include <atomic>
#include <thread>

namespace marker_test {
using namespace ac6;
struct Display {
    ID3D12Device* device;
    MarkerPass pass;
    bool prepareMarkers(const Pair& p,ID3D12Resource* atlas,std::span<const WorldMarker> marks){
        MarkerFrame frame;
        frame.build(p,marks);
        pass.begin(p.time);
        return pass.set(device,DXGI_FORMAT_R8G8B8A8_UNORM,p.time,frame,atlas);
    }
};
struct Packet {
    MarkerLayer layers[3]{};
    MarkerAnchor points[3]{};
    MarkerSubmission batch{};
    Packet(ID3D12Resource* atlas,XrTime time,uint64_t epoch=1,uint64_t update=0){
        MarkerStamp stamp{time,epoch,update?update:uint64_t(time)};
        layers[0]={{stamp,7,51,MarkerKind::health},{0,0,40,4},MarkerLayer::isolated};
        layers[1]={{stamp,8,73,MarkerKind::goal},{0,5,24,29},MarkerLayer::isolated};
        layers[2]={{stamp,9,51,MarkerKind::distance},{0,30,40,42},MarkerLayer::isolated};
        // Independently ordered scene stream, with two widgets for actor 51.
        points[0]={layers[1].key,{.25f,.05f,2},3};
        points[1]={layers[2].key,{-.15f,.03f,1},3};
        points[2]={layers[0].key,{-.15f,.09f,1},3};
        batch={sizeof(MarkerSubmission),3,stamp,atlas,layers,points};
    }
};

inline bool rejectCases(ID3D12Device* dev,ID3D12Resource* atlas,ID3D12Resource* back){
    MarkerSources feed;
    Display display{dev};
    Pair p{};
    for(unsigned i=0;i<2;++i){
        p.eye[i].l=p.eye[i].d=-1;
        p.eye[i].r=p.eye[i].u=1;
    }
    for(unsigned i=0;i<18;++i){
        p.time=1+i;
        feed.open(p.time);
        Packet input(atlas,p.time);
        switch(i){
        case 0: input.points[2].key.target++;break;
        case 1: input.points[1].key.element++;break;
        case 2: input.points[2].key.stamp.generation++;break;
        case 3: input.points[0].key.stamp.time--;break;
        case 4: input.layers[0].key.stamp.update++;break;
        case 5: input.layers[1].proof&=~MarkerLayer::removedFromHud;break;
        case 6: input.layers[1].texels.top=3;break;
        case 7: input.layers[1].texels.right=62;break;
        case 8: input.points[1].visible=4;break;
        case 9: input.points[0].point.z=std::numeric_limits<float>::quiet_NaN();break;
        case 10: input.batch.count=MarkerFrame::maxTargets+1;break;
        case 11: input.points[0].key.kind=MarkerKind::distance;break;
        case 12: input.layers[1].key.element=input.layers[0].key.element;
                 input.points[0].key=input.layers[1].key;break;
        case 13: input.layers[1].key.kind=MarkerKind::health;
                 input.layers[1].key.target=51;input.points[0].key=input.layers[1].key;break;
        case 14: input.points[2]=input.points[1];break;
        case 15: input.batch.layers=nullptr;break;
        case 16: input.batch.size--;break;
        case 17: for(auto& item:input.points) item.visible=0;break;
        }
        if(feed.submit(input.batch) || feed.prepare(display,p,dev,back,nullptr,nullptr)) return false;
    }
    auto probe=[&](XrTime time,uint64_t generation,uint64_t revision,bool valid,
                   ID3D12Resource* b,ID3D12Resource* h,ID3D12Resource* w){
        Packet input(atlas,time,generation,revision);
        feed.open(p.time=time);
        return feed.submit(input.batch)==valid && !feed.prepare(display,p,dev,b,h,w);
    };
    if(!probe(20,2,5,true,atlas,nullptr,nullptr) ||
       !probe(21,2,6,true,back,atlas,nullptr) ||
       !probe(22,2,7,true,back,nullptr,atlas) ||
       !probe(23,2,7,false,back,nullptr,nullptr) ||
       !probe(24,1,100,false,back,nullptr,nullptr) ||
       !probe(25,3,1,true,back,atlas,nullptr)) return false;
    Packet packet(atlas,26,3,2);
    feed.open(26);
    std::atomic<int> accepted{};
    auto submit=[&]{if(feed.submit(packet.batch)) ++accepted;};
    std::thread other(submit);
    submit();
    other.join();
    if(accepted!=1 || feed.ticket()) return false;
    feed.open(0);feed.open(26);
    p.time=26;
    if(feed.ticket() || feed.prepare(display,p,dev,back,nullptr,nullptr)) return false;
    feed.open(27);
    if(feed.submit(packet.batch) || feed.ticket()!=27) return false;
    p.time=27;
    return !feed.prepare(display,p,dev,back,nullptr,nullptr) && !feed.ticket();
}
} // namespace marker_test
