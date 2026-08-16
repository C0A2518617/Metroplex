# Metroplex custom UI icons

This directory is reserved for Metroplex-owned UI icons whose concepts cannot
be represented clearly by Tabler Icons. Do not place upstream Tabler files
here; those belong under `../tabler/outline/` and must be selected through
`../icon_manifest.inc`.

Custom icons must follow the Metroplex/Tabler visual language:

- SVG with a `0 0 24 24` view box;
- approximately 2 px strokes;
- round line caps and line joins;
- monochrome geometry that can be tinted by the UI;
- no embedded raster images, scripts, external references, fonts, or text;
- a concise source/copyright note in this README when a new icon is added.

Use a Metroplex semantic `UiIcon` name in the manifest. UI code must never
refer to this directory or an SVG filename directly.
