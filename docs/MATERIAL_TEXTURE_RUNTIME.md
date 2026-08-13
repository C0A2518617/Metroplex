# Material and Texture Runtime

Texture discovery is driven by `assets_source/textures/buildings/textures.manifest`. Entries contain stable ID/name, relative file, usage (`BaseColor`, `Normal`, `ORM`, `Emissive`) and provenance. Materials expose all four slots plus world-scale UV metadata (`uv_scale`, `texels_per_meter`).

`MaterialRegistry` accepts BaseColor-only manifests. `resolve_material_texture()` supplies the resident flat-normal/AO fallback for missing optional maps without mutating the source definition. Category defaults keep concrete/brick/ground rough, metal reflective and emissive classes bounded.

`TextureRegistry` owns residency, reference counts, hot reload and source/resident byte metrics. Definitions are shared by material ID, so variants do not allocate duplicate GPU resources. The fallback checker is always resident and is used for invalid or missing maps. DX12 uploads resident building textures through the existing Texture2DArray path; the building shader chooses deterministic slices from surface and instance variation.
