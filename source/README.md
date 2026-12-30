# AC6VR 0.9.09 source

This directory contains the 1,483 files from `AC6VRMOD/source.zip` in the [0.9.09 release](https://github.com/momotori01/ARMORED-CORE-VI-VR-MOD/releases/tag/AC6VR-0.9.09). The files under [AC6VRMOD/](AC6VRMOD/) retain their original names, paths and contents. The README inside that snapshot describes an earlier prototype. See the [project page](../README.md) for current installation and play instructions.

## Where to start

| Area | Files |
| --- | --- |
| What happens when you run the download | [Installer](AC6VRMOD/tools/Setup.cs), [package checks](AC6VRMOD/tools/Package.cs) |
| Starting and closing the game | [Launcher](AC6VRMOD/tools/Launcher.cs), [sessions](AC6VRMOD/tools/Session.cs), [Steam launch](AC6VRMOD/tools/SteamStart.cs) |
| Updates and bug reports | [Downloads, file checks and report collection](AC6VRMOD/tools/Support.cs), [garage prompt](AC6VRMOD/src/garage_update.hpp) |
| High-detail textures | [Texture generation](AC6VRMOD/tools/HdTextures.cs) |
| VR and cockpit | [Add-on](AC6VRMOD/src/addon.cpp), [OpenXR](AC6VRMOD/src/xr.cpp), [cockpit](AC6VRMOD/src/cockpit.cpp) |
| Tests and packaging | [Tests](AC6VRMOD/tests/), [packaging script](AC6VRMOD/tools/package.py) |

## Check your download

Run this in PowerShell in the folder containing the downloaded file. It reads the file without running it.

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath .\AC6VR.exe
```

Compare the result with the first row below. The second row is for the source archive inside the installed mod.

| File from release 0.9.09 | SHA-256 |
| --- | --- |
| `AC6VR.exe` | `23e49a588f0e64f6c3dfa7fd40efc88dd29f1ef5cf6981df175fe2e1db71101f` |
| `AC6VRMOD/source.zip` | `5340918607a7d68b4a85b150707f0011067253370972fe36e87d2678ee1b84eb` |

## Build notes

The native code targets Windows x64 with MSVC, C++20 and CMake 3.20 or later. [CMakeLists.txt](AC6VRMOD/CMakeLists.txt) defines the targets and reference paths. [build.ps1](AC6VRMOD/build.ps1) accepts the OpenXR SDK path. See [integrate.ps1](AC6VRMOD/tools/integrate.ps1) for the C# launcher compiler inputs.

A full build needs additional dependencies and assets. These include the OpenXR SDK, ReShade headers, MinHook and the separately licensed models. The integration script expects a development workspace and can deploy files. Read it before running it.

The mod code is licensed under [GPL-3.0](AC6VRMOD/LICENSE). Third-party components and models retain their own terms. See [third-party notices](AC6VRMOD/THIRD_PARTY.md).
