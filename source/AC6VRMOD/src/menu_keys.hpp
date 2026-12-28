#pragma once
// The keyboard and the mouse of the game, for the pages of this MOD over the pause menu (menu_input.hpp).
#include "menu_input.hpp"
#include "mouse_rest.hpp"
#include <MinHook.h>
#include <cstring>

namespace ac6::menuinput {
namespace detail {
using Read = HRESULT(WINAPI*)(IDirectInputDevice8W*, DWORD, LPVOID);
inline Read original{};
inline HRESULT WINAPI read(IDirectInputDevice8W* device, DWORD size, LPVOID data) {
    const auto result = original(device, size, data);
    if (result != DI_OK || !data) return result;
    auto& s = state();
    if (const auto hands = s.hands.load(std::memory_order_acquire)) hands(size, data);
    seen(size, data, GetTickCount64());
    if (size == 256) if (const auto add = s.add.load(std::memory_order_acquire)) add(static_cast<BYTE*>(data));
    calm(size, data);
    if (taken() && (size == 256 || size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2))) std::memset(data, 0, size);
    if (size == sizeof(DIMOUSESTATE) || size == sizeof(DIMOUSESTATE2)) mouserest::pass(static_cast<int32_t*>(data), size, GetTickCount64());
    return result;
}
}  // namespace detail
// Once, off the Present thread: making the device takes a moment. The method is that of every DirectInput device of the process.
// False: the game does not use DirectInput, or the method cannot be hooked. Then only the pad works the pages.
inline bool hook() {
    using Create = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
    const auto module = GetModuleHandleW(L"dinput8.dll");
    const auto create = module ? reinterpret_cast<Create>(GetProcAddress(module, "DirectInput8Create")) : nullptr;
    IDirectInput8W* api{};
    if (detail::original || !create || FAILED(create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8W, reinterpret_cast<void**>(&api), nullptr))) return false;
    IDirectInputDevice8W* keyboard{};
    bool done = false;
    if (SUCCEEDED(api->CreateDevice(GUID_SysKeyboard, &keyboard, nullptr))) {
        void* method = (*reinterpret_cast<void***>(keyboard))[9];  // GetDeviceState
        done = MH_CreateHook(method, reinterpret_cast<void*>(&detail::read), reinterpret_cast<void**>(&detail::original)) == MH_OK && MH_EnableHook(method) == MH_OK;
        keyboard->Release();
    }
    api->Release();
    return done;
}
}  // namespace ac6::menuinput
