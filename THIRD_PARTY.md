# Third-party components

Metroplex's native runtime uses the C++ standard library and Windows SDK /
DirectX 12 APIs. Its player-facing WebView bundle also includes the React
runtime. The game redistributes the selected third-party components and content
assets listed below.

| Name | URL | Version | License | Use |
| --- | --- | --- | --- | --- |
| Microsoft Visual C++ / Windows SDK | https://visualstudio.microsoft.com/ | Installed toolchain | Microsoft license | C++20 compiler, Win32, DX12 |
| DirectXTex texconv | https://github.com/microsoft/DirectXTex | May 2026 / 2026.5.8.1 | MIT | Build-only BC7 texture conversion; pinned SHA-256 in scripts/compile_bc7_textures.py; executable is not shipped |
| CMake | https://cmake.org/ | 3.25+ | BSD-3-Clause | Configure and build |
| Ninja | https://ninja-build.org/ | 1.13+ | Apache-2.0 | Build backend |
| Tracy (optional) | https://github.com/wolfpld/tracy | v0.14.1 (`30997d5ca6bb632cc10807a1da8a6d3de0aeeb3c`) | BSD-3-Clause | Opt-in, on-demand CPU zones; static client linked only in profiling builds |
| Tabler Icons | https://github.com/tabler/tabler-icons | v3.46.0 (`8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc`) | MIT | Source artwork for the Metroplex UI icon atlas |
| Microsoft Edge WebView2 SDK | https://www.nuget.org/packages/Microsoft.Web.WebView2/ | 1.0.4078.44 | Microsoft software license | Windows 11 player UI host; SDK is statically linked and its notice is packaged |
| Inter | https://github.com/google/fonts/tree/main/ofl/inter | Variable TTF | SIL Open Font License 1.1 | Web UI Latin font; notice in `workplace/fonts/OFL-Inter.txt` |
| Noto Sans JP | https://github.com/google/fonts/tree/main/ofl/notosansjp | Variable TTF | SIL Open Font License 1.1 | Web UI Japanese font; notice in `workplace/fonts/OFL-NotoSansJP.txt` |
| React / React DOM | https://react.dev/ | 19.2.8 | MIT | Player-facing modular WebView UI runtime |
| Scheduler | https://www.npmjs.com/package/scheduler | 0.27.0 | MIT | React rendering scheduler bundled into the WebView UI |
| Node.js / npm | https://nodejs.org/ | Build toolchain | Various | Locked Web UI dependency installation |
| TypeScript / Vite / Vitest | Project lockfile | Locked by `workplace/ui/package-lock.json` | Various permissive licenses | Web UI compilation and tests; not shipped as build tools |
| Sound Effect Lab | https://soundeffect-lab.info/ | Source files listed in `assets_source/audio_sources/PROVENANCE.md` | Site terms | Identified ambient audio in the commercial game; not exposed as a reusable sound library |
| FreeType | https://freetype.org/ | Pinned archive (`534ad3456055ee1f65ecde3bcf22a656a31514d1`) | FreeType License (FTL) | Font rasterization for RmlUi construction UI |
| RmlUi | https://github.com/mikke89/RmlUi | Pinned archive (`ba95ffe8bfb6370efb2cdcca927eaad4710c5413`) | MIT | Native retained construction HUD / prototype UI (`METROPLEX_ENABLE_RMLUI_CONSTRUCTION` / `METROPLEX_ENABLE_RMLUI_PROTOTYPE`) |
| OpenStreetMap contributors | https://www.openstreetmap.org/copyright | Offline cached extracts (`assets_source/geodata/pv_*.json`) | ODbL 1.0 | Offline promotional/benchmark city map inputs (`scripts/build_pv_city_maps.py`); no runtime Overpass requests |
| Geospatial Information Authority of Japan (GSI Tiles) | https://maps.gsi.go.jp/development/ | DEM10B / Global Map DEM (`assets_source/geodata/README.md`) | GSI Terms of Use | Offline Japanese national terrain elevation geodata baking (`assets/geodata/japan_national.mjp`) |

Release effects are generated from code in `scripts/generate_project_sfx.py`.
They do not derive from imported audio; the generated SHA-256 manifest ships
with the WAV files. Unidentified legacy effect imports remain excluded from the
runtime and release package.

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

vcpkg remains available for native dependencies. Web build dependencies are
managed separately through the committed npm lockfile.

## Tracy CPU profiling

`METROPLEX_ENABLE_TRACY=ON` fetches the official v0.14.1 source archive from
https://codeload.github.com/wolfpld/tracy/tar.gz/refs/tags/v0.14.1 and verifies
SHA-256 `bf4af567e9c7524d07f3caa745fad02fb33bd5694f11910750382d1efbb251c1`.
The source remains in the build tree. The build also copies its unmodified
license to `tracy-LICENSE.txt` in the build directory. OFF builds neither fetch
nor link Tracy. Enabled builds use on-demand CPU zones and accept profiler
connections on localhost; sampling, system tracing, and GPU capture are outside
this integration. Use matching v0.14.1 capture/export tools for recorded traces.

Distributions containing the linked Tracy client must retain the following
upstream notice (also available in the fetched source's `LICENSE`):

```text
Tracy Profiler (https://github.com/wolfpld/tracy) is licensed under the
3-clause BSD license.

Copyright (c) 2017-2026, Bartosz Taudul <wolf@nereid.pl>
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:
    * Redistributions of source code must retain the above copyright
      notice, this list of conditions and the following disclaimer.
    * Redistributions in binary form must reproduce the above copyright
      notice, this list of conditions and the following disclaimer in the
      documentation and/or other materials provided with the distribution.
    * Neither the name of the <organization> nor the
      names of its contributors may be used to endorse or promote products
      derived from this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
DISCLAIMED. IN NO EVENT SHALL <COPYRIGHT HOLDER> BE LIABLE FOR ANY
DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
(INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND
ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
(INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## Generated terrain materials (2026-09-22)

The weathered rock, dry grass, hillside soil, forest floor and angular scree
albedos in `assets_source/textures/roads/terrain_*_01.png` were created for
Metroplex with the built-in OpenAI image generation tool. They do not use
Cities: Skylines II textures. Prompts, source artifact identifiers, physical
scales and inspection notes are retained in
`assets_source/textures/roads/terrain_materials_20260922.provenance.txt` and
`docs/TERRAIN_TEXTURE_GENERATION_20260922.md`. They are project-generated
artwork, not a third-party texture pack or scanned physical material set.

## React runtime

The mandatory Web UI build bundles React, React DOM, and Scheduler into
`web_ui/app/metroplex-ui.js`. Exact versions and integrity hashes are locked in
`workplace/ui/package-lock.json`. Their MIT notice is retained at
`third_party/react/LICENSE` and staged as `web_ui/REACT-LICENSE.txt`.

## WebView2 player UI

`METROPLEX_ENABLE_WEB_UI=ON` downloads the pinned Microsoft.Web.WebView2 NuGet
SDK at configure time and links its static loader into the Windows application.
The mandatory `web-ui-release` preset enables it. The SDK package remains in the
build tree; release packages contain its required license and notice. Running
the player UI requires the Microsoft Edge WebView2 Evergreen Runtime available
with supported Windows 11 installations.

## VOICEVOX railway announcements

The packaged Japanese railway announcements use VOICEVOX:冥鳴ひまり (style 14).
The bundled components are VOICEVOX Core C API 0.17.0 (MIT), VOICEVOX ONNX
Runtime 1.17.3, voice model 1.vvm 0.16.4, and the Open JTalk UTF-8 dictionary.
Component origins, pinned versions and checksums are recorded in
`assets_source/voicevox/README.md`. Preserve the component-specific LICENSE,
TERMS, third-party notices and dictionary COPYING files and the voice credit;
check the included model/character conditions before public distribution.

## Background music (CC0)

- "JRPG Music Pack #4 [Calm]" by Juhani Junkala (Calm 2, 3, 5 used as in-game music) — CC0 1.0. https://opengameart.org/content/jrpg-pack-4-calm
- "Town Theme RPG" by cynicmusic (main menu music) — CC0 1.0. https://opengameart.org/content/town-theme-rpg
  The author kindly asks for credit (The Cynic Project / cynicmusic); it is not legally required.
- Converted to 48 kHz stereo ADPCM by ffmpeg (`assets_source/audio/music/`). Originals: `assets_source/audio_sources/music_cc0/`.
- Traffic, car, horn and building-select sounds are synthesized by `scripts/generate_world_sfx.py` (project-owned, no third-party audio).

## FreeType

- Purpose: font rasterization for the native RmlUi construction controls and RmlUi prototype (`tools/rmlui_probe/CMakeLists.txt`).
- Upstream: https://freetype.org/ (pinned SHA-256 `FA3BE35DCD192C98C29531ECEA16AD4CBC24B4D24694F52DB905C83FCC0E3FA5` from commit `534ad3456055ee1f65ecde3bcf22a656a31514d1`).
- License: FreeType License (FTL), `docs/FTL.TXT` in the fetched archive (`rmlui_probe/FreeType-LICENSE.txt` when staged for probe).

## RmlUi

- Purpose: native HTML/CSS-style construction UI and probe (`METROPLEX_ENABLE_RMLUI_CONSTRUCTION` / `METROPLEX_ENABLE_RMLUI_PROTOTYPE`).
- Upstream: https://github.com/mikke89/RmlUi (pinned SHA-256 `ED3162EF67D24B7D91557D710B3734433CFC2A8659C55B4D68A11DE38B178487` from commit `ba95ffe8bfb6370efb2cdcca927eaad4710c5413`).
- License: MIT License (`LICENSE.txt` and `Backends/RmlUi_DirectX/LICENSE.txt`).

## OpenStreetMap and GSI Tiles (offline geodata sources)

- **OpenStreetMap contributors** (ODbL 1.0, https://www.openstreetmap.org/copyright): offline cached extracts (`assets_source/geodata/pv_tokyo.json`, `assets_source/geodata/pv_new_york.json`) converted offline by `scripts/build_pv_city_maps.py`. The runtime makes no live OpenStreetMap or Overpass network requests.
- **Geospatial Information Authority of Japan (GSI Tiles)**: offline terrain elevation tiles (DEM10B / Global Map DEM, `assets_source/geodata/README.md`) used during build-time geodata generation (`assets/geodata/japan_national.mjp`), subject to GSI Terms of Use (https://www.gsi.go.jp/kikakuchousei/kikakuchousei40182.html).
