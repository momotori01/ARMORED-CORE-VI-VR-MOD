#pragma once
// Compiled shaders, kept from one start of the game to the next: the compiler needs seven seconds and more for the cabin's.
//
// The name of a file is the SHA-256 of everything the compiler is given and of the machine: the text, the entry, the target,
// the flags, the compiler itself, the graphics card and its driver. A change in any of them never meets an old result, and
// nothing has to be cleared with a new version. The file also holds its own name and the SHA-256 of the result: a torn,
// altered or renamed file is compiled anew. A machine that cannot be told keeps nothing. A folder that cannot be written costs
// nothing but the time.
//
// The MOD brings the results for its own texts with it, in ac6vr-shaders beside the cabin's file: what the compiler makes of a
// text depends neither on the card nor on the driver. Their names are made without the machine, everything else is the same. So
// the first start and the one after a new driver need no compiler either. They are read only when the own folder has none, and
// a text that was changed in the least does not meet them.
//   AC6VR_SHADER_CACHE=0         always compile
//   AC6VR_SHADER_CACHE=<folder>  another folder (the tests have none of their own accord)
//   AC6VR_SHADER_GIVEN=<folder>  what the MOD brings lies there instead (the tests of the package; also in the simulated build)
//   AC6VR_SHADER_PACK=<folder>   also writes each result there as the MOD brings it (tools/integrate.ps1)
#include <windows.h>
#include <bcrypt.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#pragma comment(lib,"bcrypt")
#pragma comment(lib,"dxgi")

namespace ac6::shadercache {
inline constexpr char tag[]="AC6SHDR2";           // form of the file, and part of every name
inline constexpr std::size_t most=16u<<20,kept=64,front=8+32+32; // tag, name, sum of the result; one start needs 11 files
inline std::filesystem::path folder;              // empty: nothing is kept. All are set before the first shader.
inline std::filesystem::path brought,pack;        // what comes with the MOD; where it is made
inline std::string machine;
inline constexpr char anyone[]="any machine";
inline std::atomic<unsigned> compiled{},read{},given{};
using Hash=std::array<unsigned char,32>;

inline bool hash(const std::string& bytes,Hash& out) noexcept {
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())),
                      ULONG(bytes.size()),out.data(),ULONG(out.size()))>=0;
}
// The card, its driver and the compiler, as one line of numbers; empty if one of them does not answer.
inline std::string identity(ID3D12Device* d){
    Microsoft::WRL::ComPtr<IDXGIFactory4> factory;
    Microsoft::WRL::ComPtr<IDXGIAdapter1> card;
    DXGI_ADAPTER_DESC1 a{};
    LARGE_INTEGER driver{};
    if(!d || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) || FAILED(factory->EnumAdapterByLuid(d->GetAdapterLuid(),IID_PPV_ARGS(&card))) ||
       FAILED(card->GetDesc1(&a)) || FAILED(card->CheckInterfaceSupport(__uuidof(IDXGIDevice),&driver)) || !driver.QuadPart) return {};
    const auto base=reinterpret_cast<const unsigned char*>(GetModuleHandleW(D3DCOMPILER_DLL_W));
    if(!base) return {};
    const auto& pe=*reinterpret_cast<const IMAGE_NT_HEADERS*>(base+reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
    std::string s;
    for(const unsigned long long n:{(unsigned long long)a.VendorId,(unsigned long long)a.DeviceId,(unsigned long long)a.SubSysId,
                                    (unsigned long long)a.Revision,(unsigned long long)driver.QuadPart,
                                    (unsigned long long)pe.FileHeader.TimeDateStamp,(unsigned long long)pe.OptionalHeader.SizeOfImage,
                                    (unsigned long long)pe.OptionalHeader.CheckSum}) s+=std::to_string(n)+' ';
    return s;
}
// The folder beside the cabin's file, unless the variable says otherwise.
inline void look(const std::filesystem::path& beside,ID3D12Device* d) noexcept {
    folder.clear();brought.clear();pack.clear();machine.clear();
    try{
        wchar_t v[MAX_PATH]{};
        if(const auto m=GetEnvironmentVariableW(L"AC6VR_SHADER_PACK",v,MAX_PATH);m && m<MAX_PATH) pack=v;
        std::filesystem::path theirs;
        if(const auto m=GetEnvironmentVariableW(L"AC6VR_SHADER_GIVEN",v,MAX_PATH);m && m<MAX_PATH) theirs=v;
#ifndef AC6VR_SIMULATED_XR
        else theirs=beside.parent_path()/L"ac6vr-shaders";
#endif
        const auto n=GetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",v,MAX_PATH);
        if(n==1 && v[0]==L'0') return;
        brought=theirs;
        std::filesystem::path to;
        if(n) to=n<MAX_PATH?std::filesystem::path(v):std::filesystem::path();
#ifndef AC6VR_SIMULATED_XR
        else to=beside.parent_path()/L"shader-cache";
#else
        (void)beside;
#endif
        if(to.empty()) return;
        machine=identity(d);
        if(!machine.empty()) folder=to;
    }catch(...){folder.clear();}
}
// Once in the life of the program: a cabin opened again after a lost headset may still have a compiler at work.
inline void open(const std::filesystem::path& beside,ID3D12Device* d) noexcept {
    static std::atomic_flag done;
    if(!done.test_and_set()) look(beside,d);
}
inline bool name(const std::string& whose,const char* source,std::size_t size,const char* title,const char* entry,const char* target,
                 UINT flags,Hash& out){
    if(whose.empty() || size>most) return false;
    std::string all(tag);
    all+='\n';all+=whose;all+='\n';all+=title;all+='\n';all+=entry;all+='\n';all+=target;all+='\n';all+=std::to_string(flags);all+='\n';
    all.append(source,size);
    return hash(all,out);
}
inline std::filesystem::path file(const std::filesystem::path& in,const Hash& h){
    std::wstring s;
    for(const auto b:h){s+=L"0123456789abcdef"[b>>4];s+=L"0123456789abcdef"[b&15];}
    return in/(s+L".cso");
}
inline bool load(const std::filesystem::path& from,const Hash& own,ID3DBlob** out){
    std::ifstream in(file(from,own),std::ios::binary|std::ios::ate);
    if(!in) return false;
    const auto size=std::streamoff(in.tellg());
    if(size<=std::streamoff(front) || size>std::streamoff(front+most)) return false;
    std::string all(std::size_t(size),'\0');
    in.seekg(0);
    if(!in.read(all.data(),size) || memcmp(all.data(),tag,8) || memcmp(all.data()+8,own.data(),32)) return false;
    const std::string code=all.substr(front);
    Hash is{};
    if(!hash(code,is) || memcmp(all.data()+40,is.data(),32) || FAILED(D3DCreateBlob(code.size(),out))) return false;
    memcpy((*out)->GetBufferPointer(),code.data(),code.size());
    return true;
}
// Only files with names of this cache, the oldest first. A part left by a crash goes after a day.
inline void tidy(){
    std::error_code e;
    std::vector<std::pair<std::filesystem::file_time_type,std::filesystem::path>> all;
    for(const auto& f:std::filesystem::directory_iterator(folder,e)){
        const auto whole=f.path().filename().wstring();
        if(whole.size()<68 || whole.find_first_not_of(L"0123456789abcdef")!=64 || whole.compare(64,4,L".cso")) continue;
        const auto when=f.last_write_time(e);
        if(e) continue;
        if(whole.size()==68) all.emplace_back(when,f.path());
        else if(f.path().extension()==L".part" && std::filesystem::file_time_type::clock::now()-when>std::chrono::hours(24))
            std::filesystem::remove(f.path(),e);
    }
    if(all.size()<=kept) return;
    std::sort(all.begin(),all.end());
    for(std::size_t i=0;i+kept<all.size();++i) std::filesystem::remove(all[i].second,e);
}
inline void store(const std::filesystem::path& in,const Hash& own,ID3DBlob* code){
    std::error_code e;
    std::filesystem::create_directories(in,e);
    const std::string bytes(static_cast<const char*>(code->GetBufferPointer()),code->GetBufferSize());
    Hash h;
    if(bytes.empty() || bytes.size()>most || !hash(bytes,h)) return;
    // Whole or not at all, also with two games or a crash in the middle.
    const auto to=file(in,own);
    auto part=to;
    part+=L"."+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetCurrentThreadId())+L".part";
    {
        std::ofstream out(part,std::ios::binary|std::ios::trunc);
        out.write(tag,8);out.write(reinterpret_cast<const char*>(own.data()),32);out.write(reinterpret_cast<const char*>(h.data()),32);
        out.write(bytes.data(),std::streamsize(bytes.size()));
        out.close();
        if(!out){std::filesystem::remove(part,e);return;}
    }
    if(!MoveFileExW(part.c_str(),to.c_str(),MOVEFILE_REPLACE_EXISTING)){std::filesystem::remove(part,e);return;}
    if(in==folder) tidy();
}
// In place of D3DCompile, for a text without macros and includes. Empty blobs go in, as with ComPtr's &.
inline HRESULT compile(const char* source,std::size_t size,const char* title,const char* entry,const char* target,UINT flags,
                       ID3DBlob** out,ID3DBlob** error) noexcept {
    Hash own{},common{};
    bool named=false,known=false;
    // Never let the result wait for the folders: a file that cannot be written costs nothing.
    const auto done=[&](bool keep){
        try{if(keep && named) store(folder,own,*out);}catch(...){}
        try{if(known && !pack.empty()) store(pack,common,*out);}catch(...){}
        return S_OK;
    };
    try{
        known=(!brought.empty() || !pack.empty()) && name(anyone,source,size,title,entry,target,flags,common);
        named=!folder.empty() && name(machine,source,size,title,entry,target,flags,own);
        if(named && load(folder,own,out)){
            ++read;
            std::error_code e;                    // the ones in use are the last to go
            std::filesystem::last_write_time(file(folder,own),std::filesystem::file_time_type::clock::now(),e);
            return done(false);
        }
        if(known && !brought.empty() && load(brought,common,out)){++given;return done(false);}
    }catch(...){named=known=false;}
    const auto hr=D3DCompile(source,size,title,nullptr,nullptr,entry,target,flags,0,out,error);
    ++compiled;
    return SUCCEEDED(hr)?done(true):hr;
}
} // namespace ac6::shadercache
