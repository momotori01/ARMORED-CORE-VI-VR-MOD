#pragma once
#include <windows.h>
#include <MinHook.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <mutex>
#include <string>

// Opt-in offline garage telemetry only. Match the four installed archives by
// file identity. Never inspect bytes or record names of unrelated files.
namespace ac6::corereads {
struct File {
    DWORD volume{},hi{},lo{};
    bool matches(const BY_HANDLE_FILE_INFORMATION& info) const {
        return (hi || lo) && volume==info.dwVolumeSerialNumber &&
            hi==info.nFileIndexHigh && lo==info.nFileIndexLow;
    }
};
struct Sample {
    ULONGLONG tick;
    long long offset;
    DWORD bytes;
    unsigned archive;
};
inline std::array<File,4> archives{};
inline std::array<Sample,4096> events{};
inline std::mutex mutex;
inline unsigned count=0,dropped=0;
inline decltype(&ReadFile) original=nullptr;
inline ULONGLONG start{};
inline std::wstring target;
inline std::atomic<bool> recording{false};

inline BOOL WINAPI measure(HANDLE h,LPVOID dst,DWORD size,LPDWORD done,LPOVERLAPPED pos){
    if(size && recording.load(std::memory_order_relaxed)){
        DWORD error=GetLastError();
        BY_HANDLE_FILE_INFORMATION info{};
        if(GetFileType(h)==FILE_TYPE_DISK && GetFileInformationByHandle(h,&info)){
            for(unsigned i=0;i<archives.size();++i) if(archives[i].matches(info)){
                long long offset=-1;
                if(pos && pos->OffsetHigh<64) offset=(static_cast<long long>(pos->OffsetHigh)<<32)|pos->Offset;
                if(!pos){
                    // Win32 documents FILE_CURRENT + 0 as a position query.
                    // Never seek away or attempt to restore a shared cursor.
                    LARGE_INTEGER at{};
                    if(SetFilePointerEx(h,{},&at,FILE_CURRENT)) offset=at.QuadPart;
                }
                std::lock_guard lock(mutex);
                if(count<events.size()) events[count++]={GetTickCount64()-start,offset,size,i};
                else ++dropped;
                break;
            }
        }
        SetLastError(error);
    }
    return original(h,dst,size,done,pos);
}

inline bool begin(const std::wstring& folder){
    wchar_t path[1024]{};
    auto n=GetModuleFileNameW(nullptr,path,1024);
    if(!n || n>=1024 || !wcsrchr(path,L'\\')) return false;
    std::wstring game(path,wcsrchr(path,L'\\')+1);
    for(unsigned i=0;i<archives.size();++i){
        auto name=game+L"Data"+std::to_wstring(i)+L".bdt";
        HANDLE h=CreateFileW(name.c_str(),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
        if(h==INVALID_HANDLE_VALUE) return false;
        BY_HANDLE_FILE_INFORMATION info{};
        bool ok=GetFileInformationByHandle(h,&info)!=FALSE;
        CloseHandle(h);
        if(!ok) return false;
        archives[i]={info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow};
    }
    target=folder+L"core-reads.csv";
    FILE* out=_wfopen(target.c_str(),L"wb");
    if(!out) return false;
    fprintf(out,"ms,archive,requested_offset,requested_bytes,dropped\n");
    fclose(out);
    start=GetTickCount64();
    auto status=MH_Initialize();
    if(status!=MH_OK && status!=MH_ERROR_ALREADY_INITIALIZED) return false;
    auto entry=reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"ReadFile"));
    if(!entry || MH_CreateHook(entry,reinterpret_cast<void*>(measure),
         reinterpret_cast<void**>(&original))!=MH_OK || MH_EnableHook(entry)!=MH_OK) return false;
    recording=true;
    return true;
}

inline void frame(const std::wstring& folder){
    static bool started=begin(folder);
    static unsigned written=0;
    static ULONGLONG previous=0;
    if(!started || !recording) return;
    auto now=GetTickCount64()-start;
    if(now-previous<250) return;
    previous=now;
    static std::array<Sample,4096> temp;
    unsigned n,missed;
    {
        std::lock_guard lock(mutex);
        n=count;missed=dropped;
        std::copy_n(events.begin(),n,temp.begin());
        count=dropped=0;
    }
    if(written+n>=250000 || now>300000) recording=false;
    if(!n) return;
    FILE* out=_wfopen(target.c_str(),L"ab");
    if(!out){recording=false;return;}
    for(unsigned i=0;i<n;++i){
        auto& e=temp[i];
        fprintf(out,"%llu,Data%u.bdt,%lld,%lu,%u\n",e.tick,e.archive,e.offset,e.bytes,i?0:missed);
    }
    fclose(out);
    written+=n;
}
} // namespace ac6::corereads
