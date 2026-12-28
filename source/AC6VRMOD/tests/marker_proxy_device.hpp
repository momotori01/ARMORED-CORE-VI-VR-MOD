#pragma once
// ReShade, as the add-on meets it in the game: a resource's GetDevice() returns ReShade's own
// device object, not the ID3D12Device the add-on got from get_native() and created the resource
// with ("native device match: queue=1 buffer=0" in AC6VR.log). Only what a comparison of the two
// may use works on the stand-in: IUnknown and the private data, passed on to the real device.
#include <windows.h>
#include <d3d12.h>
#include <cstdlib>
#include <cstring>

namespace markertest {
class ProxyDevice {
    void** table;             // first: this object is used as an ID3D12Device*
    ID3D12Device* real;
    bool own;                 // keeps its private data to itself: a device that is not the real one
    long references{1};
    void* slots[80]{};
    static HRESULT STDMETHODCALLTYPE query(ProxyDevice* self,REFIID id,void** out){
        if(id==__uuidof(IUnknown) || id==__uuidof(ID3D12Object) || id==__uuidof(ID3D12Device)){
            ++self->references;*out=self;return S_OK;
        }
        *out=nullptr;return E_NOINTERFACE;
    }
    static ULONG STDMETHODCALLTYPE add(ProxyDevice* self){return ULONG(++self->references);}
    static ULONG STDMETHODCALLTYPE release(ProxyDevice* self){return ULONG(--self->references);}
    static HRESULT STDMETHODCALLTYPE get(ProxyDevice* self,REFGUID key,UINT* size,void* data){
        return self->own?DXGI_ERROR_NOT_FOUND:self->real->GetPrivateData(key,size,data);
    }
    static HRESULT STDMETHODCALLTYPE put(ProxyDevice* self,REFGUID key,UINT size,const void* data){
        return self->own?S_OK:self->real->SetPrivateData(key,size,data);
    }
    [[noreturn]] static void STDMETHODCALLTYPE wrong(){std::abort();}
public:
    explicit ProxyDevice(ID3D12Device* device,bool other=false):table(slots),real(device),own(other){
        for(auto& s:slots) s=reinterpret_cast<void*>(&wrong);
        slots[0]=reinterpret_cast<void*>(&query);
        slots[1]=reinterpret_cast<void*>(&add);
        slots[2]=reinterpret_cast<void*>(&release);
        slots[3]=reinterpret_cast<void*>(&get);
        slots[4]=reinterpret_cast<void*>(&put);
    }
    ProxyDevice(const ProxyDevice&)=delete;
    long held() const {return references-1;}
};
// While it lives, this one resource answers GetDevice() with the stand-in.
class ProxiedResource {
    ID3D12Resource* resource;
    void** before;
    void* slots[32]{};
    static inline ProxyDevice* answer{};
    static HRESULT STDMETHODCALLTYPE device(ID3D12Resource*,REFIID id,void** out){
        return reinterpret_cast<ID3D12Device*>(answer)->QueryInterface(id,out);
    }
public:
    ProxiedResource(ID3D12Resource* r,ProxyDevice& with):resource(r),before(*reinterpret_cast<void***>(r)){
        std::memcpy(slots,before,sizeof slots);
        slots[7]=reinterpret_cast<void*>(&device); // ID3D12DeviceChild::GetDevice
        answer=&with;
        *reinterpret_cast<void***>(r)=slots;
    }
    ~ProxiedResource(){*reinterpret_cast<void***>(resource)=before;}
    ProxiedResource(const ProxiedResource&)=delete;
};
}
