// The kept shaders: the same bytes as the compiler's, never for another text, driver, card or compiler, and a damaged file is
// only a slower start.
#include "shader_cache.hpp"
#include <cstdio>
#include <cstdlib>
#include <thread>
#pragma comment(lib,"d3dcompiler")
#pragma comment(lib,"d3d12")
namespace sc=ac6::shadercache;
namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"shader_cache %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
static std::string make(const std::string& text,const char* entry="ps",const char* target="ps_5_0",UINT flags=0,const char* title="test"){
    ID3DBlob *out=nullptr,*error=nullptr;
    const auto hr=sc::compile(text.data(),text.size(),title,entry,target,flags,&out,&error);
    std::string r=FAILED(hr)?"failed":std::string(static_cast<char*>(out->GetBufferPointer()),out->GetBufferSize());
    CHECK(FAILED(hr)==(out==nullptr) && (SUCCEEDED(hr) || error));
    if(out) out->Release();
    if(error) error->Release();
    return r;
}
static unsigned files(const fs::path& in=sc::folder){unsigned n=0;std::error_code e;for(auto& f:fs::directory_iterator(in,e)){(void)f;++n;}return n;}
static std::string bytes(const fs::path& p){std::ifstream in(p,std::ios::binary);return {std::istreambuf_iterator<char>(in),{}};}
static void put(const fs::path& p,const std::string& b){std::ofstream(p,std::ios::binary|std::ios::trunc).write(b.data(),std::streamsize(b.size()));}
static fs::path place(const std::string& text,const char* entry="ps"){sc::Hash h;CHECK(sc::name(sc::machine,text.data(),text.size(),"test",entry,"ps_5_0",0,h));return sc::file(sc::folder,h);}
int main(){
    const auto own=fs::temp_directory_path()/(L"ac6vr-shader-cache-test-"+std::to_wstring(GetCurrentProcessId()));
    const std::string one="float4 ps(float4 p:SV_Position):SV_Target{return p*.25;}float4 other(float4 p:SV_Position):SV_Target{return 1;}",two=one+" ";
    ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter1> warp;ComPtr<ID3D12Device> d;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&d))));
    // Who compiles for whom.
    const auto here=sc::identity(d.Get());
    std::printf("machine: %s\n",here.c_str());
    CHECK(!here.empty() && here==sc::identity(d.Get()) && std::count(here.begin(),here.end(),' ')==8);
    CHECK(sc::identity(nullptr).empty());
    sc::look(own/L"cockpit.ac6mesh",d.Get());
#ifdef AC6VR_SIMULATED_XR
    CHECK(sc::folder.empty() && sc::brought.empty());              // the tests write nothing of their own accord
#else
    CHECK(sc::folder==own/L"shader-cache" && sc::brought==own/L"ac6vr-shaders");
#endif
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",L"0");sc::look(own/L"x",d.Get());CHECK(sc::folder.empty() && sc::brought.empty() && sc::pack.empty());
    const auto plain=make(one);
    CHECK(sc::compiled==1 && sc::read==0 && !fs::exists(own));
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",(own/L"a"/L"b").c_str());
    sc::look(own/L"x",nullptr);CHECK(sc::folder.empty());          // a machine that cannot be told keeps nothing
    CHECK(make(one)==plain && sc::compiled==2 && !fs::exists(own));
    sc::compiled=1;
    sc::look(own/L"x",d.Get());CHECK(sc::folder==own/L"a"/L"b" && sc::machine==here);
    CHECK(make(one)==plain && sc::compiled==2 && files()==1);
    CHECK(make(one)==plain && sc::compiled==2 && sc::read==1);     // the second start
    // Everything that changes the result changes the name.
    CHECK(make(two)==plain && sc::compiled==3 && files()==2);
    CHECK(make(one,"other")!=plain && sc::compiled==4);
    CHECK(make(one,"ps","ps_5_1")!=plain && sc::compiled==5);
    CHECK(make(one,"ps","ps_5_0",D3DCOMPILE_SKIP_OPTIMIZATION).size() && sc::compiled==6 && files()==5);
    // A text that does not compile is reported each time and leaves no file.
    CHECK(make("nonsense")=="failed" && make("nonsense")=="failed" && sc::compiled==8 && files()==5);
    // Another card, driver or compiler: each number of the machine alone brings a new file, and going back finds the old one.
    unsigned n=sc::compiled,r=sc::read;
    std::size_t from=0;
    for(unsigned i=0;i<8;++i){
        const auto end=here.find(' ',from);
        sc::machine=here.substr(0,from)+std::to_string(std::stoull(here.substr(from,end-from))+1)+here.substr(end);
        CHECK(make(one)==plain && sc::compiled==++n && sc::read==r && files()==6+i);
        from=end+1;
    }
    sc::machine=here;
    CHECK(make(one)==plain && sc::compiled==n && sc::read==++r);
    // Torn, altered, empty, foreign, under another's name: compiled anew and put right.
    const auto at=place(one);
    const auto good=bytes(at),others=bytes(place(one,"other"));
    CHECK(good.size()==plain.size()+sc::front && others.size()>sc::front);
    for(auto bad:{good.substr(0,good.size()-1),good.substr(0,sc::front),good.substr(0,20),std::string(),std::string(100,'x'),good+"x",others}){
        put(at,bad);CHECK(make(one)==plain && sc::compiled==++n && bytes(at)==good);
    }
    for(std::size_t i=0;i<good.size();i+=7){auto bad=good;bad[i]^=1;put(at,bad);CHECK(make(one)==plain && sc::compiled==++n && bytes(at)==good);}
    CHECK(sc::read==r && files()==13);
    // Held open by another program: compiled, and nothing left behind.
    {
        const auto hold=CreateFileW(at.c_str(),GENERIC_READ|GENERIC_WRITE,0,nullptr,OPEN_EXISTING,0,nullptr);
        CHECK(hold!=INVALID_HANDLE_VALUE && make(one)==plain && sc::compiled==++n && files()==13);
        CloseHandle(hold);
    }
    // Two at once.
    fs::remove(at);
    {std::thread a([&]{CHECK(make(one)==plain);}),b([&]{CHECK(make(one)==plain);});a.join();b.join();}
    CHECK(bytes(at)==good && files()==13);
    // A folder in the place of the file: compiled each time.
    fs::remove(at);fs::create_directory(at);n=sc::compiled;
    CHECK(make(one)==plain && make(one)==plain && sc::compiled==n+2 && files()==13);
    fs::remove(at);CHECK(make(one)==plain && bytes(at)==good);
    // Another title is another file (it stands in the result when that carries its source).
    n=sc::compiled;CHECK(make(one,"ps","ps_5_0",0,"other")==plain && sc::compiled==n+1 && files()==14);
    // It does not grow without end, and what is not its own stays. Parts of a crash go after a day.
    put(sc::folder/L"readme.txt","mine");put(sc::folder/L"short.cso","mine");put(sc::folder/(std::wstring(64,L'g')+L".cso"),"mine");
    auto fresh=at,old=at;fresh+=L".1-2.part";old+=L".3-4.part";
    put(fresh,"x");put(old,"x");fs::last_write_time(old,fs::file_time_type::clock::now()-std::chrono::hours(30));
    // The one in use every time stays, however old it is.
    fs::last_write_time(at,fs::file_time_type::clock::now()-std::chrono::hours(24*300));
    for(unsigned i=0;i<sc::kept+6;++i){make(one+std::string(i+2,' '));if(!(i%20)) CHECK(make(one)==plain);}
    n=sc::compiled;CHECK(make(one)==plain && sc::compiled==n);
    CHECK(files()==sc::kept+4 && fs::exists(sc::folder/L"readme.txt") && fs::exists(sc::folder/L"short.cso") && fs::exists(fresh) && !fs::exists(old));
    // A folder that cannot be made: only the time.
    put(own/L"file","x");sc::folder=own/L"file"/L"no";n=sc::compiled;
    CHECK(make(one)==plain && make(one)==plain && sc::compiled==n+2);
    // What comes with the MOD. It is made from a run that compiles and from one that finds its own.
    const auto mod=own/L"mod";
    sc::folder=own/L"maker";sc::pack=mod;
    n=sc::compiled;r=sc::read;
    CHECK(make(one)==plain && sc::compiled==n+1 && files(mod)==1 && files()==1);
    sc::pack=mod/L"again";
    CHECK(make(one)==plain && sc::read==r+1 && sc::compiled==n+1 && files(mod/L"again")==1);
    for(const auto& f:fs::directory_iterator(mod/L"again")) CHECK(bytes(f.path())==bytes(mod/f.path().filename()));
    sc::pack.clear();fs::remove_all(mod/L"again");
    // A new machine, with an empty folder of its own: no compiler, nothing written, nothing changed.
    const auto brought=fs::directory_iterator(mod)->path();
    const auto sealed=bytes(brought);
    sc::brought=mod;sc::folder=own/L"player";sc::machine="another ";
    n=sc::compiled;
    CHECK(make(one)==plain && make(one)==plain && sc::compiled==n && sc::given==2 && !fs::exists(sc::folder) && bytes(brought)==sealed);
    // Also on a machine that cannot be told, and without a folder of its own.
    sc::machine.clear();CHECK(make(one)==plain && sc::given==3);
    sc::folder.clear();CHECK(make(one)==plain && sc::given==4 && sc::compiled==n);
    // The own one comes first. The other text, entry, target, flags and title are compiled.
    sc::machine=here;sc::folder=own/L"maker";r=sc::read;
    CHECK(make(one)==plain && sc::read==r+1 && sc::given==4 && sc::compiled==n);
    sc::folder=own/L"player";
    CHECK(make(two)==plain && make(one,"other")!=plain && make(one,"ps","ps_5_1")!=plain && make(one,"ps","ps_5_0",0,"other")==plain);
    CHECK(make(one,"ps","ps_5_0",D3DCOMPILE_SKIP_OPTIMIZATION).size() && sc::given==4 && sc::compiled==n+5 && files()==5);
    // A file of one machine is no file for any, a damaged one is not used and not repaired (it is the MOD's).
    put(brought,bytes(own/L"maker"/fs::directory_iterator(own/L"maker")->path().filename()));
    CHECK(make(one)==plain && sc::given==4 && sc::compiled==n+6);
    fs::remove_all(sc::folder);
    for(std::size_t i=0;i<sealed.size();i+=11){auto bad=sealed;bad[i]^=1;put(brought,bad);sc::folder.clear();CHECK(make(one)==plain && sc::given==4 && bytes(brought)==bad);}
    put(brought,sealed);CHECK(make(one)==plain && sc::given==5 && files(mod)==1);
    // A broken text stays broken and brings nothing.
    sc::pack=mod;CHECK(make("nonsense")=="failed" && files(mod)==1);
    sc::brought.clear();sc::pack.clear();
    SetEnvironmentVariableW(L"AC6VR_SHADER_PACK",mod.c_str());sc::look(own/L"x",d.Get());CHECK(sc::pack==mod);
    SetEnvironmentVariableW(L"AC6VR_SHADER_PACK",nullptr);
    // The folder the MOD brings, named from outside: read alone, without a folder of its own; and never when all is to be compiled.
    SetEnvironmentVariableW(L"AC6VR_SHADER_GIVEN",mod.c_str());
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",L"0");sc::look(own/L"x",d.Get());CHECK(sc::brought.empty() && sc::folder.empty());
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",nullptr);sc::look(own/L"x",d.Get());CHECK(sc::brought==mod);
    sc::folder.clear();n=sc::compiled;r=sc::given;
    CHECK(make(one)==plain && sc::compiled==n && sc::given==r+1 && files(mod)==1);
    SetEnvironmentVariableW(L"AC6VR_SHADER_GIVEN",nullptr);
    // The game's own call: the first one counts.
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",(own/L"first").c_str());sc::open(own/L"x",d.Get());CHECK(sc::folder==own/L"first");
    SetEnvironmentVariableW(L"AC6VR_SHADER_CACHE",(own/L"second").c_str());sc::open(own/L"x",d.Get());CHECK(sc::folder==own/L"first");
    std::error_code e;fs::remove_all(own,e);
    std::puts("shader cache ok");
}
