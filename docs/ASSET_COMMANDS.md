# Asset Builder command interface

`metroplex_asset_cli` is the headless, AI-friendly entry point for Asset Builder
Phase 1. It does not bypass the game rules: command batches use the same
`AssetDocument` validation, schema-v5 `.massetproj` serialization, preview mesh
compiler, and immutable `PublishedAssetCatalog` as the in-game UI.

## End-to-end example

Build the required `web-ui-release` preset first, then run:

```powershell
$cli = ".\build\web-ui-release\bin\metroplex_asset_cli.exe"
$project = ".\build\web-ui-release\ai-office.massetproj"
$publishRoot = ".\build\web-ui-release\ai-assets"

& $cli apply .\examples\asset_builder\ai_office.commands.json $project `
  --asset-root .\assets_source
& $cli inspect $project
& $cli validate $project --asset-root .\assets_source
& $cli build $project $publishRoot --asset-root .\assets_source
```

Each successful operation writes one compact JSON object to stdout. Failures
write `{"ok":false,"error":"..."}` to stderr and return a nonzero exit code.
Use `-` instead of a command filename to read a batch from stdin.

`apply` creates directories as needed and saves only after the entire batch and
optional preview validation succeed. Use `--input existing.massetproj` to patch
an existing project; the input may also be the output path. No partial command
result is saved when a command fails.

## Batch format

The root object is intentionally small and versioned:

```json
{
  "version": 1,
  "commands": [
    {"op": "new", "name": "Small Office", "asset_type": "building"}
  ]
}
```

Supported operations:

| Operation | Required fields | Optional fields |
| --- | --- | --- |
| `new` | `name` | `id`, `asset_type`, `provenance` |
| `set_asset` | — | `name`, `asset_type`, `mesh_path`, `provenance`, `size`, `ground_offset`, `orientation`, `preview_camera`, `thumbnail` |
| `set_building` | — | `enabled`, `use`, `density`, `level`, `footprint` (width/depth), `road_frontage`, `scale_range`, `theme` |
| `upsert_material` | `name` | `texture`, `reflectivity`, `roughness`, `emission`, `color` (RGBA), `texture_scale_m`, `alpha_mode` (`opaque` / `mask`), `alpha_cutoff`, `double_sided` |
| `upsert_object` | `name` and `kind` for a new object; `id` or `name` for an update | `position`, `rotation`, `dimensions`, `array_count`, `array_spacing`, `segments`, `materials` |
| `delete_object` | exactly one of `id` or `name` | — |

Asset types are `building`, `station_component`, `prop`, `vehicle`, and
`infrastructure`. Object kinds are `box`, `plane`, `cylinder`, and
`imported_mesh`.

`set_building` marks a Building as a zoned growable candidate. `use` is
`residential`, `commercial`, `industrial`, or `office`; `density` is `low`,
`medium`, or `high`; and `level` is 1..5. `footprint` describes the complete lot
contract, including yard/setback, rather than only the visible mesh bounds.
`road_frontage` must fit that width. The runtime selector rejects a candidate
when the uniform scale needed to fit the parcel falls outside `scale_range`.
Population, employment, occupancy, tax and viability remain simulation-owned.

```json
{"op":"set_building", "enabled":true, "use":"residential",
 "density":"low", "level":1, "footprint":[7,9],
 "road_frontage":7, "scale_range":[0.85,1.15], "theme":"metroplex"}
```

`materials` may be one material name for every face, or an object using `all`,
`sides`, `front`, `back`, `left`, `right`, `top`, and `bottom`. Later, more
specific entries override earlier broad entries:

```json
{
  "materials": {
    "sides": "Facade",
    "top": "Roof",
    "bottom": "Foundation"
  }
}
```

Unknown fields, duplicate JSON keys, missing material names, invalid numbers,
unsafe mesh paths, excessive arrays, and invalid final documents are rejected.
Command input is capped at 1 MiB, 16 nesting levels, 16,384 JSON nodes, and
1,024 commands. Asset Builder's existing document, object, material, instance,
and preview geometry limits still apply after those parsing limits.

Passing `--asset-root` enables the stronger Preview / Validate path, including
Texture manifest lookup, Texture file existence, safe OBJ loading, and generated
vertex/index limits. AI-driven production work should always pass it.

For a texture such as `iron_fence.png`, use a plane with a mask material; do not
use alpha blending:

```json
{"op":"upsert_material", "name":"Fence", "texture":"iron_fence",
 "alpha_mode":"mask", "alpha_cutoff":0.42, "double_sided":true}
```

The bundled utility set is reproducible with:

```powershell
python3 .\tools\generate_utility_asset_projects.py `
  --cli .\build\web-ui-release\bin\metroplex_asset_cli.exe `
  --asset-root .\assets_source `
  --output-root .\assets_source\projects\utilities `
  --command-root .\examples\asset_builder\utilities
```

## Portable model workbench

`tools-external/model-workbench` wraps this contract for AI-assisted model
production on Windows and macOS. Asset Commands JSON remains the source of
truth. Its Python validator and OBJ viewer give fast cross-platform feedback;
the Windows `pipeline --native` step calls this CLI for authoritative project
validation and immutable publication. See
`tools-external/model-workbench/README.md` for setup and the production loop.
