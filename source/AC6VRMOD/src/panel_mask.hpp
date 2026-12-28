#pragma once
#include "ac6_blit.h"
#include "hud_stage.hpp"
#include <array>

namespace ac6 {
// Erase the transferred pixels only in the private XR quad, after alpha
// recovery. This never writes to AC6's HUD or the desktop mirror.
struct PanelMask {
    // The fixture-only objective never owns any live HUD pixels.
    static constexpr std::array<D3D12_RECT,7> source{{
        {115,846,489,885},{121,888,482,904},{742,890,1179,908},{654,910,1268,938},
        {115,917,486,1003},{1498,907,1806,1016},{1292,904,1463,932}
    }};
    std::array<D3D12_RECT,source.size()> boxes{};
    void prepare(UINT w,UINT h){
        if(const auto s=HudStage::of(w,h);s.left>0 || s.top>0){
            // Another shape than 16:9: on the stage, a pixel more all round.
            const UINT sw=UINT(s.width+.5f),sh=UINT(s.height+.5f);
            prepare(sw,sh);
            for(auto& r:boxes){
                r.left=LONG(r.left+s.left)-1;r.right=LONG(r.right+s.left)+2;
                r.top=LONG(r.top+s.top)-1;r.bottom=LONG(r.bottom+s.top)+2;
            }
            return;
        }
        for(size_t k=0;k<source.size();++k){
            auto r=source[k];
            // Same four native gauge rows as cockpit.cpp, including AP text.
            const UINT grid=(k<4 && w==1920 && h==1080)?1920u:1916u;
            boxes[k]={LONG(r.left*w/grid),LONG(r.top*h/1080),
                      LONG((r.right*w+grid-1)/grid),LONG((r.bottom*h+1079)/1080)};
        }
    }
    void bind(ervr::BlitParams& bp){
        bp.context=this;
        bp.overlay=[](void* ctx,ID3D12GraphicsCommandList* list,D3D12_CPU_DESCRIPTOR_HANDLE target,int){
            const auto& regions=static_cast<PanelMask*>(ctx)->boxes;
            constexpr float clear[4]{};
            list->ClearRenderTargetView(target,clear,UINT(regions.size()),regions.data());
        };
    }
};
} // namespace ac6
