// The note of a crash (src/crash_note.hpp): a program that is made to go down in every way there is, each time in a process of its own, and what it left.
#include "crash_note.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <string>
namespace note = ac6::crashnote;
namespace fs = std::filesystem;
static int bad = 0;
static void need(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "ok   " : "WRONG", what.c_str()); bad += !ok; }

// ---- what goes wrong
struct Part { virtual ~Part() = default; virtual int join(int) = 0; };
static int sink;
__declspec(noinline) static int joins(Part* one, int n) { sink += one->join(n); return sink + n; }           // a part whose memory is another's by now
__declspec(noinline) static int moves(Part* one, int n) { const int r = joins(one, n + 1); sink ^= r; return r; }
__declspec(noinline) static int writes(int* to) { *to = 7; return sink + 1; }
#pragma warning(push)
#pragma warning(disable : 4717)
__declspec(noinline) static int deeper(int n) { volatile char b[4000]; b[n % 4000] = char(n); return deeper(n + 1) + b[(n * 7) % 4000]; }
#pragma warning(pop)
static bool caught() { __try { writes(nullptr); } __except (EXCEPTION_EXECUTE_HANDLER) { return true; } return false; }
static LONG WINAPI game(EXCEPTION_POINTERS*) { sink += 100; return EXCEPTION_CONTINUE_SEARCH; }
static LONG WINAPI mends(EXCEPTION_POINTERS* p) {                          // somebody's filter that puts it right and goes on
    if (p->ExceptionRecord->ExceptionCode != 0xe0001234) return EXCEPTION_CONTINUE_SEARCH;
    return EXCEPTION_CONTINUE_EXECUTION;
}
static LPTOP_LEVEL_EXCEPTION_FILTER behind;
static LONG WINAPI ahead(EXCEPTION_POINTERS* p) { return behind ? behind(p) : EXCEPTION_CONTINUE_SEARCH; }     // came later, and asks the one that was there
// A hook in the middle of a function (midhook.cpp): a piece of code in no table of Windows, with a frame of its own, and in it something of ours goes down.
static void works(int* taken, void*) {
    if (!taken) { sink += moves(static_cast<Part*>(nullptr), 9); return; }
    *taken = caught() ? 1 : 2;
}
static int inside;
static note::Edge<int> onEdge{works, nullptr};
static void middle(void*) { note::edge<int>(&inside, &onEdge); note::edge<int>(nullptr, &onEdge); }
__declspec(noinline) static int hooked(void (*piece)(void*)) { piece(reinterpret_cast<void*>(middle)); return ++sink; }
static void (*piece())(void*) {
    static const uint8_t code[] = {0x9c, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x41, 0x50, 0x41, 0x51, 0x41, 0x52, 0x41, 0x53, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57,   // pushfq, push rax .. r15
        0x48, 0x81, 0xec, 0x08, 0x01, 0, 0, 0x48, 0x89, 0xe3, 0x48, 0x83, 0xe4, 0xf0, 0x48, 0x83, 0xec, 0x20,                       // sub rsp,264; mov rbx,rsp; and rsp,-16; sub rsp,32
        0x49, 0x89, 0xc8, 0x48, 0x89, 0xe7, 0xb9, 0x24, 0, 0, 0, 0x31, 0xc0, 0xf3, 0x48, 0xab, 0x41, 0xff, 0xd0, 0xcc};             // mov r8,rcx; rdi=rsp, 36 times 0: what xmm registers often hold; call r8
    void* at = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    memcpy(at, code, sizeof code);
    return reinterpret_cast<void (*)(void*)>(at);
}
static DWORD WINAPI second(void*) { writes(reinterpret_cast<int*>(0x20)); return 0; }
static void locked(CRITICAL_SECTION*& lock) {
    // The lock of the loader, as a DLL has it that goes down while it is being loaded.
    using Lock = LONG(NTAPI*)(ULONG, ULONG*, ULONG_PTR*);
    ULONG_PTR cookie{};
    if (auto f = reinterpret_cast<Lock>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrLockLoaderLock"))) f(0, nullptr, &cookie);
    lock = nullptr;
}

static int child(const std::wstring& folder, const std::string& how) {
    SetErrorMode(SEM_NOGPFAULTERRORBOX | SEM_FAILCRITICALERRORS);           // no window and no report of Windows: this is only a test
    SetUnhandledExceptionFilter(how == "mended" ? mends : game);
    if (!note::install((folder + L"\\").c_str(), (folder + L"\\contents.json").c_str(), &sink, 100)) return 90;
    note::scene.put(2010, 1 | 16 | 32);
    note::scene.stage = 4, note::scene.crew = 2;
    if (how != "at once") Sleep(60);
    static uint64_t dead[4]{0x4141, 2, 3, 4};
    uint64_t* table = dead;
    if (how == "nothing") return 0;
    if (how == "null" || how == "at once") return writes(nullptr);
    if (how == "part") return moves(reinterpret_cast<Part*>(&table), 3);
    if (how == "no code") { static uint64_t none[4]{}; table = none; return moves(reinterpret_cast<Part*>(&table), 3); }
    if (how == "own") {                                                     // taken where it happens: nobody's business
        return caught() ? 0 : 91;
    }
    if (how == "vectored") {
        AddVectoredExceptionHandler(1, [](EXCEPTION_POINTERS* p) -> LONG { return p->ExceptionRecord->ExceptionCode == 0xe0001234 ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH; });
        RaiseException(0xe0001234, 0, 0, nullptr);
        return 0;
    }
    if (how == "mended") { for (int i = 0; i < 3; ++i) RaiseException(0xe0001234, 0, 0, nullptr); return 0; }
    if (how == "mended, then not") { SetUnhandledExceptionFilter(mends); Sleep(300); RaiseException(0xe0001234, 0, 0, nullptr); return writes(reinterpret_cast<int*>(0x40)); }
    if (how == "heap") { HeapLock(GetProcessHeap()); return writes(nullptr); }
    if (how == "loader") { CRITICAL_SECTION* l; locked(l); return writes(nullptr); }
    if (how == "stack") return deeper(1);
    if (how == "thrown") throw std::runtime_error("nobody catches this one");
    if (how == "thread") { WaitForSingleObject(CreateThread(nullptr, 0, second, nullptr, 0, nullptr), INFINITE); return 0; }
    if (how == "many") { HANDLE all[8]; for (auto& t : all) t = CreateThread(nullptr, 0, second, nullptr, 0, nullptr); WaitForMultipleObjects(8, all, TRUE, INFINITE); return 0; }
    if (how == "replaced") { SetUnhandledExceptionFilter(game); Sleep(400); return writes(nullptr); }
    if (how == "in a ring") { behind = SetUnhandledExceptionFilter(ahead); Sleep(400); return writes(nullptr); }
    if (how == "stuck") { SuspendThread(OpenThread(THREAD_SUSPEND_RESUME, FALSE, note::detail::s.writer)); return writes(nullptr); }        // the writer never answers
    if (how == "hook") return hooked(piece());
    if (how == "names") {
        CONTEXT c{};
        c.ContextFlags = CONTEXT_FULL;
        RtlCaptureContext(&c);
        const char eight[] = "Hanako K";
        memcpy(&c.R12, eight, 8), c.R13 = 76561197960265728ull + 12345, c.R14 = 0x90ce592aull, c.R15 = uint64_t(&sink), c.Rbx = uint64_t(&dead);
        const wchar_t four[] = L"Taro";
        memcpy(&c.Rsi, four, 8);
        c.Rcx = 0x64636261;
        uint64_t stack[600]{};
        memcpy(stack + 500, eight, 8), stack[501] = uint64_t(&second);
        c.Rsp = uint64_t(stack + 500);
        c.Rip = 0;
        EXCEPTION_RECORD what{};
        what.ExceptionCode = EXCEPTION_ACCESS_VIOLATION;
        EXCEPTION_POINTERS both{&what, &c};
        return note::detail::last(&both) == EXCEPTION_CONTINUE_SEARCH && sink >= 100 ? 0 : 93;     // the filter before was asked, too
    }
    return 92;
}

// ---- the other side
struct Ran { DWORD code; double ms; std::string text; };
static Ran run(const std::wstring& self, const fs::path& folder, const std::string& how) {
    fs::create_directories(folder);
    std::ofstream(folder / "contents.json", std::ios::binary) << "{\"version\":\"42v\",\"repository\":\"\",\"files\":[]}";
    std::wstring line = L"\"" + self + L"\" --child \"" + folder.wstring() + L"\" \"" + std::wstring(how.begin(), how.end()) + L"\"";
    STARTUPINFOW si{sizeof si};
    PROCESS_INFORMATION pi{};
    LARGE_INTEGER a, b, f;
    QueryPerformanceFrequency(&f), QueryPerformanceCounter(&a);
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return {1, 0, ""};
    DWORD code = 0xdead;
    if (WaitForSingleObject(pi.hProcess, 20000) != WAIT_OBJECT_0) TerminateProcess(pi.hProcess, 0xdead);
    WaitForSingleObject(pi.hProcess, 5000);
    QueryPerformanceCounter(&b);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
    std::ifstream in(folder / "AC6VR.crash.txt", std::ios::binary);
    return {code, double(b.QuadPart - a.QuadPart) * 1000 / double(f.QuadPart), {std::istreambuf_iterator<char>(in), {}}};
}
int wmain(int argc, wchar_t** argv) {
    wchar_t self[1024];
    GetModuleFileNameW(nullptr, self, 1024);
    if (argc == 4 && !wcscmp(argv[1], L"--child")) {
        std::string how;
        for (auto* p = argv[3]; *p; ++p) how += char(*p);
        return child(argv[2], how);
    }
    const bool kept = argc > 1;
    const fs::path top = kept ? fs::path(argv[1]) : fs::temp_directory_path() / ("crash note " + std::to_string(GetCurrentProcessId()));
    const std::string exe = fs::path(self).filename().string(), none = "No crash was seen in this start.";
    const auto has = [](const Ran& r, const std::string& what) { return r.text.find(what) != std::string::npos; };
    const auto line = [](const Ran& r, const std::string& begin) { const auto i = r.text.find("\r\n" + begin); return i == std::string::npos ? std::string() : r.text.substr(i + 2, r.text.find("\r\n", i + 2) - i - 2); };
    const auto go = [&](const char* how) { return run(self, top / how, how); };

    // Text and numbers
    note::Text t;
    need(std::string(t.put("a").hex(0x12ab).put(" ").hex(5, 4).put(" ").dec(-120).put(" ").dec(7, 2).put(" ").dec(0).put(" ").dec(INT64_MIN).data()) == "a12ab 0005 -120 07 0 -9223372036854775808", "numbers");
    for (int i = 0; i < 60000; ++i) t.put("x");
    need(t.size() == (48 << 10) - 1 && t.data()[t.size()] == 0, "a text that is too long only ends");
    const auto of = [](const char* s) { uint64_t v{}; memcpy(&v, s, strnlen(s, 8)); return v; };
    need(note::quiet(of("Hanako K")) && note::quiet(of("Bobby")) && note::quiet(of("abcd")) && note::quiet(of("\xe5\xa4\xaa\xe9\x83\x8e")) && note::quiet(0x006f007200610054ull) && note::quiet(0x90ce592aull) && note::quiet(76561197960265728ull + 1) &&
         note::quiet(0x0186000012345678ull), "names and numbers of Steam are not shown");
    need(!note::quiet(0x1412c3ab0ull) && !note::quiet(0x7ff854039700ull) && !note::quiet(0x7fff54039700ull) && !note::quiet(0x5ca8b8c0ull, true) && !note::quiet(0xd4808f30ull) && !note::quiet(0x2e0000000ull) && !note::quiet(0x1f3a4b5c6d0ull) && !note::quiet(0) && !note::quiet(0xffffffffffffffffull >> 1) &&
         !note::quiet(0x40) && !note::quiet(0x33445550, true) && note::quiet(0x33445550) && note::quiet(of("Bobby"), true), "addresses are");

    const auto begins = [&](const Ran& r) { return r.text.rfind("AC6VR 42v, add-on ", 0) == 0 && has(r, "\r\nStart    20"); };
    auto r = go("nothing");
    need(r.code == 0 && begins(r) && has(r, none) && !has(r, "Crash "), "a start without a crash says so");
    r = go("null");
    need(r.code == 0xc0000005 && begins(r) && !has(r, none), "Windows still sees the crash");
    need(line(r, "Crash ").find("c0000005 (access violation), writing 0000000000000000") != std::string::npos, "what it was: " + line(r, "Crash "));
    need(line(r, "At ").rfind("At       " + exe + "+0x", 0) == 0 && has(r, "Thread   ") && has(r, ", began at " + exe + "+0x"), "where: " + line(r, "At "));
    need(has(r, "Scene    mission=2010 stage=4 known=1 cut=0 loading=0 paused=0 control=1 scene=1 film=0 together=2, seen "), "the scene: " + line(r, "Scene"));
    need(r.ms < 15000, "at once: " + std::to_string(int(r.ms)) + " ms");
    r = go("part");
    // The three functions, one after the other, and the part whose table is no table.
    unsigned calls = 0, steps = 0;
    for (size_t i = 0; (i = r.text.find("* +", i)) != std::string::npos; ++i) ++calls;
    if (const auto w = r.text.find("Way back\r\n"); w != std::string::npos) for (size_t i = w; (i = r.text.find(exe + "+0x", i)) != std::string::npos; ++i) ++steps;
    need(r.code == 0xc0000005 && calls >= 3 && calls <= 168 && steps >= 5, "the way back: " + std::to_string(calls) + " after a call, " + std::to_string(steps) + " steps in the program");
    need(has(r, "-> " + exe + "+0x") || has(r, "rcx "), "registers");
    unsigned registers = 0;
    for (const char* name : {"rip ", "rsp ", "rbp ", "rax ", "rbx ", "rcx ", "rdx ", "rsi ", "rdi ", "r8  ", "r9  ", "r10 ", "r11 ", "r12 ", "r13 ", "r14 ", "r15 ", "flags "}) registers += line(r, name) != "";
    need(registers == 18, "all registers: " + std::to_string(registers));
    r = go("no code");
    need(r.code == 0xc0000005 && has(r, "running 0000000000000000") && has(r, "At       no code: 0000000000000000") && has(r, "00  no code\r\n01  " + exe + "+0x"), "a call to nowhere, and who called: " + line(r, "01"));
    r = go("at once");
    need(r.code == 0xc0000005 && has(r, "Crash    ") && begins(r), "before the thread of the note has looked around");
    r = go("hook");
    const auto back = r.text.substr(std::min(r.text.size(), r.text.find("Way back")));
    unsigned above = 0;
    for (size_t i = back.find("code at "); i != std::string::npos && (i = back.find(exe + "+0x", i)) != std::string::npos; ++i) ++above;
    need(r.code == 0xc0000005 && has(r, "Crash ") && above >= 3, "in a hook, whose piece of code no table of Windows has: written, and " + std::to_string(above) + " steps above it");
    need(line(r, "Before ").rfind("Before   " + exe + "+0x", 0) == 0, "the filter that was there: " + line(r, "Before "));
    r = go("own");
    need(r.code == 0 && has(r, none) && !has(r, "Crash "), "taken where it happened: no note");
    r = go("vectored");
    need(r.code == 0 && has(r, none) && !has(r, "Crash "), "taken by a handler of the program: no note");
    r = go("mended");
    need(r.code == 0 && has(r, none) && !has(r, "Crash ") && begins(r), "taken by the filter that was there before: the note is taken back");
    r = go("mended, then not");
    need(r.code == 0xc0000005 && has(r, "writing 0000000000000040") && !has(r, "e0001234"), "and the next one is written: " + line(r, "Crash "));
    r = go("heap");
    need(r.code == 0xc0000005 && has(r, "Way back") && r.ms < 15000, "with the lock of the heap: " + std::to_string(int(r.ms)) + " ms");
    r = go("loader");
    need(r.code == 0xc0000005 && has(r, "Way back") && r.ms < 15000, "with the lock of the loader: " + std::to_string(int(r.ms)) + " ms");
    r = go("stack");
    need(r.code == 0xc00000fd && has(r, "c00000fd (no stack left)") && has(r, "Way back"), "no stack left: " + line(r, "Crash "));
    r = go("thrown");
    need(r.code != 0 && r.code != 0xdead && has(r, "e06d7363 (a C++ exception)"), "thrown and not caught: " + line(r, "Crash "));
    r = go("thread");
    need(r.code == 0xc0000005 && has(r, "writing 0000000000000020"), "another thread");
    r = go("many");
    need(r.code == 0xc0000005 && has(r, "Way back") && r.text.find("Crash ") == r.text.rfind("Crash ") && r.ms < 15000, "eight at a time: one note, " + std::to_string(int(r.ms)) + " ms");
    r = go("replaced");
    need(r.code == 0xc0000005 && has(r, "Crash "), "another filter took the place: it is taken again, and that one is asked, too");
    r = go("in a ring");
    need(r.code == 0xc0000005 && has(r, "Crash ") && r.ms < 15000, "two filters that ask each other: it ends");
    r = go("stuck");
    need(r.code == 0xc0000005 && r.ms > 2500 && r.ms < 18000, "the thread of the note does not answer: the game still ends, after " + std::to_string(int(r.ms)) + " ms");
    r = go("names");
    need(r.code == 0 && has(r, "r12 reads as text") && has(r, "r13 reads as text") && has(r, "r14 reads as text") && has(r, "rsi reads as text") && has(r, "rcx reads as text") && line(r, "r15 ").find(exe + "+0x") != std::string::npos,
         "names in the registers are left out: " + line(r, "r12"));
    need(!has(r, "Hanako") && !has(r, "4b206f6b616e6148") && !has(r, "11000010000") && has(r, "  +0008 " + exe + "+0x"), "and on the stack: " + line(r, "  +"));
    wchar_t user[256]{};
    DWORD n = 256;
    GetEnvironmentVariableW(L"USERNAME", user, n);
    unsigned folders = 0;
    for (const auto& one : fs::directory_iterator(top)) {
        std::ifstream in(one.path() / "AC6VR.crash.txt", std::ios::binary);
        const std::string all{std::istreambuf_iterator<char>(in), {}};
        folders += all.find('\\') != std::string::npos || all.find(":/") != std::string::npos || all.size() > 40000;
        for (const char c : all) if (!(c == '\r' || c == '\n' || c >= 0x20 && c < 0x7f)) { ++folders; break; }
    }
    need(!folders, "no name of a folder in any of them, nothing but plain letters");
    std::error_code e;
    if (!kept) fs::remove_all(top, e);
    std::printf("crash note: %d wrong\n", bad);
    return bad != 0;
}
