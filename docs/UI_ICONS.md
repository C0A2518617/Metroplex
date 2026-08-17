# Metroplex UI Icon System

## Purpose and design goals

Metroplex uses Tabler Icons as its standard UI visual language. Tabler provides
recognizable monochrome symbols on a consistent 24 x 24 grid with approximately
2 px strokes, round caps, and round joins. This lets the city remain the focus
of the screen while common actions are recognized before their labels are read.

Icons replace repetitive action text, not useful information. City names,
population, cash, temperature, time, numeric values, graph labels, window
titles, panel headings, detailed settings, and tooltips remain text where that
is clearer.

The system deliberately vendors only the manifest-selected subset. It never
loads the complete Tabler collection and never parses SVG XML at game runtime.

## License and provenance

The selected artwork comes from the official
[Tabler Icons repository](https://github.com/tabler/tabler-icons), release
[`v3.46.0`](https://github.com/tabler/tabler-icons/releases/tag/v3.46.0),
commit
[`8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc`](https://github.com/tabler/tabler-icons/commit/8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc).
The repository stores source SVGs under
[`icons/outline/`](https://github.com/tabler/tabler-icons/tree/v3.46.0/icons/outline)
and
[`icons/filled/`](https://github.com/tabler/tabler-icons/tree/v3.46.0/icons/filled).

Tabler Icons is MIT licensed. The license permits commercial use,
modification, redistribution, sublicensing, and sale. Its express condition is
that the copyright and permission notice accompany copies or substantial
portions. It does not require an in-game logo, a link in the UI, or disclosure
of Metroplex source code. The full upstream license is stored byte-for-byte at
`third_party/tabler-icons/LICENSE`; provenance and the pinned version are in
`third_party/tabler-icons/README.md` and `third_party/tabler-icons/VERSION`.
Distributions containing the icons or the compiled atlas must include that
notice.

## Source layout

```text
assets_source/ui/icons/
    icon_manifest.inc              single semantic definition
    tabler/
        SHA256SUMS                  selected-source integrity data
        outline/                    pinned upstream SVGs
    custom/
        README.md                   Metroplex-owned icon rules

third_party/tabler-icons/
    LICENSE                         unmodified upstream MIT license
    README.md                       provenance and retrieval details
    VERSION                         pinned release and commit

build/<preset>/bin/assets/ui/icons/
    metroplex_ui_icons.masset       staged compiled runtime atlas asset
```

`assets_source` is development input. Only the compiled `.masset` belongs in
the runtime path.

## Semantic `UiIcon` architecture

`assets_source/ui/icons/icon_manifest.inc` is the single definition of each
Metroplex icon ID:

```cpp
METROPLEX_UI_ICON(Roads, "tabler/outline/road.svg", "Roads")
```

The fields are the Metroplex symbol, source path relative to
`assets_source/ui/icons`, and user-facing tooltip. The file is intentionally an
X-macro include so the enum, metadata tables, compiler, and tests can consume
the same ordered definition without duplicating names.

Game and UI code use `UiIcon::Roads`; they must not use `road.svg`, a Tabler
component name, or a source directory. Multiple semantic IDs may intentionally
select the same artwork. For example, `Rail`, `Metro`, and `Train` remain
separate concepts even while the current Tabler mapping uses `train.svg`. This
keeps a future icon-set swap or a later custom Metro symbol local to the
manifest.

`Missing` is the first entry and maps to Tabler's `notdef.svg`. Numeric enum
values therefore remain deterministic as long as existing rows are not
reordered. Append new IDs instead of reordering or removing shipped IDs unless
the asset compatibility version is deliberately changed.

## Offline SVG-to-runtime pipeline

```text
icon_manifest.inc + selected SVG files
                  |
                  v
metroplex_asset_compiler --compile-ui-icons
                  |
                  v
assets/ui/icons/metroplex_ui_icons.masset
                  |
                  v
runtime atlas load -> UiIcon lookup -> tinted UI draw
```

Compile the atlas with:

```text
metroplex_asset_compiler --compile-ui-icons assets_source/ui/icons/icon_manifest.inc assets_source/ui/icons assets/ui/icons/metroplex_ui_icons.masset
```

Diagnostic and deterministic verification commands are:

```text
metroplex_asset_compiler --inspect-ui-icons assets/ui/icons/metroplex_ui_icons.masset
metroplex_asset_compiler --verify-ui-icons assets_source/ui/icons/icon_manifest.inc assets_source/ui/icons assets/ui/icons/metroplex_ui_icons.masset
```

The runtime asset uses the common `MPLX` container with a strict UI-icon payload
magic and version. It contains a single-page tightly packed R8 atlas at 16, 20,
24, 32, and 48 pixel variants. Entry metadata records the semantic `UiIcon`
value, atlas page, pixel width and height, and atlas x/y coordinates; UVs are
derived and exposed to rendering code as normalized floats. SVG parsing and
rasterization happen only in the offline compiler.

The single atlas minimizes texture resources, descriptors, texture switches,
and draw-call breaks. Identical source mappings remain semantic aliases; the
compiler/runtime contract is keyed by `UiIcon`, never by the upstream filename.

## DPI and sizing

The compiler rasterizes each SVG independently at 16, 20, 24, 32, and 48 px.
The UI chooses the closest appropriate variant for its logical size and DPI
scale instead of enlarging a small bitmap. Layout still reserves a consistent
icon box so switching variants does not move adjacent controls. New display
sizes should be added as build-time variants rather than by introducing runtime
SVG parsing.

## Interaction states

The baseline appearance is:

- Normal: outline icon and neutral foreground.
- Hover: brighter foreground plus a subtle background.
- Selected/active: accent foreground, selected background, and a border or
  indicator where needed.
- Disabled: reduced opacity while retaining a recognizable silhouette.

The initial vendored set uses outline files only. A filled counterpart is not
available for every Tabler symbol, so selection must never depend on a filled
asset. Accent, background, brightness, and a border/indicator provide multiple
state cues and satisfy the requirement not to communicate state by color
alone. A later filled-asset extension belongs in the manifest/compiler
contract, not in scattered UI conditionals.

## Tooltips and hierarchy

The third manifest field is the default tooltip for a semantic icon.
`ui_control_tooltip` is the single product-facing mapping for iconized controls
and may use more specific wording such as `Quick Save`, `Local Road`, or
`Fast Forward (2x)` when multiple controls share one icon. UI call sites do not
embed Tabler filenames. Icon-only major controls show the mapped text on hover;
the current pointer implementation displays it immediately, and a short delay
may be added later without changing the icon API.
Future keyboard/controller focus must expose the same meaning. Tooltips clarify
an icon without restoring permanent labels to every toolbar button.

The bottom bar presents categories, while their tools remain in a sub-toolbar
or panel:

```text
ROAD       -> Roads
ZONING     -> Residential, Commercial, Industrial, Office
TRANSPORT  -> Rail, Metro, Bus, Station, Route
SERVICES   -> Police, Fire, Healthcare, Education, Garbage, Utilities
```

Overview, status/information views, tiles, buildings, bulldozer, budget,
advisor, transit/route map, and statistics use their corresponding semantic
IDs. They are not presented as equal-priority items in one flat row. Metro,
bus, garbage, and other manifest concepts are ready for the corresponding
gameplay features; the current UI does not add dead controls for systems that
do not yet expose an action.

## Accessibility and missing icons

Selected state combines foreground, background, brightness, and border or
indicator treatment. Hover, focus, selection, and disabled state must remain
distinguishable without relying on hue alone. Tooltips provide a textual name
for every icon-only major operation.

The city HUD follows the same icon-first rule. Top status cells use the
semantic service icon (electricity, water, sewage, fire, police, healthcare,
education, roads, housing, employment, budget, and rail) with the percentage
retained as numeric information. The bottom HUD uses Overview/Buildings for
the city block, Demand plus zoning icons for demand bars, and Population,
Budget, Statistics, and Warning for vital values. News keeps its title and
detail text because those are changing city information rather than repeated
action labels; its header is represented by the Advisor icon. Dynamic text is
width-fitted and ellipsized before drawing so these compact panels do not bleed
into neighboring controls at low resolution.

An unknown or absent ID must resolve to `UiIcon::Missing`, never to a null
descriptor or corrupted texture. Debug builds log `Missing UiIcon: <value>`;
release builds draw the compiled `notdef` glyph. The fallback entry is compiled
unconditionally and is also used when atlas validation fails for an individual
lookup.

Disabled controls use reduced surface, border, text, and icon opacity and are
excluded from hit testing. The main menu exercises this path by disabling
Continue and Load when no saved city exists; tests verify both rendering-state
differences and non-interactivity.

## Custom Metroplex icons

Use `assets_source/ui/icons/custom/` only when an existing Tabler symbol would
be misleading. A custom SVG follows the rules in that directory's README: a
24 x 24 view box, approximately 2 px rounded strokes, monochrome/tintable
geometry, and no scripts, fonts, text, embedded raster data, or external
references. Record authorship and copyright there. Add it through a semantic
manifest row and extend the update tool's current Tabler-only path validation
as part of the same reviewed change; UI code still uses only `UiIcon`.

## Adding an upstream icon

1. Search the official [Tabler catalog](https://tabler.io/icons) and prefer the
   clearest concept, not merely a visually attractive shape.
2. Append a semantic row to `icon_manifest.inc`. Do not reuse an upstream name
   as the gameplay API and do not reorder existing rows.
3. Explicitly fetch the pinned selection:

   ```text
   python3 tools/update_ui_icons.py --fetch
   ```

4. Review the new SVG and `assets_source/ui/icons/tabler/SHA256SUMS` diff.
5. Run `python3 tools/update_ui_icons.py` for offline validation.
6. Compile and inspect the atlas, run icon-system tests and Debug/Release
   builds, then verify the icon, state treatment, and tooltip in the game.

The tool downloads each unique manifest-selected SVG once. Duplicate semantic
mappings do not duplicate vendored files.

## Updating Tabler Icons

An upstream update is an explicit maintenance operation, not part of a normal
build:

1. Select a released Tabler tag and immutable commit from the official
   repository.
2. Update the release, commit, raw URL, and expected license SHA-256 constants
   in `tools/update_ui_icons.py`.
3. Update `third_party/tabler-icons/README.md` and `VERSION`.
4. Run `python3 tools/update_ui_icons.py --fetch`. If the manifest intentionally
   removed an upstream file, inspect the reported extras and rerun with
   `--fetch --prune`.
5. Review every changed SVG, renamed/missing icon, license change, and checksum.
6. Run offline validation, atlas compilation, deterministic verification,
   tests, Debug/Release builds, packaging validation, and the GUI checklist.

`--fetch` is the only mode that enables network access. Calling the tool with
no flag performs local validation only. An optional compiler executable can be
run after validation with `--compiler` and repeated `--compiler-arg` values;
arguments beginning with `--` use the `--compiler-arg=value` form. For example:

```text
python3 tools/update_ui_icons.py --compiler out/build/debug/metroplex_asset_compiler.exe --compiler-arg=--compile-ui-icons --compiler-arg=assets_source/ui/icons/icon_manifest.inc --compiler-arg=assets_source/ui/icons --compiler-arg=assets/ui/icons/metroplex_ui_icons.masset
```

## Performance and verification

Routine validation should include texture switches, descriptor use, UI draw
calls, UI CPU time, GPU UI time, and atlas memory. The normal HUD must use the
shared atlas and must not create one texture or descriptor per icon.

The Release showcase capture on 2026-08-17 measured the complete HUD (not just
the icon quads) as follows on the development machine:

- 1920 x 1080: 0.402 ms UI mesh build, 0.013 ms GPU UI time.
- 3840 x 2160: 0.476 ms UI mesh build, 0.045 ms GPU UI time.
- Both: one UI draw call, one texture switch, two descriptors (font + icon),
  one 512 x 1024 R8 atlas page, and 524,288 atlas bytes.

These values are a smoke-test baseline rather than a cross-machine performance
guarantee. Reproduce the visual/performance captures without changing saved
resolution or VSync settings with:

```text
build/release/bin/metroplex.exe --flat-terrain --ui-icon-capture=roads.bmp --ui-icon-capture-mode=roads --ui-icon-capture-width=1920 --ui-icon-capture-height=1080
build/release/bin/metroplex.exe --flat-terrain --ui-icon-capture=zoning.bmp --ui-icon-capture-mode=zoning --ui-icon-capture-width=1280 --ui-icon-capture-height=720
build/release/bin/metroplex.exe --flat-terrain --ui-icon-capture=civic.bmp --ui-icon-capture-mode=civic --ui-icon-capture-width=3840 --ui-icon-capture-height=2160
```

Before release:

- run the updater in offline validation mode;
- compile, inspect, and deterministically verify the `.masset`;
- run existing tests plus icon manifest/compiler/runtime/fallback tests;
- build Debug and Release configurations;
- ensure the packaged game contains the runtime atlas and Tabler MIT notice;
- launch Metroplex and capture screenshots at representative DPI scales;
- check icon recognition, size, stroke weight, spacing, hover, selected,
  disabled, tooltip timing, hierarchy, and viewport occupancy;
- confirm Residential, Commercial, Industrial, and Office remain immediately
  distinguishable and that no unnecessary text-button wall remains.

## WebView2 export

The optional WebView UI reuses the compiled native atlas; it does not load or
ship source SVG. With `METROPLEX_ENABLE_WEB_UI=ON`, CMake runs:

```text
metroplex_asset_compiler --export-web-ui-icons metroplex_ui_icons.masset metroplex_ui_icons.png metroplex_ui_icons.js
```

The exporter converts the R8 coverage page to a white/alpha PNG and writes
semantic coordinates, English tooltips, all five raster sizes, and the native
content hash to JavaScript metadata. Both files are generated from the same
`.masset`, so `icon_manifest.inc` remains the only semantic mapping.

Web markup requests icons without Tabler filenames:

```html
<span data-ui-icon="Roads" data-ui-icon-size="21"></span>
```

`workplace/web_icons.js` selects the smallest raster entry that satisfies the
CSS size multiplied by `devicePixelRatio`, applies the atlas as a CSS mask, and
uses `currentColor` for normal, hover, selected, and disabled styling. Unknown
semantic names resolve to `Missing`. Generated WebView runtime content contains
PNG/JS only and continues to exclude SVG/XML.
