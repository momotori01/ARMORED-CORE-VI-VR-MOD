#pragma once
// Work that has to be done on the game's thread also while the game loads, when nothing else of the mission runs yet: called with
// every write of the game's camera (write() of camera.cpp), under the lock of the camera. None: nothing.
#include <atomic>
namespace ac6 {
inline std::atomic<void (*)() noexcept> cameraWork{};
}
