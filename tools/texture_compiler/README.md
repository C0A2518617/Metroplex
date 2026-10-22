# Texture compiler

Windows builds run `scripts/compile_bc7_textures.py` after staging runtime assets.
It downloads Microsoft's May 2026 DirectXTex texconv into `build/tools/DirectXTex`,
verifies the pinned SHA-256, and generates 512px building / 1024px road BC7 sRGB
DDS mip chains in the build's `bin/assets/textures/bc7` directory. Source artwork
is untouched. Source hashes make subsequent builds incremental. The converter
is a build tool and is not shipped with the game.

The runtime validates each DDS header and payload. An incomplete array falls
back atomically to the original RGBA8 path and logs a warning. Valid arrays are
read directly as compressed blocks without decoding source artwork or generating
mips at startup. Slice numbers follow the runtime's manifest-ID ordering and
road array ordering. Update the compiler if that array layout changes.

For an existing tool cache, texture builds work offline. The initial compiler
download needs access to the official DirectXTex GitHub release.
