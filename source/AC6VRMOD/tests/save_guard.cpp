// The guard of the ordinary save, on real files in a folder of its own: through a made-up import table that lies as the game's does, and through
// the import table of this very program. What the game does with its save is taken from its exe: 0x142F07D50 (the copy ".bak"), 0x142A518E0 (open).
#include "save_guard.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <new>
#include <thread>
#include <vector>
namespace g = ac6::saveguard;
using g::Fn; using g::Place;

namespace {
int wrong = 0;
void need(bool ok, const char* what, int line) { if (!ok) { ++wrong; std::printf("WRONG %d: %s\n", line, what); } }
#define NEED(x) need((x), #x, __LINE__)

std::wstring root;
std::vector<std::string> told; std::mutex telling;
void tell(const char* line) { std::lock_guard one(telling); told.emplace_back(line); }
void fresh() { auto& s = g::state(); s.~State(); new (&s) g::State; told.clear(); }
void counts() { auto& s = g::state(); s.sent = s.refused = s.read = 0; }

void put(const std::wstring& p, const char* t) { std::ofstream f(p.c_str(), std::ios::binary); f << t; }
bool there(const std::wstring& p) { std::ifstream f(p.c_str()); return f.good(); }
std::vector<std::wstring> folder(const std::wstring& dir) {   // a search through the folder is none of the guard's business
    std::vector<std::wstring> out; WIN32_FIND_DATAW d; const auto h = FindFirstFileW((dir + L"*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return out;
    do if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.emplace_back(d.cFileName); while (FindNextFileW(h, &d));
    FindClose(h); return out;
}

// ---- names
void names() {
    const auto known = g::choose(L"AC60000.ac6vr"), unknown = g::choose(L"");
    std::wstring to;
    const auto at = [&](const wchar_t* p, const g::Names& n) { to.clear(); return g::find(p, n, &to); };
    NEED(at(L"C:\\a\\ArmoredCore6\\1\\AC60000.sl2", known) == Place::ordinary && to == L"C:\\a\\ArmoredCore6\\1\\AC60000.ac6vr");
    NEED(at(L"C:/a/ac60000.SL2.bak", known) == Place::ordinary && to == L"C:/a/AC60000.ac6vr.bak");
    NEED(at(L"AC60000.sl2.tmp", known) == Place::ordinary && to == L"AC60000.ac6vr.tmp");
    NEED(at(L"\\\\?\\C:\\a\\AC60000.sl2", known) == Place::ordinary && to == L"\\\\?\\C:\\a\\AC60000.ac6vr");
    NEED(at(L"C:\\AC60000.sl2\\x.txt", known) == Place::other);            // a folder of that name
    for (auto* p : {L"C:\\a\\AC60000.ac6vr", L"C:\\a\\AC60000.ac6vr.bak", L"C:\\a\\AC60000.ac6vrtest", L"C:\\a\\AC60000.sl2x", L"C:\\a\\*.sl2", L"C:\\a\\AC60000.sl?", L"", L"\\",
                    L"C:\\a\\GraphicsConfig.xml", L"Data0.bdt"}) { NEED(at(p, known) == Place::other); NEED(at(p, unknown) == Place::other); }
    // Another name for the same file, a stream in it, the short name, another number: no name of ours to give, so not to be written.
    for (auto* p : {L"a\\AC60000.sl2 ", L"a\\AC60000.sl2.", L"a\\AC60000.sl2.bak ", L"a\\AC60000.sl2.bak.", L"a\\AC60000.sl2:x", L"a\\AC6000~1.SL2", L"a\\AC60001.sl2"}) NEED(at(p, known) == Place::barred && to.empty());
    NEED(at(L"a\\AC60000.sl2", unknown) == Place::barred && at(L"a\\AC60000.sl2.bak", unknown) == Place::barred);
    for (auto* n : {L"AC60000.ac6vr", L"MyVR.co2", L"\x53CB\x4EBA.save"}) NEED(g::choose(n).chosen == n);
    for (auto* n : {L"", L"AC60000.sl2", L"x.SL2.y", L"a\\b", L"a/b", L"C:x", L"a*", L"x.", L"x ", L"a\nb"}) NEED(g::choose(n).chosen.empty());
    NEED(g::choose(std::wstring(65, L'a')).chosen.empty());
    // The trial can only ever name the test's own copy.
    NEED(g::choose(L"AC60000.ac6vr", L"AC60000.ac6vr").trial.empty() && g::choose(L"", L"AC60000.sl2").trial.empty());
    const auto trial = g::choose(L"AC60000.ac6vrtest", L"AC60000.ac6vrtest");
    NEED(at(L"a\\AC60000.ac6vrtest", trial) == Place::barred && at(L"a\\AC60000.ac6vrtest.bak", trial) == Place::barred && at(L"a\\AC60000.ac6vr", trial) == Place::other);
    NEED(at(L"a\\AC60000.sl2", trial) == Place::ordinary);                // the ordinary one stays guarded
    NEED(!g::writes(GENERIC_READ, OPEN_EXISTING, 0) && !g::writes(FILE_READ_ATTRIBUTES | SYNCHRONIZE | READ_CONTROL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN) && !g::writes(0, OPEN_EXISTING, 0));
    for (DWORD a : {DWORD(GENERIC_WRITE), DWORD(GENERIC_ALL), DWORD(MAXIMUM_ALLOWED), DWORD(DELETE), DWORD(FILE_APPEND_DATA), DWORD(FILE_WRITE_DATA), DWORD(FILE_WRITE_ATTRIBUTES)}) NEED(g::writes(GENERIC_READ | a, OPEN_EXISTING, 0));
    for (DWORD d : {CREATE_NEW, CREATE_ALWAYS, OPEN_ALWAYS, TRUNCATE_EXISTING}) NEED(g::writes(GENERIC_READ, d, 0));
    NEED(g::writes(GENERIC_READ, OPEN_EXISTING, FILE_FLAG_DELETE_ON_CLOSE));
}

// ---- a made-up game: its import table lies as the real one does, four bytes off and across the processor's lines
struct Call { const void *a{}, *b{}; DWORD x{}, y{}, z{}; int n{}; } last;
HANDLE WINAPI rCreateW(LPCWSTR p, DWORD a, DWORD, LPSECURITY_ATTRIBUTES, DWORD d, DWORD f, HANDLE) { last = {p, nullptr, a, d, f, last.n + 1}; SetLastError(77); return HANDLE(5); }
HANDLE WINAPI rCreateA(LPCSTR p, DWORD a, DWORD, LPSECURITY_ATTRIBUTES, DWORD d, DWORD f, HANDLE) { last = {p, nullptr, a, d, f, last.n + 1}; return HANDLE(6); }
BOOL WINAPI rOne(LPCWSTR p) { last = {p, nullptr, 0, 0, 0, last.n + 1}; return 7; }
BOOL WINAPI rCopy(LPCWSTR p, LPCWSTR q, BOOL f) { last = {p, q, DWORD(f), 0, 0, last.n + 1}; return 8; }
BOOL WINAPI rMove(LPCWSTR p, LPCWSTR q) { last = {p, q, 0, 0, 0, last.n + 1}; return 9; }
BOOL WINAPI rMoveEx(LPCWSTR p, LPCWSTR q, DWORD f) { last = {p, q, f, 0, 0, last.n + 1}; return 10; }
BOOL WINAPI rSet(LPCWSTR p, DWORD a) { last = {p, nullptr, a, 0, 0, last.n + 1}; return 11; }
DWORD WINAPI rGet(LPCWSTR p) { last = {p, nullptr, 0, 0, 0, last.n + 1}; return 12; }
BOOL WINAPI rGetEx(LPCWSTR p, GET_FILEEX_INFO_LEVELS, LPVOID o) { last = {p, o, 0, 0, 0, last.n + 1}; return 13; }
HANDLE WINAPI rFind(LPCWSTR p, LPWIN32_FIND_DATAW o) { last = {p, o, 0, 0, 0, last.n + 1}; return HANDLE(14); }
HANDLE WINAPI rFindEx(LPCWSTR p, FINDEX_INFO_LEVELS, LPVOID o, FINDEX_SEARCH_OPS, LPVOID, DWORD f) { last = {p, o, f, 0, 0, last.n + 1}; return HANDLE(15); }
struct Game {
    static constexpr uint32_t table = 0x7C, names = 0x400, text = 0x800;   // 0x..7C: as 0x1453C9D7C, across a line
    uint8_t* at{}; uint8_t* elsewhere{};
    uint64_t was[13]{};
    explicit Game(bool apart, DWORD page = PAGE_READONLY) {
        at = static_cast<uint8_t*>(VirtualAlloc(nullptr, 0x3000, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
        IMAGE_DOS_HEADER dos{}; dos.e_magic = IMAGE_DOS_SIGNATURE; dos.e_lfanew = 0x100; std::memcpy(at, &dos, sizeof(dos));
        IMAGE_NT_HEADERS64 nt{}; nt.Signature = IMAGE_NT_SIGNATURE; nt.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR64_MAGIC; nt.OptionalHeader.SizeOfImage = 0x3000;
        nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT] = {0x1000, 60}; std::memcpy(at + 0x100, &nt, sizeof(nt));
        IMAGE_IMPORT_DESCRIPTOR d[3]{};
        d[0].Name = d[1].Name = 0x1F00; std::memcpy(at + 0x1F00, "KERNEL32.dll", 13);
        d[0].FirstThunk = 0x1100;                                           // one without names: to be passed over
        d[1].OriginalFirstThunk = 0x1000 + names; d[1].FirstThunk = 0x2000 + table; std::memcpy(at + 0x1000, d, sizeof(d));
        const void* f[13]{&rCreateW, &rCreateA, &rOne, &rCopy, &rMove, &rMoveEx, &rSet, &rGet, &rGetEx, &rFind, &rFindEx, &CloseHandle, &CloseHandle};
        if (apart) {   // Windows' functions four gigabytes and more away from ours
            for (uint64_t up = 0x10; up < 0x4000 && !elsewhere; ++up) elsewhere = static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>((up << 32) + 0x7FFF0000), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE));
            for (int i = 0; i < 11; ++i) { const uint8_t jump[]{0xFF, 0x25, 0, 0, 0, 0}; std::memcpy(elsewhere + 16 * i, jump, 6); std::memcpy(elsewhere + 16 * i + 6, &f[i], 8); f[i] = elsewhere + 16 * i; }
        }
        for (uint64_t i = 0; i < 13; ++i) {
            uint64_t name = i == 12 ? uint64_t(1) << 63 | 5 : 0x1000 + text + 32 * i;
            const char* as = i < 11 ? g::kNames[i] : "CloseHandle"; if (i < 12) std::memcpy(at + name + 2, as, std::strlen(as));
            std::memcpy(at + 0x1000 + names + 8 * i, &name, 8); std::memcpy(at + 0x2000 + table + 8 * i, &f[i], 8); was[i] = reinterpret_cast<uint64_t>(f[i]);
        }
        const uint8_t seven[]{0xB8, 7, 0, 0, 0, 0xC3}; std::memcpy(at + 0x2800, seven, 6);     // a function in the page of the table
        DWORD o; VirtualProtect(at + 0x2000, 0x1000, page, &o);
    }
    DWORD page() const { MEMORY_BASIC_INFORMATION m{}; VirtualQuery(at + 0x2000, &m, sizeof(m)); return m.Protect; }
    uint64_t entry(int i) const { return g::detail::valueAt(at + 0x2000 + table + 8 * i); }
    template <class F> F* fn(Fn f) const { return reinterpret_cast<F*>(entry(int(f))); }
};

void madeUp(bool apart) {
    fresh(); last = {};
    Game game(apart);
    if (apart) NEED(game.elsewhere);
    std::atomic<bool> stop{}; std::atomic<int> torn{}, calls{};
    std::vector<std::thread> others;   // the game goes on while the entries change
    for (int i = 0; i < 3; ++i) others.emplace_back([&] {
        while (!stop) { const auto v = *reinterpret_cast<volatile uint64_t*>(game.at + 0x2000 + Game::table); if (v != game.was[0] && v != g::state().slots[0].now) ++torn; ++calls; } });
    while (calls < 1000) std::this_thread::yield();
    NEED(g::install(reinterpret_cast<HMODULE>(game.at), g::choose(L"AC60000.ac6vr"), tell) == 11);
    NEED(g::install(reinterpret_cast<HMODULE>(game.at), g::choose(L""), tell) == 11 && g::state().names.chosen == L"AC60000.ac6vr");   // a second time changes nothing
    stop = true; for (auto& t : others) t.join();
    NEED(torn == 0); NEED(g::intact() == 11);
    for (int i = 0; i < 11; ++i) { NEED(game.entry(i) != game.was[i]); NEED(game.entry(i) >> 32 == game.was[i] >> 32); }   // one stroke of four bytes is enough
    NEED(game.entry(11) == game.was[11] && game.entry(12) == game.was[12]);
    MEMORY_BASIC_INFORMATION m{}; VirtualQuery(game.at + 0x2000, &m, sizeof(m)); NEED(m.Protect == PAGE_READONLY);
    NEED(told.size() == 1 && told[0].find("11 of 11") != std::string::npos);

    // me3 at work: every call goes on just as it came, the very same pointers, and the answer and the last error come back untouched.
    const std::wstring own = L"C:\\g\\1\\AC60000.ac6vr", bak = own + L".bak"; const std::string ansi = "C:\\g\\1\\AC60000.ac6vr"; char out[600];
    SetLastError(1);
    NEED(game.fn<decltype(CreateFileW)>(Fn::createW)(own.c_str(), GENERIC_WRITE, 1, nullptr, OPEN_ALWAYS, 0x80, nullptr) == HANDLE(5) && GetLastError() == 77);
    NEED(last.a == own.c_str() && last.x == GENERIC_WRITE && last.y == OPEN_ALWAYS && last.z == 0x80);
    SetLastError(33);
    NEED(game.fn<decltype(CreateFileA)>(Fn::createA)(ansi.c_str(), GENERIC_READ, 1, nullptr, OPEN_EXISTING, 0, nullptr) == HANDLE(6) && last.a == ansi.c_str());
    NEED(game.fn<decltype(DeleteFileW)>(Fn::deleteW)(bak.c_str()) == 7 && last.a == bak.c_str());
    NEED(game.fn<decltype(CopyFileW)>(Fn::copyW)(own.c_str(), bak.c_str(), TRUE) == 8 && last.a == own.c_str() && last.b == bak.c_str() && last.x == 1);
    NEED(game.fn<decltype(MoveFileW)>(Fn::moveW)(own.c_str(), bak.c_str()) == 9 && last.a == own.c_str() && last.b == bak.c_str());
    NEED(game.fn<decltype(MoveFileExW)>(Fn::moveExW)(own.c_str(), nullptr, 4) == 10 && last.a == own.c_str() && !last.b && last.x == 4);
    NEED(game.fn<decltype(SetFileAttributesW)>(Fn::setAttributesW)(own.c_str(), 3) == 11 && last.a == own.c_str() && last.x == 3);
    NEED(game.fn<decltype(GetFileAttributesW)>(Fn::attributesW)(own.c_str()) == 12 && last.a == own.c_str());
    NEED(game.fn<decltype(GetFileAttributesExW)>(Fn::attributesExW)(own.c_str(), GetFileExInfoStandard, out) == 13 && last.a == own.c_str() && last.b == out);
    NEED(game.fn<decltype(FindFirstFileW)>(Fn::findW)(own.c_str(), reinterpret_cast<WIN32_FIND_DATAW*>(out)) == HANDLE(14) && last.a == own.c_str());
    NEED(game.fn<decltype(FindFirstFileExW)>(Fn::findExW)(own.c_str(), FindExInfoBasic, out, FindExSearchNameMatch, nullptr, 2) == HANDLE(15) && last.a == own.c_str() && last.x == 2);
    NEED(GetLastError() == 33); NEED(last.n == 11);
    NEED(game.fn<decltype(CreateFileW)>(Fn::createW)(nullptr, 0, 0, nullptr, OPEN_EXISTING, 0, nullptr) == HANDLE(5) && !last.a);
    NEED(g::state().sent == 0 && g::state().refused == 0 && g::state().read == 0 && told.size() == 1);
    // Taken back by somebody: it can be told.
    DWORD o; VirtualProtect(game.at + 0x2000, 0x1000, PAGE_READWRITE, &o); std::memcpy(game.at + 0x2000 + Game::table, &game.was[0], 8); NEED(g::intact() == 10);
}

// ---- the page that the table is in: left as it is when it can be written; and when code lies beside the table, that goes on running all the while
void pages() {
    using g::detail::opened;
    for (DWORD p : {PAGE_READWRITE, PAGE_WRITECOPY, PAGE_EXECUTE_READWRITE, PAGE_EXECUTE_WRITECOPY}) NEED(opened(p) == 0);
    for (DWORD p : {PAGE_EXECUTE, PAGE_EXECUTE_READ}) NEED(opened(p) == PAGE_EXECUTE_READWRITE);
    NEED(opened(PAGE_READONLY) == PAGE_READWRITE && opened(PAGE_READWRITE | PAGE_GUARD) == PAGE_READWRITE);
    for (DWORD p : {PAGE_READWRITE, PAGE_EXECUTE_READWRITE, PAGE_EXECUTE_READ}) {
        fresh(); Game game(false, p);
        const bool runs = p != PAGE_READWRITE;
        std::atomic<bool> stop{}; std::atomic<int> calls{}, wrongs{};
        std::vector<std::thread> others;
        const auto seven = reinterpret_cast<int (*)()>(game.at + 0x2800);
        if (runs) for (int i = 0; i < 3; ++i) others.emplace_back([&] { while (!stop) { if (seven() != 7) ++wrongs; ++calls; } });
        while (runs && calls < 1000) std::this_thread::yield();
        for (int round = 0; round < 60; ++round) {
            fresh(); NEED(g::install(reinterpret_cast<HMODULE>(game.at), g::choose(L"AC60000.ac6vr"), tell) == 11 && g::intact() == 11 && game.page() == p);
            char as[24]; std::snprintf(as, sizeof(as), "(page 0x%lX)", p); NEED(told.size() == 1 && told[0].find(as) != std::string::npos);
            DWORD o; if (p == PAGE_EXECUTE_READ) VirtualProtect(game.at + 0x2000, 0x1000, PAGE_EXECUTE_READWRITE, &o);
            std::memcpy(game.at + 0x2000 + Game::table, game.was, 88);
            if (p == PAGE_EXECUTE_READ) VirtualProtect(game.at + 0x2000, 0x1000, p, &o);
        }
        stop = true; for (auto& t : others) t.join();
        NEED(wrongs == 0);
    }
}

// ---- the game's own way with its save, through this program's import table (which the guard has changed)
struct Seen { bool backed{}, opened{}; DWORD error{}; };
Seen save(const std::wstring& file, const char* data, DWORD disposition = OPEN_ALWAYS) {
    Seen s; const auto bak = file + L".bak"; WIN32_FIND_DATAW d;
    if (const auto h = FindFirstFileW(file.c_str(), &d); h != INVALID_HANDLE_VALUE) {            // 0x142F07D50
        FindClose(h); bool clear = true;
        if (const auto b = FindFirstFileW(bak.c_str(), &d); b != INVALID_HANDLE_VALUE) { FindClose(b); clear = DeleteFileW(bak.c_str()) != 0; }
        s.backed = clear && CopyFileW(file.c_str(), bak.c_str(), TRUE);
    }
    const auto h = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, disposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) { s.error = GetLastError(); return s; }                        // 0x142A51A3F: keeps no handle and says so
    DWORD n; s.opened = true; WriteFile(h, data, DWORD(std::strlen(data)), &n, nullptr); SetEndOfFile(h); CloseHandle(h); return s;
}
std::string load(const std::wstring& file) {
    const auto h = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return "-";
    char b[64]{}; DWORD n{}; ReadFile(h, b, 63, &n, nullptr); CloseHandle(h); return {b, n};
}
struct Ordinary {   // the ordinary save and its copy: what is in them and when they were written
    std::wstring dir; FILETIME t[2]{};
    static FILETIME when(const std::wstring& p) {   // (a directory search: past the guard, which would show the other file)
        WIN32_FIND_DATAW d; const auto cut = p.find_last_of(L'\\'); const auto h = FindFirstFileW((p.substr(0, cut + 1) + L"*").c_str(), &d); FILETIME r{};
        if (h == INVALID_HANDLE_VALUE) return r;
        do if (p.substr(cut + 1) == d.cFileName) r = d.ftLastWriteTime; while (FindNextFileW(h, &d));
        FindClose(h); return r;
    }
    explicit Ordinary(std::wstring d) : dir(std::move(d)) {
        CreateDirectoryW(dir.c_str(), nullptr); put(dir + L"AC60000.sl2", "ORDINARY"); put(dir + L"AC60000.sl2.bak", "OLDER");
        t[0] = when(dir + L"AC60000.sl2"); t[1] = when(dir + L"AC60000.sl2.bak");
    }
    bool untouched() const {   // read past the guard
        const auto raw = [&](const wchar_t* n) { const auto h = g::detail::original(Fn::createW, &::CreateFileW)((dir + n).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) return std::string("-"); char b[64]{}; DWORD k{}; ReadFile(h, b, 63, &k, nullptr); CloseHandle(h); return std::string(b, k); };
        const auto a = when(dir + L"AC60000.sl2"), b = when(dir + L"AC60000.sl2.bak");
        return raw(L"AC60000.sl2") == "ORDINARY" && raw(L"AC60000.sl2.bak") == "OLDER" && !CompareFileTime(&a, &t[0]) && !CompareFileTime(&b, &t[1]);
    }
};

void files() {
    fresh();
    Ordinary one(root + L"76561190000000001\\"), friends(root + L"\x53CB\x4EBA\x8868\\"), first(root + L"first\\"), none(root + L"none\\"), trial(root + L"trial\\");   // the last letter ends in 0x5C in Shift-JIS
    put(one.dir + L"AC60000.ac6vr", "VR1");
    NEED(g::install(GetModuleHandleW(nullptr), g::choose(L"AC60000.ac6vr"), tell) >= 11); NEED(g::intact() >= 11);
    auto& s = g::state();
    const auto sl2 = one.dir + L"AC60000.sl2", vr = one.dir + L"AC60000.ac6vr";

    // me3 at work.
    auto r = save(vr, "VR2"); NEED(r.backed && r.opened && load(vr) == "VR2" && load(vr + L".bak") == "VR1" && one.untouched());
    NEED(s.sent == 0 && s.refused == 0 && s.read == 0);
    // me3's hooks are gone: the game asks for the ordinary save. It is given its own, with the copy too.
    NEED(load(sl2) == "VR2"); r = save(sl2, "VR3"); NEED(r.backed && r.opened && load(vr) == "VR3" && load(vr + L".bak") == "VR2" && one.untouched());
    r = save(sl2, "VR4", CREATE_ALWAYS); NEED(r.opened && load(vr) == "VR4" && one.untouched()); NEED(s.refused == 0 && s.read == 0 && s.sent > 0);
    // Its own copy is not there, the ordinary one is: the game must not take that one for it, or it would never make another.
    DeleteFileW((vr + L".bak").c_str()); r = save(sl2, "VR4"); NEED(r.backed && load(vr + L".bak") == "VR4" && one.untouched() && s.read == 0);
    // Half of them: the copy from one name to the other.
    DeleteFileW((vr + L".bak").c_str()); NEED(CopyFileW(vr.c_str(), (sl2 + L".bak").c_str(), TRUE) && load(vr + L".bak") == "VR4" && one.untouched());
    // Written beside it and put in its place at the end.
    const auto beside = one.dir + L"temp123.tmp";
    put(beside, "VR5"); NEED(MoveFileExW(beside.c_str(), sl2.c_str(), MOVEFILE_REPLACE_EXISTING) && load(vr) == "VR5" && one.untouched());
    { const auto h = CreateFileW((sl2 + L".tmp").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr); DWORD n; NEED(h != INVALID_HANDLE_VALUE); WriteFile(h, "VR6", 3, &n, nullptr); CloseHandle(h); }
    NEED(there(vr + L".tmp")); NEED(DeleteFileW(sl2.c_str()) && one.untouched()); NEED(MoveFileW((sl2 + L".tmp").c_str(), sl2.c_str()) && load(vr) == "VR6" && one.untouched());
    NEED(SetFileAttributesW(sl2.c_str(), FILE_ATTRIBUTE_READONLY) && (GetFileAttributesW(vr.c_str()) & FILE_ATTRIBUTE_READONLY) && SetFileAttributesW(sl2.c_str(), FILE_ATTRIBUTE_NORMAL) && one.untouched());
    // Names that stand for the same file: refused, not guessed.
    for (auto* n : {L"AC60000.sl2.", L"AC60000.sl2 ", L"AC60001.sl2", L"AC60000.sl2:x"})
        NEED(CreateFileW((one.dir + n).c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, 0, nullptr) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED && one.untouched());
    NEED(folder(one.dir).size() == 4);

    // A friend's PC: another folder, in letters of their own, and a name of their own for the save. Also by the old functions.
    s.names = g::choose(L"MyVR.co2"); r = save(friends.dir + L"AC60000.sl2", "F1"); NEED(r.opened && load(friends.dir + L"MyVR.co2") == "F1" && friends.untouched());
    if (GetACP() == 932 || GetACP() == CP_UTF8) {
        char a[1024]; WideCharToMultiByte(CP_ACP, 0, (friends.dir + L"AC60000.sl2").c_str(), -1, a, 1024, nullptr, nullptr); DWORD n;
        const auto h = CreateFileA(a, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); NEED(h != INVALID_HANDLE_VALUE); WriteFile(h, "F2", 2, &n, nullptr); CloseHandle(h);
        NEED(load(friends.dir + L"MyVR.co2") == "F2" && friends.untouched());
    } else std::printf("(no Japanese code page here: the old functions with Japanese names were not tried)\n");
    // The first time, before there is a save of its own: the ordinary one is read, and it is written into a new one.
    s.names = g::choose(L"AC60000.ac6vr"); counts(); NEED(load(first.dir + L"AC60000.sl2") == "ORDINARY" && s.read == 1);
    put(first.dir + L"x.tmp", "COPY"); NEED(CopyFileW((first.dir + L"x.tmp").c_str(), (first.dir + L"AC60000.sl2").c_str(), FALSE) && first.untouched() && load(first.dir + L"AC60000.ac6vr") == "COPY");
    r = save(first.dir + L"AC60000.sl2", "NEW"); NEED(r.opened && load(first.dir + L"AC60000.sl2") == "NEW" && first.untouched());

    // A new save is to begin (205): the empty file that keeps me3 from copying is not there for the game, by its own name (me3 has changed it) and by the
    // ordinary one, for every way of looking; the first write makes the save of it, and from then on it is one like any other. The ordinary one stays.
    {
        const auto sl = first.dir + L"AC60000.sl2", own = first.dir + L"AC60000.ac6vr"; const auto raw = [&](const std::wstring& p) { WIN32_FILE_ATTRIBUTE_DATA a{}; return g::detail::original(Fn::attributesExW, &::GetFileAttributesExW)(p.c_str(), GetFileExInfoStandard, &a) ? int(a.nFileSizeLow) : -1; };
        const auto empty = [&] { g::detail::original(Fn::deleteW, &::DeleteFileW)(own.c_str()); put(own, ""); s.begun = false; NEED(raw(own) == 0); };
        s.names = g::choose(L"AC60000.ac6vr");
        for (const auto& p : {sl, own, first.dir + L"ac60000.AC6VR"}) {
            empty(); WIN32_FILE_ATTRIBUTE_DATA a{}; WIN32_FIND_DATAW d{}; const auto none_ = [](bool ok) { return ok && GetLastError() == ERROR_FILE_NOT_FOUND; };
            for (const DWORD access : {DWORD(GENERIC_READ), DWORD(GENERIC_READ | GENERIC_WRITE)}) { SetLastError(0); NEED(none_(CreateFileW(p.c_str(), access, 0, nullptr, OPEN_EXISTING, 0, nullptr) == INVALID_HANDLE_VALUE)); }
            SetLastError(0); NEED(none_(GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES)); SetLastError(0); NEED(none_(!GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a)));
            SetLastError(0); NEED(none_(FindFirstFileW(p.c_str(), &d) == INVALID_HANDLE_VALUE)); SetLastError(0); NEED(none_(FindFirstFileExW(p.c_str(), FindExInfoStandard, &d, FindExSearchNameMatch, nullptr, 0) == INVALID_HANDLE_VALUE));
            SetLastError(0); NEED(none_(!CopyFileW(p.c_str(), (own + L".x").c_str(), FALSE)) && raw(own + L".x") == -1); SetLastError(0); NEED(none_(!MoveFileW(p.c_str(), (own + L".x").c_str())) && raw(own) == 0);
            NEED(first.untouched());
            const auto h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr); NEED(h != INVALID_HANDLE_VALUE); DWORD n;
            NEED(raw(own) == 0 && GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES && GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a));      // made, and nothing in it yet: there
            WriteFile(h, "BEGUN", 5, &n, nullptr); CloseHandle(h);
            NEED(raw(own) == 5 && load(sl) == "BEGUN" && load(own) == "BEGUN" && first.untouched());
            NEED(CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, 0, nullptr) == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_EXISTS && raw(own) == 5);      // not twice
            empty(); r = save(p, "SAVED"); NEED(r.opened && load(own) == "SAVED" && first.untouched());
            for (int way = 0; way < 3; ++way) {      // put in place from another file
                empty(); put(first.dir + L"x.tmp", "MOVED"); const auto x = first.dir + L"x.tmp";
                NEED((way == 0 ? MoveFileW(x.c_str(), p.c_str()) : way == 1 ? MoveFileExW(x.c_str(), p.c_str(), 0) : CopyFileW(x.c_str(), p.c_str(), TRUE)) && raw(own) == 5 && load(own) == "MOVED" && first.untouched());
            }
        }
        // Without this guard (AC6VRBoot.dll does not work): me3 alone, which changes every name of the ordinary kind (a stand-in for it here). The game gets the empty
        // file as it is; what it writes, the copy it keeps beside it, too, goes to the MOD's own name. The other way round, me3's change gone, is above: p == sl.
        {
            using namespace g::detail; const auto me3 = [](std::wstring p) { const auto at = p.rfind(L".sl2"); return p.replace(at, 4, L".ac6vr"); };
            for (const bool mark : {false, true}) {      // the game takes it for a new one, or for a damaged one and takes it away first
                empty(); const auto bak = sl + L".bak"; original(Fn::deleteW, &::DeleteFileW)(me3(bak).c_str());
                auto h = original(Fn::createW, &::CreateFileW)(me3(sl).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr); NEED(h != INVALID_HANDLE_VALUE);
                char b[8]; DWORD n = 9; NEED(ReadFile(h, b, 8, &n, nullptr) && n == 0); CloseHandle(h); NEED(first.untouched());
                if (mark) NEED(original(Fn::deleteW, &::DeleteFileW)(me3(sl).c_str()));
                original(Fn::copyW, &::CopyFileW)(me3(sl).c_str(), me3(bak).c_str(), FALSE);
                h = original(Fn::createW, &::CreateFileW)(me3(sl).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); NEED(h != INVALID_HANDLE_VALUE && WriteFile(h, "ALONE", 5, &n, nullptr)); CloseHandle(h);
                NEED(raw(own) == 5 && first.untouched());
            }
            original(Fn::deleteW, &::DeleteFileW)((own + L".bak").c_str());
        }
        // Another empty file is there, and so is an empty save under another name; without a name for this session's save nothing changes.
        put(first.dir + L"y.tmp", ""); NEED(GetFileAttributesW((first.dir + L"y.tmp").c_str()) != INVALID_FILE_ATTRIBUTES); empty(); NEED(GetFileAttributesW(own.c_str()) == INVALID_FILE_ATTRIBUTES); s.names = g::choose(L"MyVR.co2"); NEED(GetFileAttributesW(own.c_str()) != INVALID_FILE_ATTRIBUTES);
        s.names = g::choose(L""); NEED(GetFileAttributesW(own.c_str()) != INVALID_FILE_ATTRIBUTES && first.untouched());
        for (const auto* n : {L"x.tmp", L"y.tmp"}) g::detail::original(Fn::deleteW, &::DeleteFileW)((first.dir + n).c_str());
    }
    // The name is not known: the ordinary save can be read. Everything that would change it is refused with "access denied", as often as it is tried and from
    // several threads at once, and the game's own way goes on after it.
    s.names = g::choose(L""); counts(); const auto lone = none.dir + L"AC60000.sl2"; NEED(load(lone) == "ORDINARY");
    std::vector<std::thread> others; std::atomic<int> bad{};
    for (int i = 0; i < 4; ++i) others.emplace_back([&] { for (int k = 0; k < 100; ++k) { const auto q = save(lone, "BAD", k & 1 ? CREATE_ALWAYS : OPEN_ALWAYS); if (q.backed || q.opened || q.error != ERROR_ACCESS_DENIED) ++bad; } });
    for (auto& t : others) t.join();
    NEED(bad == 0); NEED(s.sent == 0 && s.refused >= 800 && none.untouched() && folder(none.dir).size() == 2);
    put(none.dir + L"x.tmp", "BAD");
    NEED(!CopyFileW((none.dir + L"x.tmp").c_str(), lone.c_str(), FALSE) && GetLastError() == ERROR_ACCESS_DENIED && !CopyFileW((none.dir + L"x.tmp").c_str(), (lone + L".bak").c_str(), FALSE) && none.untouched());
    NEED(!MoveFileExW((none.dir + L"x.tmp").c_str(), lone.c_str(), MOVEFILE_REPLACE_EXISTING) && GetLastError() == ERROR_ACCESS_DENIED && there(none.dir + L"x.tmp"));
    NEED(!MoveFileExW(lone.c_str(), nullptr, MOVEFILE_DELAY_UNTIL_REBOOT) && GetLastError() == ERROR_ACCESS_DENIED); NEED(!MoveFileW(lone.c_str(), (none.dir + L"y").c_str()) && GetLastError() == ERROR_ACCESS_DENIED);
    NEED(!DeleteFileW(lone.c_str()) && GetLastError() == ERROR_ACCESS_DENIED && !SetFileAttributesW(lone.c_str(), FILE_ATTRIBUTE_HIDDEN) && none.untouched());
    // The trial: the test's own copy is refused, the ordinary one goes where it always does.
    s.names = g::choose(L"AC60000.ac6vrtest", L"AC60000.ac6vrtest"); r = save(trial.dir + L"AC60000.ac6vrtest", "BAD"); NEED(!r.opened && r.error == ERROR_ACCESS_DENIED && folder(trial.dir).size() == 2);
    for (auto& l : told) { NEED(l.find("7656119") == std::string::npos && l.find('\\') == std::string::npos); }   // no line tells the player's number
    NEED(told.size() > 5 && told.size() <= 41);
    for (const auto* o : {&one, &friends, &first, &none, &trial}) {   // what was made here, by name
        for (const auto& n : folder(o->dir)) g::detail::original(Fn::deleteW, &::DeleteFileW)((o->dir + n).c_str());
        NEED(RemoveDirectoryW(o->dir.c_str()));
    }
    NEED(RemoveDirectoryW(root.c_str()));
}

// save_guard_test EXE: which entries it would change in that exe (the game's, from the disk). Nothing is started or changed.
int list(const char* path) {
    std::ifstream f(path, std::ios::binary); std::vector<char> d(std::istreambuf_iterator<char>(f), {}); if (d.size() < 4096) return 2;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(d.data() + reinterpret_cast<const IMAGE_DOS_HEADER*>(d.data())->e_lfanew); std::vector<uint8_t> image(nt->OptionalHeader.SizeOfImage);
    std::memcpy(image.data(), d.data(), nt->OptionalHeader.SizeOfHeaders); const auto* sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; ++i) std::memcpy(image.data() + sec[i].VirtualAddress, d.data() + sec[i].PointerToRawData, std::min(sec[i].SizeOfRawData, sec[i].Misc.VirtualSize));
    int n = 0; g::entries(image.data(), [&](Fn fn, uint64_t rva) { ++n; std::printf("%-22s 0x%llX\n", g::kNames[size_t(fn)], nt->OptionalHeader.ImageBase + rva); }); std::printf("%d entries\n", n); return n ? 0 : 1;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) return list(argv[1]);
    wchar_t t[600]; GetTempPathW(600, t); root = std::wstring(t) + L"ac6vr-save-guard-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()) + L"\\";
    if (!CreateDirectoryW(root.c_str(), nullptr)) return 2;
    names(); madeUp(false); madeUp(true); pages(); files();
    std::printf(wrong ? "%d wrong\n" : "save guard: all ok\n", wrong);
    return wrong ? 1 : 0;
}
