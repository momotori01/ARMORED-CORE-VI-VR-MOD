#pragma once
// Include from the scripted OpenXR runtime only. Inspect its WARP swapchain
// after xrEndFrame, never an image released to a real compositor.
#include "cinema_cases.hpp"
namespace {
unsigned verifyCinemaImage(ID3D12CommandQueue* queue,int step,int index,const ac6::CinemaMask& mask,bool cinema){
    using Microsoft::WRL::ComPtr;
    auto texture=eyes[index].image.Get();
    auto desc=texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 bytes=0;
    device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC buffer{};
    buffer.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    buffer.Width=bytes;
    buffer.Height=buffer.DepthOrArraySize=buffer.MipLevels=buffer.SampleDesc.Count=1;
    buffer.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> target;
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    CHECK(SUCCEEDED(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&buffer,
          D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&target))));
    CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc))));
    CHECK(SUCCEEDED(device->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list))));
    D3D12_RESOURCE_BARRIER b{};
    b.Transition={texture,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1,&b);
    D3D12_TEXTURE_COPY_LOCATION from{},to{};
    from.pResource=texture;from.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource=target.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint=footprint;
    list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
    std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
    list->ResourceBarrier(1,&b);
    CHECK(SUCCEEDED(list->Close()));
    ID3D12CommandList* lists[]={list.Get()};
    queue->ExecuteCommandLists(1,lists);
    CHECK(SUCCEEDED(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence))));
    CHECK(SUCCEEDED(queue->Signal(fence.Get(),1)) && SUCCEEDED(fence->SetEventOnCompletion(1,nullptr)));
    unsigned char* data=nullptr;
    CHECK(SUCCEEDED(target->Map(0,nullptr,reinterpret_cast<void**>(&data))));
    const auto w=unsigned(desc.Width),h=desc.Height;
    unsigned wrong=0,visible=0,interior=0;
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
        auto p=data+footprint.Offset+y*footprint.Footprint.RowPitch+x*4;
        bool world=p[0]||p[1]||p[2];
        bool inside=mask.contains((x+.5f)/w,(y+.5f)/h);
        wrong+=inside!=world;
        visible+=world;
        // The input is an XY ramp with a fixed blue channel. An unmasked
        // ramp alone does not prove the cockpit was restored.
        interior+=!inside && world && (p[2]<124 || p[2]>132);
    }
    target->Unmap(0,nullptr);
    std::cout<<"cinema k="<<step<<" eye="<<index<<" mode="<<cinema<<" pixels="<<w*h
             <<" visible="<<visible<<(cinema?" mismatch=":" cabin=")<<(cinema?wrong:interior)<<"\n";
    if(cinema)CHECK(wrong<5 && visible>w*h/10 && visible<w*h*8/10);
    else CHECK(interior>w*h/20);
    return visible;
}

int cinemaTransitions(ac6::Display& xr,const ervr::Dx12Frame& f){
    CHECK(cinemaCases());
    ac6::Seat seat;
    int before=projections,holes=empty;
    unsigned neutral[2]{};
    std::fill(xr.simulatedKeys+1,xr.simulatedKeys+11,false);
    xr.simulatedKeys[0]=true;
    headX=headYaw=stickY=0;
    framePeriod=11111111;periodsElapsed=1;
    for(int k=0;k<14;k++){
        // The toggle set after the left copy at 0 and 7 must not affect
        // the already started pair. The second one arrives on no-render.
        if(k!=1 && k!=8)xr.simulatedKeys[8]=k==10 || k==12;
        xr.simulatedKeys[7]=k==0 || k==13;
        if(k==0 || k==3)pending=predicted+framePeriod;
        // Manual reset in cinema is a single edge, including across a lean.
        // A second edge on a suppressed exit must not replay in the cockpit.
        xr.simulatedKeys[1]=k==1 || k==2 || k==8 || k==9;
        if(k==2){headX=.08f;headZ=-.22f;}
        if(k==3){headX=.31f;headZ=0;headYaw=.2f;tracked=false;}
        if(k==8)render=false;
        if(k==11){
            eventState=XR_SESSION_STATE_STOPPING;
            CHECK(!xr.start(1) && !running && !frame && !xr.pad());
            eventState=XR_SESSION_STATE_READY;
            headX=.45f;headYaw=-.1f;
        }
        bool gap=false;
        auto t=xr.start(16.f/9,&gap);
        bool cinema=(k>=1 && k<=7) || k==10 || k==11;
        CHECK(xr.cinemaActive()==cinema);
        if(k==3 || k==8){
            CHECK(!t && !frame && gap==(k==3));tracked=render=true;continue;
        }
        CHECK(t && !gap && t->cinema==cinema && t->filterBob==(!cinema && k!=13));
        CHECK(t->recenter==(k==0 || k==1 || k==4 || k==11));
        if(t->recenter){anchorX=headX;anchorYaw=headYaw;seat.recenter();}
        ac6::Camera base{{0,0,-1},{0,1,0},{1,0,0},{131072,30,-131072}};
        if(k>=4)base={{-1,0,0},{0,1,0},{0,0,-1},{23,2,-31}};
        auto p=seat.locate(t->time,base,t->eyes,t->aspect);CHECK(p);
        p->gameBase=base;p->gameFov=k==6?0.f:(k>=10?.86f:1.f);p->gameAspect=t->aspect;
        auto mask=ac6::projectCinema(*p,base,p->gameFov,t->aspect);
        if(k==6){
            CHECK(!mask);
            bool left=xr.copy(f,*p,0);
            bool right=left && xr.copy(f,*p,1);
            bool sent=xr.finish(&*p);
            std::cout<<"invalid cinema mask left="<<left<<" right="<<right<<" sent="<<sent<<"\n";
            CHECK(!left && !right && !sent && !frame);continue;
        }
        CHECK(mask && p->sampledTogether(t->time));
        const float x=(p->eye[0].cabin.position.x+p->eye[1].cabin.position.x)*.5f;
        CHECK(std::abs(x-(k==2?.08f:0.f))<.00001f);
        CHECK(xr.copy(f,*p,0));
        if(k==0 || k==7)xr.simulatedKeys[8]=true;
        CHECK(!xr.start(1) && xr.cinemaActive()==cinema);
        badRightImage=k==5;
        const bool right=k!=7 && k!=12 && xr.copy(f,*p,1);
        badRightImage=false;
        CHECK(right==(k!=5 && k!=7 && k!=12));
        CHECK(xr.finish(&*p)==right && !xr.failed() && !frame);
        CHECK(!eyes[0].state && !eyes[1].state);
        if(right)for(int e=0;e<2;e++){
            unsigned count=verifyCinemaImage(f.queue,k,e,mask->eye[e],cinema);
            if(k==1)neutral[e]=count;
            if(k==2)CHECK(count>neutral[e]*11/10);
            if(k==4)CHECK(count==neutral[e]);
        }
    }
    CHECK(empty-holes==6 && projections-before==8 && !xr.cinemaActive());
    std::cout<<"PASS cinema transitions 8 stereo pairs, 6 empty, no mixed eyes\n";
    return empty-holes;
}
}
