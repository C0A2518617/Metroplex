# Third-party components

Metroplex's runtime currently uses only the C++ standard library and Windows SDK / DirectX 12 APIs.

| Name | URL | Version | License | Use |
| --- | --- | --- | --- | --- |
| Microsoft Visual C++ / Windows SDK | https://visualstudio.microsoft.com/ | Installed toolchain | Microsoft license | C++20 compiler, Win32, DX12 |
| CMake | https://cmake.org/ | 3.25+ | BSD-3-Clause | Configure and build |
| Ninja | https://ninja-build.org/ | 1.13+ | Apache-2.0 | Build backend |
| Tracy (optional) | https://github.com/wolfpld/tracy | User-selected | BSD-3-Clause | Optional CPU profiler integration |

vcpkg is supported as the dependency manager, but no third-party runtime dependency is required at this stage.
