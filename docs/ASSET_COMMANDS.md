# Asset Builder command interface

`metroplex_asset_cli` is the headless, AI-friendly entry point for Asset Builder
Phase 1. It does not bypass the game rules: command batches use the same
`AssetDocument` validation, schema-v3 `.massetproj` serialization, preview mesh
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
| `upsert_material` | `name` | `texture`, `reflectivity`, `roughness`, `emission`, `color` (RGBA), `texture_scale_m` |
| `upsert_object` | `name` and `kind` for a new object; `id` or `name` for an update | `position`, `rotation`, `dimensions`, `array_count`, `array_spacing`, `segments`, `materials` |
| `delete_object` | exactly one of `id` or `name` | — |

Asset types are `building`, `station_component`, `prop`, `vehicle`, and
`infrastructure`. Object kinds are `box`, `plane`, `cylinder`, and
`imported_mesh`.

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
