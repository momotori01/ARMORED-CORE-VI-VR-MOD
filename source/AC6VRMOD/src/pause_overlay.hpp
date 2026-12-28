#pragma once
// Text and small pictures over the HUD panel, after everything else in it: what the pause menu's own rows of
// this MOD are drawn with (pause_button_layer.hpp, pause_settings_layer.hpp).
// The panel is premultiplied linear colour with alpha, in the frame's own size.
#include "ac6_blit.h"
#include "hud_stage.hpp"
#include <Windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>

namespace ac6::report {
// In the 1920x1080 of the menu.
struct Box { float x, y, w, h; };
struct Rgba { uint8_t r, g, b, a; };  // straight alpha, sRGB
// Text as coverage, 0..255. GDI into memory, no window.
struct Ink {
    int width{}, height{};
    std::vector<uint8_t> data;
    // `x` = left edge of the text, or its right edge when `right`; `mid` = middle of the line.
    struct Line { std::wstring_view text; int x, mid, size, weight; bool right{}; };
    [[nodiscard]] bool render(int w, int h, bool japanese, std::initializer_list<Line> lines) {
        constexpr int scale = 3;
        width = w;
        height = h;
        data.assign(size_t(w) * h, 0);
        HDC dc = CreateCompatibleDC(nullptr);
        if (!dc) return false;
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w * scale, -h * scale, 1, 32, BI_RGB};
        void* bits = nullptr;
        const auto bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        const auto old = bmp ? SelectObject(dc, bmp) : nullptr;
        bool ok = old && bits && PatBlt(dc, 0, 0, w * scale, h * scale, BLACKNESS) && SetTextColor(dc, RGB(255, 255, 255)) != CLR_INVALID &&
                  SetBkMode(dc, TRANSPARENT);
        for (const auto& l : lines) {
            if (!ok) break;
            const auto font = CreateFontW(-l.size * scale, 0, 0, 0, l.weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS,
                                          CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, japanese ? L"Yu Gothic UI" : L"Segoe UI");
            const auto prior = SelectObject(dc, font);
            SIZE dim{};
            ok = GetTextExtentPoint32W(dc, l.text.data(), int(l.text.size()), &dim) && dim.cx > 0;
            const int left = l.right ? l.x * scale - dim.cx : l.x * scale;
            ok = ok && left >= 0 && left + dim.cx <= (w - 8) * scale + (l.right ? 8 * scale : 0) &&
                 TextOutW(dc, left, l.mid * scale - dim.cy / 2, l.text.data(), int(l.text.size()));
            SelectObject(dc, prior);
            DeleteObject(font);
        }
        ok = ok && GdiFlush();
        for (int y = 0; ok && y < h; ++y)
            for (int x = 0; x < w; ++x) {
                unsigned sum = 0;
                for (int j = 0; j < scale; ++j)
                    for (int k = 0; k < scale; ++k) sum += static_cast<const uint8_t*>(bits)[((y * scale + j) * w * scale + x * scale + k) * 4 + 1];
                data[size_t(y) * w + x] = uint8_t(sum / (scale * scale));
            }
        if (old) SelectObject(dc, old);
        if (bmp) DeleteObject(bmp);
        DeleteDC(dc);
        return ok;
    }
};
// `text` over a bar of colour `bg` with alpha `back`.
[[nodiscard]] inline Rgba over(Rgba bg, unsigned text, Rgba fg = {226, 243, 247, 255}) {
    const auto mix = [&](unsigned a, unsigned b) { return uint8_t((a * (255 - text) + b * text) / 255); };
    return {mix(bg.r, fg.r), mix(bg.g, fg.g), mix(bg.b, fg.b), uint8_t(bg.a + (255 - bg.a) * text / 255)};
}

// One picture of a fixed size, copied to the GPU in the blitter's own ring of three.
class Overlay {
    template <class T> using Ptr = Microsoft::WRL::ComPtr<T>;
    static constexpr UINT slots = 3;
    Ptr<ID3D12RootSignature> root;
    Ptr<ID3D12PipelineState> pipeline;
    Ptr<ID3D12Resource> buffer;
    ID3D12Device* device{};
    DXGI_FORMAT format{};
    Box box{};
    UINT bytes{}, stride{};
    const std::vector<Rgba>* art{};
    decltype(ervr::BlitParams::overlay) before{};
    void* context{};
    float width{}, height{};
    bool broken{};
    static constexpr char shader[] = R"(
ByteAddressBuffer rgba : register(t0);
cbuffer Place : register(b0) { float4 box; int2 size; };
struct V { float4 pos:SV_POSITION; float2 at:TEXCOORD0; };
V vs(uint i:SV_VertexID) {
    float2 v=float2(i==1 || i==2 || i==4,i==2 || i==4 || i==5);
    V o;
    o.pos=float4((box.xy+v*box.zw)*float2(2,-2)+float2(-1,1),0,1);
    o.at=v*size;
    return o;
}
float4 one(int2 p) {
    p=clamp(p,0,size-1);
    uint c=rgba.Load(4*(p.y*size.x+p.x));
    float4 f=float4(c&255,(c>>8)&255,(c>>16)&255,c>>24)/255.;
    return float4(lerp(f.rgb/12.92,pow((f.rgb+.055)/1.055,2.4),step(.04045,f.rgb))*f.a,f.a);
}
float4 ps(V i):SV_TARGET {
    float2 p=i.at-.5;
    int2 c=int2(floor(p));
    float2 f=p-c;
    return lerp(lerp(one(c),one(c+int2(1,0)),f.x),lerp(one(c+int2(0,1)),one(c+int2(1,1)),f.x),f.y);
}
)";
    bool prepare(ID3D12Device* dev, DXGI_FORMAT fmt, const Box& at) {
        if (pipeline) return device == dev && format == fmt && box.w == at.w && box.h == at.h;
        if (broken) return false;
        broken = true;
        device = dev;
        format = fmt;
        bytes = UINT(at.w) * UINT(at.h) * 4;
        stride = (bytes + 255u) & ~255u;
        D3D12_ROOT_PARAMETER param[2]{};
        param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
        param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        param[1].Constants.Num32BitValues = 6;
        D3D12_ROOT_SIGNATURE_DESC desc{2, param};
        Ptr<ID3DBlob> sig, vs, ps;
        if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &sig, nullptr)) ||
            FAILED(dev->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root))) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vs, nullptr)) ||
            FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &ps, nullptr))) return false;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC r{};
        r.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        r.Width = UINT64(stride) * slots;
        r.Height = r.DepthOrArraySize = r.MipLevels = 1;
        r.SampleDesc.Count = 1;
        r.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        if (FAILED(dev->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &r, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&buffer)))) return false;
        D3D12_GRAPHICS_PIPELINE_STATE_DESC p{};
        p.pRootSignature = root.Get();
        p.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
        p.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
        p.NumRenderTargets = 1;
        p.RTVFormats[0] = fmt;
        p.SampleDesc.Count = 1;
        p.SampleMask = UINT_MAX;
        p.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        p.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        p.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        p.RasterizerState.DepthClipEnable = TRUE;
        auto& b = p.BlendState.RenderTarget[0];
        b.BlendEnable = TRUE;
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        broken = FAILED(dev->CreateGraphicsPipelineState(&p, IID_PPV_ARGS(&pipeline)));
        return !broken;
    }
    void draw(ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
        void* to = nullptr;
        const D3D12_RANGE none{};
        if (slot < 0 || slot >= int(slots) || art->size() * 4 != bytes || FAILED(buffer->Map(0, &none, &to))) return;
        // The blitter has waited for this slot of its ring already.
        const SIZE_T offset = SIZE_T(slot) * stride;
        std::memcpy(static_cast<char*>(to) + offset, art->data(), bytes);
        const D3D12_RANGE written{offset, offset + bytes};
        buffer->Unmap(0, &written);
        const D3D12_VIEWPORT view{0, 0, width, height, 0, 1};
        const D3D12_RECT all{0, 0, LONG(width), LONG(height)};
        struct { float box[4]; int size[2]; } place{{box.x / 1920, box.y / 1080, box.w / 1920, box.h / 1080}, {int(box.w), int(box.h)}};
        if (const auto s = HudStage::of(uint32_t(width), uint32_t(height)); s.left > 0 || s.top > 0)
            for (int i : {0, 1}) {
                const float all_ = i ? height : width, of = i ? s.height : s.width;
                place.box[i] = ((i ? s.top : s.left) + place.box[i] * of) / all_;
                place.box[i + 2] *= of / all_;
            }
        list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        list->RSSetViewports(1, &view);
        list->RSSetScissorRects(1, &all);
        list->SetGraphicsRootSignature(root.Get());
        list->SetPipelineState(pipeline.Get());
        list->SetGraphicsRootShaderResourceView(0, buffer->GetGPUVirtualAddress() + offset);
        list->SetGraphicsRoot32BitConstants(1, 6, &place, 0);
        list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        list->DrawInstanced(6, 1, 0, 0);
    }
public:
    // Can it draw into this copy? On a panel of any shape: the boxes are on the game's stage (hud_stage.hpp).
    [[nodiscard]] bool ready(const ervr::BlitParams& bp, ID3D12Device* dev, unsigned w, unsigned h, const Box& at) {
        if (!dev || !w || !h || !prepare(dev, bp.dstFormat, at)) return false;
        box = at;
        width = float(w);
        height = float(h);
        return true;
    }
    // After ready(). `picture` (box.w * box.h) stays with the caller until the copy is recorded.
    void bind(ervr::BlitParams& bp, const std::vector<Rgba>& picture) {
        art = &picture;
        before = bp.overlay;
        context = bp.context;
        bp.context = this;
        bp.overlay = [](void* self, ID3D12GraphicsCommandList* list, D3D12_CPU_DESCRIPTOR_HANDLE rtv, int slot) {
            auto& o = *static_cast<Overlay*>(self);
            if (o.before) o.before(o.context, list, rtv, slot);
            o.draw(list, rtv, slot);
        };
    }
    void fail() { broken = true; pipeline.Reset(); }
};
}  // namespace ac6::report
