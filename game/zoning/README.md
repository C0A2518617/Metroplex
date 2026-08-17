# Zoning

The player-facing grid follows the authoritative road centreline and uses
deterministic 1 m cells oriented to the local road tangent. Straight, diagonal,
and curved roads therefore keep their zoning rows parallel to the carriageway
instead of snapping to world X/Z. Surface local, collector, and arterial roads
create frontage; highways and grade-separated roads do not. The default
frontage is four cells deep and can be adjusted from one to seven cells.

`engine/land_use/zoning_placement.*` owns grid generation and paint selection.
The placement tool emits ordinary `ZoningRect` cells, so zoning simulation and
save data remain independent of the WebView UI. A drag is committed as one
batch to avoid rebuilding chunk policy once per cell.

The zoning overlay shows unpainted developable cells at low opacity, painted
cells in their land-use colour, and the current hover/drag selection above
both. Each corner samples terrain height independently so the grid follows
slopes without covering the road surface.

The world overlay palette is grey for unzoned frontage, green for residential,
blue for commercial, yellow for industrial, and purple for office. All five
are alpha blended with the terrain. Density levels progress from a pale,
lighter tint to a darker, slightly stronger tint; hover remains the most
visible layer. Authored overlay RGBA uses traffic sentinel `254` in the shared
basic shader path, while `255` remains reserved for cyan road selection.
