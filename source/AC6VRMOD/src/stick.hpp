#pragma once
#include <d3d12.h>
#include <wrl/client.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "stereo.hpp"
#include "purge_mount.hpp"
// The control sticks as a model of their own (docs/cockpit_stick.md): offline/addons/stick.ac6mesh, made by
// tools/prepare_stick.py from the bought model. It holds both sticks, their four pictures and the glove closed around
// them. Without the file, or with AC6VR_NEW_STICK=0, the cabin keeps the sticks it came with, and their grip.
// The pivots, the rest angle and all inputs are those of controls.hpp in either case.
namespace ac6 {
class StickMount {
    template<class T> using Ptr=Microsoft::WRL::ComPtr<T>;
    static constexpr UINT stride=36,firstWorn=11;
    enum : int {Paint,Worn,Relief,Finish,pictures};
    static constexpr DXGI_FORMAT formats[pictures]{DXGI_FORMAT_BC7_UNORM_SRGB,DXGI_FORMAT_BC7_UNORM_SRGB,DXGI_FORMAT_BC5_UNORM,DXGI_FORMAT_BC7_UNORM};
    struct Picture {Ptr<ID3D12Resource> texture,upload; D3D12_PLACED_SUBRESOURCE_FOOTPRINT levels[12]{}; UINT count{};} maps[pictures];
    bool copied{},settled{};
    static bool wanted(){
        wchar_t v[4]{};
        return !(GetEnvironmentVariableW(L"AC6VR_NEW_STICK",v,4)==1 && v[0]==L'0');
    }
    static bool upload(ID3D12Device* d,UINT64 bytes,ID3D12Resource** out){
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_UPLOAD};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=bytes;desc.Height=1;
        desc.DepthOrArraySize=desc.MipLevels=1;desc.SampleDesc.Count=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        return SUCCEEDED(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
            D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(out)));
    }
    bool picture(ID3D12Device* d,std::ifstream& in,int i){
        UINT meta[3]{}; // side, levels, bytes
        if(!in.read(reinterpret_cast<char*>(meta),sizeof(meta)) || meta[0]<256 || meta[0]>4096 || meta[0]&(meta[0]-1) ||
           !meta[1] || meta[1]>12 || !(meta[0]>>(meta[1]-1))) return false;
        auto& m=maps[i];
        m.count=meta[1];
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=desc.Height=meta[0];desc.DepthOrArraySize=1;desc.SampleDesc.Count=1;
        desc.MipLevels=UINT16(m.count);desc.Format=formats[i];
        D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
        if(FAILED(d->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&m.texture)))) return false;
        UINT rows[12];UINT64 sizes[12],total{},used{};
        d->GetCopyableFootprints(&desc,0,m.count,0,m.levels,rows,sizes,&total);
        char* to{};D3D12_RANGE none{};
        if(!upload(d,total,&m.upload) || FAILED(m.upload->Map(0,&none,reinterpret_cast<void**>(&to)))) return false;
        for(UINT j=0;j<m.count;++j){
            for(UINT k=0;k<rows[j];++k) in.read(to+m.levels[j].Offset+k*m.levels[j].Footprint.RowPitch,std::streamsize(sizes[j]));
            used+=sizes[j]*rows[j];
        }
        m.upload->Unmap(0,nullptr);
        return in && used==meta[2];
    }
    bool load(ID3D12Device* d,const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);
        char tag[8]{};
        UINT head[2]{};
        if(!in.read(tag,8) || memcmp(tag,"AC6STK01",8) || !in.read(reinterpret_cast<char*>(head),sizeof(head)) ||
           !head[0] || head[0]>300000 || head[0]%3 || head[1]>540000 || head[1]%3) return false;
        std::vector<float> v(9*size_t(head[0]));
        held.resize(9*size_t(head[1]));
        if(!in.read(reinterpret_cast<char*>(v.data()),std::streamsize(v.size()*4)) ||
           head[1] && !in.read(reinterpret_cast<char*>(held.data()),std::streamsize(held.size()*4))) return false;
        grip.resize(head[1]?moves:0);
        if(head[1] && !in.read(reinterpret_cast<char*>(grip.data()),std::streamsize(grip.size()*4))) return false;
        for(float x:held) if(!std::isfinite(x)) return false;
        for(float x:grip) if(!(std::abs(x)<4)) return false;
        for(size_t i=0;i<v.size();i+=9){
            const float part=v[i+8];
            if(!(old(part) || part>=96 && part<104) || part!=std::floor(part) || !(std::abs(v[i])<.6f && v[i+1]>.4f && v[i+1]<.9f)) return false;
        }
        for(int i=0;i<pictures;++i) if(!picture(d,in,i)) return false;
        char* to{};D3D12_RANGE none{};
        if(!upload(d,v.size()*4,&mesh) || FAILED(mesh->Map(0,&none,reinterpret_cast<void**>(&to)))) return false;
        memcpy(to,v.data(),v.size()*4);
        mesh->Unmap(0,nullptr);
        count=head[0];
        return true;
    }
public:
    Ptr<ID3D12Resource> mesh;
    unsigned count{};
    std::vector<float> held; // the closed glove of this stick, nine floats a corner like glove.ac6mesh
    static constexpr size_t moves=117;
    std::vector<float> grip; // six joints of it (place, axis, half width), turns and shifts for each input, lift
    // What stands for the stick in the near shade of the cabin, where it stands upright.
    static constexpr Vec shadeLow{.361f,.515f,.129f},shadeHigh{.361f,.688f,.146f};
    static constexpr float shadeRadius=.0205f;
    bool ready() const {return count!=0;}
    static bool old(float part){return part==1 || part==3 || part>=12 && part<16;}
    // The stock sticks: their corners stay in the list, for the order of the cabin's triangles means something.
    static void hide(PurgeMount::Vertex* v,unsigned n){
        for(unsigned i=0;i<n;++i) if(old(v[i].part)) memset(static_cast<void*>(v+i),0,12);
    }
    // All or nothing: a file that breaks off leaves the cabin its sticks and the glove its grip.
    bool open(ID3D12Device* d,const std::filesystem::path& file){
        if(wanted() && load(d,file)) return true;
        held.clear();grip.clear();mesh.Reset();count=0;
        return false;
    }
    // The index off the trigger and straight, its three joints: bone by bone as the finger of the open glove at FingerPoint::straight, seen from
    // above and from the side (BACKLOG 183). Where it ends, FingerPoint::further says. Worked out from the two stored hands.
    static constexpr Vec straight[3]{{-.03894f,.11452f,-.05143f},{-.10546f,.70381f,-.01500f},{-.01553f,.10000f,-.00006f}};
    // How thumb and index of the closed glove move, for the vertex shader. Empty without that glove.
    std::string shader() const {
        if(grip.size()!=moves) return {};
        std::ostringstream s;
        s.imbue(std::locale::classic());
        s.precision(9);
        const auto list=[&](const char* type,const char* name,int n,int size,auto at){
            s<<"static const "<<type<<" "<<name<<"["<<n<<"]={";
            for(int i=0;i<n;++i){
                s<<(i?",":"")<<type<<"(";
                for(int k=0;k<size;++k) s<<(k?",":"")<<grip[at(i)+k];
                s<<")";
            }
            s<<"};\n";
        };
        s<<"#define NEW_GRIP 1\n";
        list("float3","gripJoint",6,3,[](int i){return 7*i;});
        list("float4","gripAxis",6,4,[](int i){return 7*i+3;});
        list("float3","gripTurn",18,3,[](int i){return 42+3*i;});
        list("float3","gripShift",6,3,[](int i){return 96+3*i;});
        s<<"static const float3 gripPoint[3]={";
        for(int i=0;i<3;++i) s<<(i?",":"")<<"float3("<<straight[i].x<<","<<straight[i].y<<","<<straight[i].z<<")";
        s<<"};\n";
        s<<"static const float3 gripLift=float3("<<grip[114]<<","<<grip[115]<<","<<grip[116]<<");\n";
        return s.str();
    }
    // Its own pictures in a table that is otherwise the cabin's. at: t0. suit: whether t4 has to be an array.
    void bind(ID3D12Device* d,D3D12_CPU_DESCRIPTOR_HANDLE at,UINT step) const {
        const auto view=[&](UINT place,const Picture* m,DXGI_FORMAT format,bool array=false){
            D3D12_SHADER_RESOURCE_VIEW_DESC v{};
            v.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
            v.Format=format;
            if(array){v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2DARRAY;v.Texture2DArray={0,1,0,1,0,0};}
            else{v.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;v.Texture2D.MipLevels=m?m->count:1;}
            auto h=at;h.ptr+=SIZE_T(place)*step;
            d->CreateShaderResourceView(m?m->texture.Get():nullptr,&v,h);
        };
        view(0,&maps[Paint],formats[Paint]);
        for(UINT k:{1u,2u,3u,5u}) view(k,nullptr,DXGI_FORMAT_R8G8B8A8_UNORM); // nothing on a stick gives light
        view(4,nullptr,DXGI_FORMAT_R8G8B8A8_UNORM,true);
        view(firstWorn,&maps[Relief],formats[Relief]);
        view(firstWorn+1,&maps[Finish],formats[Finish]);
        view(firstWorn+2,&maps[Worn],formats[Worn]);
    }
    void copy(ID3D12GraphicsCommandList* l){
        if(!ready()) return;
        if(copied){settled=true;return;} // the list with the copies has gone out, or resend() had been called
        for(auto& m:maps){
            for(UINT i=0;i<m.count;++i){
                D3D12_TEXTURE_COPY_LOCATION src{},dst{};
                src.pResource=m.upload.Get();src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;src.PlacedFootprint=m.levels[i];
                dst.pResource=m.texture.Get();dst.SubresourceIndex=i;
                l->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
            }
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={m.texture.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            l->ResourceBarrier(1,&b);
        }
        copied=true;
    }
    void resend(){if(!settled) copied=false;}
    void draw(ID3D12GraphicsCommandList* l) const {
        if(!ready()) return;
        D3D12_VERTEX_BUFFER_VIEW v{mesh->GetGPUVirtualAddress(),count*stride,stride};
        l->IASetVertexBuffers(0,1,&v);
        l->DrawInstanced(count,1,0,0);
    }
};
}
