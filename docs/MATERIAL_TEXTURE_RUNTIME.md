# Material and Texture Runtime

Texture discovery is driven by `assets_source/textures/buildings/textures.manifest`. Every entry contains stable ID/name, relative file, usage (`BaseColor`, `Normal`, `ORM`, `Emissive`) and author/source/license. The supplied set contains 28 256×256 images. Six files delivered with `.jpg` names had PNG signatures and were renamed to `.png`; the manifest reflects actual encoding.

`TextureRegistry` validates extension and binary signature/dimensions, rejects duplicates and malformed entries, tracks nonresident/requested/resident/failed state, reference counts, source/resident bytes and timestamps, supports eviction and development hot reload, and always owns a generated magenta checker fallback. A missing required BaseColor resolves to fallback; optional Normal/ORM/Emissive resolve to zero/default.

`assets_source/materials/buildings.manifest` declares shared material class, BaseColor and optional maps, UV scale/texel density, roughness, metallic and tint. Materials are registry objects, never per-building copies. The initial library provides 12 shared wall, roof, window/emissive and ground materials.

On Windows, DX12 uses WIC to decode manifest images to RGBA8 and uploads one 28-slice `Texture2DArray`. The building shader selects a slice by surface and deterministic instance variation, uses repeated UVs, and applies age/value/condition state. Resident texture memory is 7,340,032 bytes before allocator padding. Decode failure uses the generated checker without crashing the renderer.

Normal/ORM fields and material classes are supported by the CPU registry but the current DX12 building shader samples BaseColor/emissive-looking window variants only; physically based normal/ORM lighting is a later renderer enhancement.
