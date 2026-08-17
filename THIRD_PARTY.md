# Third-party components

Metroplex's runtime code currently uses only the C++ standard library and
Windows SDK / DirectX 12 APIs. The game also redistributes the selected
third-party content asset listed below.

| Name | URL | Version | License | Use |
| --- | --- | --- | --- | --- |
| Microsoft Visual C++ / Windows SDK | https://visualstudio.microsoft.com/ | Installed toolchain | Microsoft license | C++20 compiler, Win32, DX12 |
| CMake | https://cmake.org/ | 3.25+ | BSD-3-Clause | Configure and build |
| Ninja | https://ninja-build.org/ | 1.13+ | Apache-2.0 | Build backend |
| Tracy (optional) | https://github.com/wolfpld/tracy | User-selected | BSD-3-Clause | Optional CPU profiler integration |
| Tabler Icons | https://github.com/tabler/tabler-icons | v3.46.0 (`8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc`) | MIT | Source artwork for the Metroplex UI icon atlas |
| Microsoft Edge WebView2 SDK | https://www.nuget.org/packages/Microsoft.Web.WebView2/ | 1.0.4078.44 | Microsoft software license | Optional HTML/CSS UI technology probe only |

## Tabler Icons

- Purpose: monochrome UI symbols for controls, construction tools, zoning,
  services, management, environment, transport, and information views.
- Upstream: https://github.com/tabler/tabler-icons
- License: MIT; the complete unmodified notice is stored at
  `third_party/tabler-icons/LICENSE`.
- Provenance: `third_party/tabler-icons/README.md` and
  `third_party/tabler-icons/VERSION`.
- Selected development sources: `assets_source/ui/icons/tabler/outline/`.
- Selection definition: `assets_source/ui/icons/icon_manifest.inc`.
- Runtime derivative: `assets/ui/icons/metroplex_ui_icons.masset`.

The MIT copyright and permission notice must remain with distributions that
contain the selected SVGs or a derived icon atlas. The license permits use,
modification, redistribution, sublicensing, and sale, including use in a
commercial game; it does not require Metroplex source disclosure or on-screen
branding.

vcpkg is supported as the dependency manager, but no additional third-party
runtime code dependency is required at this stage.

## Optional WebView2 UI probe

`METROPLEX_ENABLE_WEB_UI=ON` downloads the pinned Microsoft.Web.WebView2 NuGet
SDK at configure time and links its static loader into the standalone probe.
The option is off by default. The SDK package is held in the build tree and is
not committed or included in normal Metroplex packages. The SDK license and
notice are staged beside the probe executable. Running the probe also requires
the Microsoft Edge WebView2 Evergreen Runtime installed on Windows. This is an
explicit experimental dependency and is not yet a shipping-game requirement.
