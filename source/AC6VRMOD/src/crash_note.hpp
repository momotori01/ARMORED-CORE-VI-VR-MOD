#pragma once
// AC6VR.crash.txt: where and how the game went down, for the bug report. On 12-26 a friend's game ended at +0x12C3AB0, and nothing told which part had been
// asked for. Only a crash that nobody takes: this is the filter that Windows asks last, after every handler of the game, of me3 and of the add-on, and the one
// that stood there before is asked as well. Should that one take it after all, the note is taken back.
//
// What is written: the kind of exception, addresses as module+offset, the registers, what lies on the stack only where it points into a module, the scene.
// Never: pieces of memory, names of folders or people, the number of a Steam account (quiet()).
//
// The thread that crashed may hold any lock, that of the heap or of the loader too, and may have no stack left. So it only copies two records and waits, at
// most kWait. A thread made at the start does the rest, with a file that is open already, in memory that is there already, without the C runtime.
// Not seen here: a program that ends itself (fast fail, abort, a broken heap that Windows itself finds), and a thread whose rsp is no stack any more. Windows writes
// those down (report.txt, "Crash").
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <cstdint>

namespace ac6::crashnote {
constexpr DWORD kWait = 3000;                       // ms, for the thread that crashed
constexpr unsigned kNear = 0x400, kUp = 0x8000;     // bytes of the stack: everything in a module; then only what comes after a call
constexpr unsigned kMost = 40, kSteps = 32;         // of the second; and of the way back

// Once a frame from the add-on. -1: not known.
struct Scene {
    std::atomic<int> mission{-1}, stage{-1}, state{-1}, crew{-1};
    std::atomic<uint64_t> at{};                     // GetTickCount64
    void put(int newMission, int newState) { mission = newMission, state = newState, at = GetTickCount64(); }
};
inline Scene scene;

// snprintf asks for the heap the first time a thread uses it.
class Text {
public:
    Text& put(const char* s) { while (*s) add(*s++); return *this; }
    Text& hex(uint64_t v, int digits = 1) {
        int n = 16;
        while (n > digits && !(v >> (n * 4 - 4))) --n;
        while (n--) add("0123456789abcdef"[v >> (n * 4) & 15]);
        return *this;
    }
    Text& dec(int64_t v, int digits = 1) {
        char t[24];
        int n = 0;
        uint64_t u = v < 0 ? add('-'), uint64_t(0) - uint64_t(v) : uint64_t(v);
        for (; u || n < digits; u /= 10) t[n++] = char('0' + u % 10);
        while (n) add(t[--n]);
        return *this;
    }
    Text& time(const SYSTEMTIME& t) { return dec(t.wYear, 4).put("-").dec(t.wMonth, 2).put("-").dec(t.wDay, 2).put(" ").dec(t.wHour, 2).put(":").dec(t.wMinute, 2).put(":").dec(t.wSecond, 2); }
    void clear() { size_ = 0, text_[0] = 0; }
    const char* data() const { return text_; }
    unsigned size() const { return size_; }
private:
    void add(char c) { if (size_ + 1 < sizeof text_) text_[size_++] = c, text_[size_] = 0; }
    char text_[48 << 10]{};
    unsigned size_ = 0;
};

// A value that reads as text, or is the number of a person or a lobby in Steam: a register can hold eight letters of a name. `address`: there is memory at
// it. Four letters look like an address below 4 GB, where the game keeps much of what it has: those stay when they are one.
inline bool quiet(uint64_t v, bool address = false) {
    if (const auto top = v >> 52; top == 0x011 || top == 0x018) return true;
    unsigned letters = 0, high = 0, wide = 0;
    bool plain = true, pairs = true, over = false;
    for (int i = 0; i < 8; ++i) {
        const auto c = uint8_t(v >> i * 8);
        if (!c) over = true;
        else if (over || c < 0x20 || c == 0x7f) plain = false;
        else ++letters, high += c > 0x7f;
    }
    bool ended = false;
    for (int i = 0; i < 4; ++i) {
        const auto c = uint16_t(v >> i * 16);
        if (v >> 36 == 0x7ff) pairs = false;        // where Windows puts its DLLs: 7ff0 and up are letters of Chinese, too
        if (!c) ended = true;
        else if (!ended && (c >= 0x20 && c < 0x7f || c >= 0x3040 && c < 0x3100 || c >= 0x4e00 && c < 0xa000)) ++wide;
        else pairs = false;
    }
    if (plain && letters > 4 || pairs && wide > 2) return true;
    return !(address && !(v & 7)) && (plain && letters == 4 && !high || pairs && wide == 2);
}

namespace detail {
using Query = LONG(NTAPI*)(HANDLE, PVOID, int, PVOID, SIZE_T, PSIZE_T);
using Thread = LONG(NTAPI*)(HANDLE, int, PVOID, ULONG, PULONG);
struct Name { USHORT size, most; wchar_t* text; };
struct Known { uint64_t base; char name[48]; };
struct State {
    HANDLE file = INVALID_HANDLE_VALUE, wake{}, done{};
    std::atomic<DWORD> writer{}, holder{};
    std::atomic<LPTOP_LEVEL_EXCEPTION_FILTER> before{};
    std::atomic<unsigned> taken{};                  // how often another one had taken the place
    std::atomic<bool> back{};
    std::atomic<DWORD> beat{5000};
    Query query{};
    Thread thread{};
    EXCEPTION_RECORD record{};
    CONTEXT context{}, walk{};
    SYSTEMTIME started{};
    char version[24]{};
    uint32_t build{};
    wchar_t list[1100]{};
    Known known[48]{};
    unsigned names{};
    uint64_t path[300]{};
    Text head, text;
};
inline State s;

inline bool read(uint64_t from, void* to, size_t n) {
    SIZE_T got{};
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(from), to, n, &got) && got == n;
}
constexpr DWORD kCode = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
struct Place { uint64_t base{}; bool image{}, code{}; };
inline Place place(uint64_t at) {
    MEMORY_BASIC_INFORMATION m{};
    if (at < 0x10000 || at >> 47 || !VirtualQuery(reinterpret_cast<const void*>(at), &m, sizeof m) || m.State != MEM_COMMIT) return {};
    return {uint64_t(m.AllocationBase), m.Type == MEM_IMAGE, (m.Protect & kCode) != 0};
}
// Windows knows from which file a piece of memory comes. The list of the modules would need the lock of the loader.
inline const char* name(uint64_t base) {
    for (unsigned i = 0; i < s.names; ++i) if (s.known[i].base == base) return s.known[i].name;
    if (s.names == sizeof s.known / sizeof *s.known) return "?";
    auto& k = s.known[s.names++];
    k.base = base, k.name[0] = '?', k.name[1] = 0;
    SIZE_T got{};
    if (!s.query || s.query(GetCurrentProcess(), reinterpret_cast<PVOID>(base), 2, s.path, sizeof s.path, &got) < 0) return k.name;
    const auto& n = *reinterpret_cast<const Name*>(s.path);
    unsigned begin = 0, end = n.size / 2, to = 0;
    for (unsigned i = 0; i < end; ++i) if (n.text[i] == L'\\') begin = i + 1;
    for (; begin < end && to < sizeof k.name - 1; ++begin) k.name[to++] = n.text[begin] > 0x20 && n.text[begin] < 0x7f ? char(n.text[begin]) : '?';
    k.name[to] = 0;
    return k.name;
}
// " name+0x123" for what lies in a module, " code at ..." for a piece of code outside of one: hooks (the log tells which is where).
inline bool where(Text& t, uint64_t at, bool loose = true) {
    const auto p = place(at);
    if (p.image) return t.put(" ").put(name(p.base)).put("+0x").hex(at - p.base), true;
    if (p.code && loose) return t.put(" code at ").hex(at, 16), true;
    return false;
}
inline bool afterCall(uint64_t at) {
    uint8_t b[7];
    if (!read(at - 7, b, 7)) return false;
    if (b[2] == 0xe8) return true;
    for (int n = 2; n <= 7; ++n) {
        const uint8_t* c = b + 7 - n;
        if (c[0] != 0xff || (c[1] >> 3 & 7) != 2) continue;
        const int mod = c[1] >> 6, rm = c[1] & 7;
        const bool sib = mod != 3 && rm == 4;
        if (sib && n < 3) continue;
        if (n == 2 + sib + (mod == 1 ? 1 : mod == 2 || !mod && (rm == 5 || sib && (c[2] & 7) == 5) ? 4 : 0)) return true;
    }
    return false;
}
inline const char* kind(DWORD code) {
    switch (code) {
    case EXCEPTION_ACCESS_VIOLATION: return " (access violation)";
    case EXCEPTION_IN_PAGE_ERROR: return " (a page could not be read from the disk)";
    case EXCEPTION_ILLEGAL_INSTRUCTION: return " (illegal instruction)";
    case EXCEPTION_PRIV_INSTRUCTION: return " (privileged instruction)";
    case EXCEPTION_STACK_OVERFLOW: return " (no stack left)";
    case EXCEPTION_INT_DIVIDE_BY_ZERO: return " (division by zero)";
    case EXCEPTION_BREAKPOINT: return " (breakpoint)";
    case 0xe06d7363: return " (a C++ exception)";
    default: return "";
    }
}
inline void write(const Text& t, bool fresh) {
    if (s.file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER to{};
    DWORD n{};
    SetFilePointerEx(s.file, to, nullptr, fresh ? FILE_BEGIN : FILE_END);
    WriteFile(s.file, t.data(), t.size(), &n, nullptr);
    SetEndOfFile(s.file);
}
inline void facts(DWORD thread) {
    auto& t = s.text;
    const auto& r = s.record;
    const auto& c = s.context;
    SYSTEMTIME now;
    GetLocalTime(&now);
    t.clear();
    t.put(s.head.data()).put("Crash    ").time(now).put("  ").hex(r.ExceptionCode, 8).put(kind(r.ExceptionCode));
    if ((r.ExceptionCode == EXCEPTION_ACCESS_VIOLATION || r.ExceptionCode == EXCEPTION_IN_PAGE_ERROR) && r.NumberParameters >= 2) {
        t.put(r.ExceptionInformation[0] == 0 ? ", reading " : r.ExceptionInformation[0] == 1 ? ", writing " : ", running ");
        if (quiet(r.ExceptionInformation[1], true)) t.put("an address that reads as text");
        else t.hex(r.ExceptionInformation[1], 16);
    }
    t.put("\r\nAt      ");
    if (!where(t, uint64_t(r.ExceptionAddress))) t.put(" no code: ").hex(uint64_t(r.ExceptionAddress), 16);
    t.put("\r\nThread   ").dec(thread);
    if (HANDLE h = OpenThread(THREAD_QUERY_INFORMATION, FALSE, thread)) {
        uint64_t begin{};
        if (s.thread && s.thread(h, 9, &begin, sizeof begin, nullptr) >= 0) t.put(", began at").put(where(t, begin) ? "" : " ?");
        CloseHandle(h);
    }
    t.put("\r\nBefore  ").put(where(t, uint64_t(s.before.load())) ? "" : " ?").put(", ").dec(s.taken);         // the filter that was there, and how often the place had to be taken again
    const int state = scene.state;
    const uint64_t at = scene.at;
    t.put("\r\nScene    mission=").dec(scene.mission).put(" stage=").dec(scene.stage);
    if (state >= 0) t.put(" known=").dec(state & 1).put(" cut=").dec(state >> 1 & 1).put(" loading=").dec(state >> 2 & 1).put(" paused=").dec(state >> 3 & 1).put(" control=").dec(state >> 4 & 1).put(" scene=").dec(state >> 5 & 1).put(" film=").dec(state >> 6 & 1);
    t.put(" together=").dec(scene.crew);
    if (at) t.put(", seen ").dec(int64_t(GetTickCount64() - at)).put(" ms before");
    t.put("\r\n\r\nRegisters. Behind the arrow: what the first eight bytes there point to, where that is in a module\r\n");
    const struct { const char* name; uint64_t v; } all[] = {{"rip", c.Rip}, {"rsp", c.Rsp}, {"rbp", c.Rbp}, {"rax", c.Rax}, {"rbx", c.Rbx}, {"rcx", c.Rcx}, {"rdx", c.Rdx}, {"rsi", c.Rsi}, {"rdi", c.Rdi},
        {"r8 ", c.R8}, {"r9 ", c.R9}, {"r10", c.R10}, {"r11", c.R11}, {"r12", c.R12}, {"r13", c.R13}, {"r14", c.R14}, {"r15", c.R15}};
    for (const auto& one : all) {
        t.put(one.name).put(" ");
        if (quiet(one.v, place(one.v).base != 0)) { t.put("reads as text or a number of Steam, left out\r\n"); continue; }
        t.hex(one.v, 16);
        where(t, one.v);
        uint64_t first{};
        if (one.v != c.Rip && read(one.v, &first, 8) && place(first).image) t.put(" ->"), where(t, first);
        t.put("\r\n");
    }
    t.put("flags ").hex(c.EFlags, 8).put("\r\n");
    write(t, true);
}
// Everything on the stack that points into a module, then further up what a call has left there. Old values lie between the new ones.
inline void stack() {
    auto& t = s.text;
    t.clear();
    t.put("\r\nStack from rsp on. *: comes after a call\r\n");
    static uint64_t page[64];
    unsigned more = 0;
    for (unsigned at = 0; at < kUp && more < kMost; at += sizeof page) {
        if (!read(s.context.Rsp + at, page, sizeof page)) {
            // Up to the end of the stack, which ends with a page.
            unsigned got = 0;
            while (got < 64 && read(s.context.Rsp + at + got * 8, page + got, 8)) ++got;
            if (!got) break;
            for (unsigned i = got; i < 64; ++i) page[i] = 0;
        }
        for (unsigned i = 0; i < 64 && more < kMost; ++i) {
            const uint64_t v = page[i];
            const unsigned off = at + i * 8;
            const auto p = place(v);
            if (!p.image && !p.code) continue;
            const bool call = p.code && afterCall(v);
            if (off >= kNear && (!call || !more++ && (t.put("Further up, only after a call\r\n"), false))) continue;
            t.put(call ? "* +" : "  +").hex(off, 4);
            where(t, v);
            t.put("\r\n");
        }
    }
    write(t, false);
}
// The way back by the tables that the compiler left for it. Last: this part may ask for locks of Windows, and it believes what lies on the stack.
inline void way() {
    auto& t = s.text;
    t.clear();
    t.put("\r\nWay back\r\n");
    auto& c = s.walk;
    MEMORY_BASIC_INFORMATION m{};
    const uint64_t low = c.Rsp;
    VirtualQuery(reinterpret_cast<const void*>(low), &m, sizeof m);
    const uint64_t high = uint64_t(m.BaseAddress) + m.RegionSize;
    __try {
        // As Windows itself does it: what is in no table is taken for a function that has put nothing on the stack. So it finds the way again above a
        // hook of ours, too, whose piece of code stands in no table (midhook).
        for (unsigned i = 0, tries = 0; i < kSteps && tries < 4096; ++tries) {
            const bool code = place(c.Rip).code;
            if (code || !tries) {
                t.dec(i++, 2).put(" ");
                if (!code) t.put(" no code");
                else where(t, c.Rip);
                t.put("\r\n");
            }
            if (c.Rsp < low || c.Rsp + 8 > high) break;
            DWORD64 base{};
            if (auto* f = RtlLookupFunctionEntry(c.Rip, &base, nullptr)) {
                PVOID data{};
                DWORD64 frame{};
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, c.Rip, f, &c, &data, &frame, nullptr);
            } else {
                if (!read(c.Rsp, &c.Rip, 8)) break;
                c.Rsp += 8;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { t.put("cannot be read further\r\n"); }
    write(t, false);
}
inline void heading(const char* more) {
    auto& t = s.head;
    t.clear();
    t.put("AC6VR ").put(s.version[0] ? s.version : "of the development folder").put(", add-on ").hex(s.build, 8).put("\r\nStart    ").time(s.started).put("\r\n");
    s.text.clear();
    s.text.put(t.data()).put(more);
}
inline void findVersion() {
    const HANDLE f = CreateFileW(s.list, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char b[512];
    DWORD n{};
    if (!ReadFile(f, b, sizeof b, &n, nullptr)) n = 0;
    CloseHandle(f);
    static constexpr char key[] = "\"version\":\"";
    constexpr unsigned size = sizeof key - 1;
    for (unsigned i = 0; i + size < n; ++i) {
        unsigned k = 0;
        while (k < size && b[i + k] == key[k]) ++k;
        if (k < size) continue;
        for (unsigned to = 0, j = i + size; j < n && to < sizeof s.version - 1; ++j) {
            const char c = b[j];
            if (!(c >= '0' && c <= '9' || c >= 'a' && c <= 'z' || c >= 'A' && c <= 'Z' || c == '.' || c == '-')) break;
            s.version[to++] = c;
        }
        return;
    }
}
inline LONG WINAPI last(EXCEPTION_POINTERS* p);
inline void stand() {
    const auto there = SetUnhandledExceptionFilter(last);
    if (there == last) return;
    s.before = there;
    ++s.taken;
}
inline DWORD WINAPI work(void*) {
    findVersion();
    static constexpr char none[] = "No crash was seen in this start.\r\n";
    heading(none);
    if (!s.holder) write(s.text, true);
    for (;;) {
        if (WaitForSingleObject(s.wake, s.beat) == WAIT_TIMEOUT) { stand(); continue; }      // whoever came later does not know of this one
        if (s.back.exchange(false)) {
            heading(none);
            write(s.text, true);
        } else {
            const DWORD thread = s.holder;
            s.walk = s.context;
            facts(thread);
            stack();
            way();
        }
        SetEvent(s.done);
    }
}
inline LONG goOn(EXCEPTION_POINTERS* p) {
    const auto next = s.before.load();
    return next && next != last && place(uint64_t(next)).code ? next(p) : EXCEPTION_CONTINUE_SEARCH;       // its module may be gone
}
inline void ask(EXCEPTION_POINTERS* p) {
    s.record = *p->ExceptionRecord;
    s.context = *p->ContextRecord;
    SetEvent(s.wake);
    WaitForSingleObject(s.done, kWait);
}
inline LONG WINAPI last(EXCEPTION_POINTERS* p) {
    const DWORD me = GetCurrentThreadId();
    DWORD holder = 0;
    if (me == s.writer) return EXCEPTION_CONTINUE_SEARCH;
    if (!s.holder.compare_exchange_strong(holder, me)) {
        if (holder == me) return EXCEPTION_CONTINUE_SEARCH;           // from the one before, which goes on to this one again
        WaitForSingleObject(s.done, kWait);                           // two at a time: the program must not end before the first is written down
        return goOn(p);
    }
    ask(p);
    const LONG answer = goOn(p);
    if (answer == EXCEPTION_CONTINUE_EXECUTION) {
        ResetEvent(s.done);
        s.back = true;
        SetEvent(s.wake);
        WaitForSingleObject(s.done, kWait);
        ResetEvent(s.done);
        s.holder = 0;
    }
    return answer;
}
// The outermost filter of a hook in the middle of the game's code. Its piece of code is in no table of Windows, which looks for a filter no further than that
// (the test shows it): the last place where a crash in what the hook calls can be seen, a function of the game's too. Nothing of ours further in has taken it.
inline LONG atEdge(EXCEPTION_POINTERS* p) {
    const DWORD me = GetCurrentThreadId();
    DWORD holder = 0;
    if (me != s.writer && s.holder.compare_exchange_strong(holder, me)) {
        ask(p);
        ResetEvent(s.done);
        s.holder = 0;                               // the last filter writes it again, should Windows find it after all
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace detail

// In the place of the handler of such a hook: edge<Regs> with an Edge<Regs> as its data.
template <class Regs> struct Edge { void (*handler)(Regs*, void*); void* data; };
template <class Regs> void edge(Regs* regs, void* one) {
    const auto* e = static_cast<const Edge<Regs>*>(one);
    __try { e->handler(regs, e->data); } __except (detail::atEdge(GetExceptionInformation())) {}
}

// `folder` ends with a backslash; `list`: contents.json of the package, for the version. The module of `inside` must stay for good. Can be called in DllMain.
inline bool install(const wchar_t* folder, const wchar_t* list, const void* inside, DWORD beat = 5000) {
    auto& s = detail::s;
    if (s.wake) return false;
    wchar_t path[1100];
    if (lstrlenW(folder) > 1000 || lstrlenW(list) > 1000) return false;
    lstrcpyW(path, folder);
    lstrcatW(path, L"AC6VR.crash.txt");
    lstrcpyW(s.list, list);
    s.beat = beat;
    GetLocalTime(&s.started);
    if (const HMODULE nt = GetModuleHandleW(L"ntdll.dll")) {
        s.query = reinterpret_cast<detail::Query>(GetProcAddress(nt, "NtQueryVirtualMemory"));
        s.thread = reinterpret_cast<detail::Thread>(GetProcAddress(nt, "NtQueryInformationThread"));
    }
    const auto base = detail::place(uint64_t(inside)).base;
    if (base) s.build = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew)->FileHeader.TimeDateStamp;
    s.file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (s.file == INVALID_HANDLE_VALUE) return false;
    s.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    s.wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    detail::heading("");
    DWORD id{};
    const HANDLE thread = s.done && s.wake ? CreateThread(nullptr, 256 << 10, detail::work, nullptr, CREATE_SUSPENDED, &id) : nullptr;
    if (!thread) return false;
    s.writer = id;
    detail::stand();
    s.taken = 0;
    SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
    ResumeThread(thread);
    CloseHandle(thread);
    return true;
}
inline unsigned taken() { return detail::s.taken; }
} // namespace ac6::crashnote
