#pragma once
// Keeps the game's hands off the ordinary save. me3 gives this mod's session a save of its own by changing the name inside the game's
// own functions; the game puts its code back now and then (seen with a hook of ours, 2026-12-25), and from that moment on it would write
// AC60000.sl2. Here the game's own table of imported functions is changed instead: data, not code, and nobody's calls but the game's.
// While me3 does its work the ordinary name never comes this way, and every call is passed on exactly as it came.
#include <windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace ac6::saveguard {

struct Names {
    std::wstring chosen;   // what this session's save is called ("AC60000.ac6vr"). Empty: not known, and then nothing may be written
    std::wstring trial;    // a test only: a save (a copy of its own) that is refused, to see what the game does then
};
inline constexpr std::wstring_view kOrdinary = L"AC60000.sl2", kKind = L".sl2", kTrial = L"AC60000.ac6vrtest";

enum class Place : uint8_t {
    other,      // nothing of ours to look after
    ordinary,   // the ordinary save, or what the game puts beside it (.bak)
    barred      // a save under a name that we cannot give another one: it may be read
};

namespace detail {
constexpr wchar_t low(wchar_t c) noexcept { return c >= L'A' && c <= L'Z' ? wchar_t(c + 32) : c; }
constexpr bool same(std::wstring_view a, std::wstring_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) if (low(a[i]) != low(b[i])) return false;
    return true;
}
constexpr bool starts(std::wstring_view text, std::wstring_view with) noexcept {
    return text.size() >= with.size() && same(text.substr(0, with.size()), with);
}
// What may follow the save's name: nothing, or a further ending. "x.sl2 " and "x.sl2." are the same file to Windows, "x.sl2:y" is in it.
constexpr bool plainEnding(std::wstring_view tail) noexcept {
    return tail.empty() || (tail[0] == L'.' && tail.size() > 1 && tail.back() != L'.' && tail.back() != L' ' &&
                            tail.find(L':') == tail.npos);
}
constexpr bool ends(std::wstring_view tail) noexcept {
    return tail.empty() || tail[0] == L'.' || tail[0] == L' ' || tail[0] == L':';
}
}  // namespace detail

// A name for a save: a plain file name, and not itself one of the ordinary kind.
constexpr bool usable(std::wstring_view name) noexcept {
    if (name.empty() || name.size() > 64 || name.back() == L'.' || name.back() == L' ') return false;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] < 32 || std::wstring_view(L"\\/:*?\"<>|").find(name[i]) != std::wstring_view::npos) return false;
        if (detail::starts(name.substr(i), kKind)) return false;
    }
    return true;
}
inline Names choose(std::wstring_view chosen, std::wstring_view trial = {}) {
    Names n;
    if (usable(chosen)) n.chosen = chosen;
    if (detail::same(trial, kTrial)) n.trial = trial;
    return n;
}

// Which file this is. `instead` is filled for an ordinary save whose other name is known; its first `bare` letters are the save itself,
// without a further ending.
inline Place find(std::wstring_view path, const Names& names, std::wstring* instead = nullptr, size_t* bare = nullptr) {
    const auto cut = path.find_last_of(L"\\/");
    const auto name = cut == path.npos ? path : path.substr(cut + 1);
    if (name.find_first_of(L"*?") != name.npos) return Place::other;   // a search through the folder
    if (!names.trial.empty() && detail::starts(name, names.trial) && detail::ends(name.substr(names.trial.size()))) return Place::barred;
    if (detail::starts(name, kOrdinary) && detail::plainEnding(name.substr(kOrdinary.size()))) {
        if (names.chosen.empty()) return Place::barred;
        if (instead) {
            instead->assign(path.substr(0, path.size() - name.size()));
            instead->append(names.chosen);
            if (bare) *bare = instead->size();
            instead->append(name.substr(kOrdinary.size()));
        }
        return Place::ordinary;
    }
    for (size_t i = 0; i < name.size(); ++i)
        if (detail::starts(name.substr(i), kKind) && detail::ends(name.substr(i + kKind.size()))) return Place::barred;
    return Place::other;
}

// Whether opening a file this way can change it or make it.
constexpr bool writes(DWORD access, DWORD disposition, DWORD flags) noexcept {
    constexpr DWORD changing = GENERIC_WRITE | GENERIC_ALL | MAXIMUM_ALLOWED | DELETE | WRITE_DAC | WRITE_OWNER | FILE_WRITE_DATA |
                               FILE_APPEND_DATA | FILE_WRITE_EA | FILE_WRITE_ATTRIBUTES;
    return (access & changing) || disposition != OPEN_EXISTING || (flags & FILE_FLAG_DELETE_ON_CLOSE);
}

// Every function of Windows that the game's exe imports and that takes the path of a file (1.09: no ReplaceFile, CopyFileEx, CreateFile2).
enum class Fn : unsigned { createW, createA, deleteW, copyW, moveW, moveExW, setAttributesW, attributesW, attributesExW, findW, findExW, count };
inline constexpr std::array<const char*, size_t(Fn::count)> kNames{"CreateFileW", "CreateFileA", "DeleteFileW", "CopyFileW", "MoveFileW",
    "MoveFileExW", "SetFileAttributesW", "GetFileAttributesW", "GetFileAttributesExW", "FindFirstFileW", "FindFirstFileExW"};

using Tell = void (*)(const char* line);
struct Slot { uint8_t* at{}; uintptr_t now{}; };
struct State {
    Names names;
    Tell tell{};
    std::array<std::atomic<uintptr_t>, size_t(Fn::count)> original{};
    std::array<Slot, 2 * size_t(Fn::count)> slots{};
    unsigned slotCount{};
    std::atomic<uint32_t> sent{}, refused{}, read{};   // sent to the other name; refused; the ordinary save read
    std::atomic<uint32_t> written[2]{};                 // lines in the log: about reading, about writing
    std::atomic<bool> begun{};                          // this session's save has something in it, or the game has made it: it is there from then on
};
inline State& state() { static State s; return s; }

namespace detail {
// What happens with one path. `path` is the caller's own pointer as long as nothing has to be changed.
struct Way { const wchar_t* path{}; std::wstring own; bool refuse{}; };

inline void tell(Fn fn, const wchar_t* path, bool changes, const char* what) noexcept {
    auto& s = state();
    if (!s.tell || s.written[changes].fetch_add(1, std::memory_order_relaxed) >= 20) return;
    // The name alone: the folder has the player's number in it.
    char name[96]{}, line[256];
    const std::wstring_view all(path);
    const auto cut = all.find_last_of(L"\\/");
    const auto last = cut == all.npos ? all : all.substr(cut + 1);
    for (size_t i = 0; i < last.size() && i + 1 < sizeof(name); ++i) name[i] = last[i] > 31 && last[i] < 127 ? char(last[i]) : '?';
    std::snprintf(line, sizeof(line), "Save guard: the game's %s came with %s: %s", kNames[size_t(fn)], name, what);
    s.tell(line);
}
template <class F> F* original(Fn fn, F* usual) noexcept {
    const auto p = state().original[size_t(fn)].load(std::memory_order_acquire);
    return p ? reinterpret_cast<F*>(p) : usual;
}
struct KeepError {   // looking a name up leaves no trace in the game's last error
    DWORD was = GetLastError();
    ~KeepError() { SetLastError(was); }
};
// The settings app puts an empty file in the place of this session's save when a new one is to begin (tools/Launcher.cs, BeginSave), so that me3
// makes no copy of the ordinary save. For the game that file is not there: it begins as on a PC without a save, and its first write fills the file.
inline bool isChosen(const wchar_t* path) noexcept {
    const auto& chosen = state().names.chosen;
    if (!path || chosen.empty()) return false;
    const std::wstring_view all(path);
    const auto cut = all.find_last_of(L"\\/");
    return same(cut == all.npos ? all : all.substr(cut + 1), chosen);
}
inline bool blank(const wchar_t* path) noexcept {
    auto& begun = state().begun;
    if (begun.load(std::memory_order_acquire) || !isChosen(path)) return false;
    KeepError keep;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!original(Fn::attributesExW, &::GetFileAttributesExW)(path, GetFileExInfoStandard, &a) ||
        !a.dwFileAttributes || a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return false;      // a file that is there always has some
    if (!a.nFileSizeHigh && !a.nFileSizeLow) return true;
    begun.store(true, std::memory_order_release);
    return false;
}
// The game makes the file itself: between that and its first byte it must find it.
inline HANDLE made(HANDLE h, const wchar_t* path, DWORD disposition) noexcept {
    KeepError keep;
    if (h != INVALID_HANDLE_VALUE && (disposition == CREATE_ALWAYS || disposition == OPEN_ALWAYS) && isChosen(path)) state().begun.store(true, std::memory_order_release);
    return h;
}
template <class R> R gone(R value) noexcept { SetLastError(ERROR_FILE_NOT_FOUND); return value; }
// The path a call goes on with. Something that writes never gets the ordinary save, whatever goes wrong here.
inline void lead(Way& way, Fn fn, const wchar_t* path, bool changes) noexcept {
    way.path = path;
    if (!path) return;
    KeepError keep;
    auto& s = state();
    try {
        size_t bare = 0;
        const auto place = find(path, s.names, &way.own, &bare);
        if (place == Place::other) return;
        if (changes) {
            if (place == Place::ordinary) {
                way.path = way.own.c_str();
                s.sent.fetch_add(1, std::memory_order_relaxed);
                tell(fn, path, changes, "sent to this session's own save");
            } else {
                way.refuse = true;
                s.refused.fetch_add(1, std::memory_order_relaxed);
                tell(fn, path, changes, "refused");
            }
            return;
        }
        // Read what was written: this session's own save and what lies beside it, once there is one. Until then the ordinary one, as me3
        // begins with a copy of it.
        if (place == Place::ordinary &&
            original(Fn::attributesW, &::GetFileAttributesW)(way.own.substr(0, bare).c_str()) != INVALID_FILE_ATTRIBUTES) {
            way.path = way.own.c_str();
            s.sent.fetch_add(1, std::memory_order_relaxed);
            tell(fn, path, changes, "read from this session's own save");
        } else {
            s.read.fetch_add(1, std::memory_order_relaxed);
            tell(fn, path, changes, "read as it is");
        }
    } catch (...) {
        way.path = path;
        way.refuse = changes;
    }
}
template <class R> R no(R value) noexcept { SetLastError(ERROR_ACCESS_DENIED); return value; }

inline HANDLE WINAPI createW(LPCWSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags,
                             HANDLE like) noexcept {
    Way way;
    lead(way, Fn::createW, path, writes(access, disposition, flags));
    if (way.refuse) return no(INVALID_HANDLE_VALUE);
    if (disposition != CREATE_ALWAYS && disposition != OPEN_ALWAYS && blank(way.path)) {
        if (disposition != CREATE_NEW) return gone(INVALID_HANDLE_VALUE);
        disposition = CREATE_ALWAYS;
    }
    return made(original(Fn::createW, &::CreateFileW)(way.path, access, share, security, disposition, flags, like), way.path, disposition);
}
inline HANDLE WINAPI createA(LPCSTR path, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES security, DWORD disposition, DWORD flags,
                             HANDLE like) noexcept {
    // Through the wide name: in Japanese text a byte of a letter can look like a backslash.
    wchar_t wide[1024];
    bool known = false;
    Way way;
    if (path) {
        KeepError keep;
        known = MultiByteToWideChar(AreFileApisANSI() ? CP_ACP : CP_OEMCP, 0, path, -1, wide, 1024) > 0;
    }
    if (known) lead(way, Fn::createA, wide, writes(access, disposition, flags));
    if (way.refuse) return no(INVALID_HANDLE_VALUE);
    if (known && disposition != CREATE_ALWAYS && disposition != OPEN_ALWAYS && blank(way.path)) {
        if (disposition != CREATE_NEW) return gone(INVALID_HANDLE_VALUE);
        disposition = CREATE_ALWAYS;
    }
    if (known && way.path != wide)
        return made(original(Fn::createW, &::CreateFileW)(way.path, access, share, security, disposition, flags, like), way.path, disposition);
    return made(original(Fn::createA, &::CreateFileA)(path, access, share, security, disposition, flags, like), known ? way.path : nullptr, disposition);
}
inline BOOL WINAPI deleteW(LPCWSTR path) noexcept {
    Way way;
    lead(way, Fn::deleteW, path, true);
    return way.refuse ? no(FALSE) : original(Fn::deleteW, &::DeleteFileW)(way.path);
}
inline BOOL WINAPI copyW(LPCWSTR from, LPCWSTR to, BOOL fail) noexcept {
    Way a, b;
    lead(a, Fn::copyW, from, false);
    lead(b, Fn::copyW, to, true);
    if (b.refuse) return no(FALSE);
    if (blank(a.path)) return gone(FALSE);
    return original(Fn::copyW, &::CopyFileW)(a.path, b.path, fail && !blank(b.path));
}
inline BOOL WINAPI moveW(LPCWSTR from, LPCWSTR to) noexcept {
    Way a, b;
    lead(a, Fn::moveW, from, true);
    lead(b, Fn::moveW, to, true);
    if (a.refuse || b.refuse) return no(FALSE);
    if (blank(a.path)) return gone(FALSE);
    if (blank(b.path)) return original(Fn::moveExW, &::MoveFileExW)(a.path, b.path, MOVEFILE_REPLACE_EXISTING);
    return original(Fn::moveW, &::MoveFileW)(a.path, b.path);
}
inline BOOL WINAPI moveExW(LPCWSTR from, LPCWSTR to, DWORD flags) noexcept {
    Way a, b;
    lead(a, Fn::moveExW, from, true);
    lead(b, Fn::moveExW, to, true);
    if (a.refuse || b.refuse) return no(FALSE);
    if (blank(a.path)) return gone(FALSE);
    return original(Fn::moveExW, &::MoveFileExW)(a.path, b.path, blank(b.path) ? flags | MOVEFILE_REPLACE_EXISTING : flags);
}
inline BOOL WINAPI setAttributesW(LPCWSTR path, DWORD attributes) noexcept {
    Way way;
    lead(way, Fn::setAttributesW, path, true);
    return way.refuse ? no(FALSE) : original(Fn::setAttributesW, &::SetFileAttributesW)(way.path, attributes);
}
inline DWORD WINAPI attributesW(LPCWSTR path) noexcept {
    Way way;
    lead(way, Fn::attributesW, path, false);
    if (blank(way.path)) return gone(INVALID_FILE_ATTRIBUTES);
    return original(Fn::attributesW, &::GetFileAttributesW)(way.path);
}
inline BOOL WINAPI attributesExW(LPCWSTR path, GET_FILEEX_INFO_LEVELS level, LPVOID out) noexcept {
    Way way;
    lead(way, Fn::attributesExW, path, false);
    if (blank(way.path)) return gone(FALSE);
    return original(Fn::attributesExW, &::GetFileAttributesExW)(way.path, level, out);
}
inline HANDLE WINAPI findW(LPCWSTR path, LPWIN32_FIND_DATAW out) noexcept {
    Way way;
    lead(way, Fn::findW, path, false);
    if (blank(way.path)) return gone(INVALID_HANDLE_VALUE);
    return original(Fn::findW, &::FindFirstFileW)(way.path, out);
}
inline HANDLE WINAPI findExW(LPCWSTR path, FINDEX_INFO_LEVELS level, LPVOID out, FINDEX_SEARCH_OPS search, LPVOID filter,
                             DWORD flags) noexcept {
    Way way;
    lead(way, Fn::findExW, path, false);
    if (blank(way.path)) return gone(INVALID_HANDLE_VALUE);
    return original(Fn::findExW, &::FindFirstFileExW)(way.path, level, out, search, filter, flags);
}
inline uintptr_t mine(Fn fn) noexcept {
    switch (fn) {
    case Fn::createW: return reinterpret_cast<uintptr_t>(&createW);
    case Fn::createA: return reinterpret_cast<uintptr_t>(&createA);
    case Fn::deleteW: return reinterpret_cast<uintptr_t>(&deleteW);
    case Fn::copyW: return reinterpret_cast<uintptr_t>(&copyW);
    case Fn::moveW: return reinterpret_cast<uintptr_t>(&moveW);
    case Fn::moveExW: return reinterpret_cast<uintptr_t>(&moveExW);
    case Fn::setAttributesW: return reinterpret_cast<uintptr_t>(&setAttributesW);
    case Fn::attributesW: return reinterpret_cast<uintptr_t>(&attributesW);
    case Fn::attributesExW: return reinterpret_cast<uintptr_t>(&attributesExW);
    case Fn::findW: return reinterpret_cast<uintptr_t>(&findW);
    case Fn::findExW: return reinterpret_cast<uintptr_t>(&findExW);
    case Fn::count: break;
    }
    return 0;
}

// What a page has to be made while an entry in it is changed; 0: it can be written as it is, and is left alone (so it is with the table of 1.09, a
// section of its own that is data, by the exe on the disk). A page that runs goes on running: another thread may be in it at that moment.
constexpr DWORD opened(DWORD now) noexcept {
    constexpr DWORD open = PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    constexpr DWORD runs = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((now & open) && !(now & PAGE_GUARD)) return 0;
    return now & runs ? PAGE_EXECUTE_READWRITE : PAGE_READWRITE;
}
inline uintptr_t valueAt(const uint8_t* at) noexcept { uintptr_t v; std::memcpy(&v, at, sizeof(v)); return v; }

// The entries of 1.09 lie across two lines of the processor's memory (0x1453C9D7C), so eight bytes cannot be changed at one stroke while
// another thread reads them. The upper four stay as they are, and the lower four are changed: that is one stroke. When our own function
// does not share the upper four with Windows', a jump to it goes into memory that does.
inline uint8_t* pageBeside(uintptr_t windows) noexcept {
    SYSTEM_INFO info{};
    GetSystemInfo(&info);
    const uintptr_t step = info.dwAllocationGranularity, first = (windows & ~uintptr_t{0xFFFFFFFF}) + step, last = first + 0xFFFFFFFF - 2 * step;
    const auto from = windows & ~(step - 1);
    MEMORY_BASIC_INFORMATION m{};
    const auto take = [&](uintptr_t at) noexcept -> uint8_t* {
        if (!VirtualQuery(reinterpret_cast<void*>(at), &m, sizeof(m)) || m.State != MEM_FREE) return nullptr;
        return static_cast<uint8_t*>(VirtualAlloc(reinterpret_cast<void*>(at), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    };
    for (uintptr_t d = step; d < 0x40000000; d += step) {
        if (from >= first + d) if (auto* p = take(from - d)) return p;
        if (from + d <= last) if (auto* p = take(from + d)) return p;
    }
    return nullptr;
}
}  // namespace detail

// The entries of `image`'s import table that belong to us, in the order of kNames. Nothing is changed.
template <class Each> void entries(const uint8_t* image, Each&& each) {
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
    if (!image || dos->e_magic != IMAGE_DOS_SIGNATURE) return;
    const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(image + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) return;
    const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    const auto size = nt->OptionalHeader.SizeOfImage;
    const auto inside = [&](uint64_t rva, uint64_t bytes) { return rva && rva + bytes <= size; };
    if (!inside(dir.VirtualAddress, sizeof(IMAGE_IMPORT_DESCRIPTOR))) return;
    for (uint64_t d = dir.VirtualAddress; inside(d, sizeof(IMAGE_IMPORT_DESCRIPTOR)); d += sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
        IMAGE_IMPORT_DESCRIPTOR one;
        std::memcpy(&one, image + d, sizeof(one));
        if (!one.Name || !one.FirstThunk) break;
        // (Some linkers leave the list of names out: then there is nothing to go by, and nothing is found.)
        for (uint64_t i = 0; inside(one.OriginalFirstThunk + 8 * i, 8) && inside(one.FirstThunk + 8 * i, 8); ++i) {
            const auto named = detail::valueAt(image + one.OriginalFirstThunk + 8 * i);
            if (!named) break;
            if (!inside(named + 2, 24)) continue;   // by its number: the top bit is set, so it is outside
            for (size_t f = 0; f < kNames.size(); ++f)
                if (!std::strcmp(reinterpret_cast<const char*>(image + named + 2), kNames[f])) each(Fn(f), one.FirstThunk + 8 * i);
        }
    }
}

// Once, before the game reads its save. Returns how many entries were changed. The entries are never given back: the game may be in one.
inline unsigned install(HMODULE module, Names names, Tell tell = nullptr) {
    auto& s = state();
    if (s.slotCount) return s.slotCount;
    s.names = std::move(names);
    s.tell = tell;
    auto* image = reinterpret_cast<uint8_t*>(module);
    uint8_t* page = nullptr;
    size_t used = 0;
    entries(image, [&](Fn fn, uint64_t rva) {
        if (s.slotCount == s.slots.size()) return;
        auto* at = image + rva;
        const auto was = detail::valueAt(at);
        auto to = detail::mine(fn);
        if (!was || reinterpret_cast<uintptr_t>(at) % 4) return;
        if (was >> 32 != to >> 32) {
            if (page && reinterpret_cast<uintptr_t>(page) >> 32 != was >> 32) return;
            if (!page && !(page = detail::pageBeside(was))) return;
            const uint8_t jump[]{0xFF, 0x25, 0, 0, 0, 0};
            std::memcpy(page + used, jump, 6);
            std::memcpy(page + used + 6, &to, 8);
            to = reinterpret_cast<uintptr_t>(page + used);
            used += 16;
        }
        s.slots[s.slotCount++] = {at, to};
        // The first one of a name is what our function goes on to; a second entry of the same name leads to the same.
        uintptr_t none = 0;
        s.original[size_t(fn)].compare_exchange_strong(none, was, std::memory_order_release);
    });
    DWORD before{};
    if (page) {
        VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &before);
        FlushInstructionCache(GetCurrentProcess(), page, used);
    }
    unsigned done = 0;
    DWORD table = 0;    // what the page of the first entry was
    for (unsigned i = 0; i < s.slotCount; ++i) {
        auto& slot = s.slots[i];
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(slot.at, &m, sizeof(m)) || m.State != MEM_COMMIT) continue;
        if (!table) table = m.Protect;
        const DWORD open = detail::opened(m.Protect);
        if (open && !VirtualProtect(slot.at, 4, open, &before)) continue;   // the four bytes that are changed: always in one page
        InterlockedExchange(reinterpret_cast<volatile LONG*>(slot.at), LONG(uint32_t(slot.now)));
        DWORD mine{};
        if (open) VirtualProtect(slot.at, 4, before, &mine);
        done += detail::valueAt(slot.at) == slot.now;
    }
    if (tell) {
        char line[200];
        std::snprintf(line, sizeof(line), "Save guard: %u of %u entries changed (page 0x%lX), this session's own save is %s%s", done, unsigned(kNames.size()),
                      table, s.names.chosen.empty() ? "not known (the ordinary one can only be read)" : "known", s.names.trial.empty() ? "" : ", TRIAL");
        tell(line);
    }
    return done;
}

// How many entries still lead to us.
[[nodiscard]] inline unsigned intact() noexcept {
    const auto& s = state();
    unsigned n = 0;
    for (unsigned i = 0; i < s.slotCount; ++i) n += detail::valueAt(s.slots[i].at) == s.slots[i].now;
    return n;
}
}  // namespace ac6::saveguard
