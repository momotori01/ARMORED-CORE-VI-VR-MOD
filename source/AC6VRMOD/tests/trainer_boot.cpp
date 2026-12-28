// CPU-only boot state machine. All time, window and key observations are simulated.
#include <windows.h>
#define DIRECTINPUT_VERSION 0x0800
#include <dinput.h>
#include <MinHook.h>
#include <cstdio>
#include <cstdlib>
#include "log.h"
// All platform observations used by the step function are synthetic.
static ULONGLONG clockMs = 1000;
static HWND windowToken = reinterpret_cast<HWND>(&clockMs);
static bool inFront = true;
static HWND fakeFront() {
    return inFront ? windowToken : nullptr;
}
static DWORD fakeOwner(HWND, DWORD* out) {
    *out = 5;
    return 1;
}
#define GetForegroundWindow fakeFront
#define GetWindowThreadProcessId fakeOwner
#define GetCurrentProcessId() 5
#define GetTickCount64() clockMs
#define IsIconic(x) FALSE
#include "garage.cpp"
#undef GetForegroundWindow
#undef GetWindowThreadProcessId
#undef GetCurrentProcessId
#undef GetTickCount64
#undef IsIconic
extern "C" MH_STATUS WINAPI MH_CreateHook(LPVOID, LPVOID, LPVOID*) {
    std::abort();
}
extern "C" MH_STATUS WINAPI MH_EnableHook(LPVOID) {
    std::abort();
}
void ervr::Log(LogLevel, const char*, ...) {
    std::abort();
}
#define REQUIRE(c)                                                                                           \
    do {                                                                                                     \
        if (!(c)) {                                                                                          \
            std::printf("FAIL %d %s\n", __LINE__, #c);                                                       \
            return 1;                                                                                        \
        }                                                                                                    \
    } while (false)
int main() {
    using namespace ac6;
    constexpr unsigned codes[] = {DIK_ESCAPE, DIK_DOWN,  DIK_RETURN, DIK_RETURN, DIK_UP,    DIK_RETURN,
                                  DIK_DOWN,   DIK_RIGHT, DIK_RETURN, DIK_ESCAPE, DIK_ESCAPE};
    constexpr unsigned base = inspect::Trainer::base;
    static_assert(std::size(codes) + 1 == std::size(inspect::Trainer::steps));
    auto send = [](unsigned n) { return GarageInspectStep(windowToken, n) != FALSE; };
    inspecting = done = true;
    stepWindow = windowToken;
    REQUIRE(!send(base + 1));
    operationTest = true;
    REQUIRE(!send(base + 1));
    operationConfirms = 2;
    manualTest = true;
    REQUIRE(!send(base + 1));
    manualTest = false;
    inFront = false;
    REQUIRE(!send(base + 1));
    inFront = true;
    for (unsigned i = 0; i < std::size(codes); ++i) {
        REQUIRE(!send(base + i) && !send(base + i + 2));
        REQUIRE(send(base + i + 1) && stepCode == codes[i]);
        REQUIRE(!send(base + i + 1) && !send(base + i + 2));
        clockMs += 1500;
        REQUIRE(!send(base + i + 2)); // No simulated read yet.
        trainerRead = true;
        stepCode = 0; // simulate observed press then release
        REQUIRE(!send(1) && !send(5) && !send(7));
    }
    REQUIRE(!send(base + 1) && !send(base + 12) && !send(0xffffffffu));
    std::puts("PASS Boot private ordered keys and release gate, simulated foreground, no input calls");
}
