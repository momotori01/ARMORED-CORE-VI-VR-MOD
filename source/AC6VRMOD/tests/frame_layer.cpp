// The layer that makes pictures in between: when it is asked for, what happens without it, how long it is asked for, and
// what is kept for it until its instance is gone.
#include "frame_layer.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"line %d: %s\n",__LINE__,#x);return 1;}}while(0)
using namespace ac6::framelayer;
static bool set(const wchar_t* key) { return GetEnvironmentVariableW(key,nullptr,0)!=0; }
// A device or a queue: only its count.
struct Thing final : IUnknown {
    ULONG count=1;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID,void** out) override { *out=nullptr;return E_NOINTERFACE; }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++count; }
    ULONG STDMETHODCALLTYPE Release() override { return --count; }
};
int main() {
    CHECK(folder(L"",L"C:\\a").empty() && folder(L"0",L"C:\\a").empty() && folder(L"yes",L"C:\\a").empty());
    CHECK(folder(L"1",L"C:\\a")==L"C:\\a\\ofxr" && folder(L"S:\\b c",L"C:\\a")==L"S:\\b c");
    CHECK(armed(L"C:\\x\\OFXR_openxr_layer.json",REG_DWORD,0) && armed(L"C:\\XRFrameBridge.json",REG_DWORD,0));
    CHECK(!armed(L"C:\\x\\ofxr.json",REG_DWORD,1) && !armed(L"C:\\x\\ofxr.json",REG_SZ,0) && !armed(L"C:\\vive.json",REG_DWORD,0));
    CHECK(!armed(L"C:\\my ofxr things\\another.json",REG_DWORD,0));   // the folder's name does not count
    for(const auto* key:kVariables) SetEnvironmentVariableW(key,nullptr);

    int calls=0,seen=0;
    const auto count=[&](int r){return [&,r]{++calls;seen+=set(kVariables[0]) && set(kVariables[1]) && set(kVariables[2]);return r;};};
    SetEnvironmentVariableW(L"AC6VR_OFXR",nullptr);
    CHECK(with(nullptr,count(0))==0 && calls==1 && !seen && state==State::off);
    const auto dir=std::filesystem::temp_directory_path()/(L"ac6 ofxr test "+std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(dir/L"Profiles");
    SetEnvironmentVariableW(L"AC6VR_OFXR",dir.c_str());
    if(!armedByTray()){
        CHECK(with(nullptr,count(0))==0 && calls==2 && !seen && state==State::missing);
        for(const auto* file:kFiles) std::ofstream(dir/file)<<' ';
        CHECK(!missing(dir));
        // Beside the loop that is on from the start: the layer has the word, unless that loop was asked for by hand.
        CHECK(direct(dir,L"",L"") && direct(dir,L"0",L"") && !direct(dir,L"1",L""));
        CHECK(!direct(L"",L"",dir) && !direct(L"0",L"",dir) && !direct(L"1",L"",dir));   // off; off; no folder "ofxr" there
        CHECK(std::strstr(news(),"missing") && !news());
        // With it: the variables are there for the call. The loader's two are gone after it, the settings' folder stays.
        CHECK(with(nullptr,count(5))==5 && calls==3 && seen==1 && state==State::on);
        CHECK(!set(kVariables[0]) && !set(kVariables[1]) && set(kVariables[2]));
        CHECK(!std::strcmp(news(),"on") && !news());
        // No headset at all: asked with and without, and the next try has it again.
        CHECK(with(nullptr,count(-1))==-1 && calls==5 && seen==2 && state==State::on);
        // The layer's fault: goes on without, and does not try it again.
        CHECK(with(nullptr,[&]{++calls;return set(kVariables[1])?-1:7;})==7 && calls==7 && state==State::refused);
        CHECK(with(nullptr,count(0))==0 && calls==8 && seen==2);
        for(const auto* key:kVariables) CHECK(!set(key));
        CHECK(std::strstr(news(),"without it"));
        // An instance but no session: once may be the headset, twice is the layer. One that worked starts the count again.
        state=State::on;session(false);session(true);session(false);CHECK(state==State::on);
        session(false);CHECK(state==State::refused);
        // Set by hand: left alone, and said.
        state=State::off;SetEnvironmentVariableW(kVariables[1],L"another");
        CHECK(with(nullptr,count(0))==0 && calls==9 && seen==2 && set(kVariables[1]) && state==State::byHand);
        CHECK(std::strstr(news(),"by hand"));
        SetEnvironmentVariableW(kVariables[1],nullptr);
        // Beside the loop of AC6VR_PACED: without it, whatever is in the folder.
        state=State::off;
        CHECK(with(nullptr,count(0),true)==0 && calls==10 && seen==2 && state==State::paced && !set(kVariables[1]));
        // For the first connection only: the instance may be made any number of times, the sessions with it are counted.
        state=State::off;sessions=0;SetEnvironmentVariableW(L"AC6VR_OFXR_CONNECTIONS",L"1");
        CHECK(limit()==1);
        CHECK(with(nullptr,count(0))==0 && seen==3 && state==State::on);
        CHECK(with(nullptr,count(0))==0 && seen==4 && state==State::on);      // looked for again before a session came about
        session(true);
        CHECK(sessions==1);
        CHECK(with(nullptr,count(0))==0 && seen==4 && state==State::spent);
        for(const auto* key:kVariables) CHECK(!set(key));
        CHECK(with(nullptr,count(0))==0 && seen==4 && state==State::spent && calls==14);
        (void)news();
        CHECK(!news());
        SetEnvironmentVariableW(L"AC6VR_OFXR_CONNECTIONS",L"x");CHECK(limit()==0);
        SetEnvironmentVariableW(L"AC6VR_OFXR_CONNECTIONS",L"123");CHECK(limit()==0);
        SetEnvironmentVariableW(L"AC6VR_OFXR_CONNECTIONS",nullptr);CHECK(limit()==0);
        // A session without the layer is not counted.
        state=State::off;sessions=0;session(true);CHECK(sessions==0);
    }
    std::error_code e;std::filesystem::remove_all(dir,e);
    // In every frame: nothing is asked for in this program's own folder, and after a failure it stays so.
    SetEnvironmentVariableW(L"AC6VR_OFXR",nullptr);
    CHECK(setting(L"AC6VR_OFXR").empty() && !direct());
    SetEnvironmentVariableW(L"AC6VR_OFXR",L"C:\\nowhere");
    CHECK(setting(L"AC6VR_OFXR")==L"C:\\nowhere" && !direct());
    CHECK(!here() && !present());                          // the layer is not in this program
    // What the session was made with: one reference each while a layer is there, given back once, or never.
    Thing device,queue,other;
    hold(&device,&queue);                                  // no layer: nothing is kept
    CHECK(device.count==1 && queue.count==1 && !holds(&queue));
    hold(&device,&queue,true);
    CHECK(device.count==2 && queue.count==2 && holds(&queue) && !holds(&other) && !holds(nullptr));
    hold(&device,&other,true);                             // the next session: the last one's go back first
    CHECK(device.count==2 && queue.count==1 && other.count==2 && holds(&other));
    letGo();letGo();
    CHECK(device.count==1 && other.count==1 && !holds(&other));
    hold(&device,&queue,true);abandon();letGo();           // a connection that stays open keeps them for good
    CHECK(device.count==2 && queue.count==2 && !holds(&queue));
    hold(nullptr,&queue,true);
    CHECK(queue.count==2 && !holds(&queue));
    std::puts("frame_layer ok");
    return 0;
}
