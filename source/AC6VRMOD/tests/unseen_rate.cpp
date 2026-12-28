// src/unseen_rate.hpp: the seen part of the picture keeps every pixel, the rest is drawn in blocks.
#include "unseen_rate.hpp"
#include "effect_rate.hpp"
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <iostream>
#include <string>
#include <wrl/client.h>
#pragma comment(lib, "d3dcompiler.lib")
using Microsoft::WRL::ComPtr;
using namespace ac6::unseen;

static int failed;
#define CHECK(x) do { if (!(x)) { std::cout << "FAIL " << __LINE__ << ": " #x "\n"; ++failed; } } while (0)
#define HR(x) do { if (const HRESULT hr_ = (x); FAILED(hr_)) { std::cout << "FAIL " << __LINE__ << ": " #x << " " << std::hex << hr_ << "\n"; return 1; } } while (0)

// A view that takes the picture from (l,t) to (r,b), leaning by k.
static Warp part(float l, float t, float r, float b, float k = 0) { return {l, t, 1, 0, r - l, k, 0, 0, k, b - t, 0, 0}; }

static int planned() {
    const Size z{2560, 1440};
    const auto v = plan(part(.1f, .05f, .6f, .9f), z, 16, 64, D3D12_SHADING_RATE_4X4);
    CHECK(v.size() == 160 * 90);
    const auto at = [&](float x, float y) { return v[size_t(y / 16) * 160 + size_t(x / 16)]; };
    CHECK(at(256, 72) == 0 && at(900, 700) == 0 && at(1535, 1295) == 0);   // inside and its corners
    CHECK(at(256 - 60, 700) == 0 && at(1536 + 60, 700) == 0);             // the border
    CHECK(at(1536 + 90, 700) == D3D12_SHADING_RATE_2X2);
    CHECK(at(1536 + 200, 700) == D3D12_SHADING_RATE_4X4 && at(8, 700) == D3D12_SHADING_RATE_4X4 && at(2550, 1430) == D3D12_SHADING_RATE_4X4);
    // Every pixel of the view is fine, leaning ones too, whichever way round its corners go.
    for (const auto& w : {part(.2f, .1f, .7f, .8f, .05f), part(.7f, .1f, .2f, .8f), part(-.2f, -.1f, 1.3f, 1.2f)}) {
        const auto p = plan(w, z, 16, 0, D3D12_SHADING_RATE_4X4);
        int bad = 0;
        for (int i = 0; i <= 200; ++i) for (int j = 0; j <= 200; ++j) {
            const float u = float(i) / 200, t = float(j) / 200, h = w[2] + u * w[6] + t * w[10];
            const float x = (w[0] + u * w[4] + t * w[8]) / h * 2560, y = (w[1] + u * w[5] + t * w[9]) / h * 1440;
            if (x >= 0 && x < 2560 && y >= 0 && y < 1440 && p[size_t(y / 16) * 160 + size_t(x / 16)]) ++bad;
        }
        CHECK(!bad);
    }
    const auto all = [&](const Warp& w) { const auto p = plan(w, z, 16, 64, D3D12_SHADING_RATE_4X4); return std::all_of(p.begin(), p.end(), [](uint8_t x) { return !x; }); };
    CHECK(all(Warp{}));                          // no view at all
    CHECK(all(part(.5f, .5f, .5f, .5f)));        // a point
    CHECK(all(Warp{NAN, 0, 1, 0, 1, 0, 0, 0, 0, 1, 0, 0}));
    CHECK(all(part(0, 0, 1, 1)));
    CHECK(plan(part(0, 0, .3f, .3f), {1922, 1082}, 16, 48, 10).size() == 121 * 68);
    return failed;
}

static int drawn() {
    ComPtr<IDXGIFactory4> factory;
    HR(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)));
    ComPtr<ID3D12Debug> debug;
    if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)))) debug->EnableDebugLayer();
    ComPtr<ID3D12Device> d;
    ComPtr<IDXGIAdapter1> adapter;
    std::wstring name;
    for (UINT i = 0; factory->EnumAdapters1(i, &adapter) == S_OK; ++i) {
        ComPtr<ID3D12Device> one;
        D3D12_FEATURE_DATA_D3D12_OPTIONS6 o{};
        if (SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&one))) &&
            SUCCEEDED(one->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS6, &o, sizeof(o))) && o.VariableShadingRateTier >= D3D12_VARIABLE_SHADING_RATE_TIER_2) {
            DXGI_ADAPTER_DESC1 a{};
            adapter->GetDesc1(&a);
            name = a.Description;
            d = one;
            break;
        }
    }
    if (!d) { std::cout << "SKIP no device with variable rate shading\n"; return 0; }
    ComPtr<ID3D12InfoQueue> info;
    d.As(&info);
    ComPtr<ID3D12CommandQueue> q;
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    HR(d->CreateCommandQueue(&qd, IID_PPV_ARGS(&q)));
    ComPtr<ID3D12CommandAllocator> a;
    ComPtr<ID3D12GraphicsCommandList5> l;
    HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&a)));
    HR(d->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, a.Get(), nullptr, IID_PPV_ARGS(&l)));
    const char* code = "float4 vs(uint i:SV_VertexID):SV_Position{return float4(i==1?3:-1,i==2?3:-1,0,1);}"
                       "float2 ps(float4 p:SV_Position):SV_Target{return p.xy;}";
    ComPtr<ID3DBlob> vs, ps, sig, error;
    HR(D3DCompile(code, strlen(code), nullptr, nullptr, nullptr, "vs", "vs_5_1", 0, 0, &vs, &error));
    HR(D3DCompile(code, strlen(code), nullptr, nullptr, nullptr, "ps", "ps_5_1", 0, 0, &ps, &error));
    D3D12_ROOT_SIGNATURE_DESC rd{};
    HR(D3D12SerializeRootSignature(&rd, D3D_ROOT_SIGNATURE_VERSION_1, &sig, &error));
    ComPtr<ID3D12RootSignature> root;
    HR(d->CreateRootSignature(0, sig->GetBufferPointer(), sig->GetBufferSize(), IID_PPV_ARGS(&root)));
    D3D12_GRAPHICS_PIPELINE_STATE_DESC pd{};
    pd.pRootSignature = root.Get();
    pd.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    pd.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    pd.BlendState.RenderTarget[0].RenderTargetWriteMask = 15;
    pd.SampleMask = UINT_MAX;
    pd.RasterizerState = {D3D12_FILL_MODE_SOLID, D3D12_CULL_MODE_NONE};
    pd.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pd.NumRenderTargets = 1;
    pd.RTVFormats[0] = DXGI_FORMAT_R32G32_FLOAT;
    pd.SampleDesc.Count = 1;
    ComPtr<ID3D12PipelineState> pso;
    HR(d->CreateGraphicsPipelineState(&pd, IID_PPV_ARGS(&pso)));
    constexpr UINT W = 640, H = 360, P = W * 8;
    D3D12_HEAP_PROPERTIES gpu{D3D12_HEAP_TYPE_DEFAULT}, cpu{D3D12_HEAP_TYPE_READBACK};
    D3D12_RESOURCE_DESC td{D3D12_RESOURCE_DIMENSION_TEXTURE2D, 0, W, H, 1, 1, DXGI_FORMAT_R32G32_FLOAT, {1, 0}, D3D12_TEXTURE_LAYOUT_UNKNOWN, D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    D3D12_RESOURCE_DESC bd{D3D12_RESOURCE_DIMENSION_BUFFER, 0, uint64_t(P) * H, 1, 1, 1, DXGI_FORMAT_UNKNOWN, {1, 0}, D3D12_TEXTURE_LAYOUT_ROW_MAJOR, D3D12_RESOURCE_FLAG_NONE};
    ComPtr<ID3D12Resource> target, back;
    HR(d->CreateCommittedResource(&gpu, D3D12_HEAP_FLAG_NONE, &td, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&target)));
    HR(d->CreateCommittedResource(&cpu, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&back)));
    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    ComPtr<ID3D12DescriptorHeap> heap;
    HR(d->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&heap)));
    const auto rtv = heap->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(), nullptr, rtv);

    // Seen: from the picture's column 64 to 320, over its full height.
    const auto execute = [](ID3D12CommandQueue* to, UINT n, ID3D12CommandList* const* lists) { to->ExecuteCommandLists(n, lists); };
    const Warp left = part(.1f, 0, .5f, 1), right = part(.5f, 0, .9f, 1);
    CHECK(!rates.on());
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}));
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}) && rates.on());
    const D3D12_VIEWPORT whole{0, 0, W, H, 0, 1}, half{0, 0, W / 2, H / 2, 0, 1}, other{0, 0, 512, 512, 0, 1}, moved{8, 0, W, H, 0, 1};
    CHECK(rates.image(false, 1, &whole) && rates.image(true, 1, &whole) && rates.image(false, 1, &whole) != rates.image(true, 1, &whole));
    CHECK(rates.image(false, 1, &half) && rates.image(false, 1, &half) != rates.image(false, 1, &whole));
    CHECK(!rates.image(false, 1, &other) && !rates.image(false, 1, &moved) && !rates.image(false, 0, &whole));

    CHECK(std::abs(rates.fine(0) - .5f) < .001f);   // 256 of 640 columns, and two tiles of 16 on both sides

    // A recording: settled at the draw, for both lists, and not for the UI.
    {
        std::vector<std::pair<ID3D12GraphicsCommandList*, ID3D12Resource*>> set;
        const auto none = [](ID3D12GraphicsCommandList*, D3D12_SHADING_RATE, const D3D12_SHADING_RATE_COMBINER*) {};
        const auto note = [&](ID3D12GraphicsCommandList* to, ID3D12Resource* r) { set.push_back({to, r}); };
        auto* one = reinterpret_cast<ID3D12GraphicsCommandList*>(16);
        auto* two = reinterpret_cast<ID3D12GraphicsCommandList*>(32);
        Recording rec;
        rec.draw(one, two, false, none, note);
        CHECK(set.empty());
        rec.viewport(1, &whole);
        CHECK(set.empty());
        rec.draw(one, two, false, none, note);
        rec.draw(one, two, false, none, note);
        CHECK(set.size() == 2 && set[0] == std::pair(one, rates.image(false, 1, &whole)) && set[1] == std::pair(two, rates.image(true, 1, &whole)));
        rec.viewport(1, &other);
        rec.draw(one, two, false, none, note);
        CHECK(set.size() == 4 && !set[2].second && !set[3].second);
        rec.viewport(1, &whole);
        rec.draw(one, two, true, none, note);
        CHECK(set.size() == 4);
        rec.changed = true;   // another target
        rec.draw(one, nullptr, false, none, note);
        CHECK(set.size() == 5 && set[4].first == one && set[4].second);
        // Smoke after stone, and stone again: the rate changes, the image stays.
        std::vector<int> rated;
        const auto noteRate = [&](ID3D12GraphicsCommandList*, D3D12_SHADING_RATE r, const D3D12_SHADING_RATE_COMBINER* c) { rated.push_back(int(r) * 10 + int(c[1])); };
        rec.pipeline(false);
        CHECK(!rec.changed);
        rec.pipeline(true);
        rec.draw(one, two, false, noteRate, note);
        rec.pipeline(true);
        rec.draw(one, two, false, noteRate, note);
        CHECK(rated == std::vector<int>(2, D3D12_SHADING_RATE_2X2 * 10 + D3D12_SHADING_RATE_COMBINER_MAX) && set.size() == 6);
        rec.pipeline(false);
        rec.draw(one, two, false, noteRate, note);
        CHECK(rated.size() == 4 && rated[2] == D3D12_SHADING_RATE_COMBINER_OVERRIDE && set.size() == 6);
    }
    int calls = 0;
    List state;
    const auto rate = [&](ID3D12GraphicsCommandList*, D3D12_SHADING_RATE r, const D3D12_SHADING_RATE_COMBINER* c) { l->RSSetShadingRate(r, c); };
    const auto image = [&](ID3D12GraphicsCommandList*, ID3D12Resource* r) { l->RSSetShadingRateImage(r); ++calls; };
    apply(state, l.Get(), nullptr, false, rate, image);
    CHECK(calls == 0);
    l->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    l->SetGraphicsRootSignature(root.Get());
    l->SetPipelineState(pso.Get());
    l->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    l->RSSetViewports(1, &whole);
    apply(state, l.Get(), rates.image(false, 1, &whole), false, rate, image);
    apply(state, l.Get(), rates.image(false, 1, &whole), false, rate, image);
    CHECK(calls == 1);
    const D3D12_RECT upper{0, 0, W, H / 2}, lower{0, H / 2, W, 272}, last{0, 272, W, H};
    l->RSSetScissorRects(1, &upper);
    l->DrawInstanced(3, 1, 0, 0);
    apply(state, l.Get(), nullptr, false, rate, image);   // the lower half without it
    CHECK(calls == 2);
    l->RSSetScissorRects(1, &lower);
    l->DrawInstanced(3, 1, 0, 0);
    apply(state, l.Get(), rates.image(false, 1, &whole), true, rate, image);   // the last rows as smoke: 2x2 where the eye looks
    apply(state, l.Get(), rates.image(false, 1, &whole), true, rate, image);
    CHECK(calls == 3 && state.effect);
    l->RSSetScissorRects(1, &last);
    l->DrawInstanced(3, 1, 0, 0);
    apply(state, l.Get(), rates.image(false, 1, &whole), false, rate, image);   // back: the image stays
    CHECK(calls == 3 && !state.effect);
    apply(state, l.Get(), nullptr, true, rate, image);   // never without the image
    CHECK(calls == 4 && !state.effect);
    D3D12_RESOURCE_BARRIER b{D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, D3D12_RESOURCE_BARRIER_FLAG_NONE, {}};
    b.Transition = {target.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    l->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{back.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}}, src{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    dst.PlacedFootprint = {0, {DXGI_FORMAT_R32G32_FLOAT, W, H, 1, P}};
    src.SubresourceIndex = 0;
    l->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    HR(l->Close());
    ID3D12CommandList* lists[]{l.Get()};
    q->ExecuteCommandLists(1, lists);
    ComPtr<ID3D12Fence> fence;
    HR(d->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)));
    HR(q->Signal(fence.Get(), 1));
    HR(fence->SetEventOnCompletion(1, nullptr));
    const float* px{};
    HR(back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<float**>(&px))));
    int wrongSeen = 0, fineLow = 0, coarsePixels = 0, exact = 0, wrongSmoke = 0;
    for (UINT y = 0; y < H; ++y) for (UINT x = 0; x < W; ++x) {
        const float* v = px + (size_t(y) * W + x) * 2;
        const bool own = v[0] == float(x) + .5f && v[1] == float(y) + .5f;
        if (y >= 272) {
            const UINT side = x >= 384 ? 4 : 2;
            if ((x >= 64 && x < 320) || x >= 384) wrongSmoke += v[0] != float(x / side * side + side / 2) || v[1] != float(y / side * side + side / 2);
            continue;
        }
        if (y >= H / 2) { fineLow += own; continue; }
        if (x >= 64 && x < 320) wrongSeen += !own;
        if (x >= 384) {   // 64 pixels past the edge: four times the border of 16
            coarsePixels += v[0] == float(x / 4 * 4 + 2) && v[1] == float(y / 4 * 4 + 2);
            exact += own;
        }
    }
    CHECK(!wrongSeen);
    CHECK(fineLow == int(W * (272 - H / 2)) && !wrongSmoke);
    CHECK(coarsePixels == int((W - 384) * H / 2) && !exact);
    // A new view: new images, the old ones stay for lists that are on their way.
    ID3D12Resource* before = rates.image(false, 1, &whole);
    CHECK(rates.view(execute, d.Get(), q.Get(), part(.2f, 0, .8f, 1), right, {W, H}) && rates.image(false, 1, &whole) != before);
    CHECK(rates.fine(0) > .6f);
    // Back to the first one, as when a level is chosen again: its own images and numbers, nothing new is made.
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}) && rates.image(false, 1, &whole) == before);
    CHECK(std::abs(rates.fine(0) - .5f) < .001f);
    // With a lens: rates for the headset's pictures too, and new ones when only the angles change.
    CHECK(!rates.own(0) && !rates.own(1));
    HR(q->Signal(fence.Get(), 3));
    HR(fence->SetEventOnCompletion(3, nullptr));
    {
        const auto mesh = ac6::lens::round(40);
        const ac6::lens::Fov fov{-1, 1, 1, -1}, wide{-1.2f, 1, 1, -1};
        // As it is played nothing of the headset's pictures is coarse for the lens (lens_mask.hpp): no rates for them.
        const ac6::lens::Needs played(&mesh, fov, 0, false);
        Rates::Lenses lenses{{&played, nullptr}, {fov, {}}, {Size{W, W}, Size{W, W}}, {7, 0}};
        CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}, lenses) && !rates.own(0) && !rates.own(1));
        HR(q->Signal(fence.Get(), 4));
        HR(fence->SetEventOnCompletion(4, nullptr));
        // The corners coarse, as with AC6VR_COARSE_CORNERS=1.
        const ac6::lens::Needs narrow(&mesh, fov, 0, true), broad(&mesh, wide, 0, true);
        lenses = {{&narrow, nullptr}, {fov, {}}, {Size{W, W}, Size{W, W}}};
        CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}, lenses) && rates.own(0) && !rates.own(1));
        ID3D12Resource* one = rates.own(0);
        CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}, lenses) && rates.own(0) == one);
        HR(q->Signal(fence.Get(), 5));
        HR(fence->SetEventOnCompletion(5, nullptr));
        lenses = {{&broad, nullptr}, {wide, {}}, {Size{W, W}, Size{W, W}}};
        CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}, lenses) && rates.own(0) && rates.own(0) != one);
        CHECK(!rates.own(2) && !rates.own(-1));
        HR(q->Signal(fence.Get(), 6));
        HR(fence->SetEventOnCompletion(6, nullptr));
    }
    // The world only in the upper left part of the pictures (narrow_view.hpp): that part's passes have a viewport of its size.
    const D3D12_VIEWPORT thin{0, 0, W * 52 / 80, H, 0, 1}, thinHalf{0, 0, W * 52 / 160, H / 2, 0, 1};
    CHECK(!rates.image(false, 1, &thin));
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}, {}, {W * 52 / 80, H}) && !rates.image(false, 1, &whole) && !rates.image(false, 1, &half));
    CHECK(rates.image(false, 1, &thin) && rates.image(true, 1, &thinHalf) && rates.image(false, 1, &thin) != before);
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}) && rates.image(false, 1, &whole) == before && !rates.image(false, 1, &thin));
    HR(q->Signal(fence.Get(), 6));
    HR(fence->SetEventOnCompletion(6, nullptr));
    // The lenses are being moved: another view in every frame. The sets run out, and none of them goes while a list could still have it.
    uint64_t done = 10;
    const auto wait = [&] { if (FAILED(q->Signal(fence.Get(), ++done)) || FAILED(fence->SetEventOnCompletion(done, nullptr))) ++failed; };
    int made = 0;
    for (int i = 0; i < 40; ++i) { made += rates.view(execute, d.Get(), q.Get(), part(.01f * float(i), 0, .5f, 1), right, {W, H}); wait(); }
    CHECK(made >= 8 && made < 16 && rates.count() == 16 && !rates.on());
    // Ten seconds later there is room again, and the view that is in use has kept its own.
    for (int i = 0; i < 1000; ++i) CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}));
    CHECK(rates.image(false, 1, &whole) == before && rates.count() == 16);
    CHECK(rates.view(execute, d.Get(), q.Get(), part(.45f, 0, .5f, 1), right, {W, H}) && rates.count() == 16 && rates.image(false, 1, &whole) != before);
    wait();
    CHECK(rates.view(execute, d.Get(), q.Get(), left, right, {W, H}) && rates.image(false, 1, &whole) == before);
    rates.off();
    CHECK(!rates.on() && !rates.image(false, 1, &whole) && !rates.own(0));
    if (info) {
        for (UINT64 i = 0; i < info->GetNumStoredMessages(); ++i) {
            SIZE_T n = 0;
            info->GetMessage(i, nullptr, &n);
            std::vector<char> room(n);
            auto* m = reinterpret_cast<D3D12_MESSAGE*>(room.data());
            info->GetMessage(i, m, &n);
            if (m->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) { std::cout << "FAIL debug layer: " << m->pDescription << "\n"; ++failed; }
        }
    }
    std::wcout << L"drawn on " << name << L", tile " << rates.tileSize() << L", debug layer " << (info ? 1 : 0) << L"\n";
    return failed;
}

static void effects() {
    using namespace ac6::effectrate;
    const DXGI_FORMAT lit[2]{DXGI_FORMAT_R11G11B10_FLOAT, DXGI_FORMAT_R11G11B10_FLOAT}, dark[1]{DXGI_FORMAT_R8_UNORM};
    D3D12_BLEND_DESC blend{}, solid{};
    blend.RenderTarget[0].BlendEnable = TRUE;
    D3D12_DEPTH_STENCIL_DESC tested{TRUE, D3D12_DEPTH_WRITE_MASK_ZERO}, written{TRUE, D3D12_DEPTH_WRITE_MASK_ALL}, none{};
    const char* smoke = "..\\Dist\\GR\\WIN_D3D12_Pdb\\Ffx\\PS_GXFfxtessellateBillboardGlowDSoft.ppo.pdb";
    CHECK(effect(smoke, 2, lit, &blend, &tested) && effect("", 2, lit, &blend, &tested) && effect(smoke, 1, lit, &blend, &none));
    CHECK(!effect(smoke, 2, lit, &solid, &tested) && !effect(smoke, 2, lit, &blend, &written) && !effect(smoke, 1, dark, &blend, &tested));
    CHECK(!effect(smoke, 2, lit, &blend, nullptr) && !effect(smoke, 2, lit, nullptr, &tested) && !effect(smoke, 0, nullptr, &blend, &tested));
    CHECK(!effect("Filter\\GXLightAcc_DDirLightShadowed1.ppo.pdb", 2, lit, &blend, &tested) && !effect("SkySimulation/GXFogVolume_noShadowing.ppo.pdb", 1, lit, &blend, &tested));
    const auto at = [](uintptr_t i) { return reinterpret_cast<const void*>(i * 64); };
    Pipelines p;
    p.made(at(5), false);
    CHECK(!p.size() && !p.has(at(5)) && !p.has(nullptr));
    for (uintptr_t i = 1; i <= 3000; ++i) p.made(at(i), i % 3 == 0);
    int wrong = 0;
    for (uintptr_t i = 1; i <= 4000; ++i) wrong += p.has(at(i)) != (i <= 3000 && i % 3 == 0);
    CHECK(!wrong && p.size() == 1000);
    for (uintptr_t i = 1; i <= 3000; ++i) p.made(at(i), i % 3 == 1);   // the addresses are used again
    for (uintptr_t i = 1; i <= 4000; ++i) wrong += p.has(at(i)) != (i <= 3000 && i % 3 == 1);
    CHECK(!wrong);
    for (uintptr_t i = 1; i <= 30000; ++i) p.made(at(i + 5000), true);   // more than it takes: the rest is simply not in it
    CHECK(p.size() <= (1u << 13) && p.has(at(1)) && !p.has(at(35001)));
    CHECK(!frame(0) && !coarse(at(1)));   // not asked for
}

int main() {
    SetEnvironmentVariableW(L"AC6VR_COARSE_UNSEEN", L"2");
    planned();
    effects();
    drawn();
    std::cout << (failed ? "FAILED\n" : "PASS unseen rate\n");
    return failed != 0;
}
