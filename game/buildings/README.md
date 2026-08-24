# Buildings

Metroplex ships 30 procedural low-poly growable buildings covering residential,
commercial, industrial, and office uses. Local `+Z` is the authored road-facing
front; parcel placement rotates that front toward the nearest road.

Built-ins use a small set of readable parts rather than a single textured box:
podiums, towers or halls, entrances, canopies, roof equipment, and use-specific
accents. Towers use a secondary facade on their side and crown so their base,
middle, top, and visible faces do not read as one repeated photograph. Roof tint
also varies by use. Keep each definition at eight objects or fewer so a large
city remains cheap to render.

Roadside parcel frontage is density-aware. Low-density zoning keeps parcels at
8 m or less, medium density can assemble up to 12 m, and high/special density can
assemble up to 18 m. The high-density built-ins use 13--16 m footprints with
podiums, wings, and setbacks so they read as urban blocks instead of thin towers.
Occupied parcels loaded from an older save remain intact; new vacant parcels use
the wider rules, and authored geometry is fitted to its saved parcel footprint.

After changing geometry or materials, build the `web-ui-release` preset and run:

```bat
scripts\capture_building_visuals.bat out\building_visual_check --no-pause
```

The capture set contains an overview plus detail pages at 12:00 and 00:00. Detail
pages show the road front and one side from the fixed 45-degree review camera.
